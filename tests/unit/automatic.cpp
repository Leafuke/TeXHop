#include "app/worker.hpp"
#include "app/diagnostics.hpp"
#include "app/report_package.hpp"
#include "app/result.hpp"
#include "app/feedback.hpp"
#include "core/format_policy.hpp"
#include "win32/clipboard.hpp"
#include "fake_port.hpp"
#include <condition_variable>
#include <deque>

namespace {
using namespace texhop;
using namespace texhop::testing;
using namespace std::chrono_literals;

struct Pipeline {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Report> results;
    std::unique_ptr<Fake> adapter{std::make_unique<Fake>()};
    Fake& port{*adapter};
    std::atomic<unsigned> parsed{};
    Worker worker{[this](const Report& r) {
        std::scoped_lock lock(mutex);
        results.push_back(r);
        changed.notify_one();
    }, nullptr, std::make_unique<Clipboard>(std::move(adapter), SessionId{}),
    [this](std::uint64_t) { ++parsed; }};

    Report run(Mode mode = Mode::Auto, std::shared_ptr<const SourcePolicy> policy = {}) {
        auto job = worker.submit(mode,port.seq,{.sources=std::move(policy)});
        return wait(job);
    }
    Report run_wps(Mode mode=Mode::Auto) {
        return wait(worker.submit(mode,port.seq,{.wps=true}));
    }
    Report run_wpp(Mode mode=Mode::Auto,bool writer=false) {
        return wait(worker.submit(mode,port.seq,{.wps=writer,.wpp=true}));
    }
    Report wait(std::uint64_t job,bool idle=true) {
        std::unique_lock lock(mutex);
        CHECK(job && changed.wait_for(lock, 8s, [this]{ return !results.empty(); }));
        auto r = results.front();
        results.pop_front();
        CHECK(!r.worker_stopped && r.commit.job_id == job);
        if (idle) port.audit();
        return r;
    }
};

TEST(T32) {
    Pipeline p;
    auto sample = resource(IDR_MAGNETIZATION);
    while (sample.ends_with('\n') || sample.ends_with('\r')) sample.remove_suffix(1);
    const auto original = to_utf16(sample).value();
    CHECK(original.size() == 192);
    auto rich = encode_cf_html(resource(IDR_MAGNETIZATION_HTML)).value();
    auto* data = reinterpret_cast<char*>(rich.data());
    CHECK(View(data, rich.size()).starts_with("Version:1.0"));
    std::memcpy(data + 8, "0.9", 3);
    for (int i = 1; i <= 2; ++i) {
        p.port.replace(original);
        p.port.extra = {.chromium_token = true, .chromium_url = true};
        p.port.at(F::Html) = rich;
        const auto r = p.run();
        CHECK(r.commit.state == State::Published && r.conversion.path == InputPath::Rich && r.formulas == 3);
        const auto html = decode_cf_html(p.port.at(F::Html)).value().fragment;
        CHECK(html.contains("<mfrac>") && html.contains("检查一下单位"));
        CHECK(!html.contains("data-math-source") && p.port.at(F::Text) == unicode(original));
        CHECK(p.run().commit.error == Error::OwnWrite);
        CHECK(p.port.empties == i);
    }
    CHECK(p.parsed == 2);
}

TEST(T33) {
    Pipeline p;
    p.port.extra.excluded = true;
    CHECK(p.run().commit.error == Error::Protected);
    p.port.extra = {.unknown = true, .files = true};
    CHECK(p.run().commit.error == Error::Embedded);
    p.port.extra = {};
    p.port.source.clear();
    CHECK(p.run().commit.error == Error::SourceDenied);
    CHECK(!p.port.body_reads && !p.port.empties);
    p.port.source = L"editor.exe";
    p.port.at(F::Html) = encode_cf_html(fragment).value();
    CHECK(p.run().commit.error == Error::AlreadyStructured);
    for (auto text : {L"普通文字", L"价格 $10 和 $20", L"\x60$x$\x60", L"\\$5", L"\\[a"}) {
        p.port.replace(text);
        CHECK(p.run().commit.state == State::Unchanged);
    }
    CHECK(!p.port.empties && !p.parsed);
    p.port.replace(L"$x$");
    CHECK(p.run().formulas == 1 && p.parsed == 1 && p.port.empties == 1);
}

TEST(T34) {
    AutoGate gate;
    CHECK(!gate.start(0) && gate.start(7));
    CHECK(!gate.take(7, false));
    CHECK(gate.take(10, false));
    CHECK(!gate.take(10, false));
    CHECK(!gate.take(11, true));   // Own event, even before the result reaches UI.
    CHECK(!gate.take(11, false));  // Duplicate.
    CHECK(gate.take(18, false));
    CHECK(!gate.take(0, false));
    CHECK(gate.start(30) && !gate.take(30, false)); // Resume without catch-up.
    CHECK(gate.take(1, false));    // Sequences may wrap.
}

TEST(T230) {
    Pipeline p;
    AutoGate automatic;
    OnceGate skip;
    using D=AutoGate::Decision;
    const auto now=Clock::now();
    CHECK(automatic.start(p.port.seq));
    auto notify=[&] {
        const auto decision=automatic.observe(p.port.seq,p.port.owner,false,skip,now);
        if (decision==D::Convert) CHECK(p.run().commit.state==State::Published);
        if (decision==D::Skip) p.worker.cancel();
        return decision;
    };
    for (int sample=0;sample<5;++sample) {
        CHECK(skip.arm(p.port.seq,now));
        CHECK(notify()==D::Ignore && skip.armed());
        p.port.replace(sample==1?L"普通文字":L"$x$");
        if (sample==0) {
            p.port.at(F::Html)=encode_cf_html("<p>$x$</p>").value();
            p.port.at(F::Rtf)=bytes(R"({\rtf1\ansi $x$})");
            p.port.extra.unknown=true;
        }
        if (sample==2) p.port.extra.files=true;
        if (sample==3) p.port.source.clear();
        if (sample==4) p.port.extra.excluded=true;
        const auto original=p.port.contents;
        const auto opens=p.port.opens,reads=p.port.reads,empties=p.port.empties;
        CHECK(notify()==D::Skip && !skip.armed() && notify()==D::Ignore);
        CHECK(p.port.opens==opens && p.port.reads==reads && p.port.empties==empties);
        CHECK(p.port.contents==original && !p.port.owner);
        p.port.source=L"ChatGPT.exe";
        p.port.extra={};
        p.port.replace(L"$x$"); // Same text, new external version.
        CHECK(notify()==D::Convert && p.port.empties==empties+1);
        CHECK(notify()==D::Ignore);
    }
}

TEST(T231) {
    Pipeline p;
    p.port.extra.unknown=true;
    const auto pending=p.run(Mode::Manual);
    CHECK(pending.awaiting_confirmation);
    AutoGate automatic;
    OnceGate skip;
    const auto now=Clock::now();
    CHECK(automatic.start(p.port.seq) && skip.arm(p.port.seq,now));
    p.port.replace(L"$b$");
    const auto opens=p.port.opens;
    CHECK(automatic.observe(p.port.seq,false,false,skip,now)==AutoGate::Decision::Skip);
    p.worker.cancel();
    const auto job=pending.commit.job_id;
    CHECK(p.wait(job).commit.error==Error::ConfirmationExpired && !p.worker.decide(job,true));
    CHECK(p.port.opens==opens && !p.port.empties && p.port.at(F::Text)==unicode(L"$b$"));
    p.port.extra={};
    p.port.replace(L"$c$");
    CHECK(automatic.observe(p.port.seq,false,false,skip,now)==AutoGate::Decision::Convert);
    CHECK(p.run().commit.state==State::Published);
}

TEST(T35) {
    Scheduler scheduler;
    auto active = scheduler.submit(Mode::Auto, 30);
    const auto a = scheduler.take();
    CHECK(a && scheduler.submit(Mode::Auto, 31));
    CHECK(scheduler.submit(Mode::Auto, 32));
    CHECK(a->stop.stop_requested() && !scheduler.begin_commit(active, Clock::now()));
    scheduler.finish(active);
    const auto last = scheduler.take();
    CHECK(last && last->request_seq == 32);
    scheduler.cancel();
    CHECK(!scheduler.begin_commit(last->job_id, Clock::now()));

    auto backend = std::make_unique<Fake>();
    auto& port = *backend;
    Clipboard service(std::move(backend), {});
    Request req{4, Mode::Auto, port.seq};
    port.after_read = [&]{ ++port.seq; };
    const auto old = service.read(req).value();
    CHECK(old.snapshot_seq != req.request_seq);
    port.replace(L"普通文字");
    auto r = service.commit(req, old, fragment, []{return true;});
    CHECK(r.error == Error::Stale && !port.empties);
    port.audit();
}

TEST(T36) {
    for (auto mode : {Mode::Manual, Mode::Once, Mode::Auto}) {
        Pipeline p;
        p.port.at(F::Html) = encode_cf_html(to_utf8(input).value()).value();
        const Bytes yes{std::byte{1}, {}, {}, {}};
        p.port.at(F::Cloud) = p.port.at(F::History) = yes;
        const auto original = p.port.contents;
        p.port.synthesized_on_close = 3; // CF_LOCALE, OEM and ANSI on Windows.
        CHECK(p.run(mode).commit.state == State::Published);
        p.worker.cancel();  // Pausing keeps the backup.
        CHECK(p.worker.recovery_sequence() == p.port.seq);
        p.port.synthesized_on_close = 3;
        auto r = p.run(Mode::Restore);
        CHECK(r.commit.state == State::Restored && r.commit.error == Error::None);
        CHECK(p.port.contents == original && !p.worker.recovery_sequence());
        CHECK(p.run().commit.error == Error::OwnWrite);
        CHECK(p.run(Mode::Restore).commit.error == Error::Stale);
        CHECK(p.run(Mode::Manual).commit.state == State::Published);
        p.port.replace(L"new");
        CHECK(p.run(Mode::Restore).commit.error == Error::Stale);
        CHECK(p.port.at(F::Text) == unicode(L"new") && !p.worker.recovery_sequence());
        CHECK(p.port.empties == 3);
    }
}

TEST(T37) {
    for (int fault = 0; fault < 6; ++fault) {
        Pipeline p;
        p.port.at(F::Html) = encode_cf_html(to_utf8(input).value()).value();
        CHECK(p.run().commit.state == State::Published);
        const auto first = p.port.attempts + 1;
        switch (fault) {
        case 0: p.port.fail_set.insert(first + 1); break;
        case 1: p.port.fail_set = {first, first + 1}; break;
        case 2: p.port.fail_close.insert(p.port.closes + 1); break;
        case 3: p.port.fail_alloc.insert(p.port.allocations + 1); break;
        case 4: p.port.owner = false; break;
        case 5: p.port.busy.insert(p.port.opens + 1); break;
        }
        const auto result = p.run(Mode::Restore).commit;
        if (!fault) CHECK(result.state == State::TextOnly && result.has_text);
        if (fault == 1 || fault == 2) CHECK(result.state == State::Unconfirmed);
        if (fault == 3 || fault == 4) CHECK(result.state == State::Unchanged && p.port.empties == 1);
        if (fault == 3) CHECK(p.run(Mode::Restore).commit.state == State::Restored);
        if (fault == 5) CHECK(result.state == State::Restored);
        CHECK(!p.worker.recovery_sequence());
    }
}

TEST(T38) {
    Feedback feedback;
    const auto t = Clock::now();
    feedback.begin(1, t);
    CHECK(!feedback.slow(1, t + 1s)); // Costs alone don't announce prices/ordinary text.
    feedback.parsed(1);
    CHECK(!feedback.slow(1, t + 199ms));
    CHECK(feedback.slow(1, t + 200ms));
    feedback.begin(2, t);
    feedback.parsed(1);
    CHECK(!feedback.slow(1, t + 1s) && !feedback.slow(2, t + 1s));
    feedback.parsed(2);
    feedback.reset();
    CHECK(!feedback.slow(2, t + 1s));
}

TEST(T39) {
    Pipeline p;
    p.worker.prewarm();
    const auto doc = to_utf16(resource(IDR_SAMPLE)).value();
    for (int i = 0; i < 5; ++i) {
        p.port.replace(doc);
        auto r = p.run();
        CHECK(r.formulas == 6 && r.commit.state == State::Published);
        CHECK(p.port.at(F::Text) == unicode(doc));
    }
    CHECK(p.parsed == 5 && p.port.empties == 5 && p.port.body_reads == 5);
}

TEST(T44) {
    Pipeline p;
    AutoGate gate;
    auto filter = std::make_shared<SourcePolicy>();
    filter->scope = SourcePolicy::Scope::Exclude;
    filter->names = {L"code.exe"};
    CHECK(gate.start(p.port.seq));
    CHECK(!gate.take(p.port.seq, false));
    for (int i = 0; i < 3; ++i) {
        p.port.source = L"ChatGPT.exe";
        p.port.replace(L"正文 $x$ 和 \\[\\frac{a}{b}\\]");
        p.port.at(F::Html) = encode_cf_html(R"(<p>正文 $x$ 和 \[\frac{a}{b}\]</p>)").value();
        p.port.extra = {.chromium_url = true};
        const auto original = p.port.contents;
        CHECK(gate.take(p.port.seq, false));
        const auto result = p.run(Mode::Auto, filter);
        CHECK(result.formulas == 2 && result.commit.state == State::Published);
        CHECK(!gate.take(p.port.seq, true));
        p.worker.cancel();
        CHECK(p.run(Mode::Restore).commit.state == State::Restored);
        CHECK(p.port.contents == original && !gate.take(p.port.seq, true));
        CHECK(gate.start(p.port.seq));
        p.port.source = L"Code.exe";
        p.port.replace(L"$x$");
        const auto reads = p.port.body_reads;
        CHECK(gate.take(p.port.seq, false));
        CHECK(p.run(Mode::Auto, filter).commit.error == Error::SourceDenied);
        CHECK(p.port.body_reads == reads);
        CHECK(p.run(Mode::Manual, filter).commit.state == State::Published);
        CHECK(p.run(Mode::Restore).commit.state == State::Restored);
    }
    CHECK(p.port.empties == 12 && p.parsed == 3);
}
TEST(T60) {
    Pipeline p;
    Bytes reference;
    const auto html = encode_cf_html(resource(IDR_LECTURE_HTML)).value();
    auto text = to_utf16(resource(IDR_LECTURE_TEXT)).value();
    for (auto mode : {Mode::Once, Mode::Manual, Mode::Auto}) {
        p.port.replace(text);
        p.port.at(F::Html)=html;
        p.port.extra={.chromium_token=true, .chromium_url=true};
        auto r=p.run(mode);
        CHECK(r.commit.state==State::Published && r.formulas==3 && r.conversion.path==InputPath::Rich);
        if (reference.empty()) reference=p.port.at(F::Html);
        CHECK(p.port.at(F::Html)==reference && p.port.at(F::Text)==unicode(text));
        CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.at(F::Html)==html);
    }
}
TEST(T68) {
    Pipeline p;
    p.port.replace(L"x 和 y");
    p.port.at(F::Html)=encode_cf_html("<math><mi>x</mi></math> 和 <span data-math-source='y'>y</span>").value();
    auto r=p.run();
    CHECK(r.commit.state==State::Published && r.formulas==1 && r.conversion.preserved==1);
    CHECK(p.run().commit.error==Error::OwnWrite);
    p.port.replace(L"新复制 $a$");
    p.port.at(F::Html)=encode_cf_html("<p>新复制 $b$</p>").value();
    auto mismatch = p.run();
    CHECK(mismatch.conversion_error && mismatch.conversion_error->code==ConvertCode::SourceMismatch &&
          p.port.empties==1);
    p.port.extra.excluded=true;
    const auto reads=p.port.body_reads;
    for (auto m : {Mode::Once,Mode::Auto,Mode::Manual}) CHECK(p.run(m).commit.error==Error::Protected);
    CHECK(p.port.body_reads==reads && p.port.empties==1);
    CHECK(p.run(Mode::Restore).commit.error==Error::Stale);
}

