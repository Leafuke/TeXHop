#include "fake_port.hpp"
#include "core/format_policy.hpp"
#include "win32/clipboard.hpp"
namespace {
using namespace texhop;
using namespace texhop::testing;

struct Rig {
    std::unique_ptr<Fake> backend{std::make_unique<Fake>()};
    Fake& port{*backend};
    Clipboard service{std::move(backend), SessionId{}};
    std::stop_source stop;
    Request request{72, Mode::Manual, port.seq, {}, stop.get_token()};
    int entered{};
    auto read() { return service.read(request); }
    CommitResult commit(const Snapshot& old) {
        return service.commit(request, old, fragment, [&] { ++entered; return true; });
    }
    void rejected(Error reason) {
        const auto before = port.contents;
        auto result = read();
        CHECK(!result && result.error() == reason);
        CHECK(port.contents == before && !port.empties);
        port.audit();
    }
};

TEST(T07) {
    for (auto mode : {Mode::Manual, Mode::Once}) {
        Rig rig;
        rig.request.mode = mode;
        rig.port.at(F::Text) = unicode(L"普通文字");
        rig.rejected(Error::NoMath);
        CHECK(rig.port.body_reads == 1);
        for (auto candidate : {L"\\(", L"\\[", L"$$", L"$x"}) {
            rig.port.at(F::Text) = unicode(candidate);
            auto result = rig.read();
            CHECK(result && result->original == candidate);
        }
        rig.port.at(F::Html) = encode_cf_html(fragment).value();
        rig.rejected(Error::AlreadyStructured);
        CHECK(rig.port.body_reads == 7);
    }
    Rig rig;
    auto& port = rig.port;
    port.extra = {.unknown=true, .files=true};
    rig.rejected(Error::Embedded);
    port.extra = {.dedicated_math = true};
    rig.rejected(Error::AlreadyStructured);
    port.extra = {};
    port.at(F::Text).clear();
    rig.rejected(Error::MissingText);
    port.fail_enum = true;
    rig.rejected(Error::ReadFailed);
    CHECK(!port.body_reads);
}

TEST(T07_Bounds) {
    Rig rig;
    auto& port = rig.port;
    auto& text = port.at(F::Text);
    text.pop_back();
    rig.rejected(Error::InvalidText);
    text.pop_back();
    rig.rejected(Error::InvalidText);
    text = unicode(std::wstring{L'$', wchar_t{0xd800}});
    rig.rejected(Error::InvalidText);
    text = unicode(std::wstring{L'$', L'\0', L'Z'});
    CHECK(rig.read().value().original == L"$");
    text = unicode(std::wstring(400'000, L'磁'));
    rig.rejected(Error::TooLarge);
    const auto locks = port.lock_calls;
    text.resize(3u << 20);
    rig.rejected(Error::TooLarge);
    CHECK(port.lock_calls == locks);
    text = unicode(std::wstring(1u << 20, L'$'));
    port.at(F::Html).resize(max_cf_html_bytes);
    rig.rejected(Error::TooLarge);
    CHECK(port.lock_calls == locks + 1);
    port.at(F::Html).clear();
    CHECK(rig.read());
    port.audit();
}

std::size_t offset(View html, View field) {
    auto pos = html.find(field);
    CHECK(pos != View::npos);
    auto number = html.substr(pos + field.size(), 10);
    CHECK(html.substr(pos + field.size() + 10, 2) == "\r\n");
    std::size_t value{};
    const auto last = number.data() + number.size();
    auto [end, ec] = std::from_chars(number.data(), last, value);
    CHECK(ec == std::errc{} && end == last);
    return value;
}

TEST(T08) {
    Rig rig;
    auto& port = rig.port;
    auto old = rig.read().value();
    CHECK(old.original == input);
    const auto result = rig.commit(old);
    CHECK(result.state == State::Published && result.error == Error::None);
    CHECK(port.at(F::Text) == unicode(input));
    const auto html = raw(port.at(F::Html));
    CHECK(html.starts_with("Version:1.0\r\n") && html.ends_with('\0'));
    const auto hs = offset(html, "StartHTML:"), he = offset(html, "EndHTML:");
    const auto fs = offset(html, "StartFragment:"), fe = offset(html, "EndFragment:");
    CHECK(html.substr(hs, fs - hs) == "<html><head><meta charset=\"utf-8\"></head><body><!--StartFragment-->");
    CHECK(html.substr(fs, fe - fs) == fragment);
    CHECK(html.substr(fe, he - fe) == "<!--EndFragment--></body></html>");
    CHECK(he + 1 == html.size());
    auto decoded = decode_cf_html(port.at(F::Html)).value();
    CHECK(decoded.fragment == fragment && decoded.selection == fragment);
    CHECK(selected_math(decoded) == MathPresence::Present);
    CHECK(!encode_cf_html(std::string(1, '\xff')) && !encode_cf_html(View("a\0b", 3)));
    CHECK(!encode_cf_html(std::string((8u << 20) + 1, 'x')));
    port.audit();

    auto backend=std::make_unique<Fake>();
    auto& simulated=*backend;
    Clipboard no_marker(std::move(backend));
    Request request{1,Mode::Manual,simulated.seq};
    const auto sample=no_marker.read(request);
    CHECK(sample && no_marker.commit(request,*sample,fragment,[]{return true;}).state==State::Published);
    CHECK(simulated.body_reads==1 && simulated.at(F::Marker).empty());
    CHECK(simulated.at(F::Text)==unicode(input) && simulated.at(F::Html)==port.at(F::Html));
    simulated.audit();
}

TEST(T08_Fixture) {
    const auto sample = resource(IDR_SAMPLE);
    CHECK(!sample.empty());
    for (bool windows_newlines : {false, true}) {
        std::string markdown;
        for (char ch : sample) {
            if (windows_newlines && ch == '\n') markdown += '\r';
            markdown += ch;
        }
        if (windows_newlines) markdown += " \t\r\n";
        Rig rig;
        auto& port = rig.port;
        const auto original = unicode(to_utf16(markdown).value());
        port.at(F::Text) = original;
        const auto snapshot = rig.read().value();
        const auto source = to_utf8(snapshot.original).value();
        CHECK(source == markdown);
        const auto converted = Converter{}.convert(source);
        CHECK(converted && converted->inline_count() == 3 && converted->display_count() == 3);
        auto result = rig.service.commit(rig.request, snapshot, converted->html(), [] { return true; });
        CHECK(result.state == State::Published && port.at(F::Text) == original);
        const auto decoded = decode_cf_html(port.at(F::Html)).value();
        CHECK(decoded.fragment == converted->html() && decoded.selection == converted->html());
        CHECK(selected_math(decoded) == MathPresence::Present);
        port.audit();
    }
}

TEST(T09) {
    Rig rig;
    auto old = rig.read().value();
    rig.port.replace(L"B");
    auto result = rig.commit(old);
    CHECK(result.error == Error::Stale && result.state == State::Unchanged);
    CHECK(!rig.entered && !rig.port.empties && rig.port.at(F::Text) == unicode(L"B"));
    rig.port.audit();
}

TEST(T10) {
    for (bool marker : {true, false}) {
        Rig rig;
        auto& port = rig.port;
        if (!marker) port.fail_set = {3};
        auto result = rig.commit(rig.read().value());
        CHECK(result.has_marker == marker && result.written_seq == port.seq);
        CHECK(result.state == State::Published && result.has_html && result.has_text);
        CHECK(port.empties == 1 && port.order[0] == F::Html && port.order[1] == F::Text);
        CHECK(port.order[2] == F::Marker && port.at(F::Marker).size() == (marker ? 24 : 0));
        rig.request.request_seq = result.written_seq;
        auto own = rig.read();
        CHECK(!own && own.error() == Error::OwnWrite && port.reads == 1);
        port.replace(L"$B$");
        port.replace(L"$C$");
        rig.request.request_seq = port.seq;
        CHECK(rig.read().value().original == L"$C$");
        CHECK(port.body_reads == 2);
        port.audit();
    }
}

TEST(T11) {
    Rig rig;
    auto& port = rig.port;
    port.busy = {1, 2, 3};
    for (int i = 0; i < 3; ++i) CHECK(rig.read().error() == Error::Busy);
    auto old = rig.read().value();
    CHECK(port.opens == 4 && port.body_reads == 1);
    port.busy.insert(5);
    CHECK(rig.commit(old).error == Error::Busy);
    CHECK(!rig.entered && !port.empties);
    CHECK(rig.commit(old).state == State::Published);
    port.audit();

    Rig read_lock;
    read_lock.port.fail_lock = {1};
    read_lock.rejected(Error::ReadFailed);
    for (int stage = 1; stage <= 4; ++stage) {
        for (bool allocation : {true, false}) {
            Rig fault;
            auto& os = fault.port;
            os.at(F::Html) = encode_cf_html(prior).value();
            auto snapshot = fault.read().value();
            if (allocation) os.fail_alloc.insert(stage);
            else os.fail_lock.insert(os.lock_calls + stage);
            const auto before = os.contents;
            CHECK(fault.commit(snapshot).error == Error::PrepareFailed);
            CHECK(!os.empties && os.contents == before);
            os.audit();
        }
    }
    Rig second_write;
    second_write.port.fail_set = {2};
    auto result = second_write.commit(second_write.read().value());
    CHECK(result.error == Error::TextFailed && result.state == State::Published);
    CHECK(second_write.port.at(F::Text) == unicode(input));
    second_write.port.audit();
}

TEST(T24) {
    for (auto mode : {Mode::Manual, Mode::Once}) {
        Rig rig;
        rig.request.mode = mode;
        rig.port.busy = {1};
        CHECK(rig.read().error() == Error::Busy);
        rig.port.replace(L"$B$");
        rig.rejected(Error::Stale);
        CHECK(!rig.port.body_reads && rig.port.at(F::Text) == unicode(L"$B$"));
    }
}

TEST(T25) {
    for (bool changed : {false, true}) {
        Rig rig;
        auto& port = rig.port;
        port.at(F::Html) = encode_cf_html(prior).value();
        port.after_read = [&] { port.seq += 31; };
        auto snapshot = rig.read().value();
        CHECK(snapshot.snapshot_seq == rig.request.request_seq + 62);
        if (changed) port.replace(L"B");
        auto result = rig.commit(snapshot);
        CHECK(result.state == (changed ? State::Unchanged : State::Published));
        CHECK(result.error == (changed ? Error::Stale : Error::None));
        CHECK(port.empties == (changed ? 0 : 1));
        CHECK(port.at(F::Text) == unicode(changed ? L"B" : input));
        port.audit();
    }
    Rig rig;
    rig.request.request_seq = 0;
    rig.rejected(Error::Stale);
    CHECK(!rig.port.opens);
    rig.request.request_seq = rig.port.seq;
    rig.port.after_read = [&] { rig.port.seq = 0; };
    rig.rejected(Error::Stale);
    rig.port.seq = rig.request.request_seq;
    rig.port.after_read = {};
    auto old = rig.read().value();
    rig.port.seq = 0;
    CHECK(rig.commit(old).error == Error::Stale);
    CHECK(!rig.port.empties && !rig.entered);
    rig.port.audit();
}

TEST(T26) {
    const std::array<Bytes, 6> variants{
        Bytes{}, Bytes(4), Bytes{std::byte{1}, {}, {}, {}}, Bytes{std::byte{2}, {}, {}, {}},
        Bytes{std::byte{1}}, Bytes{std::byte{1}, {}, {}, {}, {}}};
    for (std::size_t i = 0; i < variants.size(); ++i) {
        for (std::size_t j = 0; j < variants.size(); ++j) {
            Rig rig;
            auto& port = rig.port;
            port.at(F::History) = variants[i];
            port.at(F::Cloud) = variants[j];
            if ((i == 0 || i == 2) && (j == 0 || j == 2)) {
                auto snapshot = rig.read().value();
                CHECK(snapshot.history_requested == (i == 2) && snapshot.cloud_requested == (j == 2));
                CHECK(port.body_reads == 1 && port.flags == (i == 2) + (j == 2));
            } else {
                rig.rejected(Error::Protected);
                CHECK(!port.body_reads);
            }
            port.audit();
        }
    }
    Rig rig;
    auto& port = rig.port;
    port.at(F::History) = variants[2];
    port.at(F::Cloud) = variants[2];
    port.extra.excluded = true;
    rig.rejected(Error::Protected);
    CHECK(!port.flags);
    port.extra = {.unknown = true, .files = true};
    rig.rejected(Error::Embedded);
    CHECK(!port.flags);
    port.extra = {};
    port.fail_copy = {2};
    rig.rejected(Error::Protected);
    CHECK(!port.body_reads);
    port.fail_lock = {2};
    rig.rejected(Error::Protected);
    CHECK(!port.body_reads);

    Rig delayed;
    delayed.port.at(F::Cloud) = variants[2];
    delayed.port.after_read = [&] {
        ++delayed.port.seq;
        delayed.port.extra.excluded = true;
    };
    delayed.rejected(Error::Protected);
    CHECK(!delayed.port.body_reads);

    Rig incomplete;
    incomplete.port.after_read = [&] {
        ++incomplete.port.seq;
        incomplete.port.at(F::Html) = bytes("added during rendering");
    };
    CHECK(incomplete.read().error() == Error::Stale);
    CHECK(!incomplete.port.empties && incomplete.port.at(F::Text) == unicode(input));
    CHECK(incomplete.port.at(F::Html) == bytes("added during rendering"));
    incomplete.port.audit();
}

// Independent external producer. Nine-digit fields, selectable newline and
// version, real subranges, optional URL and a no-context variant.
std::string external(View version, View eol, View text, bool context, View selection = {}) {
    std::string packet;
    auto line = [&](View key, View value) {
        packet.append(key).append(": ").append(value).append(eol);
    };
    constexpr View placeholder = "000000000";
    line("Version", version);
    line("StartHTML", context ? placeholder : "-1");
    line("EndHTML", context ? placeholder : "-1");
    line("StartFragment", placeholder);
    line("EndFragment", placeholder);
    if (!selection.empty()) {
        line("StartSelection", placeholder);
        line("EndSelection", placeholder);
    }
    line("SourceURL", "https://example.invalid/path");
    const auto hs = packet.size();
    if (context) packet.append("<html><body><math><mi>y</mi></math><!--StartFragment-->");
    const auto fs = packet.size();
    packet.append(text);
    const auto fe = packet.size();
    if (context) packet.append("<!--EndFragment--></body></html>");
    auto field = [&](View name, std::size_t value) {
        const auto number = std::to_string(value);
        packet.replace(packet.find(name) + name.size() + 2 + placeholder.size() - number.size(),
                       number.size(), number);
    };
    if (context) {
        field("StartHTML", hs);
        field("EndHTML", packet.size());
    }
    field("StartFragment", fs);
    field("EndFragment", fe);
    if (!selection.empty()) {
        auto start = text.find(selection);
        CHECK(start != View::npos);
        field("StartSelection", fs + start);
        field("EndSelection", fs + start + selection.size());
    }
    return packet;
}

TEST(T31) {
    // A Chromium rich selection can provide LaTeX both as visible text
    // and in data-math-source attributes, with no native math structure.
    auto sample = resource(IDR_MAGNETIZATION);
    while (sample.ends_with('\r') || sample.ends_with('\n')) sample.remove_suffix(1);
    CHECK(!sample.empty());
    const auto original = unicode(to_utf16(sample).value());
    const auto rich = bytes(external("0.9", "\r\n", resource(IDR_MAGNETIZATION_HTML), true));
    for (const auto& metadata : {
         ClipboardFormats{.chromium_token = true},
         ClipboardFormats{.chromium_url = true},
         ClipboardFormats{.chromium_token = true, .chromium_url = true}}) {
        Rig rig;
        auto& port = rig.port;
        port.extra = metadata;
        port.at(F::Text) = original;
        port.at(F::Html) = rich;
        const auto snapshot = rig.read().value();
        CHECK(snapshot.has_html() && snapshot.html_backup == rich && port.body_reads == 2);
        const auto md = to_utf8(snapshot.original).value();
        CHECK(md == sample);
        const auto output = Converter{}.convert(md);
        CHECK(output && output->inline_count() == 0 && output->display_count() == 3);
        CHECK(output->html().contains("<mfrac>") && output->html().contains("安培分子电流模型"));
        CHECK(!output->html().contains("data-math-source") && !output->html().contains("example.invalid"));
        const auto result = rig.service.commit(rig.request, snapshot, output->html(), [] { return true; });
        CHECK(result.state == State::Published && port.at(F::Text) == original);
        const auto html = decode_cf_html(port.at(F::Html)).value();
        CHECK(html.fragment == output->html() && selected_math(html) == MathPresence::Present);
        port.audit();
    }
}

TEST(T31_Safety) {
    Rig rig;
    auto& port = rig.port;
    port.extra = {.chromium_token = true, .chromium_url = true};
    port.at(F::Html) = encode_cf_html("<p>text</p>").value();
    rig.request.mode = Mode::Once;
    CHECK(rig.read() && port.body_reads == 2);
    port.body_reads = 0;
    rig.request.mode = Mode::Manual;
    port.extra.unknown = true;
    CHECK(rig.read().value().needs_confirmation());
    port.body_reads = 0;
    port.extra.excluded = true;
    rig.rejected(Error::Protected);
    port.extra.excluded = false;
    port.at(F::History) = Bytes(4);
    rig.rejected(Error::Protected);
    CHECK(port.body_reads == 0);
    port.at(F::History).clear();
    port.at(F::Html) = encode_cf_html(fragment).value();
    rig.rejected(Error::AlreadyStructured);
    CHECK(!port.empties);
}

TEST(T27) {
    constexpr View math = "<MATH title='a>b'><mi>x</mi></MATH>";
    constexpr View code = "<code>&lt;math&gt;</code><!-- <math>example</math> -->磁场";
    std::string text = std::string(code) + std::string(math);
    for (const auto* version : {"0.9", "1.0"}) {
        for (const auto* newline : {"\r\n", "\n", "\r"}) {
            for (bool context : {true, false}) {
                for (auto range : {code, math, View{"<mi>x</mi>"}, View{}}) {
                    auto data = bytes(external(version, newline, text, context, range));
                    auto html = decode_cf_html(data).value();
                    CHECK(html.fragment == text && html.selection == (range.empty() ? text : range));
                    auto expected = range == code ? MathPresence::None :
                        range == math || range.empty() ? MathPresence::Present : MathPresence::Uncertain;
                    CHECK(selected_math(html) == expected);
                    Rig rig;
                    rig.port.at(F::Html) = data;
                    if (expected == MathPresence::None) {
                        auto result = rig.read().value();
                        CHECK(result.html_backup == data);
                        CHECK(rig.commit(result).state == State::Published);
                        CHECK(raw(rig.port.at(F::Html)).find("SourceURL") == View::npos);
                    } else {
                        rig.rejected(expected == MathPresence::Present ? Error::AlreadyStructured :
                                     Error::InvalidHtml);
                    }
                    rig.port.audit();
                }
            }
        }
    }
    for (auto example : {"<m:math/>", "<m:oMath><m:r/></m:oMath>", "<M:OMathPara/>"}) {
        auto data = bytes(external("1.0", "\r", example, false));
        CHECK(selected_math(decode_cf_html(data).value()) == MathPresence::Present);
    }
}

TEST(T27_Broken) {
    auto sample = external("1.0", "\n", "μ🧲", false, "μ");
    auto bad = [](View text) {
        CHECK(!decode_cf_html(bytes(text)));
        Rig rig;
        rig.port.at(F::Html) = bytes(text);
        rig.rejected(Error::InvalidHtml);
    };
    auto replace = [&](View find, View substitute) {
        auto copy = sample;
        copy.replace(copy.find(find), find.size(), substitute);
        bad(copy);
    };
    replace("EndHTML: -1", "EndHTML: 10");
    replace("EndHTML", "StartHTML");
    replace("EndSelection", "EndFragment");
    replace("Version: 1.0", "Version: 2.0");
    replace("EndFragment: 000", "EndFragment: 999");
    replace("EndFragment: 000", "EndFragment: 99999999999999999999");
    replace("StartFragment: 000", "StartFragment: -00");
    replace("StartSelection: 000", "StartSelection: 999");
    replace("μ", "\xff\xff");
    replace("μ", View("\0A", 2));
    auto split = sample;
    auto pos = split.find("EndSelection: ") + View("EndSelection: ").size();
    auto number = std::to_string(sample.find("μ") + 1);
    split.replace(pos + 9 - number.size(), number.size(), number);
    bad(split);
    for (std::size_t len = 1; len < sample.size(); ++len) bad(sample.substr(0, len));
    bad("Version:1.0\r\n");
    for (auto markup : {"<math><mi>x</mi>", "<math>x</span>", "<!--", "<p title='>"}) {
        auto data = bytes(external("1.0", "\n", markup, false));
        CHECK(selected_math(decode_cf_html(data).value()) == MathPresence::Uncertain);
    }
}

TEST(T28) {
    Rig waiting;
    waiting.port.busy.insert(1);
    CHECK(waiting.read().error() == Error::Busy);
    waiting.stop.request_stop();
    waiting.rejected(Error::Cancelled);
    CHECK(waiting.port.opens == 1);
    Rig reading;
    reading.port.at(F::Html) = encode_cf_html(prior).value();
    reading.port.after_read = [&] { reading.stop.request_stop(); };
    reading.rejected(Error::Cancelled);
    CHECK(reading.port.body_reads == 1);

    for (int step = 0; step < 6; ++step) {
        Rig rig;
        auto old = rig.read().value();
        auto& port = rig.port;
        switch (step) {
        case 0: rig.stop.request_stop(); break;
        case 1: port.after_open = [&] { rig.stop.request_stop(); }; break;
        case 2: rig.request.deadline = std::chrono::steady_clock::time_point{}; break;
        case 3: ++rig.request.job_id; break;
        case 4: break; // A newer job wins the controller's atomic transition.
        case 5: port.after_open = [&] { rig.request.deadline = std::chrono::steady_clock::time_point{}; }; break;
        }
        auto result = step == 4 ? rig.service.commit(rig.request, old, fragment, [] { return false; })
                                : rig.commit(old);
        CHECK(result.state == State::Unchanged && !port.empties && !rig.entered);
        CHECK(result.error == (step == 3 ? Error::Stale :
                               step == 2 || step == 5 ? Error::Expired : Error::Cancelled));
        CHECK(port.at(F::Text) == unicode(input));
        port.audit();
    }
    for (bool fault : {false, true}) {
        Rig rig;
        rig.port.after_empty = [&] { rig.stop.request_stop(); };
        if (fault) rig.port.fail_set.insert(1);
        auto result = rig.commit(rig.read().value());
        CHECK(result.state == (fault ? State::Restored : State::Published));
        CHECK(rig.entered == 1 && rig.port.at(F::Text) == unicode(input));
        rig.port.audit();
    }
}

TEST(T29) {
    const auto original = encode_cf_html(prior).value();
    const auto flag = Bytes{std::byte{1}, {}, {}, {}};
    struct Case {
        std::set<int> faults;
        State state;
        bool text, html;
    };
    for (const auto& item : std::array{
        Case{{1}, State::Restored, true, true},
        Case{{1, 2}, State::Restored, true, true},
        Case{{1, 2, 3}, State::Unconfirmed, false, true},
        Case{{1, 2, 3, 4}, State::Unconfirmed, false, false},
        Case{{1, 2, 4}, State::TextOnly, true, false},
        Case{{1, 3}, State::TextOnly, true, false},
        Case{{1, 4}, State::TextOnly, true, true},
        Case{{1, 5}, State::TextOnly, true, true},
        Case{{2}, State::Published, true, true},
        Case{{2, 3}, State::Unconfirmed, false, true},
        Case{{2, 4}, State::Published, true, true},
        Case{{3}, State::Published, true, true}
    }) {
        Rig rig;
        auto& port = rig.port;
        port.at(F::History) = port.at(F::Cloud) = flag;
        port.at(F::Html) = original;
        port.fail_set = item.faults;
        auto result = rig.commit(rig.read().value());
        CHECK(result.state == item.state && result.has_text == item.text && result.has_html == item.html);
        CHECK(result.has_text == !port.at(F::Text).empty());
        CHECK(result.has_html == !port.at(F::Html).empty());
        CHECK(result.has_marker == !port.at(F::Marker).empty());
        CHECK(result.has_history == !port.at(F::History).empty());
        CHECK(result.has_cloud == !port.at(F::Cloud).empty());
        CHECK(result.job_id == rig.request.job_id && result.written_seq == port.seq);
        CHECK(result.error == (item.faults.contains(1) ? Error::HtmlFailed :
                               item.faults.contains(2) ? Error::TextFailed : Error::None));
        if (result.has_text) CHECK(port.at(F::Text) == unicode(input));
        if (result.has_html) {
            CHECK(result.has_new_html == !item.faults.contains(1));
            CHECK(port.at(F::Html) == (result.has_new_html ? encode_cf_html(fragment).value() : original));
        }
        if (item.state == State::Restored) {
            CHECK(port.at(F::Cloud) == flag && port.at(F::History) == flag);
        }
        CHECK(port.empties == 1 && port.closes == 2);
        port.audit();
    }
}

TEST(T29_PlainBackup) {
    for (auto mode : {Mode::Manual, Mode::Once, Mode::Auto}) {
        for (bool persistent : {false, true}) {
            Rig rig;
            rig.request.mode = mode;
            auto& port = rig.port;
            port.fail_set = {1, 2};
            if (persistent) port.fail_set.insert(3);
            const auto result = rig.commit(rig.read().value());
            CHECK(result.error == Error::HtmlFailed && !result.has_html && !result.has_marker);
            CHECK(result.state == (persistent ? State::Unconfirmed : State::Restored));
            CHECK(port.attempts == 3 && port.order[0] == F::Html &&
                  port.order[1] == F::Text && port.order[2] == F::Text);
            CHECK(result.has_text == !persistent && port.empties == 1 && port.closes == 2);
            CHECK(port.at(F::Text) == (persistent ? Bytes{} : unicode(input)));
            port.audit();
        }
    }
}

TEST(T29_Session) {
    Rig failed;
    failed.port.refuse_empty = true;
    const auto initial = failed.port.contents;
    auto result = failed.commit(failed.read().value());
    CHECK(result.state == State::Unchanged && result.error == Error::EmptyFailed);
    CHECK(failed.port.contents == initial && !failed.port.attempts);
    failed.port.audit();
    Rig marker;
    marker.port.fail_alloc = {4};
    result = marker.commit(marker.read().value());
    CHECK(result.state == State::Published && !result.has_marker && marker.port.attempts == 2);
    marker.port.audit();
    Rig close_read;
    close_read.port.fail_close.insert(1);
    close_read.rejected(Error::CloseFailed);
    for (bool restoring : {false, true}) {
        Rig rig;
        if (restoring) rig.port.fail_set = {1, 2};
        rig.port.fail_close.insert(2);
        result = rig.commit(rig.read().value());
        CHECK(result.close_failed && result.state == State::Unconfirmed);
        CHECK(result.error == (restoring ? Error::HtmlFailed : Error::CloseFailed));
        CHECK(rig.port.empties == 1 && rig.port.closes == 2);
        CHECK(rig.port.at(F::Text) == unicode(input));
        rig.port.audit();
    }
}

TEST(T29_RetryRestored) {
    for (bool consecutive : {false,true}) {
        Rig rig;
        rig.port.fail_set.insert(1);
        if (consecutive) {
            rig.port.fail_set.insert(2);
            rig.port.synthesized_on_close=3;
        }
        const auto result = rig.commit(rig.read().value());
        CHECK(result.state == State::Restored && result.written_seq==rig.port.seq);
        ++rig.request.job_id;
        rig.request.request_seq = result.written_seq;
        for (auto mode:{Mode::Once,Mode::Auto}) {
            rig.request.mode = mode;
            CHECK(rig.read().error() == Error::OwnWrite);
        }
        rig.request.mode = Mode::Manual;
        CHECK(rig.commit(rig.read().value()).state == State::Published);
        CHECK(rig.port.empties == 2 && rig.port.at(F::Text) == unicode(input));
        rig.port.audit();
    }
}

TEST(T99) {
    for (int scenario=0;scenario<4;++scenario) {
        Rig rig;
        auto& p=rig.port;
        const auto old=rig.read().value();
        p.busy={2,3};
        int retries{};
        const auto r=rig.service.commit(rig.request,old,fragment,[&]{ ++rig.entered; return true; },[&]{
            if (++retries==2) {
                if (scenario==1) p.replace(L"new");
                if (scenario==2) rig.stop.request_stop();
                if (scenario==3) return false;
            }
            return true;
        });
        CHECK(retries==2 && p.allocations==4 && rig.entered==(scenario==0));
        CHECK(p.empties==(scenario==0));
        if (scenario==0) CHECK(r.state==State::Published && p.transferred==3);
        if (scenario==1) CHECK(r.error==Error::Stale && p.at(F::Text)==unicode(L"new"));
        if (scenario==2) CHECK(r.error==Error::Cancelled);
        if (scenario==3) CHECK(r.error==Error::Busy);
        p.audit();
    }
}

} // namespace

TEST(T110) {
    Rig r;
    auto& f=r.port.extra;
    for (auto name:{L"DataObject", L"Ole Private Data", L"EnterpriseDataProtectionId"})
        classify_registered(f,name);
    CHECK(f==ClipboardFormats{});
    f.excluded=true;
    r.rejected(Error::Protected);
    f.excluded=false;
    for (auto flag:{F::History,F::Cloud}) {
        r.port.at(flag)=Bytes(4);
        r.rejected(Error::Protected);
        r.port.at(flag).clear();
    }
    CHECK(!r.port.body_reads && !r.port.empties);
    classify_registered(f,L"EnterpriseDataProtectionId.Extra");
    CHECK(f.unknown && r.read().value().needs_confirmation());
    r.port.at(F::Text).clear();
    r.rejected(Error::Unsupported);
    CHECK(r.port.body_reads==1 && !r.port.empties);
}
TEST(T111) {
    Rig r;
    auto& p=r.port;
    p.at(F::Text)=unicode(L"test $x$");
    for (auto name:{L"QQ_Unicode_RichEdit_Format",L"WeChat_RichEdit_Format",L"x-application-mimetype-xwechat"})
        classify_registered(p.extra,name);
    p.at(F::WeChat)=bytes(R"(<WeChatRichEditFormat><EditElement type="0"><![CDATA[test $x$]]></EditElement></WeChatRichEditFormat>)");
    p.at(F::QQ)=unicode(LR"(<QQRichEditFormat><EditElement type="0"><![CDATA[test $x$]]></EditElement></QQRichEditFormat>)");
    classify_registered(p.extra,L"Unknown chat data");
    CHECK(!r.read().value().needs_confirmation());
    p.at(F::WeChat)=bytes(R"(<WeChatRichEditFormat><EditElement type="2"/></WeChatRichEditFormat>)");
    auto snap=r.read().value();
    CHECK(snap.needs_confirmation());
    CHECK(r.commit(snap).error==Error::NeedsConfirmation && !p.empties);
    p.extra.excluded=true;
    CHECK(r.service.commit(r.request,snap,fragment,[]{return true;},{},{.confirmed=true}).error==Error::Stale);
    CHECK(!p.empties);
}
TEST(T112) {
    Rig r;
    r.port.extra.rtf=true;
    r.port.at(F::Text)=unicode(L"$x$");
    r.port.at(F::Rtf)=bytes(R"({\rtf1\ansi $x$})");
    CHECK(!r.read().value().needs_confirmation());
    r.port.at(F::Rtf)=bytes(R"({\rtf1\ansi \b $x$})");
    CHECK(r.read().value().needs_confirmation());
    r.port.extra.files=true;
    r.rejected(Error::Embedded);
}
TEST(T113) {
    Rig r;
    auto s=r.read().value();
    ++r.port.identity;
    CHECK(r.commit(s).error==Error::Stale && !r.port.empties);
}

TEST(T129) {
    Rig r;
    r.port.extra.wechat=true;
    const auto xml=LR"(<WeChatRichEditFormat><EditElement type="0"><![CDATA[测试 \(x\)]]></EditElement></WeChatRichEditFormat>)";
    r.port.at(F::WeChat)=unicode(xml);
    r.port.at(F::Text)=unicode(L"测试 \\(x\\)");
    CHECK(!r.read().value().needs_confirmation());
    for (auto text:{L"@联系人 $x$",L"测试 \\(y\\)",L"测试 \ufffc $x$"}) {
        r.port.at(F::Text)=unicode(text);
        CHECK(r.read().value().needs_confirmation());
    }
    r.port.at(F::Text)=unicode(L"测试 \\(x\\)");
    r.port.at(F::WeChat)=bytes("<WeChatRichEditFormat><EditElement type=\"0\">");
    CHECK(r.read().value().needs_confirmation());
    CHECK(!r.port.empties);
}
TEST(T130) {
    Rig r;
    classify_registered(r.port.extra,L"x-application-mimetype-xwechat");
    r.port.at(F::Text).clear();
    r.rejected(Error::MissingText);
    CHECK(!r.port.body_reads);
    r.port.extra={.embedded=true};
    r.rejected(Error::Embedded);
    CHECK(!r.port.body_reads);
}

TEST(T131) {
    std::array<UINT,4> ids{CF_TEXT,CF_OEMTEXT,CF_UNICODETEXT,CF_LOCALE};
    const ClipboardFormats expected{.text=true};
    int count=0;
    do {
        ClipboardFormats f;
        for (auto id:ids) CHECK(classify_standard(f,id));
        CHECK(f==expected && f.mask()==expected.mask());
        CHECK(preflight(f,Mode::Auto)==Error::None);
        ++count;
    } while (std::ranges::next_permutation(ids).found);
    CHECK(count==24);
    ClipboardFormats notepad;
    classify_registered(notepad,L"DataObject");
    CHECK(classify_standard(notepad,CF_TEXT) && classify_standard(notepad,CF_UNICODETEXT));
    classify_registered(notepad,L"EnterpriseDataProtectionId");
    classify_registered(notepad,L"Ole Private Data");
    CHECK(classify_standard(notepad,CF_LOCALE) && classify_standard(notepad,CF_OEMTEXT));
    CHECK(notepad==expected);
    Rig r;
    r.port.extra=notepad;
    r.request.mode=Mode::Auto;
    r.port.source=L"Notepad.exe";
    auto data=r.read();
    CHECK(data && !data->needs_confirmation() && data->format_mask==notepad.mask());
    CHECK(r.port.opens==1 && r.port.closes==1 && r.port.reads==1 && r.port.body_reads==1);
}
TEST(T132) {
    Rig r;
    r.port.extra.wechat=true;
    r.port.at(F::Text)=unicode(L"ordinary text");
    r.rejected(Error::NoMath);
    CHECK(r.port.reads==1);
}
