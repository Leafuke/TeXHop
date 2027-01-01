#include "engine/js_host.hpp"
#include "core/resource.hpp"
#include "ids.h"
#include <array>

namespace texhop::engine {
namespace {
int interrupt(JSContext*, void* arg) noexcept {
    return static_cast<RenderControl*>(arg)->interruption().has_value() ? 1 : 0;
}
int deny_eval(JSContext* ctx, const JSCompileInfo*, void*) noexcept {
    JS_ThrowTypeError(ctx, "Dynamic code disabled");
    return -1;
}

} // namespace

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

Engine::Engine(const Limits& limits, RenderControl& control) {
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

void Engine::load(unsigned id, std::vector<uint8_t>* compiled) const {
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

void Engine::load_scripts(const RenderControl& control) const {
    // Keep only immutable resource bytecode. Pure Markdown never loads parse5.
    static constexpr std::array<unsigned, 8> scripts{
        IDR_KATEX, IDR_MARKDOWN, IDR_TEX_PLUGIN, IDR_MATH_RULES, IDR_KATEX_BRIDGE,
        IDR_CONVERT, IDR_PARSE5, IDR_RICH_INPUT};
    thread_local std::array<std::vector<uint8_t>, scripts.size()> compiled;
    for (std::size_t i = 0; i < scripts.size(); ++i) {
        if (!control.rich && (scripts[i] == IDR_PARSE5 || scripts[i] == IDR_RICH_INPUT)) continue;
        if (const auto why = control.interruption()) throw JsFailure{*why};
        load(scripts[i], &compiled[i]);
    }
}
} // namespace texhop::engine