TEST(T71) {
    Pipeline p;
    for (auto mode : {Mode::Manual,Mode::Once,Mode::Auto}) {
        p.port.replace(L"$x$ −x");
        p.port.at(F::Html) = encode_cf_html("<p>$x$ <span data-math-source='x'>−x</span></p>").value();
        const auto before = p.port.contents;
        const auto r=p.run(mode);
        CHECK(r.conversion_error && r.conversion_error->conflict==Conflict::Sign);
        CHECK(r.commit.state==State::Unchanged && p.port.empties==0 && p.port.contents==before);
    }
    std::wstring text;
    for(int i=0;i<19;++i) text+=L"$a$ ";
    p.port.replace(text+L"$\\bad$");
    const auto before=p.port.contents;
    auto r=p.run();
    CHECK(r.formulas==19 && r.conversion.literal==1 && r.conversion.first_issue);
    CHECK(r.conversion.first_issue->formula_number==20);
    CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.contents==before);
}


TEST(T78) {
    Pipeline p;
    Bytes reference;
    const auto text=to_utf16(resource(IDR_LECTURE_TEXT)).value();
    const auto html=encode_cf_html(resource(IDR_LECTURE_HTML)).value();
    for(auto lang:{Language::Chinese,Language::English}) for(auto mode:{Mode::Auto,Mode::Manual,Mode::Once}) {
        select_language(lang);
        p.port.replace(text);
        p.port.at(F::Html)=html;
        CHECK(p.run(mode).commit.state==State::Published);
        if(reference.empty()) reference=p.port.at(F::Html);
        CHECK(reference==p.port.at(F::Html) && p.port.at(F::Text)==unicode(text));
        const auto seq=p.worker.recovery_sequence();
        select_language(lang==Language::Chinese ? Language::English : Language::Chinese);
        CHECK(seq && seq==p.worker.recovery_sequence());
        CHECK(p.run(Mode::Restore).commit.state==State::Restored);
        CHECK(html==p.port.at(F::Html) && p.port.at(F::Text)==unicode(text));
    }
    select_language(Language::System);
}


TEST(T81) {
    Pipeline p;
    RecentConversion latest;
    CHECK(!latest.get());
    p.port.source=L"Codex.exe";
    p.port.replace(L"private $a$ $\\bad$");
    auto r=p.run(Mode::Once);
    CHECK(r.mode==Mode::Once && r.rendered && r.source_exe==L"Codex.exe");
    CHECK(r.sequence==p.port.seq && r.elapsed>=r.render_time);
    CHECK(r.conversion.first_issue && r.conversion.first_issue->formula_number==2);
    CHECK(!latest.accept(r,r.commit.job_id+1,p.port.seq));
    CHECK(latest.accept(r,r.commit.job_id,p.port.seq));
    p.worker.cancel();
    select_language(Language::Chinese);
    CHECK(describe(*latest.get()).contains(L"保留源码"));
    select_language(Language::English);
    CHECK(describe(*latest.get()).contains(L"1 equation left as LaTeX"));
    CHECK(!latest.expire(p.port.seq));
    p.port.replace(L"$b$");
    CHECK(latest.expire(p.port.seq) && !latest.get());
    CHECK(!latest.accept(r,r.commit.job_id,p.port.seq));
    auto next=p.run(Mode::Manual);
    CHECK(latest.accept(next,next.commit.job_id,p.port.seq));
    CHECK(!latest.accept(r,next.commit.job_id,p.port.seq));
    CHECK(latest.get()->commit.job_id==next.commit.job_id);
    auto restore=p.run(Mode::Restore);
    CHECK(restore.commit.state==State::Restored);
    CHECK(!latest.accept(restore,restore.commit.job_id,p.port.seq) && !latest.get());
    select_language(Language::System);
}
TEST(T82) {
    Pipeline p;
    p.port.replace(L"$x$");
    p.port.extra.excluded=true;
    for(auto mode:{Mode::Manual,Mode::Once,Mode::Auto}) {
        auto r=p.run(mode);
        CHECK(r.commit.error==Error::Protected && r.source_exe.empty() && !p.port.body_reads);
    }
    p.port.extra.excluded=false;
    auto policy=std::make_shared<SourcePolicy>();
    policy->scope=SourcePolicy::Scope::Include;
    CHECK(p.run(Mode::Auto,policy).source_exe.empty() && !p.port.body_reads);
    for (auto name : {L"C:\\private\\app.exe", L"not an app", L"bad\n.exe",L"test\u202e.exe"}) {
        p.port.replace(L"$x$");
        p.port.source=name;
        auto r=p.run(Mode::Manual);
        CHECK(r.commit.state==State::Published && r.source_exe.empty());
    }
}
TEST(T83) {
    RecentConversion latest;
    Report r;
    r.commit.job_id=5;
    r.sequence=71;
    r.conversion_error=ConvertReason{ConvertCode::SourceMismatch,{},8,Conflict::Exponent};
    CHECK(latest.accept(r,5,71));
    select_language(Language::English);
    CHECK(describe(*latest.get())==L"Equation 8 · Superscripts disagree");
    r.conversion_error.reset();
    r.commit.state=State::TextOnly;
    CHECK(latest.accept(r,5,71) && describe(*latest.get())==tr(Msg::TextOnly));
    r.commit.state=State::Unconfirmed;
    CHECK(latest.accept(r,5,71) && describe(*latest.get())==tr(Msg::Unconfirmed));
    CHECK(latest.expire(0) && !latest.get());
    select_language(Language::System);
}

TEST(T85) {
    Pipeline p;
    for (auto mode : {Mode::Manual, Mode::Once, Mode::Auto}) {
        for (auto html : {"$a$ $x<sup>2</sup>$", "$a$ $x<span style='vertical-align:sub'>2</span>$",
                          "$a$ <span data-math-source='x2'>x<sub>2</sub></span>"}) {
            p.port.replace(std::string_view(html).contains("data-math") ? L"$a$ x2" : L"$a$ $x2$");
            p.port.at(F::Html)=encode_cf_html(html).value();
            const auto original=p.port.contents;
            auto r=p.run(mode);
            CHECK(r.conversion_error && r.conversion_error->code==ConvertCode::SourceMismatch);
            CHECK(r.conversion_error->formula_number==2 && p.port.empties==0 && p.port.contents==original);
        }
    }
}

TEST(T87) {
    Pipeline p;
    for (auto mode : {Mode::Manual,Mode::Once,Mode::Auto}) {
        auto original=to_utf16(resource(IDR_COMPLEX)).value();
        p.port.replace(original);
        p.port.at(F::Html)=encode_cf_html(resource(IDR_COMPLEX_KATEX)).value();
        const auto before=p.port.contents;
        auto r=p.run(mode);
        CHECK(r.commit.state==State::Published && r.conversion.preserved==6 && r.formulas==0);
        CHECK(p.port.at(F::Text)==unicode(original));
        CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.contents==before);
    }
}

