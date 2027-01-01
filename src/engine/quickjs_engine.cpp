#include "engine/quickjs_engine.hpp"
#include "engine/js_host.hpp"
#include "ids.h"
#include <algorithm>
#include <utility>

namespace texhop::engine {
namespace {
// Fixed, no-argument progress signal. No user text crosses into the UI.
JSValue math_found(JSContext* ctx, JSValueConst, int, JSValueConst*) noexcept {
    const auto* control = static_cast<const RenderControl*>(JS_GetContextOpaque(ctx));
    if (control) control->found_math();
    return JS_UNDEFINED;
}
// Count the same UTF-8 encoding returned to the host without interpreting a
// JS loop for every output character. Inputs come only from our own writer.
JSValue output_bytes(JSContext* ctx, JSValueConst, int argc, JSValueConst* args) noexcept {
    if (argc!=1 || !JS_IsString(args[0])) return JS_ThrowTypeError(ctx,"Expected string");
    std::size_t n{};
    const auto text=JS_ToCStringLen(ctx,&n,args[0]);
    if (!text) return JS_EXCEPTION;
    JS_FreeCString(ctx,text);
    return JS_NewInt64(ctx,static_cast<std::int64_t>(n));
}
ConvertCode parse_code(std::string_view name) noexcept {
    if (name == "AlreadyStructured") return ConvertCode::AlreadyStructured;
    if (name == "SourceMismatch") return ConvertCode::SourceMismatch;
    if (name == "UnsupportedRich") return ConvertCode::UnsupportedRich;
    if (name == "NoMath") return ConvertCode::NoMath;
    if (name == "InvalidInput") return ConvertCode::InvalidInput;
    if (name == "AmbiguousTable") return ConvertCode::AmbiguousTable;
    if (name == "UnclosedDelimiter") return ConvertCode::UnclosedDelimiter;
    if (name == "ParseFailed") return ConvertCode::ParseFailed;
    if (name == "ForbiddenCommand") return ConvertCode::ForbiddenCommand;
    if (name == "InvalidStructure") return ConvertCode::InvalidStructure;
    if (name == "LimitExceeded") return ConvertCode::LimitExceeded;
    return ConvertCode::EngineError;
}
ConvertReason reason_from(const Value& result) {
    ConvertReason reason{parse_code(result.property("code").string(64)),
        result.property("inputByte").number(), result.property("formulaNumber").number()};
    const auto kind = result.property("conflict");
    if (!JS_IsUndefined(kind.get())) {
        const auto label = kind.string(32);
        if (reason.code != ConvertCode::SourceMismatch) throw JsFailure{ConvertCode::InvalidStructure};
        if (label == "Exponent") reason.conflict = Conflict::Exponent;
        else if (label == "Subscript") reason.conflict = Conflict::Subscript;
        else if (label == "Sign") reason.conflict = Conflict::Sign;
        else if (label == "Value") reason.conflict = Conflict::Value;
        else throw JsFailure{ConvertCode::InvalidStructure};
    }
    return reason;
}
} // namespace

RenderResult render(std::string_view markdown,const Limits& limits,RenderControl& control) try {
    const auto loading = RenderClock::now();
    Engine js(limits, control);
    js.load_scripts(control);
    if (control.times) {
        control.times->load=RenderClock::now()-loading;
        control.times->rendering=true;
    }
    return render_loaded(js,markdown,limits,control);
} catch (JsFailure why) {
    return std::unexpected(ConvertReason{control.interruption().value_or(why.code), {}, {}});
}

RenderResult render_loaded(const Engine& js,std::string_view markdown,const Limits& limits,RenderControl& control) try {
    JSContext* ctx = js.ctx();
    const auto entry = js.function("convert");
    const Value input(ctx, JS_NewStringLen(ctx, markdown.data(), markdown.size()));
    const Value options(ctx, JS_NewObjectProto(ctx, JS_NULL));
    options.set("outputBytes",JS_NewCFunction(ctx,output_bytes,"outputBytes",1));
    if (control.on_math) {
        JS_SetContextOpaque(ctx, &control);
        options.set("onMath", JS_NewCFunction(ctx, math_found, "onMath", 0));
    }
    if (const auto* rich = control.rich) {
        const auto html = rich->context;
        const auto range=html_selection(*rich);
        if (!range) throw JsFailure{ConvertCode::InvalidInput};
        options.set("html",JS_NewStringLen(ctx,html.data(),html.size()));
        options.set("begin",JS_NewUint32(ctx,static_cast<std::uint32_t>(range->begin)));
        options.set("end",JS_NewUint32(ctx,static_cast<std::uint32_t>(range->end)));
    }
    options.set("maxInputBytes", JS_NewUint32(ctx, static_cast<uint32_t>(limits.max_input_bytes)));
    options.set("enableSingleDollar", JS_NewBool(ctx, limits.enable_single_dollar));
    options.set("maxFormulas", JS_NewUint32(ctx, static_cast<uint32_t>(limits.max_formulas)));
    options.set("maxFormulaBytes", JS_NewUint32(ctx, static_cast<uint32_t>(limits.max_formula_bytes)));
    options.set("maxOutputBytes", JS_NewUint32(ctx, static_cast<uint32_t>(limits.max_output_bytes)));
    if (limits.native_math()) options.set("wps", JS_TRUE);
    if (limits.compare_sources) options.set("compareSources",JS_TRUE);
    JSValue args[]{input.get(), options.get()};
    const Value result(ctx, JS_Call(ctx, entry.get(), JS_UNDEFINED, 2, args));
    if (!JS_IsObject(result.get())) throw JsFailure{ConvertCode::EngineError};
    const auto code = result.property("code");
    if (!JS_IsUndefined(code.get())) {
        return std::unexpected(reason_from(result));
    }
    const auto inlines = result.property("inlineCount").number();
    const auto displays = result.property("displayCount").number();
    const auto preserved = result.property("preserved").number();
    const auto literal = result.property("literal").number();
    const auto route = result.property("route").number();
    const auto objects = result.property("hasObjects").number();
    const auto total = result.property("total").number();
    if (!inlines || !displays || !preserved || !literal || !route || *route > 2 ||
        !objects || *objects > 1 ||
        !total || *total != *inlines + *displays + *literal) throw JsFailure{ConvertCode::InvalidStructure};
    std::optional<ConvertReason> issue;
    if (*literal) {
        const auto first = result.property("firstIssue");
        if (!JS_IsObject(first.get())) throw JsFailure{ConvertCode::InvalidStructure};
        issue = reason_from(first);
        if (issue->code != ConvertCode::ParseFailed ||
            (issue->formula_number && (*issue->formula_number == 0 || *issue->formula_number > *total)))
            throw JsFailure{ConvertCode::InvalidStructure};
    }
    RenderOutput output{result.property("html").string(limits.max_output_bytes), *inlines, *displays,
        {*preserved, *literal, static_cast<InputPath>(*route), issue, *objects!=0}};
    const auto unverified=result.property("unverified").number();
    if (!unverified || *unverified>1 || (*unverified && output.report.path!=InputPath::Rich))
        throw JsFailure{ConvertCode::InvalidStructure};
    if (*unverified) output.report.proof=SourceProof::UnicodeOnly;
    const auto occurrences=result.property("occurrences");
    if (!JS_IsUndefined(occurrences.get())) {
        const auto count=occurrences.property("length").number();
        const auto units=utf16_length(markdown);
        if (!units || !count || *count!=*total || *count>limits.max_formulas)
            throw JsFailure{ConvertCode::InvalidStructure};
        output.occurrences.reserve(*count);
        std::size_t previous{}, remaining=limits.max_input_bytes, failed{}, blocks{};
        for (std::size_t i=0;i<*count;++i) {
            const Value item(ctx,JS_GetPropertyUint32(ctx,occurrences.get(),static_cast<uint32_t>(i)));
            const auto begin=item.property("begin").number(), end=item.property("end").number();
            const auto display=item.property("display").number(), kept=item.property("literal").number();
            if (!begin || !end || *begin<previous || *end<=*begin || *end>static_cast<std::size_t>(*units) ||
                !display || *display>1 || !kept || *kept>1) throw JsFailure{ConvertCode::InvalidStructure};
            auto tex=item.property("tex").string((std::min)(remaining,limits.max_formula_bytes));
            if (tex.empty() || !valid_utf8(tex) || tex.contains('\0')) throw JsFailure{ConvertCode::InvalidStructure};
            remaining-=tex.size();
            previous=*end;
            failed+=*kept;
            if (!*kept) blocks+=*display;
            output.occurrences.push_back({{*begin,*end},*display!=0,*kept!=0,std::move(tex)});
        }
        if (failed!=*literal || blocks!=*displays) throw JsFailure{ConvertCode::InvalidStructure};
    }
    if (limits.native_math()) {
        const auto html = result.property("wpsHtml");
        if (!JS_IsUndefined(html.get())) output.wps_html = html.string(limits.max_output_bytes);
        const auto sources = result.property("sources");
        const auto count = sources.property("length").number();
        if (!count || *count != *inlines + *displays || *count > limits.max_formulas)
            throw JsFailure{ConvertCode::InvalidStructure};
        output.sources.reserve(*count);
        auto remaining = limits.max_input_bytes;
        for (std::size_t i = 0; i < *count; ++i) {
            const Value item(ctx, JS_GetPropertyUint32(ctx, sources.get(), static_cast<uint32_t>(i)));
            auto number = item.property("number").number();
            if (!number || !*number || *number > *total ||
                (i && *number <= output.sources.back().number)) throw JsFailure{ConvertCode::InvalidStructure};
            auto text = item.property("source").string(remaining);
            if (!valid_utf8(text) || text.contains('\0')) throw JsFailure{ConvertCode::InvalidStructure};
            remaining -= text.size();
            output.sources.push_back({*number,std::move(text)});
        }
    }
    return output;
} catch (JsFailure why) {
    return std::unexpected(ConvertReason{control.interruption().value_or(why.code), {}, {}});
}

bool check_bridge(std::string_view value) noexcept try {
    const Limits limits;
    RenderControl control{{}, RenderClock::now() + limits.conversion_timeout};
    Engine js(limits, control);
    js.load(IDR_ECHO);
    const auto echo = js.function("echo");
    const Value input(js.ctx(), JS_NewStringLen(js.ctx(), value.data(), value.size()));
    JSValue args[]{input.get()};
    const Value output(js.ctx(), JS_Call(js.ctx(), echo.get(), JS_UNDEFINED, 1, args));
    return output.string(limits.max_input_bytes) == value;
} catch (...) { return false; }
} // namespace texhop::engine
