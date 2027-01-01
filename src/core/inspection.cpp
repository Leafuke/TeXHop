#include "core/inspection.hpp"
#include <algorithm>
#include <format>

namespace texhop::inspection {
namespace {
// One pass over opening tags. Treat names case-insensitively and distinguish
// e.g. <ul> from <ultra>. These labels describe the selection, not a DOM.
void classify(std::string_view s,Profile& p) {
    p.layout=Layout::Paragraph;
    bool math=false;
    for (auto at=s.find('<');at!=s.npos;at=s.find('<',at+1)) {
        const auto tail=s.substr(at+1);
        char name[9]{};
        std::size_t n=0;
        while (n<tail.size() && n<sizeof(name) && !std::string_view(" />\r\n\t\f").contains(tail[n])) {
            const auto c=tail[n];
            name[n++]=c>='A' && c<='Z' ? static_cast<char>(c+32) : c;
        }
        const std::string_view tag(name,n);
        if (tag=="math") math=true;
        else if (tag=="table") p.layout=Layout::Table;
        else if (p.layout!=Layout::Table) {
            if (tag=="ul" || tag=="ol") p.layout=Layout::List;
            else if (p.layout!=Layout::List) {
                if (tag=="b" || tag=="strong") p.layout=Layout::Bold;
                else if (p.layout!=Layout::Bold && (tag=="img" || tag=="pre" || tag=="code"))
                    p.layout=Layout::Other;
            }
        }
    }
    const bool attr=has_math_attribute(s);
    if (math && s.contains("katex-html")) p.structure=Structure::KaTeX;
    else if (math && attr) p.structure=Structure::Mixed;
    else if (math) p.structure=Structure::MathML;
    else if (attr) p.structure=Structure::Attribute;
}
} // namespace

const char* stage(ConvertCode c) noexcept {
    using enum ConvertCode;
    switch (c) {
    case SourceMismatch: case UnsupportedRich: case InvalidInput: case AmbiguousTable:
    case UnclosedDelimiter: case AlreadyStructured: case NoMath: return "selection";
    case InvalidStructure: return "validation";
    default: return "render";
    }
}
const char* label(ConvertCode c) noexcept {
    using enum ConvertCode;
    switch (c) {
    case SourceMismatch: return "source-mismatch";
    case UnsupportedRich: return "unsupported-rich";
    case WpsUnsupported: return "wps-unsupported";
    case InvalidInput: return "invalid-input";
    case AmbiguousTable: return "ambiguous-table";
    case UnclosedDelimiter: return "unclosed-delimiter";
    case AlreadyStructured: return "already-structured";
    case NoMath: return "no-math";
    case InvalidStructure: return "invalid-structure";
    case ForbiddenCommand: return "forbidden-command";
    case LimitExceeded: return "limit-exceeded";
    case ParseFailed: return "parse-failed";
    case Cancelled: return "cancelled";
    default: return "engine";
    }
}
std::string expectation(const Profile& s) {
    constexpr const char* layouts[]{"plain","paragraph","emphasis","list","table","other"};
    constexpr const char* structures[]{"delimiters","attribute","mathml","katex","mixed"};
    constexpr const char* paths[]{"markdown","rich","reflow"};
    constexpr const char* conflicts[]{"none","sign","exponent","subscript","value"};
    auto value=std::format(
        R"({{"format":"{}","layout":"{}","structure":"{}","route":"{}","validated":{},)"
        R"("inline":{},"display":{},"converted":{},"preserved":{},"literal":{},)"
        R"("issue":"{}","first":{},"conflict":"{}"}})",
        s.html?"unicode+html":"unicode",layouts[std::size_t(s.layout)],structures[std::size_t(s.structure)],
        paths[std::size_t(s.route)],s.published_candidate,s.inlines,s.displays,
        s.inlines+s.displays-s.preserved,s.preserved,s.literal,s.issue?label(*s.issue):"none",
        s.first?std::to_string(s.first):"null",conflicts[std::size_t(s.conflict)]);
    if (s.writer || s.slides) {
        value.pop_back();
        value+=std::format(R"(,"writer":{},"slides":{},"native_count":{},"native_literal":{},"first_native":{}}})",
            s.writer,s.slides,s.native_count,s.native_literal,s.first_native);
    }
    return value;
}

Review inspect(const Snapshot& snapshot,std::stop_token stop,const Limits& limits) {
    if (stop.stop_requested()) return std::unexpected(ClipboardError::Cancelled);
    const auto input=prepare_selection(snapshot);
    if (!input) return std::unexpected(input.error());
    Summary s;
    s.history=snapshot.history_requested;
    s.cloud=snapshot.cloud_requested;
    if (const auto& rich=input->rich) {
        s.html=true;
        s.begin=static_cast<std::size_t>(rich->selection.data()-rich->context.data());
        s.end=s.begin+rich->selection.size();
    }
    static_cast<Profile&>(s)=profile(*input,input->convert(limits,stop),limits);
    if (stop.stop_requested()) return std::unexpected(ClipboardError::Cancelled);
    return s;
}

Profile profile(const SelectionInput& input, const Conversion& result,const Limits& limits) noexcept {
    Profile s;
    s.writer=limits.wps;
    s.slides=limits.wpp;
    if (const auto& rich=input.rich) {
        const auto part=rich->selection;
        s.html=true;
        classify(part,s);
        s.route=InputPath::Rich;
    }
    if (result) {
        s.published_candidate=true;
        s.route=result->report().path;
        s.inlines=result->inline_count();
        s.displays=result->display_count();
        s.preserved=result->report().preserved;
        s.literal=result->report().literal;
        s.native_count=result->report().wps_count;
        s.native_literal=result->report().wps_literal;
        s.first_native=result->report().first_wps_issue;
    }
    const auto* issue=!result ? &result.error() :
        result->report().first_issue ? &*result->report().first_issue : nullptr;
    if (issue) {
        s.first=issue->formula_number.value_or(0);
        s.issue=issue->code;
        s.conflict=issue->conflict;
    }
    return s;
}

Review read_only(Clipboard& clipboard, std::uint32_t sequence) {
    const auto sample=clipboard.read(Request{1, Mode::Manual, sequence, {}, {}});
    if (!sample) return std::unexpected(sample.error());
    return inspect(*sample);
}

std::string describe(const Review& result) {
    if (!result) {
        using enum ClipboardError;
        const auto why=result.error();
        const auto reason=why==Protected?"protected":why==Unsupported?"unsupported":
            why==InvalidHtml?"invalid-html":why==NoMath?"no-math":why==Stale?"stale":
            why==AlreadyStructured?"already-structured":why==Busy?"busy":"read-error";
        return std::format("stage={} reason={} code={} no write",
            why==InvalidHtml || why==NoMath ? "selection":"preflight",reason,int(why));
    }
    const auto& s=*result;
    constexpr const char* layouts[]{"plain","paragraph","emphasis","list","table","other"};
    constexpr const char* paths[]{"Markdown","rich","reflow"};
    constexpr const char* conflicts[]{"none","sign","exponent","subscript","value"};
    return std::format("formats=Unicode{}{}{} selection_utf8=[{},{}) layout={} route={} "
        "stage={} reason={} conflict={} first={} inline={} display={} converted={} preserved={} literal={} no write",
        s.html?"+HTML":"",s.history?"+History":"",s.cloud?"+Cloud":"",s.begin,s.end,
        layouts[std::size_t(s.layout)],paths[std::size_t(s.route)],s.issue?stage(*s.issue):"validated",
        s.issue?label(*s.issue):"none",conflicts[std::size_t(s.conflict)],s.first,
        s.inlines,s.displays,s.inlines+s.displays-s.preserved,s.preserved,s.literal);
}

// Build a minimal reproducer from scratch. Don't attempt to redact HTML by
// deleting selected attributes: text can also appear in styles or comments.
std::optional<Snapshot> synthesize(const Profile& s,std::stop_token stop) {
    if (stop.stop_requested()) return {};
    if (s.first>budget::formula_count || s.inlines+s.displays+s.literal>budget::formula_count ||
        s.layout==Layout::Other) return {};
    std::string plain="样例 ", html="样例 ";
    auto both=[&](std::string_view token){plain+=token;html+=token;};
    if (!s.published_candidate) {
        if (!s.first || !s.issue) return {};
        for (std::size_t i=1;i<s.first;++i) both("$a$ ");
        if (*s.issue==ConvertCode::SourceMismatch && s.html) {
            const auto [visible,tex]=[&]() -> std::pair<const char*,const char*> {
                switch (s.conflict) {
                case Conflict::Exponent: return {"q²","q^3"};
                case Conflict::Subscript: return {"q₁","q_2"};
                case Conflict::Sign: return {"−q","q"};
                default: return {"q","z"};
                }
            }();
            plain+=visible;
            html+=std::format("<span data-math-source=\"{}\">{}</span>",tex,visible);
        } else if (*s.issue==ConvertCode::ParseFailed) both("$\\testUnknown$");
        else if (*s.issue==ConvertCode::UnclosedDelimiter) both("\\(q");
        else return {};
    } else {
        if (s.preserved > s.inlines || s.literal>1) return {};
        std::size_t saved=s.preserved, blocks=s.displays;
        for (std::size_t i=1;i<=s.inlines+s.displays+s.literal;++i) {
            if (s.literal && i==s.first) both("$\\testUnknown$ ");
            else if (saved) { plain+="x "; html+="<math><mi>x</mi></math> "; --saved; }
            else if (s.structure==Structure::Attribute) {
                const std::string token=blocks ? "\\[b\\]" : "$a$";
                plain+=token+" ";
                html+="<span data-math-source='"+token+"'>"+token+"</span> ";
                if (blocks) --blocks;
            }
            else if (blocks) { both("\\[b\\] "); --blocks; }
            else both("$a$ ");
        }
    }
    Snapshot sample{};
    sample.original=to_utf16(plain).value();
    if (s.html) {
        if (s.layout==Layout::Bold) html="<strong>"+html+"</strong>";
        if (s.layout==Layout::List) html="<ul><li>"+html+"</li></ul>";
        if (s.layout==Layout::Table) html="<table><tr><td>"+html+"</td></tr></table>";
        if (s.route==InputPath::Reflow) html="<sample-block>"+html+"</sample-block>";
        auto packet=encode_cf_html(html);
        if (!packet) return {};
        sample.html_backup=std::move(*packet);
    }
    Limits limits;
    limits.wps=s.writer;
    limits.wpp=s.slides;
    const auto replay=inspect(sample,stop,limits);
    if (!replay || expectation(*replay)!=expectation(s)) return {};
    return sample;
}
} // namespace texhop::inspection