TEST(T88) {
    Pipeline p;
    p.port.replace(L"secret_text $q$ $\\secretMacro$");
    p.port.source=L"private-##.exe";
    p.port.at(F::Html)=encode_cf_html(
        "<p><a href='https://private.example/test'>secret_text</a> $q$ $\\secretMacro$</p>").value();
    auto report=p.run(Mode::Manual);
    const auto event=diagnostics::summarize(report);
    CHECK(event.profile && event.profile->inlines==1 && event.profile->first==2);
    CHECK(event.read_ms && event.convert_ms && event.write_ms);
    const auto encoded=diagnostics::details(event);
    CHECK(encoded.contains("parse-failed") && encoded.contains("published") && encoded.contains("unicode+html"));
    CHECK(!encoded.contains("private") && !encoded.contains("secret") && !encoded.contains("https"));
    const auto restored=diagnostics::summarize(p.run(Mode::Restore));
    CHECK(restored.write_ms && !restored.convert_ms && !restored.read_ms && !restored.profile);
    p.port.replace(L"secret");
    p.port.extra.excluded=true;
    const auto before=p.port.body_reads;
    auto rejected=diagnostics::summarize(p.run());
    CHECK(before==p.port.body_reads && !rejected.profile && rejected.read_ms && !rejected.convert_ms);
    const auto summary=diagnostics::details(rejected);
    CHECK(summary.contains("protected") && summary.contains("\"convert_ms\":null"));
    CHECK(summary.contains("\"input\":null") && !summary.contains("private"));
    p.port.extra.excluded=false;
    p.port.busy={p.port.opens+1,p.port.opens+2,p.port.opens+3,p.port.opens+4};
    const auto busy=diagnostics::summarize(p.run());
    CHECK(busy.read_retries==3 && busy.read_ms && *busy.read_ms>0 && !busy.write_ms);
}

TEST(T89) {
    diagnostics::History log;
    const auto t=Clock::now();
    Report r;
    r.commit.job_id=8;
    r.started=t;
    r.sequence=8;
    r.source_exe=L"private.exe";
    CHECK(!log.record(r,t));
    log.start(t+1s);
    CHECK(!log.record(r,t+2s));
    for(int i=0;i<201;++i) {
        r.started=t+2s+i*1s;
        CHECK(log.record(r,r.started+1ms));
    }
    CHECK(log.entries().size()==200 && log.entries().front().id==2);
    CHECK(log.remaining(t+899s)==2s && !log.active(t+901s));
    CHECK(!log.record(r,t+901s));
    log.expire(t+905s);
    CHECK(log.entries().size()==198);
    log.expire(t+1200s);
    CHECK(log.entries().empty());
    log.start(t+1200s);
    r.started=t+1201s;
    CHECK(log.record(r,r.started));
    log.stop();
    CHECK(!log.record(r,t+1202s) && log.entries().size()==1);
    log.start(t+1203s);
    log.clear(t+1204s);
    CHECK(log.entries().empty() && !log.record(r,t+1205s));
}

TEST(T95) {
    Pipeline p;
    const auto md=to_utf16(resource(IDR_COMPLEX)).value();
    for (auto mode:{Mode::Manual,Mode::Once,Mode::Auto}) {
        for (bool html:{false,true}) {
            p.port.replace(md);
            if (html) p.port.at(F::Html)=encode_cf_html(resource(IDR_COMPLEX_KATEX)).value();
            const auto before=p.port.contents;
            const auto r=p.run(mode);
            CHECK(r.commit.state==State::Published && r.profile && r.profile->displays==6);
            CHECK(r.profile->structure==(html ? inspection::Structure::KaTeX : inspection::Structure::Delimiters));
            CHECK(r.formulas+r.conversion.preserved==6 && !r.conversion.literal);
            CHECK(p.port.at(F::Text)==unicode(md));
            const auto packet=decode_cf_html(p.port.at(F::Html));
            CHECK(packet && packet->fragment.contains("<maligngroup />") &&
                  packet->fragment.contains("<msqrt>") && packet->fragment.contains("<mover"));
            CHECK(!packet->fragment.contains("<svg") && !packet->fragment.contains("annotation"));
            CHECK(p.run(Mode::Restore).commit.state==State::Restored && before==p.port.contents);
        }
    }
}

TEST(T96) {
    Pipeline p;
    for (auto mode : {Mode::Manual,Mode::Auto,Mode::Once}) {
        for (const auto* field : {"data-latex","data-tex","DATA-TEX"}) {
            const auto lead=std::string("<span role='math' ")+field;
            p.port.replace(L"磁场 x²");
            p.port.at(F::Html)=encode_cf_html("磁场 "+lead+" = 'x^2'>x²</span>").value();
            const auto original=p.port.contents;
            auto r=p.run(mode);
            CHECK(r.commit.state==State::Published && r.formulas==1);
            CHECK(r.profile && r.profile->structure==inspection::Structure::Attribute);
            CHECK(decode_cf_html(p.port.at(F::Html))->fragment.contains("<msup>"));
            CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.contents==original);
            const auto empties=p.port.empties;
            p.port.replace(L"x²");
            p.port.at(F::Html)=encode_cf_html(lead+"='x^3'>x²</span>").value();
            const auto bad=p.run(mode);
            CHECK(bad.conversion_error && bad.conversion_error->conflict==Conflict::Exponent);
            CHECK(p.port.empties==empties);
        }
    }
    p.port.replace(L"x²");
    p.port.at(F::Html)=encode_cf_html("<span data-latex='x^2'>x²</span>").value();
    CHECK(p.run().commit.state==State::Unchanged);
}

} // namespace

TEST(T104) {
    using namespace texhop;
    Report r;
    r.mode=Mode::Auto;
    r.sequence=r.commit.written_seq=7;
    r.commit.state=CommitState::Published;
    for (auto n:{Notice::Smart,Notice::Each,Notice::Issues}) {
        CHECK(automatic_cue(r,n,true,8)==Cue::Silent);
        CHECK(automatic_cue(r,n,false,7)==(n==Notice::Each ? Cue::Ready : Cue::Silent));
        CHECK(automatic_cue(r,n,true,7)==(n==Notice::Issues ? Cue::Silent : Cue::Ready));
        auto changed=r;
        changed.conversion.path=InputPath::Reflow;
        CHECK(automatic_cue(changed,n,false,7)==Cue::Changed);
        changed.conversion.path=InputPath::Rich;
        changed.conversion.literal=1;
        CHECK(automatic_cue(changed,n,false,7)==Cue::Changed);
        changed.commit.state=CommitState::Unchanged;
        changed.conversion_error=ConvertReason{ConvertCode::SourceMismatch,{},2,Conflict::Exponent};
        CHECK(automatic_cue(changed,n,false,7)==Cue::Failed);
        for (auto code:{ConvertCode::NoMath,ConvertCode::AlreadyStructured,ConvertCode::Cancelled}) {
            changed.conversion_error->code=code;
            CHECK(automatic_cue(changed,n,true,7)==Cue::Silent);
        }
        changed.commit.state=CommitState::Unconfirmed;
        CHECK(automatic_cue(changed,n,false,8)==Cue::Critical);
    }
}

TEST(T108) {
    Pipeline p;
    p.port.source=L"Notepad.exe";
    classify_registered(p.port.extra,L"DataObject");
    CHECK(classify_standard(p.port.extra,CF_TEXT));
    CHECK(classify_standard(p.port.extra,CF_UNICODETEXT));
    classify_registered(p.port.extra,L"EnterpriseDataProtectionId");
    classify_registered(p.port.extra,L"Ole Private Data");
    CHECK(classify_standard(p.port.extra,CF_LOCALE));
    CHECK(classify_standard(p.port.extra,CF_OEMTEXT));
    p.port.replace(LR"(利用 \[ \int_0^{2\pi}\cos^2\theta\,\mathrm d\theta =\int_0^{2\pi}\sin^2\theta\,\mathrm d\theta =\pi, \] 得到)");
    auto original=p.port.at(F::Text);
    const auto r=p.run();
    CHECK(r.commit.state==State::Published && r.formulas==1);
    const auto html=decode_cf_html(p.port.at(F::Html)).value().fragment;
    CHECK(html.contains("∫") && html.find("∫")!=html.rfind("∫") && html.contains("π"));
    CHECK(original==p.port.at(F::Text));
    CHECK(p.port.reads==1 && p.port.opens==2 && p.port.empties==1);
}

TEST(T108_Metadata) {
    for (auto mode:{Mode::Auto,Mode::Once,Mode::Manual}) {
        for (auto name:{L"EnterpriseDataProtectionId",L"X-Application-MimeType-XWeChat",
                        L"x-application-mimetype-xwechat",L"ole private data",L"DATAOBJECT"}) {
            Pipeline p;
            classify_registered(p.port.extra,name);
            p.port.replace(L"文字 \\[x^2\\]");
            const auto result=p.run(mode);
            CHECK(result.commit.state==State::Published && result.formulas==1);
            CHECK(p.port.reads==1 && p.port.empties==1);
        }
    }
}

TEST(T108_Chat) {
    Pipeline p;
    p.port.source=L"Weixin.exe";
    classify_registered(p.port.extra,L"x-application-mimetype-xwechat");
    p.port.replace(L"普通文字 $x$");
    CHECK(p.run().commit.state==State::Published);
    p.port.replace(L"@同学\u2005 $x$");
    CHECK(p.run().commit.error==Error::NeedsConfirmation);
    CHECK(p.port.empties==1);
}

TEST(T108_Multiline) {
    Pipeline p;
    p.port.source=L"Notepad.exe";
    classify_registered(p.port.extra,L"dataobject");
    classify_registered(p.port.extra,L"OLE PRIVATE DATA");
    classify_registered(p.port.extra,L"enterprisedataprotectionid");
    p.port.replace(L"利用\r\n\\[ x=1 \\]\r\n得到\r\n\r\n利用\r\n\\[ x=1 \\]\r\n"
                   L"得到\r\n\\[ y=2 \\]\r\n因此\r\n\\[ \\boxed{x+y=3} \\]\r\n");
    const auto original=p.port.at(F::Text);
    const auto r=p.run();
    CHECK(r.commit.state==State::Published && r.formulas==4);
    CHECK(decode_cf_html(p.port.at(F::Html)).value().fragment.contains("<menclose"));
    CHECK(p.port.at(F::Text)==original);
}

TEST(T109) {
    for (const auto* exe:{L"QQ.exe",L"Weixin.exe",L"WeChat.exe",L"ONENOTE.EXE",L"WINWORD.EXE",
                          L"Code.exe",L"firefox.exe",L"chrome.exe",L"Codex.exe",L"other.exe"}) {
        Pipeline p;
        p.port.source=exe;
        classify_registered(p.port.extra,L"Unknown private format");
        p.port.replace(L"测试 $x$");
        p.port.at(F::Html)=encode_cf_html("<p>测试 $x$</p>").value();
        CHECK(p.run().commit.state==State::Published && p.port.reads==2);
        p.port.extra={};
        p.port.replace(L"测试 $x$");
        CHECK(p.run().commit.state==State::Published);
    }
}

TEST(T109_Chat) {
    for (auto kind:{F::QQ,F::WeChat}) {
        Pipeline p;
        const bool qq=kind==F::QQ;
        p.port.source=qq ? L"QQ.exe" : L"Weixin.exe";
        classify_registered(p.port.extra,qq ? L"QQ_Unicode_RichEdit_Format" : L"WeChat_RichEdit_Format");
        classify_registered(p.port.extra,L"Editor internal metadata");
        p.port.replace(L"文字 $a$");
        p.port.at(kind)=bytes(qq ?
            R"(<QQRichEditFormat><EditElement type="0"><![CDATA[文字 $a$]]></EditElement></QQRichEditFormat>)" :
            R"(<WeChatRichEditFormat><EditElement type="0"><![CDATA[文字 $a$]]></EditElement></WeChatRichEditFormat>)");
        const auto r=p.run();
        CHECK(r.commit.state==State::Published && r.formulas==1 && r.limited_restore);
        p.port.replace(L"文字 $a$");
        p.port.at(kind)=bytes("<unexpected/>");
        p.port.at(F::Html)=encode_cf_html("<p>文字 $a$</p>").value();
        CHECK(p.run().commit.error==Error::NeedsConfirmation && p.port.empties==1);
    }
}

