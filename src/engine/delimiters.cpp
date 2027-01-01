#include "engine/markdown.hpp"
#include "core/markdown/syntax.hpp"
#include "core/rich/selection.hpp"

namespace texhop::engine {
namespace {
using markdown::Text;
JSValue number(JSContext* ctx,std::size_t n) {
    if (n>UINT32_MAX) throw JsFailure{ConvertCode::LimitExceeded};
    return JS_NewUint32(ctx,static_cast<std::uint32_t>(n));
}

class InlinePlugin final : public markdown::Plugin {
    JSContext* ctx;
    const Value& state;
    const Value& invoke;
    mutable std::optional<Value> cursor;
public:
    InlinePlugin(JSContext* context,const Value& object,const Value& action)
        :ctx(context),state(object),invoke(action) {}
    std::optional<std::size_t> probe(Action action,std::size_t pos,Text sample) const override {
        const auto kind=JS_NewUint32(ctx,static_cast<std::uint32_t>(action));
        const auto at=number(ctx,pos);
        if (action==Action::SkipToken) {
            auto next=invoke.call(state.get(),kind,at,cursor?cursor->get():JS_UNDEFINED);
            cursor.emplace(std::move(next));
            return cursor->property("pos").size();
        }
        if (sample.empty()) return invoke.call(state.get(),kind,at).number();
        return invoke.call(state.get(),kind,at,Value::from(ctx,sample).get()).number();
    }
};
} // namespace

struct MarkdownRules::InlineText {
    std::wstring value;
    markdown::Delimiters delimiters;
    explicit InlineText(std::wstring text):value(std::move(text)),delimiters(value) {}
};

JSValue MarkdownRules::inline_match(const Value& state,const Value& probe) {
    // Compare object identity. QuickJS string equality may rescan all UTF-16
    // units at every candidate, even when the string is the same.
    if (!inline_owner || !JS_IsStrictEqual(ctx,state.get(),inline_owner->get())) {
        auto active=std::make_shared<InlineText>(state.property("src").wide(budget::output_bytes));
        inline_owner.emplace(ctx,state.dup());
        inline_text=std::move(active);
    }
    // A nested skipToken probe may enter another owner. Keep the current
    // string stable without copying a long prefix for every delimiter.
    const auto active=inline_text;
    const auto pos=state.property("pos").size(),limit=state.property("posMax").size();
    const auto result=active->delimiters.match(pos,limit,limits.enable_single_dollar,InlinePlugin(ctx,state,probe),control);
    if (!result) return JS_UNDEFINED;
    const Value out(ctx,JS_NewObjectProto(ctx,JS_NULL));
    out.set("display",JS_NewBool(ctx,result->display));
    if (result->end==Text::npos) {
        if (result->continuation) out.set("depth",number(ctx,result->depth));
    } else {
        out.set("end",number(ctx,result->end));
        out.set("width",number(ctx,result->width));
    }
    return out.dup();
}

rich::Scan MarkdownRules::delimiters(const Value& adapter,Text run) {
    rich::Scan result;
    ContextData data(ctx,this);
    const auto state=adapter.property("state").call(Value::from(ctx,run).get());
    const auto probe=adapter.property("probe");
    const InlinePlugin plugin(ctx,state,probe);
    markdown::Delimiters search(run);
    for (std::size_t i=0;i<run.size();) {
        if (i%4096==0) control.check();
        const auto c=run[i];
        if (c==L'\\' && i+1<run.size() && (run[i+1]==L'\\' || run[i+1]==L'$')) {
            i+=2;
            continue;
        }
        if (c!=L'$' && c!=L'\\') { ++i; continue; }
        const auto found=search.match(i,run.size(),limits.enable_single_dollar,plugin,control);
        if (!found) { ++i; continue; }
        if (found->end==Text::npos) {
            result.failure=ConvertCode::UnclosedDelimiter;
            break;
        }
        const auto end=found->end+found->width;
        result.items.push_back({{i,end},found->width,found->display});
        if (result.items.size()>limits.max_formulas) break;
        i=end;
    }
    return result;
}
} // namespace texhop::engine
