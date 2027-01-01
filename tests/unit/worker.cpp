#include "app/worker.hpp"
#include "app/inbox.hpp"
#include "fake_port.hpp"
#include <condition_variable>
#include <deque>

namespace {
using namespace texhop;
using namespace std::chrono_literals;
namespace sim = texhop::testing;

TEST(T30_Worker) {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Report> results;
    bool reading{}, release{};
    auto fake = std::make_unique<sim::Fake>();
    auto& port = *fake;
    auto wait = [&](std::uint64_t id) {
        std::unique_lock lock(mutex);
        CHECK(changed.wait_for(lock, 10s, [&] { return !results.empty(); }));
        auto r = results.front();
        results.pop_front();
        CHECK(!r.worker_stopped && r.commit.job_id == id);
        return r;
    };
    Worker worker([&](const Report& report) {
        std::scoped_lock guard(mutex);
        results.push_back(report);
        changed.notify_one();
    }, nullptr, std::make_unique<Clipboard>(std::move(fake), SessionId{}));

    const auto original = to_utf16(resource(IDR_SAMPLE)).value();
    port.replace(original);
    port.busy = {1, 3};
    auto report = wait(worker.submit(Mode::Manual, port.seq));
    CHECK(report.commit.state == CommitState::Published && report.formulas == 6);
    CHECK(port.at(sim::F::Text) == sim::unicode(original));
    CHECK(report.commit.has_marker && port.empties == 1 && port.opens == 4);
    const auto decoded = decode_cf_html(port.at(sim::F::Html));
    CHECK(decoded && selected_math(*decoded) == MathPresence::Present);
    port.audit();

    port.replace(L"\\(x\\)");
    port.after_read = [&] {
        std::unique_lock guard(mutex);
        reading = true;
        changed.notify_one();
        changed.wait_for(guard, 3s, [&] { return release; });
    };
    const auto seq = port.seq;
    const auto delayed = worker.submit(Mode::Once,seq,{.deadline=Clock::now()+30s});
    {
        std::unique_lock guard(mutex);
        CHECK(changed.wait_for(guard, 3s, [&]{ return reading; }));
        worker.cancel();
        CHECK(worker.submit(Mode::Manual, seq) > delayed);
        // A newer queued request replaces the previous queued request.
        const auto latest = worker.submit(Mode::Manual, seq);
        release = true;
        changed.notify_one();
        guard.unlock();
        CHECK(wait(delayed).commit.error == ClipboardError::Cancelled);
        CHECK(wait(latest).commit.state == CommitState::Published);
    }
    CHECK(port.empties == 2);
    port.after_read = {};
    port.replace(L"\\(y\\) \\(broken");
    auto failed = wait(worker.submit(Mode::Manual, port.seq));
    CHECK(failed.conversion_error && failed.conversion_error->code == ConvertCode::UnclosedDelimiter);
    CHECK(port.empties == 2);
    port.audit();
    worker.shutdown();
    std::unique_lock lock(mutex);
    CHECK(changed.wait_for(lock, 5s, [&]{ return !results.empty(); }));
    CHECK(results.front().worker_stopped && !results.front().worker_failed);
}
} // namespace

TEST(T97_Warm) {
    using namespace texhop;
    auto adapter=std::make_unique<testing::Fake>();
    auto& fake=*adapter;
    std::atomic_int reports{};
    Worker worker([&](const Report& r){ if (!r.worker_stopped) ++reports; },
        nullptr,std::make_unique<Clipboard>(std::move(adapter)));
    worker.prewarm();
    const auto until=Clock::now()+std::chrono::seconds(5);
    while (!worker.warmed() && Clock::now()<until) Sleep(1);
    CHECK(worker.warmed() && !reports && !fake.opens);
    CHECK(worker.submit(Mode::Once,fake.seq)==1);
    while (!reports && Clock::now()<until) Sleep(1);
    CHECK(reports==1 && fake.empties==1);
    fake.audit();
}

TEST(T101) {
    texhop::ResultInbox box;
    texhop::Report r;
    for (unsigned i=1;i<=301;++i) {
        r.commit.state=i==2?texhop::CommitState::TextOnly:texhop::CommitState::Published;
        r.commit.job_id=i;
        CHECK(box.push(r)==(i==1));
    }
    r.worker_stopped=r.worker_failed=true;
    CHECK(!box.push(r));
    unsigned lost{};
    CHECK(box.pop(&lost)->commit.job_id==2 && lost==100);
    for(unsigned i=102;i<=301;++i) CHECK(box.pop()->commit.job_id==i);
    auto stop=box.pop();
    CHECK(stop && stop->worker_stopped && stop->worker_failed && !box.pop());
    CHECK(box.push(r) && box.pop()->worker_stopped);
}
