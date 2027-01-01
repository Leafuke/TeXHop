#pragma once
#include "core/markdown/source.hpp"
#include "engine/js_host.hpp"

namespace texhop::rich { struct Scan; }
namespace texhop::engine {
// The only addresses installed in the JS context belong to a synchronous
// host call. The script can pass token data, never executable source.
class MarkdownRules {
    JSContext* ctx;
    const Limits& limits;
    const RenderControl& control;
    markdown::SourceMap positions;
    std::optional<Value> owner,inline_owner;
    struct InlineText;
    std::shared_ptr<InlineText> inline_text;
    JSValue inline_match(const Value& state,const Value& probe);
    std::optional<ConvertReason> failure;
    void record(const Value& current,std::size_t index,const Value& token,bool display);
    static JSValue dispatch(JSContext*,JSValueConst,int,JSValueConst*,int) noexcept;
public:
    MarkdownRules(JSContext* context,markdown::Text source,const Limits& caps,const RenderControl& policy)
        :ctx(context),limits(caps),control(policy),positions(source,caps) {}
    const markdown::SourceMap& locations() const { return positions; }
    rich::Scan delimiters(const Value& adapter,markdown::Text run);
    Value api() const;
    Value parse(const Value& adapter,bool ranges);
};
} // namespace texhop::engine