TEST(T109_OneNote) {
    for (auto mode:{Mode::Auto,Mode::Once,Mode::Manual}) {
        Pipeline p;
        p.port.source=L"ONENOTE.EXE";
        // Observed OneNote format set. The text and HTML are synthetic.
        auto& f=p.port.extra;
        classify_registered(f,L"DataObject");
        classify_registered(f,L"OneNote 2016 Internal");
        for (auto id:{CF_UNICODETEXT,CF_TEXT,CF_ENHMETAFILE,CF_LOCALE,CF_OEMTEXT,CF_METAFILEPICT})
            CHECK(classify_standard(f,id));
        classify_registered(f,L"Ole Private Data");
        p.port.replace(L"利用\r\n\\[ \\int_0^1 x\\,dx=1/2 \\]\r\n得到 \\(x=2\\)\r\n");
        const auto original=p.port.at(F::Text);
        const auto html=encode_cf_html(R"(<div><p><b>利用</b></p><p><span lang="zh-CN">\[ \int_0^1 x\,dx=1/2 \]</span></p><p>得到 \(x=2\)</p></div>)").value();
        p.port.at(F::Html)=html;
        const auto r=p.run(mode);
        CHECK(r.commit.state==State::Published && r.formulas==2 && r.conversion.path==InputPath::Rich);
        CHECK(r.limited_restore && p.worker.limited_restore() && p.port.reads==2);
        auto out=decode_cf_html(p.port.at(F::Html)).value().fragment;
        CHECK(out.contains("<strong>利用</strong>") && out.contains("∫") && p.port.at(F::Text)==original);
        CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.at(F::Html)==html);
    }
}

TEST(T243) {
    for (auto mode:{Mode::Auto,Mode::Once,Mode::Manual}) {
        Pipeline p;
        p.port.source=L"ONENOTE.EXE";
        classify_registered(p.port.extra,L"OneNote 2016 Internal");
        CHECK(classify_standard(p.port.extra,CF_ENHMETAFILE));
        CHECK(classify_standard(p.port.extra,CF_METAFILEPICT));
        constexpr auto source=L"前文 $w$\r\n\\[\r\n\\begin{aligned}\r\nx&=\\alpha y\\\\\r\n"
                              L"&=z\r\n\\end{aligned}\r\n\\]\r\n结论";
        const auto page=[](std::string_view middle) {
            return encode_cf_html("<p><b>前文</b> $w$</p><p>\\[</p><p>\\begin{aligned}</p>"+
                std::string(middle)+"<p>&amp;=z</p><p>\\end{aligned}</p><p>\\]</p><p>结论</p>").value();
        };
        p.port.replace(source);
        p.port.at(F::Html)=page("<p>x&amp;=\\alpha\r\ny\\\\</p>");
        const auto original=p.port.contents;
        const auto converted=p.run(mode);
        CHECK(converted.commit.state==State::Published && converted.formulas==2);
        CHECK(converted.conversion.path==InputPath::Rich && !converted.plain_fallback);
        CHECK(converted.limited_restore && p.port.at(F::Text)==unicode(source));
        const auto html=decode_cf_html(p.port.at(F::Html)).value().fragment;
        CHECK(html.contains("<strong>前文</strong>") && html.contains("<maligngroup />") &&
              html.ends_with("<p>结论</p>"));
        CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.contents==original);
        const auto clears=p.port.empties;
        for (auto bad:{"<p>x&amp;=\\alpha\r\nq\\\\</p>", "<p>x&amp;=\\alpha <sup>y</sup>\\\\</p>",
                       "<p>x&amp;=\\alpha <img>y\\\\</p>", "<p><code>x&amp;=\\alpha y\\\\</code></p>"}) {
            p.port.replace(source);
            p.port.at(F::Html)=page(bad);
            const auto before=p.port.contents;
            const auto r=p.run(mode);
            CHECK(r.commit.state==State::Unchanged && !r.awaiting_confirmation && r.conversion_error);
            CHECK(p.port.empties==clears && p.port.contents==before);
        }
    }
}

TEST(T247) {
    constexpr auto source=L"| 温度 | 标记 |\r\n|---|---|\r\n| \\(5℃\\) | \\(A、B\\) |";
    const auto page=[](View body) {
        return encode_cf_html("<table><tr><th>温度</th><th>标记</th></tr><tr>"+
            std::string(body)+"</tr></table>").value();
    };
    for (auto mode:{Mode::Auto,Mode::Once,Mode::Manual}) {
        Pipeline p;
        p.port.replace(source);
        p.port.at(F::Html)=page(R"(<td>\(5℃\)</td><td>\(A、B\)</td>)");
        const auto original=p.port.contents;
        const auto converted=p.run(mode);
        CHECK(converted.commit.state==State::Published && converted.formulas==2);
        CHECK(converted.conversion.path==InputPath::Rich && !converted.plain_fallback && !converted.conversion.literal);
        const auto html=decode_cf_html(p.port.at(F::Html)).value().fragment;
        CHECK(html.contains("<mtext>℃</mtext>") && html.contains("<mtext>、</mtext>"));
        CHECK(p.port.at(F::Text)==unicode(source));
        CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.contents==original);
        const auto clears=p.port.empties;
        p.port.replace(source);
        p.port.at(F::Html)=page(R"(<td>\(5℃\)\(A、B\)</td><td></td>)");
        const auto before=p.port.contents;
        const auto bad=p.run(mode);
        CHECK(bad.commit.state==State::Unchanged && bad.conversion_error &&
              bad.conversion_error->code==ConvertCode::SourceMismatch);
        CHECK(p.port.empties==clears && p.port.contents==before);
    }
}

TEST(T249) {
    constexpr auto text=L"1. 先 $v$\r\n2. 再算\\[\r\n   u=v\r\n   +1\r\n   \\]\r\n   完成";
    const auto page=[](const std::string& term) {
        return encode_cf_html("<ol><li>先 $v$</li><li>再算<span data-math-source='u=v\n"+term+
            "' data-math-display='true'>\\[\nu=v\n"+term+"\n\\]</span>完成</li></ol>").value();
    };
    for (auto mode:{Mode::Auto,Mode::Once,Mode::Manual}) {
        Pipeline p;
        p.port.replace(text);
        p.port.at(F::Html)=page("+1");
        const auto original=p.port.contents;
        const auto r=p.run(mode);
        CHECK(r.commit.state==State::Published && r.formulas==2 && !r.conversion.literal);
        CHECK(r.conversion.path==InputPath::Rich && !r.plain_fallback && p.port.at(F::Text)==unicode(text));
        CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.contents==original);
        const auto clears=p.port.empties;
        p.port.replace(text);
        p.port.at(F::Html)=page("-1");
        const auto before=p.port.contents;
        const auto bad=p.run(mode);
        CHECK(bad.commit.state==State::Unchanged && bad.conversion_error &&
              bad.conversion_error->code==ConvertCode::SourceMismatch && bad.conversion_error->formula_number==2);
        CHECK(p.port.empties==clears && p.port.contents==before);
    }
}

TEST(T109_Word) {
    Pipeline p;
    p.port.source=L"WINWORD.EXE";
    for (auto name:{L"Object Descriptor",L"Link Source Descriptor",L"Embed Source",L"Rich Text Format",
                    L"Rich Text Format Without Objects",L"Word custom data"})
        classify_registered(p.port.extra,name);
    p.port.replace(L"结果 \\(x^2\\)\r\n");
    p.port.at(F::Html)=encode_cf_html(R"(<p class=MsoNormal><b>结果</b> <span lang=EN-US>\(x^2\)</span><o:p>&nbsp;</o:p></p>)").value();
    p.port.at(F::Rtf)=bytes(R"({\rtf1\ansi\ansicpg936{\fonttbl{\f0 Arial;}}\b \u32467?\u26524?\b0 \\(x^2\\)\par})");
    auto r=p.run();
    CHECK(r.commit.state==State::Published && r.conversion.path==InputPath::Rich && r.formulas==1);
    auto out=decode_cf_html(p.port.at(F::Html)).value().fragment;
    CHECK(out.contains("<strong>结果</strong>") && out.contains("<msup>") && !out.contains("o:p"));
    CHECK(r.limited_restore && p.port.reads==3);
}

TEST(T109_Firefox) {
    Pipeline p;
    p.port.source=L"firefox.exe";
    auto& f=p.port.extra;
    classify_registered(f,L"DataObject");
    for (auto id:{CF_UNICODETEXT,CF_TEXT,CF_LOCALE,CF_OEMTEXT})
        CHECK(classify_standard(f,id));
    classify_registered(f,L"text/x-moz-url-priv");
    classify_registered(f,L"Ole Private Data");
    for (auto mode:{Mode::Auto,Mode::Once,Mode::Manual}) {
        p.port.replace(L"Test \\(x^2+1\\)");
        const auto reads=p.port.reads;
        const auto r=p.run(mode);
        CHECK(!r.awaiting_confirmation && r.commit.state==State::Published && r.formulas==1);
        CHECK(p.port.reads==reads+1 && decode_cf_html(p.port.at(F::Html))->fragment.contains("<msup>"));
    }
    p.port.replace(L"Test \\(x^2+1\\)");
    f.excluded=true;
    CHECK(p.run().commit.error==Error::Protected);
    f.excluded=false;
    classify_registered(f,L"text/x-moz-url-priv-extra");
    CHECK(p.run().commit.error==Error::NeedsConfirmation && p.port.empties==3);
}

TEST(T109_Extra) {
    Pipeline p;
    classify_registered(p.port.extra,L"Private editor metadata");
    p.port.replace(L"文字 $a$");
    for (auto mode:{Mode::Auto,Mode::Once})
        CHECK(p.run(mode).commit.error==Error::NeedsConfirmation && !p.port.empties);
    auto r=p.run(Mode::Manual);
    CHECK(r.awaiting_confirmation && !p.port.empties);
    CHECK(p.worker.decide(r.commit.job_id,true));
    CHECK(p.wait(r.commit.job_id).commit.state==State::Published);
}

TEST(T109_Content) {
    for (auto html:{"<p>图 $x$<img alt='示意'></p>","<p>图 $x$<img></p>",
                    "<p>图 $x$<object data='example'></object></p>","<p>图 $x$<embed src='example'></p>",
                    "<p style='background-image:url(example)'>图 $x$</p>"}) {
        Pipeline p;
        p.port.replace(std::string_view(html).contains("alt") ? L"图 $x$示意" : L"图 $x$");
        p.port.at(F::Html)=encode_cf_html(html).value();
        CHECK(p.run().commit.error==Error::NeedsConfirmation && !p.port.empties);
        auto r=p.run(Mode::Manual);
        CHECK(r.awaiting_confirmation && p.worker.decide(r.commit.job_id,true));
        CHECK(p.wait(r.commit.job_id).commit.state==State::Published && p.port.empties==1);
    }
}

TEST(T109_Special) {
    for (auto name:{L"PNG",L"Image/Jpeg",L"audio/wav",L"video/mp4",L"Embedded Object",L"QQ_MultiMsg_RichEdit_Format"}) {
        Pipeline p;
        classify_registered(p.port.extra,L"Extra");
        classify_registered(p.port.extra,name);
        p.port.replace(L"$x$");
        p.port.at(F::Html)=encode_cf_html("<p>$x$</p>").value();
        CHECK(p.run().commit.error==Error::NeedsConfirmation && !p.port.empties);
    }
    for (auto copy:{R"({\rtf1\ansi $y$})",R"({\rtf1{\b $x$})",R"({\rtf1\ansi{\pict\pngblip 01}$x$})",
                    R"({\rtf1\ansi{\object\objemb}$x$})",
                    R"({\rtf1\ansi{\*\objdata 01}$x$})",R"({\rtf1\ansi\bin3 xyz$x$})","broken"}) {
        Pipeline p;
        classify_registered(p.port.extra,L"Rich Text Format");
        p.port.replace(L"$x$");
        p.port.at(F::Html)=encode_cf_html("<p>$x$</p>").value();
        p.port.at(F::Rtf)=bytes(copy);
        CHECK(p.run().commit.error==Error::NeedsConfirmation && !p.port.empties);
    }
}

