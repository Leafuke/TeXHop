#include "engine/quickjs_engine.hpp"
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "ids.h"
#include <quickjs.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

namespace texhop::engine {
std::optional<ConvertCode> Context::interruption() const noexcept {
    if (stop.stop_requested()) return ConvertCode::Cancelled;
    if (Clock::now() >= expires) return ConvertCode::LimitExceeded;
    return {};
}

namespace {
using Runtime = std::unique_ptr<JSRuntime, decltype(&JS_FreeRuntime)>;
using JsContext = std::unique_ptr<JSContext, decltype(&JS_FreeContext)>;

int interrupt(JSContext*, void* arg) noexcept {
    return static_cast<Context*>(arg)->interruption().has_value() ? 1 : 0;
}
// Fixed, no-argument progress signal. No user text crosses into the UI.
JSValue math_found(JSContext* ctx, JSValueConst, int, JSValueConst*) noexcept {
    const auto* control = static_cast<const Context*>(JS_GetContextOpaque(ctx));
    try {
        if (control && control->on_math) (*control->on_math)();
    } catch (...) {} // Nonessential feedback must never interrupt conversion.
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
int deny_eval(JSContext* ctx, const JSCompileInfo*, void*) noexcept {
    JS_ThrowTypeError(ctx, "Dynamic code disabled");
    return -1;
}

struct JsFailure { ConvertCode code; };

[[noreturn]] void js_error(JSContext* ctx) {
    const JSValue ex = JS_GetException(ctx);
    bool limit = JS_IsNull(ex) || JS_IsUncatchableError(ex);
    if (!limit && JS_IsError(ex)) {
        const JSValue msg = JS_GetPropertyStr(ctx, ex, "message");
        if (JS_IsString(msg)) {
            const char* str = JS_ToCString(ctx, msg);
            if (str) {
                const std::string_view what{str};
                limit = what.starts_with("out of memory") || what == "Maximum call stack size exceeded"
                    || what.starts_with("stack overflow");
                JS_FreeCString(ctx, str);
            } else limit = true;
        }
        JS_FreeValue(ctx, msg);
    }
    JS_FreeValue(ctx, ex);
    // Never propagate an exception string or JS stack to the UI or logs.
    throw JsFailure{limit ? ConvertCode::LimitExceeded : ConvertCode::EngineError};
}

// One owning reference per Value. JS_Call arguments borrow these references.
class Value {
public:
    Value(JSContext* ctx, JSValue owned) : ctx_(ctx), value_(owned) {
        if (JS_IsException(owned)) js_error(ctx);
    }
    ~Value() { JS_FreeValue(ctx_, value_); }
    Value(const Value&) = delete;
    Value& operator=(const Value&) = delete;
    JSValue get() const noexcept { return value_; }
    Value property(const char* name) const {
        return Value(ctx_, JS_GetPropertyStr(ctx_, value_, name));
    }
    void set(const char* name, JSValue owned) const {
        if (JS_SetPropertyStr(ctx_, value_, name, owned) < 0) js_error(ctx_);
    }
    std::optional<std::size_t> number() const {
        if (JS_IsUndefined(value_) || JS_IsNull(value_)) return {};
        double val{};
        if (!JS_IsNumber(value_) || JS_ToFloat64(ctx_, &val, value_) < 0 ||
            !std::isfinite(val) || val < 0 || val > UINT32_MAX || std::trunc(val) != val)
            throw JsFailure{ConvertCode::EngineError};
        return static_cast<std::size_t>(val);
    }
    std::string string(std::size_t max_bytes) const {
        if (!JS_IsString(value_)) throw JsFailure{ConvertCode::EngineError};
        std::size_t n{};
        const auto release = [this](const char* ptr) { JS_FreeCString(ctx_, ptr); };
        std::unique_ptr<const char, decltype(release)> text(JS_ToCStringLen(ctx_, &n, value_), release);
        if (!text) js_error(ctx_);
        if (n > max_bytes) throw JsFailure{ConvertCode::LimitExceeded};
        return {text.get(), n};
    }
private:
    JSContext* ctx_;
    JSValue value_;
};

class Engine {
public:
    Engine(const Limits& limits, Context& control) {
        if (!runtime_) throw JsFailure{ConvertCode::LimitExceeded};
        auto* rt = runtime_.get();
        JS_SetMemoryLimit(rt, limits.max_js_heap_bytes);
        JS_SetMaxStackSize(rt, limits.max_js_stack_bytes);
        JS_SetInterruptHandler(rt, interrupt, &control);
        JS_SetCanBlock(rt, false);
        const JSDynamicCodeHooks hooks{nullptr, deny_eval};
        JS_SetDynamicCodeHooks(rt, &hooks, nullptr);
        context_.reset(JS_NewContext(rt));
        if (!context_) throw JsFailure{ConvertCode::LimitExceeded};
    }
    JSContext* ctx() const noexcept { return context_.get(); }

    void load(unsigned id, std::vector<uint8_t>* compiled = nullptr) const {
        // These bytes are compiled from our RCDATA on this thread by this
        // exact engine binary. Never deserialize input, a file, or an IPC buffer.
        if (compiled && !compiled->empty()) {
            const JSValue code = JS_ReadObject(ctx(), compiled->data(), compiled->size(), JS_READ_OBJ_BYTECODE);
            if (JS_IsException(code)) js_error(ctx());
            Value result(ctx(), JS_EvalFunction(ctx(), code)); // consumes code
            return;
        }
        // QuickJS requires a readable NUL after the exact source bytes.
        const std::string source{resource(id)};
        if (source.empty()) throw JsFailure{ConvertCode::EngineError};
        const int flags = JS_EVAL_TYPE_GLOBAL | (compiled ? JS_EVAL_FLAG_COMPILE_ONLY : 0);
        Value code(ctx(), JS_Eval(ctx(), source.c_str(), source.size(), "builtin.js", flags));
        if (compiled) {
            std::size_t length{};
            const auto release = [this](uint8_t* ptr) { js_free(ctx(), ptr); };
            std::unique_ptr<uint8_t, decltype(release)> bytes(
                JS_WriteObject(ctx(), &length, code.get(), JS_WRITE_OBJ_BYTECODE), release);
            if (!bytes) js_error(ctx());
            compiled->assign(bytes.get(), bytes.get() + length);
            Value result(ctx(), JS_EvalFunction(ctx(), JS_DupValue(ctx(), code.get())));
        }
    }
    Value function(const char* name) const {
        const Value global(ctx(), JS_GetGlobalObject(ctx()));
        return global.property(name);
    }
private:
    Runtime runtime_{JS_NewRuntime(), JS_FreeRuntime};
    JsContext context_{nullptr, JS_FreeContext};
};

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

std::expected<Output, ConvertReason> render(std::string_view markdown, const Limits& limits,
                                            Context& control) try {
    const auto loading = Clock::now();
    Engine js(limits, control);
    // Keep only immutable resource bytecode. Pure Markdown never loads parse5.
    static constexpr std::array<unsigned, 8> scripts{
        IDR_KATEX, IDR_MARKDOWN, IDR_TEX_PLUGIN, IDR_MATH_RULES, IDR_OFFICE_MATH,
        IDR_CONVERT, IDR_PARSE5, IDR_RICH_INPUT};
    thread_local std::array<std::vector<uint8_t>, scripts.size()> compiled;
    for (std::size_t i = 0; i < scripts.size(); ++i) {
        if (!control.rich && (scripts[i] == IDR_PARSE5 || scripts[i] == IDR_RICH_INPUT)) continue;
        if (const auto why = control.interruption()) throw JsFailure{*why};
        js.load(scripts[i], &compiled[i]);
    }
    if (control.times) {
        control.times->load=Clock::now()-loading;
        control.times->rendering=true;
    }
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
        // CF_HTML uses UTF-8 byte offsets. parse5 uses the JS string's UTF-16
        // indices. Compute both boundaries before any entity or CRLF decoding.
        const auto first = reinterpret_cast<std::uintptr_t>(rich->selection.data()) -
                           reinterpret_cast<std::uintptr_t>(html.data());
        if (first > html.size() || rich->selection.size() > html.size() - first)
            throw JsFailure{ConvertCode::InvalidInput};
        const auto before = utf16_length(html.substr(0, first));
        const auto selected = utf16_length(rich->selection);
        if (!before || !selected) throw JsFailure{ConvertCode::InvalidInput};
        options.set("html", JS_NewStringLen(ctx, html.data(), html.size()));
        options.set("begin", JS_NewInt32(ctx, *before));
        options.set("end", JS_NewInt32(ctx, *before + *selected));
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
    Output output{result.property("html").string(limits.max_output_bytes), *inlines, *displays,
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
            output.occurrences.push_back({*begin,*end,*display!=0,*kept!=0,std::move(tex)});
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
    Context control{{}, Clock::now() + limits.conversion_timeout};
    Engine js(limits, control);
    js.load(IDR_ECHO);
    const auto echo = js.function("echo");
    const Value input(js.ctx(), JS_NewStringLen(js.ctx(), value.data(), value.size()));
    JSValue args[]{input.get()};
    const Value output(js.ctx(), JS_Call(js.ctx(), echo.get(), JS_UNDEFINED, 1, args));
    return output.string(limits.max_input_bytes) == value;
} catch (...) { return false; }
} // namespace texhop::engine
