#pragma once
#include "core/render_model.hpp"
#include <quickjs.h>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <utility>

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
    Value(Value&& other) noexcept :ctx_(other.ctx_),value_(std::exchange(other.value_,JS_UNDEFINED)) {}
    Value(const Value&) = delete;
    Value& operator=(const Value&) = delete;
    JSValue get() const noexcept { return value_; }
    bool missing() const noexcept { return JS_IsUndefined(value_) || JS_IsNull(value_); }
    template<class... Args> Value call(Args... args) const {
        std::array<JSValue,sizeof...(args)> values{args...};
        return Value(ctx_,JS_Call(ctx_,value_,JS_UNDEFINED,static_cast<int>(values.size()),values.data()));
    }
    static Value borrow(JSContext* ctx,JSValueConst value) { return Value(ctx,JS_DupValue(ctx,value)); }
    JSValue dup() const noexcept { return JS_DupValue(ctx_,value_); }
    static Value from(JSContext* ctx,std::wstring_view value) {
        if (value.empty()) return Value(ctx,JS_NewStringLen(ctx,"",0));
        std::vector<std::uint16_t> units(value.size());
        std::memcpy(units.data(),value.data(),value.size()*sizeof(wchar_t));
        return Value(ctx,JS_NewStringUTF16(ctx,units.data(),units.size()));
    }
    std::wstring wide(std::size_t max_units) const {
        if (!JS_IsString(value_)) throw JsFailure{ConvertCode::EngineError};
        std::size_t n{};
        const auto release=[this](const std::uint16_t* p){JS_FreeCStringUTF16(ctx_,p);};
        std::unique_ptr<const std::uint16_t,decltype(release)> raw(JS_ToCStringLenUTF16(ctx_,&n,value_),release);
        if (!raw) js_error(ctx_);
        if (n>max_units) throw JsFailure{ConvertCode::LimitExceeded};
        std::wstring out(n,L'\0');
        static_assert(sizeof(wchar_t)==sizeof(std::uint16_t));
        if (n) std::memcpy(out.data(),raw.get(),n*sizeof(wchar_t));
        return out;
    }
    Value item(std::size_t index) const {
        if (index>UINT32_MAX) throw JsFailure{ConvertCode::LimitExceeded};
        return Value(ctx_,JS_GetPropertyUint32(ctx_,value_,static_cast<std::uint32_t>(index)));
    }
    bool boolean() const {
        if (!JS_IsBool(value_)) throw JsFailure{ConvertCode::EngineError};
        return JS_ToBool(ctx_,value_)!=0;
    }
    std::size_t size() const {
        const auto value=number();
        if (!value) throw JsFailure{ConvertCode::EngineError};
        return *value;
    }
    Value property(const char* name) const {
        return Value(ctx_, JS_GetPropertyStr(ctx_, value_, name));
    }
    void set(const char* name, JSValue owned) const {
        // Allocation failures return a sentinel, never a property value.
        if (JS_IsException(owned)) js_error(ctx_);
        if (JS_SetPropertyStr(ctx_, value_, name, owned) < 0) js_error(ctx_);
    }
    void set(std::uint32_t index,JSValue owned) const {
        if (JS_IsException(owned)) js_error(ctx_);
        if (JS_SetPropertyUint32(ctx_,value_,index,owned)<0) js_error(ctx_);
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

// Nesting is synchronous. A parse5 error handler and the Markdown hooks
// always restore whichever context was active before the vendor call.
class ContextData {
    JSContext* ctx;
    void* previous;
public:
    ContextData(JSContext* c,void* state):ctx(c),previous(JS_GetContextOpaque(c)) { JS_SetContextOpaque(c,state); }
    ContextData(const ContextData&)=delete;
    ContextData& operator=(const ContextData&)=delete;
    ~ContextData() { JS_SetContextOpaque(ctx,previous); }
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
