#include "engine/katex.hpp"
#include "core/math/office.hpp"
#include "core/text.hpp"

namespace texhop::engine {
math::Equation equation(JSContext* ctx,std::wstring_view tex,bool display,bool dual,const RenderControl& control) {
    control.check();
    const auto prepared=math::prepare(tex,display);
    const auto utf8=text::utf8(prepared);
    const Value input(ctx,JS_NewStringLen(ctx,utf8.data(),utf8.size()));
    const Value global(ctx,JS_GetGlobalObject(ctx));
    const auto render=global.property("renderKaTeX");
    JSValue args[]{input.get(),JS_NewBool(ctx,display),JS_NewBool(ctx,dual)};
    const Value facts(ctx,JS_Call(ctx,render.get(),JS_UNDEFINED,3,args));
    if (facts.property("blocked").boolean()) return std::unexpected(ConvertCode::ForbiddenCommand);
    if (facts.property("expansions").boolean()) return std::unexpected(ConvertCode::LimitExceeded);
    if (facts.property("failed").boolean() || facts.property("unknown").boolean())
        return std::unexpected(ConvertCode::ParseFailed);

    const auto symbols=facts.property("symbols");
    const auto count=symbols.property("length").size();
    if (count%3) return std::unexpected(ConvertCode::InvalidStructure);
    if (count/3>budget::formula_bytes) return std::unexpected(ConvertCode::LimitExceeded);
    std::vector<math::Diagnostic> diagnostics;
    diagnostics.reserve(count/3);
    for (std::size_t i=0;i<count;i+=3) {
        if (i%768==0) control.check();
        const auto kind=symbols.item(i).size();
        const auto c=symbols.item(i+1).size();
        const auto at=symbols.item(i+2).size();
        if ((kind!=1 && kind!=2) || c>0xffff || at>=prepared.size())
            return std::unexpected(ConvertCode::InvalidStructure);
        using Kind=math::Diagnostic::Kind;
        diagnostics.push_back({kind==1?Kind::TextInMath:Kind::UnknownSymbol,static_cast<wchar_t>(c),at});
    }
    const auto raw=facts.property("raw");
    if (!JS_IsString(raw.get())) return std::unexpected(ConvertCode::InvalidStructure);
    return math::validate(prepared,display,dual,raw.string(budget::output_bytes),diagnostics,control);
}
} // namespace texhop::engine
