#include "engine/quickjs_engine.hpp"
#include "core/converter.hpp"
#include "core/unicode.hpp"
#include "core/validate.hpp"
#include "core/omml/tree.hpp"
#include <utility>
#include <version>

static_assert(_MSVC_LANG == 202302L, "TeXHop requires /std:c++23 (not c++latest)");
static_assert(__cpp_lib_expected >= 202211L);
static_assert(std::expected<int, int>{41}.transform([](int n) { return n + 1; }).value() == 42);

namespace texhop {
RenderedFragment::RenderedFragment(std::string html, std::size_t inlines, std::size_t displays,
                                   ConversionReport report,std::string wps,std::string wpp,
                                   std::vector<FormulaOccurrence> occurrences)
    : html_(std::move(html)), wps_(std::move(wps)), wpp_(std::move(wpp)),
      inline_count_(inlines), display_count_(displays), report_(report), occurrences_(std::move(occurrences)) {}
std::string_view RenderedFragment::html() const noexcept { return html_; }
std::size_t RenderedFragment::inline_count() const noexcept { return inline_count_; }
std::size_t RenderedFragment::display_count() const noexcept { return display_count_; }

namespace {
auto fail(ConvertCode code) noexcept { return std::unexpected(ConvertReason{code, {}, {}}); }
}

Conversion Converter::convert(std::string_view markdown, const Limits& limits,
                              std::stop_token stop, const std::function<void()>& on_math,
                              const DecodedHtml* rich, ConversionTimes* times) const noexcept try {
    if (times) *times = {};
    if (stop.stop_requested()) return fail(ConvertCode::Cancelled);
    // Budgets are configurable downwards. Never allow a caller to disable a safety limit.
    const Limits ceiling;
    if (limits.conversion_timeout.count() <= 0 ||
        limits.conversion_timeout > ceiling.conversion_timeout ||
        limits.max_input_bytes > ceiling.max_input_bytes ||
        limits.max_output_bytes > ceiling.max_output_bytes ||
        limits.max_formulas > ceiling.max_formulas ||
        limits.max_formula_bytes > ceiling.max_formula_bytes ||
        limits.max_js_heap_bytes > ceiling.max_js_heap_bytes ||
        limits.max_js_stack_bytes > ceiling.max_js_stack_bytes ||
        !limits.max_js_stack_bytes || !limits.max_js_heap_bytes ||
        markdown.size() > limits.max_input_bytes) return fail(ConvertCode::LimitExceeded);

    RenderControl control{stop, RenderClock::now() + limits.conversion_timeout, on_math ? &on_math : nullptr, rich, times};
    if (!valid_utf8(markdown) || markdown.find('\0') != std::string_view::npos)
        return fail(ConvertCode::InvalidInput);
    if (rich) {
        if (rich->context.size() > max_cf_html_bytes) return fail(ConvertCode::LimitExceeded);
        if (markdown.empty() || rich->selection.empty() || !valid_utf8(rich->context) ||
            rich->context.contains('\0')) return fail(ConvertCode::InvalidInput);
    }
    if (!rich && markdown.find_first_of("$\\") == std::string_view::npos) return fail(ConvertCode::NoMath);

    const auto start = RenderClock::now();
    if (times) times->loading=true;
    auto raw = engine::render(markdown, limits, control);
    if (times) {
        if (times->rendering) times->render=RenderClock::now()-start-times->load;
        else times->load=RenderClock::now()-start;
    }
    if (const auto reason = control.interruption()) return fail(*reason);
    if (!raw) return std::unexpected(raw.error());
    struct CheckTime {
        ConversionTimes* times;
        RenderClock::time_point start;
        ~CheckTime() { if (times) times->validation=RenderClock::now()-start; }
    } check_time{times,RenderClock::now()};
    if (times) times->checking=true;
    const auto roots = raw->inline_count + raw->display_count;
    if (!roots || raw->report.preserved > roots ||
        (raw->report.preserved == roots && ((raw->report.literal && !limits.native_math()) || raw->report.path != InputPath::Rich)) ||
        (rich == nullptr) != (raw->report.path == InputPath::Markdown))
        return fail(ConvertCode::InvalidStructure);
    if (raw->html.size() > limits.max_output_bytes ||
        roots + raw->report.literal > limits.max_formulas)
        return fail(ConvertCode::LimitExceeded);
    omml::Node tree;
    auto checked = validate_fragment(*raw, control,limits.native_math() && raw->wps_html.empty() ? &tree : nullptr);
    omml::Packages packages;
    if (checked && limits.native_math()) {
        if (!raw->wps_html.empty()) {
            raw->html.swap(raw->wps_html);
            checked=validate_fragment(*raw,control,&tree);
            raw->html.swap(raw->wps_html);
        }
        if (checked) {
            if (times) times->packaging=true;
            packages=omml::package(tree,*raw,control,limits);
        }
    }
    if (!checked) return fail(checked.error());
    if (const auto reason = control.interruption()) return fail(*reason);
    return RenderedFragment(std::move(raw->html), raw->inline_count, raw->display_count, raw->report,
                            std::move(packages.writer),std::move(packages.presentation),std::move(raw->occurrences));
} catch (const ConvertReason& reason) {
    return std::unexpected(reason);
} catch (const std::bad_alloc&) {
    return fail(ConvertCode::LimitExceeded);
} catch (...) {
    return fail(ConvertCode::EngineError);
}
} // namespace texhop
