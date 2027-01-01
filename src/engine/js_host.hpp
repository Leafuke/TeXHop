#pragma once
#include "core/render_model.hpp"
#include <quickjs.h>
#include <cmath>
#include <memory>

namespace texhop::engine {
struct JsFailure { ConvertCode code; };

[[noreturn]] void js_error(JSContext* ctx);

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
    Engine(const Limits& limits,RenderControl& control);
    void load_scripts(const RenderControl& control) const;
    JSContext* ctx() const noexcept { return context_.get(); }

    void load(unsigned id,std::vector<uint8_t>* compiled=nullptr) const;
    Value function(const char* name) const {
        const Value global(ctx(), JS_GetGlobalObject(ctx()));
        return global.property(name);
    }
private:
    using Runtime=std::unique_ptr<JSRuntime,decltype(&JS_FreeRuntime)>;
    using JsContext=std::unique_ptr<JSContext,decltype(&JS_FreeContext)>;
    Runtime runtime_{JS_NewRuntime(), JS_FreeRuntime};
    JsContext context_{nullptr, JS_FreeContext};
};

RenderResult render_loaded(const Engine& js,std::string_view markdown,const Limits& limits,RenderControl& control);
} // namespace texhop::engine