TEST(T109_Conflict) {
    Pipeline p;
    classify_registered(p.port.extra,L"OneNote 2016 Internal");
    CHECK(classify_standard(p.port.extra,CF_ENHMETAFILE));
    p.port.replace(L"值 $x$");
    CHECK(p.run().commit.error==Error::NeedsConfirmation && !p.port.empties);
    for (auto html:{"<p>值 $y$</p>","<p>值 $x$<object>missing</object></p>","<p>值 $x$<m:oMath></m:oMath></p>"}) {
        p.port.at(F::Html)=encode_cf_html(html).value();
        for (auto mode:{Mode::Manual,Mode::Auto}) {
            const auto r=p.run(mode);
            CHECK(!r.awaiting_confirmation && r.conversion_error && !p.port.empties);
        }
    }
}

TEST(T109_Preview) {
    Pipeline p;
    classify_registered(p.port.extra,L"Third party rich text");
    CHECK(classify_standard(p.port.extra,CF_METAFILEPICT));
    p.port.replace(L"求 \\[ \\mathrm d x \\]");
    p.port.at(F::Html)=encode_cf_html("<p>求 \\[ \\mathrm\r\nd x \\]</p>").value();
    p.port.after_open=[&] { if (p.port.opens==2) p.port.extra.embedded=true; };
    CHECK(p.run().commit.error==Error::Stale && !p.port.empties);
    p.port.after_open={};
    CHECK(p.run().commit.error==Error::NeedsConfirmation && !p.port.empties);
    p.port.extra.embedded=false;
    CHECK(p.run().commit.state==State::Published);
}

TEST(T109_Protection) {
    Pipeline p;
    classify_registered(p.port.extra,L"Extra");
    p.port.replace(L"文本 $x$");
    p.port.at(F::Html)=encode_cf_html("<p>文本 $x$</p>").value();
    for (auto mode:{Mode::Manual,Mode::Once,Mode::Auto}) {
        p.port.extra.excluded=true;
        CHECK(p.run(mode).commit.error==Error::Protected);
        p.port.extra.excluded=false;
        for (auto flag:{F::History,F::Cloud}) {
            p.port.at(flag)=Bytes(4);
            CHECK(p.run(mode).commit.error==Error::Protected);
            p.port.at(flag).clear();
        }
        classify_registered(p.port.extra,L"application/mathml+xml");
        CHECK(p.run(mode).commit.error==Error::AlreadyStructured);
        p.port.extra.dedicated_math=false;
        p.port.extra.files=true;
        CHECK(p.run(mode).commit.error==Error::Embedded);
        p.port.extra.files=false;
    }
    CHECK(!p.port.body_reads && !p.port.empties);
    p.port.at(F::Html)=bytes("truncated");
    CHECK(p.run().commit.error==Error::InvalidHtml && !p.port.empties);
    p.port.at(F::Html)=encode_cf_html("<p>文本 $x$</p>").value();
    p.port.extra.chat_object=true;
    auto r=p.run(Mode::Manual);
    CHECK(r.awaiting_confirmation);
    p.port.extra.unknown=false;
    CHECK(p.worker.decide(r.commit.job_id,true));
    CHECK(p.wait(r.commit.job_id).commit.error==Error::Stale && !p.port.empties);
}

TEST(T119) {
    Pipeline p;
    p.port.extra.rtf=true;
    for (auto mode:{Mode::Auto,Mode::Once}) {
        auto r=p.run(mode);
        CHECK(!r.awaiting_confirmation && r.commit.error==Error::NeedsConfirmation && !p.port.empties);
    }
    auto request=p.run(Mode::Manual);
    const auto id=request.commit.job_id;
    CHECK(request.awaiting_confirmation && !p.port.opened && !p.port.empties);
    CHECK(!p.worker.decide(id+1,true) && p.worker.decide(id,true) && !p.worker.decide(id,true));
    auto r=p.wait(id);
    CHECK(r.limited_restore && r.commit.state==State::Published && p.port.empties==1);
    CHECK(p.worker.limited_restore() && p.run(Mode::Restore).commit.state==State::Restored);
}
TEST(T120) {
    Pipeline p;
    p.port.extra.embedded=true;
    auto request=p.run(Mode::Manual);
    auto id=request.commit.job_id;
    CHECK(request.awaiting_confirmation && p.worker.decide(id,false));
    CHECK(p.wait(id).commit.error==Error::Declined && p.port.empties==0);
    id=p.run(Mode::Manual).commit.job_id;
    p.port.replace(L"new plain text");
    auto next=p.worker.submit(Mode::Auto,p.port.seq);
    CHECK(p.wait(id,false).commit.error==Error::ConfirmationExpired);
    CHECK(!p.worker.decide(id,true));
    CHECK(p.wait(next).commit.error==Error::NoMath && p.port.empties==0);
}
TEST(T121) {
    Pipeline p;
    p.port.extra.unknown=true;
    auto id=p.run(Mode::Manual).commit.job_id;
    p.worker.cancel();
    CHECK(p.wait(id).commit.error==Error::ConfirmationExpired && !p.port.empties);
    id=p.run(Mode::Manual).commit.job_id;
    ++p.port.identity;
    CHECK(p.worker.decide(id,true));
    CHECK(p.wait(id).commit.error==Error::Stale && !p.port.empties);
}
TEST(T122) {
    Pipeline p;
    p.port.extra.chat_object=true;
    p.port.replace(L"$x$");
    p.port.at(F::Html)=encode_cf_html("<p>$y$</p>").value();
    auto r=p.run(Mode::Manual);
    CHECK(r.conversion_error && r.conversion_error->code==ConvertCode::SourceMismatch);
    CHECK(!r.awaiting_confirmation && !p.port.empties);
}

TEST(T124) {
    Report r;
    r.mode=Mode::Auto;
    r.sequence=45;
    for (auto why:{Error::Superseded,Error::Protected,Error::NoMath,Error::SourceDenied,Error::MissingText,
                   Error::Unsupported,Error::NeedsConfirmation}) {
        r.commit.error=why;
        CHECK(automatic_cue(r,Notice::Smart,true,45)==Cue::Silent);
        CHECK(!processing_failed(why));
    }
    r.formulas=1;
    for (auto why:{Error::NeedsConfirmation,Error::ConversionTimeout,Error::ReadTimeout,Error::ReaderFailed,
                   Error::ServicePaused,Error::Busy,Error::TaskTimeout,Error::ReadFailed,Error::CloseFailed}) {
        r.commit.error=why;
        CHECK(processing_failed(why)==(why!=Error::NeedsConfirmation));
        CHECK(automatic_cue(r,Notice::Smart,false,45)==Cue::Failed);
        CHECK(automatic_cue(r,Notice::Smart,true,46)==Cue::Silent);
    }
}
TEST(T125) {
    Report r;
    r.source_exe=L"private-name.exe";
    r.startup=StartupTimes{1,2,34};
    r.commit.error=Error::ConfirmationExpired;
    r.decision_time=8s;
    r.reader_restarted=true;
    r.limited_restore=true;
    auto e=diagnostics::summarize(r);
    const auto json=diagnostics::details(e);
    CHECK(json.contains("confirmation-expired") && json.contains("8000") &&
        json.contains("reader_restarted") && json.contains("\"ready_ms\":34") && !json.contains("private-name"));
    CHECK(std::string_view(diagnostics::stage(e))=="confirmation");
    r.commit.state=State::Restored;
    r.commit.error=Error::None;
    CHECK(describe(r)==tr(Msg::BackupRestored));
}

TEST(T126) {
    for (int fault:{0,1,2,3}) {
        Pipeline p;
        p.port.extra.chat_object=true;
        auto candidate=p.run(Mode::Manual);
        CHECK(candidate.awaiting_confirmation);
        const auto reads=p.port.body_reads;
        if (fault==0) p.port.extra.excluded=true;
        if (fault==1) p.port.at(F::Text)=unicode(L"$other$");
        if (fault==2) p.port.extra.chat_object=false;
        if (fault==3) p.port.at(F::Cloud)=Bytes(4);
        CHECK(p.worker.decide(candidate.commit.job_id,true));
        auto report=p.wait(candidate.commit.job_id);
        CHECK(!p.port.empties && !report.publish_attempted);
        if (!fault || fault==3) CHECK(report.commit.error==Error::Protected && p.port.body_reads==reads);
        else CHECK(report.commit.error==Error::Stale);
    }
}
TEST(T262_Atomicity) {
    for (const auto mode:{Mode::Auto,Mode::Once,Mode::Manual}) {
        Pipeline p;
        p.port.replace(L"x+1 $y$");
        p.port.at(F::Html)=encode_cf_html(
            "<span data-math-source='x'><math><mi>x</mi></math>+1</span> $y$").value();
        const auto before=p.port.contents;
        const auto result=p.run(mode);
        CHECK(result.commit.state==State::Unchanged && result.conversion_error &&
              result.conversion_error->code==ConvertCode::UnsupportedRich);
        CHECK(!result.plain_fallback && p.port.empties==0 && p.port.contents==before);
    }
}

