#include "engine/js_host.hpp"
#include "core/resource.hpp"
#include "ids.h"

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

void Engine::load_source(unsigned id) const {
    // Test-only fixtures are plain source and need a trailing NUL.
    const std::string source{resource(id)};
    if (source.empty()) throw JsFailure{ConvertCode::EngineError};
    Value result(ctx(), JS_Eval(ctx(), source.c_str(), source.size(), "fixture.js", JS_EVAL_TYPE_GLOBAL));
}

void Engine::load_scripts(const RenderControl& control) const {
    // Only these immutable resources come from the matching build of qjsc.
    // Never deserialize clipboard, filesystem or IPC bytes.
    for (unsigned id : {IDR_KATEX, IDR_MARKDOWN, IDR_TEX_PLUGIN, IDR_MARKDOWN_BRIDGE,
                        IDR_KATEX_BRIDGE, IDR_PARSE5}) {
        if (!control.rich && id == IDR_PARSE5) continue;
        if (const auto why = control.interruption()) throw JsFailure{*why};
        const auto script = resource(id);
        if (script.empty()) throw JsFailure{ConvertCode::EngineError};
        const auto* bytes = reinterpret_cast<const uint8_t*>(script.data());
        const Value code(ctx(), JS_ReadObject(ctx(), bytes, script.size(), JS_READ_OBJ_BYTECODE));
        if (JS_VALUE_GET_TAG(code.get()) != JS_TAG_FUNCTION_BYTECODE)
            throw JsFailure{ConvertCode::EngineError};
        Value result(ctx(), JS_EvalFunction(ctx(), code.dup())); // consumes its argument
    }
}
} // namespace texhop::engine
