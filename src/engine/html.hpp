#pragma once
#include "core/rich/dom.hpp"
#include "engine/js_host.hpp"

namespace texhop::engine {
// Only parse5 handles browser error recovery, implicit elements and entities.
// The adapter copies its relevant, bounded fields directly, never via JSON.
class Html final : public rich::HtmlParser {
    JSContext* ctx;
    Value parser;
    const RenderControl& control;
public:
    Html(const Engine& js,const RenderControl& policy)
        :ctx(js.ctx()),parser(js.function("TeXHopHTML")),control(policy) {}
    rich::Tree parse(rich::Text html,std::optional<Utf16Range> selection={}) const override;
    std::wstring decode(rich::Text encoded) const override;
};
} // namespace texhop::engine