TEST(T253) {
    for (auto mode:{Mode::Manual,Mode::Once,Mode::Auto}) {
        for (auto same:{false,true}) {
            Pipeline p;
            p.port.replace(same ? L"$x$ and x" : L"$x$ and y");
            p.port.at(F::Html)=encode_cf_html(same ?
                "<p><code>$x$</code> and <span data-math-source='x'>x</span><img></p>" :
                "<p><code>$x$</code> and <span data-math-source='y'>y</span><img></p>").value();
            const auto old=p.port.contents;
            const auto r=p.run(mode);
            CHECK(!r.awaiting_confirmation && !r.publish_attempted && !r.plain_eligible);
            CHECK(r.conversion_error && r.conversion_error->code==ConvertCode::SourceMismatch);
            CHECK(p.port.contents==old && !p.port.empties && !p.worker.recovery_sequence());
        }
    }
}
TEST(T254) {
    constexpr auto text=L"A\tB\r\n$x$\t";
    constexpr auto page="<table><tr><td>A</td><td>B</td></tr><tr><td colspan='2'>$x$</td></tr></table>";
    for (auto mode:{Mode::Auto,Mode::Once,Mode::Manual}) {
        Pipeline p;
        p.port.replace(text);
        p.port.at(F::Html)=encode_cf_html(page).value();
        const auto old=p.port.contents;
        const auto r=p.run_wpp(mode,true);
        CHECK(r.commit.error==Error::NeedsConfirmation && r.risk==FormatRisk::None);
        CHECK(r.conversion.proof==SourceProof::UnicodeOnly && r.plain_eligible && !r.manual_confirmed);
        CHECK(!p.port.empties && p.port.contents==old && r.awaiting_confirmation==(mode==Mode::Manual));
        if (mode!=Mode::Manual) continue;
        CHECK(!p.worker.decide(r.commit.job_id+1,true));
        CHECK(p.worker.decide(r.commit.job_id,true) && !p.worker.decide(r.commit.job_id,true));
        const auto done=p.wait(r.commit.job_id);
        CHECK(done.commit.state==State::Published && done.manual_confirmed && done.limited_restore);
        CHECK(done.commit.has_wps && done.commit.has_wpp && done.conversion.proof==SourceProof::UnicodeOnly);
        CHECK(p.port.empties==1 && p.port.at(F::Text)==unicode(text));
        CHECK(!decode_cf_html(p.port.at(F::Html))->fragment.contains("<table"));
        CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.contents==old);
    }
}
TEST(T254_Lists) {
    for (bool split:{false,true}) {
        Pipeline p;
        const auto text=split ? L"1. 求\\[\n   x=\\alpha y\n   +2\n   \\]" : L"1. A\n3. B $x$";
        p.port.replace(text);
        p.port.at(F::Html)=encode_cf_html(split ? "<ol><li>求\\[\nx=\\alpha y\n+2\n\\]</li></ol><img>" :
            "<ol><li>A</li><li value='3'>B $x$</li></ol><img>").value();
        const auto r=p.run_wpp(Mode::Manual,true);
        CHECK(r.awaiting_confirmation && r.plain_eligible && p.worker.decide(r.commit.job_id,true));
        CHECK(p.wait(r.commit.job_id).commit.state==State::Published);
        if (!split) {
            CHECK(decode_cf_html(p.port.at(F::Html))->fragment.contains("<li value=\"3\">"));
            CHECK(raw(p.port.at(F::Wpp)).contains(">3. "));
        }
    }
}
TEST(T255) {
    constexpr auto text=L"A\tB\n甲\n乙\t$x$";
    const auto table=std::string("<table><tr><td>A</td><td>B</td></tr><tr><td>甲<br>乙</td><td>$x$</td></tr>");
    for (unsigned action=0;action<7;++action) {
        Pipeline p;
        p.port.replace(text);
        p.port.at(F::Html)=encode_cf_html(table+"</table><img>").value();
        auto r=p.run(Mode::Manual);
        CHECK(r.awaiting_confirmation && r.risk==FormatRisk::Object && r.plain_eligible);
        CHECK(r.conversion.proof==SourceProof::UnicodeOnly && !p.port.empties);
        if (action==1) p.port.replace(text);
        if (action==2) ++p.port.identity;
        if (action==3) p.port.extra.excluded=true;
        if (action==4) p.port.at(F::Text)=unicode(L"other $x$");
        if (action==5) p.port.at(F::Html)=encode_cf_html(table+"</table><img hidden>").value();
        if (action==6) p.worker.cancel();
        else CHECK(p.worker.decide(r.commit.job_id,action!=0));
        const auto done=p.wait(r.commit.job_id);
        CHECK(done.commit.state==State::Unchanged && !p.port.empties && !done.publish_attempted);
    }
    Pipeline p;
    p.port.replace(L"A\tB\n甲\n乙\t$x$\n12\t3");
    p.port.at(F::Html)=encode_cf_html(table+"<tr><td>1</td><td>23</td></tr></table>").value();
    const auto rejected=p.run(Mode::Manual);
    CHECK(rejected.conversion_error && !rejected.awaiting_confirmation && !p.port.empties);
}
TEST(T127) {
    Pipeline p;
    p.port.extra.rtf=true;
    p.port.replace(L"note $x$");
    p.port.at(F::Html)=encode_cf_html("<p>note <strong>$x$</strong></p>").value();
    const auto backed=p.port.at(F::Html);
    auto first=p.run(Mode::Manual);
    CHECK(first.awaiting_confirmation);
    CHECK(p.worker.decide(first.commit.job_id,true));
    auto r=p.wait(first.commit.job_id);
    CHECK(r.commit.state==State::Published && r.limited_restore && r.formulas==1);
    CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.at(F::Html)==backed);
}
TEST(T128) {
    Pipeline p;
    p.port.extra.embedded=true;
    p.port.replace(L"note $x$");
    p.port.at(F::Html)=encode_cf_html("<pre>note $x$</pre>").value();
    auto r=p.run(Mode::Manual);
    CHECK(!r.awaiting_confirmation && !p.port.empties);
    CHECK(r.conversion_error && r.conversion_error->code==ConvertCode::NoMath);
}

TEST(T177) {
    for (auto mode:{Mode::Manual,Mode::Once,Mode::Auto}) {
        Pipeline off,on;
        auto old=off.run(mode),r=on.run_wps(mode);
        CHECK(!old.wps_requested && !old.commit.has_wps && off.port.at(F::Wps).empty());
        CHECK(r.wps_requested && r.commit.has_wps && r.commit.has_marker && r.conversion.wps_count==1);
        CHECK(off.port.at(F::Html)==on.port.at(F::Html) && off.port.at(F::Text)==on.port.at(F::Text));
        CHECK(on.port.order[0]==F::Html && on.port.order[1]==F::Text &&
              on.port.order[2]==F::Wps && on.port.order[3]==F::Marker);
        const auto binary=raw(on.port.at(F::Wps));
        CHECK(binary.starts_with("PK\x03\x04") && binary.substr(binary.size()-22,4)=="PK\x05\x06");
        CHECK(on.run_wps(mode).commit.error==Error::OwnWrite && on.port.empties==1);
    }
}
TEST(T178) {
    for (auto mode:{Mode::Manual,Mode::Once,Mode::Auto}) {
        Pipeline p;
        p.port.replace(L"已有 x");
        p.port.at(F::Html)=encode_cf_html("<p>已有 <math><mi>x</mi></math></p>").value();
        auto before=p.port.contents;
        CHECK(p.run(mode).commit.error==Error::AlreadyStructured);
        auto r=p.run_wps(mode);
        CHECK(r.commit.has_wps && !r.formulas && r.conversion.wps_count==1);
        CHECK(describe(r).contains(L"WPS") && !describe(r).contains(tr(Msg::Merged)));
        auto restore=p.run_wps(Mode::Restore);
        CHECK(!restore.wps_requested && restore.commit.state==State::Restored && before==p.port.contents);
    }
}
TEST(T179) {
    for (auto mode:{Mode::Manual,Mode::Once,Mode::Auto}) {
        Pipeline p;
        p.port.replace(to_utf16(resource(IDR_COMPLEX)).value());
        p.port.at(F::Html)=encode_cf_html(resource(IDR_COMPLEX_KATEX)).value();
        auto r=p.run_wps(mode);
        CHECK(r.conversion.wps_count==6 && !r.conversion.wps_literal && r.commit.has_wps);
        CHECK(raw(p.port.at(F::Wps)).contains("<m:rad>"));
    }
}
TEST(T180) {
    Pipeline p;
    p.port.replace(LR"($x$ 与 $\phantom{x}+a$)");
    auto r=p.run_wps();
    CHECK(r.conversion.wps_literal==1 && !r.conversion.literal && r.commit.has_wps);
    CHECK(automatic_cue(r,Notice::Issues,false,p.port.seq)==Cue::Changed);
    CHECK(raw(p.port.at(F::Wps)).contains(R"($\phantom{x}+a$)"));
    CHECK(raw(p.port.at(F::Html)).contains("<mphantom>"));
    for (auto lang:{Language::English,Language::Chinese}) {
        select_language(lang);
        CHECK(describe(r).contains(message_text(Msg::WpsSource,1)));
    }
}
TEST(T181) {
    Pipeline p;
    p.port.replace(L"$b$ a");
    p.port.at(F::Html)=encode_cf_html("$b$ <math><menclose notation='circle'><mi>a</mi></menclose></math>").value();
    const auto before=p.port.contents;
    auto r=p.run_wps();
    CHECK(r.conversion_error && r.conversion_error->code==ConvertCode::WpsUnsupported &&
          r.conversion_error->formula_number==2 && !r.publish_attempted);
    CHECK(describe(r).contains(L"WPS") && p.port.contents==before && !p.port.empties && !p.port.allocations);
}
TEST(T182) {
    Pipeline p;
    p.port.replace(LR"($\phantom{x}+a$)");
    auto r=p.run_wps(Mode::Once);
    CHECK(r.conversion_error && r.conversion_error->code==ConvertCode::WpsUnsupported &&
          !p.port.empties && describe(r).contains(L"WPS"));
}
TEST(T183) {
    for (bool fail_lock:{false,true}) {
        Pipeline p;
        if (fail_lock) p.port.fail_lock={5}; // 1 read + 3 original allocations, then WPS
        else p.port.fail_alloc={4};
        auto r=p.run_wps();
        CHECK(r.commit.error==Error::PrepareFailed && !p.port.empties && p.port.opens==1);
        CHECK(!p.worker.recovery_sequence() && p.port.at(F::Text)==unicode(input));
    }
}
TEST(T184) {
    Pipeline p;
    p.port.fail_set={3};
    const auto before=p.port.contents;
    auto r=p.run_wps();
    CHECK(r.commit.error==Error::WpsFailed && r.commit.state==State::Published && r.commit.has_marker);
    CHECK(r.commit.has_html && r.commit.has_text && !r.commit.has_wps && p.port.at(F::Wps).empty());
    CHECK(describe(r)==tr(Msg::WpsFailed) && automatic_cue(r,Notice::Issues,false,p.port.seq)==Cue::Failed);
    CHECK(p.worker.recovery_sequence()==p.port.seq && p.port.empties==1);
    CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.contents==before);
}
TEST(T185) {
    for (int failures : {1, 2}) {
        Pipeline p;
        p.port.fail_set={1};
        if (failures==2) p.port.fail_set.insert(2);
        auto r=p.run_wpp(Mode::Auto,true);
        CHECK(r.commit.error==Error::HtmlFailed && r.commit.state==State::Restored);
        CHECK(!r.commit.native_published() && !r.commit.has_marker && p.port.empties==1);
        CHECK(p.port.at(F::Wps).empty() && p.port.at(F::Wpp).empty());
        CHECK(p.port.at(F::Text)==unicode(input) && !p.worker.recovery_sequence());
    }
}
TEST(T186) {
    Pipeline p;
    p.port.fail_set={2,3};
    auto r=p.run_wps();
    CHECK(r.commit.state==State::Unconfirmed && r.commit.has_new_html && !r.commit.has_text);
    CHECK(!r.commit.has_wps && p.port.at(F::Wps).empty() && !p.worker.recovery_sequence());
}
TEST(T187) {
    Pipeline p;
    p.port.fail_close={2};
    auto r=p.run_wps();
    CHECK(r.commit.close_failed && r.commit.state==State::Unconfirmed && !p.worker.recovery_sequence());
    CHECK(automatic_cue(r,Notice::Smart,false,p.port.seq)==Cue::Critical);
}
TEST(T188) {
    Pipeline p;
    p.port.after_open=[&] { if (p.port.opens==2) ++p.port.seq; };
    auto r=p.run_wps();
    CHECK(r.commit.error==Error::Stale && !p.port.empties && !p.worker.recovery_sequence());
}
TEST(T189) {
    Pipeline p;
    p.port.after_open=[&] { if (p.port.opens==2) ++p.port.identity; };
    CHECK(p.run_wps().commit.error==Error::Stale && !p.port.empties);
}
TEST(T190) {
    Pipeline p;
    p.port.busy={2,3};
    auto r=p.run_wps();
    CHECK(r.commit.has_wps && r.publish_retries==2 && p.port.allocations==5 && p.port.empties==1);
}
TEST(T191) {
    Pipeline p;
    p.port.extra.unknown=true;
    auto r=p.run_wps(Mode::Manual);
    CHECK(r.awaiting_confirmation && !p.port.empties && !p.port.opened && p.worker.decide(r.commit.job_id,true));
    r=p.wait(r.commit.job_id);
    CHECK(r.commit.has_wps && r.limited_restore && r.wps_requested && p.port.empties==1);
}
TEST(T192) {
    Pipeline p;
    p.port.extra.unknown=true;
    auto r=p.run_wps(Mode::Manual);
    CHECK(r.awaiting_confirmation);
    p.worker.cancel();
    CHECK(p.wait(r.commit.job_id).commit.error==Error::ConfirmationExpired && !p.port.empties);
    p.port.extra.unknown=false;
    CHECK(!p.run().commit.has_wps && p.port.at(F::Wps).empty());
}
TEST(T193) {
    Pipeline p;
    p.port.extra.rtf=true;
    for (auto mode:{Mode::Once,Mode::Auto}) CHECK(p.run_wps(mode).commit.error==Error::NeedsConfirmation);
    auto r=p.run_wps(Mode::Manual);
    p.port.replace(L"新复制的内容");
    CHECK(p.worker.decide(r.commit.job_id,true));
    CHECK(p.wait(r.commit.job_id).commit.error==Error::Stale && !p.port.empties);
}
TEST(T194) {
    Pipeline p;
    p.port.at(F::History)=Bytes(4);
    CHECK(p.run_wps().commit.error==Error::Protected && !p.port.body_reads);
    p.port.at(F::History).clear();
    p.port.extra.excluded=true;
    CHECK(p.run_wps().commit.error==Error::Protected && !p.port.body_reads);
    p.port.extra.excluded=false;
    classify_registered(p.port.extra,L"Kingsoft WPS 9.0 Format");
    CHECK(p.port.extra.unknown && !p.port.extra.dedicated_math);
    p.port.at(F::Wps)=bytes("private");
    CHECK(p.run_wps().commit.error==Error::NeedsConfirmation);
    CHECK(p.port.reads==2 && p.port.body_reads==1 && !p.port.empties);
    p.port.extra.dedicated_math=true;
    CHECK(p.run_wps().commit.error==Error::AlreadyStructured && p.port.reads==2);
}
TEST(T195) {
    Pipeline p;
    const auto policy=std::make_shared<SourcePolicy>(Scope::Exclude,std::vector<std::wstring>{p.port.source});
    for (auto mode:{Mode::Once,Mode::Auto})
        CHECK(p.wait(p.worker.submit(mode,p.port.seq,{.sources=policy,.wps=true})).commit.error==Error::SourceDenied);
    CHECK(!p.port.reads && !p.port.empties);
}
TEST(T196) {
    Pipeline p;
    p.port.fail_set={3};
    auto r=p.run_wps();
    CHECK(r.commit.error==Error::WpsFailed);
    p.port.owner=false;
    CHECK(p.run(Mode::Restore).commit.error==Error::Stale && p.port.empties==1);
    CHECK(!p.worker.recovery_sequence());
}
TEST(T197) {
    Pipeline p;
    auto r=p.run_wps();
    CHECK(r.commit.has_wps);
    p.port.replace(L"新的剪贴板");
    CHECK(p.run(Mode::Restore).commit.error==Error::Stale && p.port.empties==1);
    CHECK(p.port.at(F::Text)==unicode(L"新的剪贴板"));
}
TEST(T198) {
    Pipeline p;
    p.port.replace(LR"(秘密片段 $x$ 和 $\phantom{x}+a$)");
    auto r=p.run_wps();
    auto json=diagnostics::details(diagnostics::summarize(r));
    CHECK(json.contains(R"("wps":{"written":true,"equations":1,"additional_literal":1})"));
    CHECK(!json.contains("秘密") && !json.contains("phantom") && !json.contains("word/") && !json.contains("ChatGPT"));
    CHECK(std::string_view(diagnostics::reason(Error::WpsFailed))=="wps-failed");
}
TEST(T199) {
    auto adapter=std::make_unique<Fake>();
    auto& port=*adapter;
    Clipboard cb(std::move(adapter));
    Request req{1,Mode::Manual,port.seq};
    req.wps=true;
    auto snapshot=cb.read(req).value();
    for (auto bad:{"","not a document"})
        CHECK(cb.commit(req,snapshot,fragment,[]{return true;},{},{.writer=bad}).error==Error::PrepareFailed);
    req.wps=false;
    CHECK(cb.commit(req,snapshot,fragment,[]{return true;},{},{.writer="PK\x03\x04"}).error==Error::PrepareFailed);
    CHECK(!port.empties);
    port.audit();
}
TEST(T200) {
    std::atomic_bool emptied{};
    Pipeline p;
    p.port.extra.rtf=true;
    auto r=p.run_wps(Mode::Manual);
    CHECK(r.awaiting_confirmation && !p.port.empties);
    p.port.after_empty=[&]{ emptied=true; };
    p.worker.shutdown();
    std::unique_lock lock(p.mutex);
    CHECK(p.changed.wait_for(lock,5s,[&]{return !p.results.empty() && p.results.back().worker_stopped;}));
    CHECK(!emptied);
}

