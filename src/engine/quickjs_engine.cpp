#include "engine/quickjs_engine.hpp"
#include "engine/document.hpp"
#include "ids.h"

namespace texhop::engine {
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
    return process_document(js,markdown,limits,control);
} catch (const ConvertReason& why) {
    return std::unexpected(why);
} catch (JsFailure why) {
    return std::unexpected(ConvertReason{control.interruption().value_or(why.code), {}, {}});
}

bool check_bridge(std::string_view value) noexcept try {
    const Limits limits;
    RenderControl control{{}, RenderClock::now() + limits.conversion_timeout};
    Engine js(limits, control);
    js.load_source(IDR_ECHO);
    const auto echo = js.function("echo");
    const Value input(js.ctx(), JS_NewStringLen(js.ctx(), value.data(), value.size()));
    JSValue args[]{input.get()};
    const Value output(js.ctx(), JS_Call(js.ctx(), echo.get(), JS_UNDEFINED, 1, args));
    return output.string(limits.max_input_bytes) == value;
} catch (...) { return false; }
} // namespace texhop::engine
