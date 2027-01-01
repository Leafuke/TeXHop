#include "core/rich/layout.hpp"
#include <utility>

namespace texhop::rich {
namespace {
// A default foreground/background wins over a page color when both occur.
// For equal weights retain the first style encountered in the document.
template<class Key>
class Histogram {
    struct Item { std::size_t weight{},order{}; };
    std::map<Key,Item> items;
public:
    void add(const Key& key,std::size_t weight) {
        if (weight) items.try_emplace(key,Item{0,items.size()}).first->second.weight+=weight;
    }
    Key dominant() const {
        if (items.contains(Key{})) return {};
        Key current{};
        Item best{};
        for (const auto& [key,item]:items) {
            if (item.weight>best.weight || (item.weight==best.weight && item.order<best.order)) {
                current=key;
                best=item;
            }
        }
        return current;
    }
};

class Output {
    Document& doc;
    std::vector<Mark> marks;
    std::vector<View> groups;
    View paragraph_attrs;
    bool paragraph{};
    std::size_t remaining=budget::output_bytes;
    void raw(View value) {
        if (value.empty()) return;
        if (remaining<value.size()) limit();
        remaining-=value.size();
        doc.text_bytes+=value.size();
        if (doc.blocks.empty() || doc.blocks.back().kind!=Block::Kind::RichMarkup)
            doc.blocks.push_back({Block::Kind::RichMarkup});
        doc.blocks.back().value+=value;
    }
    void change(std::vector<Mark> next) {
        std::size_t i{};
        while (i<marks.size() && i<next.size() && marks[i]==next[i]) ++i;
        for (auto n=marks.size();n>i;--n) raw("</"+marks[n-1].tag+">");
        for (;i<next.size();++i) raw("<"+next[i].tag+next[i].attrs+">");
        marks=std::move(next);
    }
    void end_line() {
        change({});
        if (paragraph) raw("</p>");
        paragraph=false;
    }
    View parent() const { return groups.empty()?View{}:groups.back(); }
    bool block_only() const { return one_of(parent(),"ol","ul","tr","thead","tbody","tfoot","table"); }
    bool direct() const { return heading(parent()) || one_of(parent(),"td","th","pre"); }
    void equation(std::size_t number) {
        Block block{Block::Kind::RichEquation};
        block.number=number;
        doc.blocks.push_back(std::move(block));
    }
public:
    explicit Output(Document& document):doc(document) {}
    void boundary(View tag,View attrs) {
        end_line();
        paragraph_attrs=tag.empty()?attrs:View{};
        if (tag.empty()) return;
        if (tag=="hr") { raw("<hr />"); return; }
        if (tag.front()=='/') {
            if (groups.empty() || parent()!=tag.substr(1)) fail();
            groups.pop_back();
        } else groups.push_back(tag);
        raw("<"); raw(tag); raw(attrs); raw(">");
    }
    void content(const Style& style,const Style& base,View value,std::size_t number,bool br,bool space) {
        if (number && doc.formulas[number-1].display) {
            if (block_only() || heading(parent())) fail();
            end_line();
            equation(number);
            return;
        }
        if (!number && !br && !style.code && !paragraph && !direct() && space)
            return;
        if (block_only()) fail();
        if (!paragraph && !direct()) {
            raw("<p"); raw(paragraph_attrs); raw(">");
            paragraph=true;
        }
        if (br) { raw("<br />"); return; }
        change(style.wrappers(base));
        if (number) equation(number);
        else raw(text::escape(value));
    }
    void finish() {
        end_line();
        if (!groups.empty()) fail();
    }
};
} // namespace

void Layout::account(std::size_t bytes) {
    if (bytes>remaining) limit();
    remaining-=bytes;
}
void Layout::add(Event event) {
    if (events.size()>=budget::xml_nodes) limit();
    events.push_back(std::move(event));
}
void Layout::line_break() { add({Kind::Break}); }
void Layout::prose(Text value,const Style& style) {
    if (value.empty()) return;
    auto data=text::utf8(value);
    account(data.size());
    add({Kind::TextRun,style,std::move(data),{},0,text::trim(value).size()});
}
void Layout::equation(Formula f,const Style& style) {
    const auto number=document.formulas.size()+1;
    if (f.native.size()>limits.max_formula_bytes) limit();
    const auto bytes=utf8_length(f.tex);
    if (!bytes) fail();
    const auto size=static_cast<std::size_t>(*bytes);
    account(size);
    if (size>limits.max_formula_bytes || number>limits.max_formulas)
        throw ConvertReason{ConvertCode::LimitExceeded,{},number};
    if (text::trim(f.tex).empty()) throw ConvertReason{ConvertCode::InvalidStructure,{},number};
    f.rich=true;
    document.dual|=f.evidence && f.evidence->visual.has_value();
    document.formulas.push_back(std::move(f));
    add({Kind::Equation,style,{},{},number});
}
void Layout::boundary(View tag,View attrs) {
    add({Kind::Tag,{},std::string{tag},std::string{attrs}});
}
Style Layout::base_style() const {
    Histogram<std::string> foreground,background;
    Histogram<double> size;
    std::size_t count{};
    for (const auto& event:events) {
        if (count++%256==0) control.check();
        const auto& s=event.style;
        if (event.kind!=Kind::TextRun || s.heading || s.code) continue;
        const auto weight=event.weight;
        foreground.add(s.fg,weight);
        background.add(s.bg,weight);
        size.add(s.pixels?s.pixels:16,weight);
    }
    Style style;
    style.fg=foreground.dominant();
    style.bg=background.dominant();
    style.pixels=size.dominant();
    return style;
}
Document Layout::emit() {
    const auto base=base_style();
    Output output(document);
    std::size_t n{};
    for (const auto& e:events) {
        if (n++%256==0) control.check();
        if (e.kind==Kind::Tag) output.boundary(e.value,e.attrs);
        else output.content(e.style,base,e.value,e.number,e.kind==Kind::Break,!e.weight);
    }
    output.finish();
    return std::move(document);
}
} // namespace texhop::rich