TEST(T209) {
    for (auto mode:{Mode::Manual,Mode::Once,Mode::Auto}) {
        for (bool writer:{false,true}) {
            Pipeline p;
            const auto original=p.port.contents;
            const auto r=p.run_wpp(mode,writer);
            CHECK(r.wpp_requested && r.commit.has_wpp && r.wps_requested==writer && r.commit.has_wps==writer);
            CHECK(r.commit.has_marker && r.conversion.wps_count==1 && p.port.empties==1);
            CHECK(p.port.order[0]==F::Html && p.port.order[1]==F::Text &&
                p.port.order[writer?3:2]==F::Wpp && p.port.order[writer?4:3]==F::Marker);
            CHECK(raw(p.port.at(F::Wpp)).contains("clipboard/drawings/drawing1.xml"));
            CHECK(p.run_wpp(mode,writer).commit.error==Error::OwnWrite);
            auto restore=p.run_wpp(Mode::Restore,true);
            CHECK(!restore.wpp_requested && !restore.wps_requested && restore.commit.state==State::Restored);
            CHECK(p.port.contents==original);
        }
    }
}
TEST(T210) {
    Pipeline p;
    p.port.replace(L"已有 x");
    p.port.at(F::Html)=encode_cf_html("<p>已有 <math><mi>x</mi></math></p>").value();
    CHECK(p.run().commit.error==Error::AlreadyStructured);
    auto r=p.run_wpp();
    CHECK(r.commit.has_wpp && !r.formulas && !r.commit.has_wps && !describe(r).contains(tr(Msg::Merged)));
    CHECK(r.conversion.wps_count==1 && describe(r).contains(L"WPS"));
    p.port.replace(L"a $b$");
    p.port.at(F::Html)=encode_cf_html("<math><menclose notation='circle'><mi>a</mi></menclose></math> $b$").value();
    auto before=p.port.contents;
    auto bad=p.run_wpp(Mode::Manual,true);
    CHECK(bad.conversion_error && bad.conversion_error->code==ConvertCode::WpsUnsupported);
    CHECK(p.port.contents==before && p.port.empties==1);
}
TEST(T211) {
    for (int fail:{3,4}) {
        Pipeline p;
        const auto before=p.port.contents;
        p.port.fail_set={fail};
        auto r=p.run_wpp(Mode::Once,true);
        CHECK(r.commit.error==Error::WpsFailed && r.commit.state==State::Published && r.commit.has_marker);
        CHECK(r.commit.has_wps==(fail==4) && r.commit.has_wpp==(fail==3));
        CHECK(describe(r)==tr(fail==4 ? Msg::WppFailed : Msg::WriterFailed));
        CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.contents==before);
    }
}
TEST(T212) {
    Pipeline p;
    const auto before=p.port.contents;
    p.port.fail_alloc={5};
    auto r=p.run_wpp(Mode::Manual,true);
    CHECK(r.commit.error==Error::PrepareFailed && !p.port.empties && p.port.contents==before);
    auto adapter=std::make_unique<Fake>();
    auto& port=*adapter;
    Clipboard cb(std::move(adapter));
    Request req{9,Mode::Manual,port.seq};
    req.wpp=true;
    auto snap=cb.read(req).value();
    for (auto bad:{"","invalid"})
        CHECK(cb.commit(req,snap,fragment,[]{return true;},{},{.slides=bad}).error==Error::PrepareFailed);
    CHECK(!port.empties);
    port.audit();
}
TEST(T213) {
    Pipeline p;
    p.port.extra.unknown=true;
    auto r=p.run_wpp(Mode::Manual,true);
    CHECK(r.awaiting_confirmation && !p.port.empties && p.worker.decide(r.commit.job_id,true));
    auto done=p.wait(r.commit.job_id);
    CHECK(done.commit.has_wps && done.commit.has_wpp && done.limited_restore && done.wpp_requested);
    p.port.replace(L"$x$");
    auto next=p.run_wpp(Mode::Manual);
    CHECK(next.awaiting_confirmation);
    p.port.replace(L"新内容");
    CHECK(p.worker.decide(next.commit.job_id,true));
    CHECK(p.wait(next.commit.job_id).commit.error==Error::Stale && p.port.empties==1);
}
TEST(T214) {
    Pipeline p;
    p.port.replace(LR"(私密 $x$ 与 $\phantom{x}+a$)");
    auto r=p.run_wpp();
    CHECK(r.commit.has_wpp && r.conversion.wps_literal==1 && r.conversion.first_wps_issue==2);
    auto json=diagnostics::details(diagnostics::summarize(r));
    CHECK(json.contains(R"("wpp":{"written":true,"equations":1,"additional_literal":1})"));
    CHECK(!json.contains("\"wps\":") && !json.contains("私密") && !json.contains("phantom") && !json.contains("drawing1"));
}
TEST(T215) {
    Pipeline p;
    p.port.extra.excluded=true;
    CHECK(p.run_wpp().commit.error==Error::Protected && !p.port.body_reads);
    p.port.extra={};
    p.port.at(F::Wpp)=bytes("foreign");
    CHECK(p.run_wpp().commit.error==Error::NeedsConfirmation && !p.port.empties);
    p.port.replace(L"$x$");
    p.port.fail_set={3};
    auto r=p.run_wpp();
    CHECK(r.commit.error==Error::WpsFailed && !r.commit.has_wpp && r.commit.has_marker);
    CHECK(describe(r)==tr(Msg::WppFailed) && automatic_cue(r,Notice::Issues,false,p.port.seq)==Cue::Failed);
}

namespace {
using diagnostics::CaptureSession;
using diagnostics::Part;
Report captured(Pipeline& p,CaptureSession& session,bool native=false,Mode mode=Mode::Auto,
                std::shared_ptr<const SourcePolicy> sources={}) {
    const auto now=Clock::now();
    CHECK(session.arm(p.port.seq-1,now));
    session.observe(p.port.seq,false,now);
    auto token=session.bind(mode,p.port.seq,now);
    CHECK(!token.expired() && session.bind(mode,p.port.seq,now).expired());
    return p.wait(p.worker.submit(mode,p.port.seq,{.sources=std::move(sources),.wps=native,.wpp=native,.ticket=token}));
}
TEST(T217) {
    CaptureSession s;
    const auto now=Clock::now();
    CHECK(!s.arm(0,now) && s.arm(2,now));
    s.observe(2,false,now);
    s.observe(3,true,now);
    CHECK(s.state()==CaptureSession::State::Waiting && s.bind(Mode::Restore,3,now).expired());
    s.observe(4,false,now);
    CHECK(s.state()==CaptureSession::State::Selected);
    s.observe(5,false,now);
    CHECK(!s.active() && s.bind(Mode::Manual,5,now).expired());
    CHECK(s.arm(5,now));
    s.observe(6,false,now+60s);
    CHECK(s.state()==CaptureSession::State::Expired);
    CHECK(s.arm(7,now));
    s.observe(8,false,now);
    auto late=s.bind(Mode::Manual,8,now).lock();
    CHECK(late);
    s.discard();
    late->finish({});
    CHECK(!s.original(now) && !s.active());
}
TEST(T217_CancelDuringRender) {
    for (bool during_render:{false,true}) {
        CaptureSession session;
        const auto now=Clock::now();
        CHECK(session.arm(1,now));
        session.observe(2,false,now);
        auto ticket=session.bind(Mode::Manual,2,now).lock();
        ticket->data[Part::Formats]="{}";
        ticket->data[Part::Text]="sample";
        Report report;
        std::stop_source stop;
        if (during_render) report.conversion_error=ConvertReason{ConvertCode::Cancelled,{},{}};
        else {
            report.commit.error=Error::NeedsConfirmation;
            stop.request_stop();
        }
        ticket->finish(report,stop.get_token());
        CHECK(!session.original(Clock::now()) && session.state()==CaptureSession::State::Rejected);
        CHECK(!ticket->data[Part::Text] && !ticket->data[Part::Formats]);
    }
}
TEST(T218) {
    for (auto mode:{Mode::Manual,Mode::Once,Mode::Auto}) {
        Pipeline p;
        CaptureSession s;
        p.port.replace(L"private sample without delimiters");
        const auto r=captured(p,s,false,mode);
        CHECK(r.commit.error==Error::NoMath && !p.port.empties && p.port.body_reads==1);
        auto data=s.original(Clock::now());
        CHECK(data && data->input_skip==Error::NoMath && !data->event.convert_ms);
        CHECK(data->files[0].value()=="private sample without delimiters" && !data->files[3]);
        CHECK(!diagnostics::details(data->event).contains("private"));
        p.port.replace(L"second $y$");
        CHECK(p.run(mode).commit.state==State::Published);
        CHECK(s.original(data->finished+299s)==data && !s.arm(9,data->finished+299s));
        CHECK(!s.original(data->finished+300s) && s.state()==CaptureSession::State::Expired);
    }
}
TEST(T219) {
    for (unsigned i=0;i<6;++i) {
        Pipeline p;
        CaptureSession s;
        if (i==0) p.port.extra.excluded=true;
        if (i==1) p.port.at(F::History)=Bytes(4);
        if (i==2) p.port.at(F::Cloud)=Bytes(1);
        if (i==3) p.port.source.clear();
        if (i==4) {
            p.port.extra.dedicated_math=true;
            p.port.at(F::History)=Bytes(4);
        }
        if (i==5) {
            p.port.at(F::Text).clear();
            p.port.at(F::Html)=encode_cf_html("<p>private</p>").value();
            p.port.at(F::Cloud)=Bytes(4);
        }
        const auto r=captured(p,s);
        CHECK(r.commit.error==(i==3?Error::SourceDenied:Error::Protected));
        CHECK(!p.port.body_reads && !p.port.inventories && !p.port.empties && !s.original(Clock::now()));
        CHECK(s.state()==CaptureSession::State::Rejected);
        s.observe(77,false,Clock::now());
        CHECK(s.bind(Mode::Auto,77,Clock::now()).expired());
    }
}
TEST(T219_ManualCaptureScope) {
    for (unsigned i=0;i<7;++i) {
        Pipeline p;
        CaptureSession s;
        auto policy=std::make_shared<SourcePolicy>();
        if (i==0) p.port.source.clear();
        if (i==1) p.port.source=L"C:\\private\\ChatGPT.exe";
        if (i==2) p.port.source=L"bad\u202e.exe";
        if (i==3) {
            policy->scope=SourcePolicy::Scope::Exclude;
            policy->names={L"CHATgpt.exe"};
        }
        if (i==6) p.port.identity=0;
        if (i==4 || i==5) {
            policy->scope=SourcePolicy::Scope::Include;
            policy->names={i==4?L"Other.exe":L"chatgpt.EXE"};
        }
        const auto r=captured(p,s,true,Mode::Manual,policy);
        CHECK(r.commit.state==State::Published && r.commit.has_wps && r.commit.has_wpp);
        CHECK(p.port.body_reads==1 && p.port.inventories==(i==5));
        CHECK(bool(s.original(Clock::now()))==(i==5));
        if (i!=5) {
            CHECK(s.state()==CaptureSession::State::Rejected && std::string_view(s.rejected())=="source-denied");
            s.observe(123,false,Clock::now());
            CHECK(s.bind(Mode::Manual,123,Clock::now()).expired());
        }
        CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.at(F::Text)==unicode(input));
    }
}
TEST(T219_DeniedExtraReads) {
    for (unsigned i=0;i<4;++i) {
        Pipeline p;
        CaptureSession s;
        p.port.source.clear();
        if (i==0) {
            p.port.at(F::Text).clear();
            p.port.at(F::Html)=encode_cf_html("<p>synthetic</p>").value();
        }
        if (i==1) p.port.extra.dedicated_math=true;
        if (i==2) p.port.replace(L"plain text");
        if (i==3) p.port.at(F::Cloud)=Bytes(4);
        const auto r=captured(p,s,false,Mode::Manual);
        constexpr Error errors[]{Error::MissingText,Error::AlreadyStructured,Error::NoMath,Error::Protected};
        CHECK(r.commit.error==errors[i] && !p.port.empties && p.port.body_reads==(i==2));
        CHECK(!p.port.inventories && !s.original(Clock::now()) && s.state()==CaptureSession::State::Rejected);
        CHECK(std::string_view(s.rejected())==(i==3 ? "protected":"source-denied") && r.read_detail==ReadDetail::None);
    }
}
TEST(T220) {
    Pipeline p;
    CaptureSession s;
    p.port.replace(L"私人 $x$ 和 $\\phantom{x}+a$");
    const auto r=captured(p,s,true);
    CHECK(r.commit.has_wps && r.commit.has_wpp && r.conversion.first_wps_issue==2);
    auto data=s.original(Clock::now());
    CHECK(data && data->event.first_wps_issue==2 && data->files[0]->contains("私人"));
    CHECK(*data->files[4]==raw(p.port.at(F::Wps)) && *data->files[5]==raw(p.port.at(F::Wpp)));
    CHECK(data->files[3]->contains("mphantom") && data->files[2]->contains("CF_UNICODETEXT"));
    const auto e=diagnostics::details(data->event);
    CHECK(e.contains("\"first_wps_issue\":2") && !e.contains("私人"));
    const std::array events{data->event};
    diagnostics::Package sanitized(events,true);
    CHECK(!sanitized.cases() && !sanitized.preview().contains(L"私人"));
    CHECK(p.run(Mode::Restore).commit.state==State::Restored && s.original(Clock::now())==data);
    for (auto part:{Part::Writer,Part::Slides}) {
        const auto first=diagnostics::preview_part(*data,part,0);
        bool found=false;
        for (std::size_t n=0;n<first.pages;++n)
            found|=diagnostics::preview_part(*data,part,n).text.contains(L"phantom");
        CHECK(found);
    }
}
TEST(T221) {
    Pipeline p;
    CaptureSession s;
    p.port.replace(L"private $x$ a²");
    auto web=encode_cf_html(R"(<p>private $x$ <span data-math-source="a^3">a²</span></p>)").value();
    p.port.at(F::Html)=web;
    auto r=captured(p,s);
    CHECK(r.conversion_error && r.conversion_error->code==ConvertCode::SourceMismatch);
    auto data=s.original(Clock::now());
    CHECK(data && data->files[1]->contains("a^3") && !data->files[3] && !p.port.empties);
    CHECK(diagnostics::preview_part(*data,Part::Web,0).text.contains(L"StartSelection"));
    CHECK(std::string_view(diagnostics::stage(data->event))=="selection");
    s.discard();
    p.port.at(F::Text).clear();
    r=captured(p,s);
    data=s.original(Clock::now());
    CHECK(r.commit.error==Error::MissingText && !p.port.empties && data && !data->files[0] && data->files[1]);
}
TEST(T222) {
    Pipeline p;
    p.port.extra.unknown=true;
    CaptureSession s;
    auto r=captured(p,s,false,Mode::Manual);
    CHECK(r.awaiting_confirmation && !s.original(Clock::now()));
    p.port.replace(L"$new$");
    CHECK(p.worker.decide(r.commit.job_id,true));
    auto done=p.wait(r.commit.job_id);
    CHECK(done.commit.error==Error::Stale && !s.original(Clock::now()) && !p.port.empties);
    CHECK(std::string_view(diagnostics::stage(diagnostics::summarize(done)))=="confirmation-recheck");
}
TEST(T223) {
    Pipeline p;
    p.port.extra.unknown=true;
    CaptureSession s;
    auto r=captured(p,s,false,Mode::Manual);
    CHECK(r.awaiting_confirmation && p.worker.decide(r.commit.job_id,true));
    CHECK(p.wait(r.commit.job_id).commit.state==State::Published);
    const auto data=s.original(Clock::now());
    CHECK(data && data->event.decision_attempted && data->files[2]->contains("\\u0022attachment\\u0022"));
    CHECK(p.port.body_reads==2 && p.port.empties==1 && p.port.inventories==1);
}
TEST(T223_OriginalRecheck) {
    for (bool denied:{false,true}) {
        Pipeline p;
        p.port.extra.unknown=true;
        if (denied) p.port.source.clear();
        CaptureSession session;
        const auto prompt=captured(p,session,false,Mode::Manual);
        CHECK(prompt.awaiting_confirmation);
        session.poll(Clock::now());
        CHECK(session.state()==(denied ? CaptureSession::State::Rejected : CaptureSession::State::Running));
        p.port.source=denied ? L"ChatGPT.exe" : L"";
        CHECK(p.worker.decide(prompt.commit.job_id,true));
        CHECK(p.wait(prompt.commit.job_id).commit.state==State::Published);
        CHECK(!session.original(Clock::now()) && p.port.inventories==!denied);
        CHECK(std::string_view(session.rejected())=="source-denied");
    }
    for (auto error:{Error::CloseFailed,Error::ReadFailed,Error::ReadTimeout,Error::ReaderFailed,Error::Busy}) {
        CaptureTicket ticket;
        ticket.data[Part::Formats]="{}";
        ticket.data[Part::Text]="sample";
        Report report;
        report.failure=FailureStage::Recheck;
        report.commit.error=error;
        ticket.finish(report);
        CHECK(ticket.failed && !ticket.data[Part::Text] && !ticket.data[Part::Formats]);
    }
    for (bool denied:{false,true}) {
        Pipeline p;
        p.port.extra.unknown=true;
        if (denied) p.port.source.clear();
        CaptureSession s;
        auto r=captured(p,s,false,Mode::Manual);
        CHECK(r.awaiting_confirmation);
        if (!denied) p.port.fail_close.insert(2);
        CHECK(p.worker.decide(r.commit.job_id,true));
        r=p.wait(r.commit.job_id);
        CHECK(denied ? r.commit.state==State::Published : r.commit.error==Error::CloseFailed);
        CHECK(!s.original(Clock::now()) && p.port.inventories==!denied);
    }
}
TEST(T236) {
    // Keep all three generated formats through a manual confirmation. Even
    // with an unchanged sequence, different HTML must veto publication.
    for (const bool changed:{false,true}) {
        Pipeline p;
        p.port.replace(L"讲义 $x$");
        p.port.at(F::Html)=encode_cf_html("<p>讲义 $x$<img hidden></p>").value();
        const auto original=p.port.contents;
        CaptureSession session;
        const auto pending=captured(p,session,true,Mode::Manual);
        CHECK(pending.awaiting_confirmation && !p.port.empties && pending.plain_fallback);
        if (changed) p.port.at(F::Html)=encode_cf_html("<p>讲义 $x$<img alt='new'></p>").value();
        CHECK(p.worker.decide(pending.commit.job_id,true));
        const auto result=p.wait(pending.commit.job_id);
        CHECK(p.port.body_reads==4);
        const auto data=session.original(Clock::now());
        if (changed) {
            CHECK(result.commit.error==Error::Stale && !p.port.empties && !data);
            continue;
        }
        CHECK(result.commit.state==State::Published && result.commit.has_wps && result.commit.has_wpp);
        CHECK(data && data->files[3]==decode_cf_html(p.port.at(F::Html))->fragment);
        CHECK(data->files[4]==raw(p.port.at(F::Wps)) && data->files[5]==raw(p.port.at(F::Wpp)));
        CHECK(p.run(Mode::Restore).commit.state==State::Restored && p.port.contents==original);
    }
}
TEST(T224) {
    Pipeline p;
    CaptureSession s;
    p.port.extra.dedicated_math=true;
    CHECK(captured(p,s).commit.error==Error::AlreadyStructured);
    CHECK(s.original(Clock::now())->files[0] && !p.port.empties);
    s.discard();
    p.port.extra={};
    p.port.at(F::Marker)=bytes("self");
    const auto before=p.port.body_reads;
    CHECK(captured(p,s).commit.error==Error::AlreadyStructured);
    CHECK(!s.original(Clock::now()) && before==p.port.body_reads);
}
}
