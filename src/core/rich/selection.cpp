#include "core/rich/selection.hpp"

namespace texhop::rich {
namespace {
using Group=Block::Kind;
using Line=Inline::Kind;
bool marked(Text source) {
    if (source.contains(L"**") || source.contains(L"__")) return true;
    bool beginning=true;
    for (std::size_t i=0;i<source.size();++i) {
        if (beginning && source[i]==L'#') {
            auto end=i+1;
            while (end<source.size() && source[end]==L'#') ++end;
            if (end-i<=6 && end<source.size() && source[end]==L' ') return true;
        }
        beginning=one_of(source[i],L'\n',L'\r',wchar_t{0x2028},wchar_t{0x2029});
    }
    return false;
}

std::wstring restore_tabs(Text source,Text projection) {
    const auto wanted=folded(projection);
    std::size_t index{};
    std::wstring result;
    for (auto c:source) {
        if (blank(c)) result+=c;
        else if (index<wanted.size() && wanted[index]==c) { result+=c; ++index; }
        else if (!one_of(c,L'*',L'_',L'#')) mismatch();
    }
    if (index!=wanted.size()) mismatch();
    return result;
}

// Project only the safe visible subset. Record edges even when a table cell
// is empty so that matching equal text cannot swap cells or expressions.
struct Projection {
    std::wstring value;
    std::vector<Edge> grid;
    std::size_t position{};
    bool table{};
    void mark(EdgeKind kind) { grid.push_back({kind,position}); }
    void append(View input,bool equation=false) {
        if (equation) mark(EdgeKind::Math);
        const auto piece=text::wide(input);
        for (auto c:piece) if (!blank(c)) ++position;
        if (equation) mark(EdgeKind::MathEnd);
        if (piece.size()>budget::output_bytes-value.size()) limit();
        value+=piece;
    }
    void line(const Block& block,const Document& doc,ConvertReason error) {
        if (table && !block.cell) throw error;
        for (const auto& child:block.children) {
            switch (child.kind) {
            case Line::Text: append(child.value); break;
            case Line::Equation: case Line::Display:
                append(doc.formulas.at(child.number-1).literal,true);
                break;
            case Line::SoftBreak: case Line::HardBreak: value+=L'\n'; break;
            case Line::MarkOpen: case Line::MarkClose:
                if (!one_of(child.value,"strong","em","s")) throw error;
                break;
            default: throw error;
            }
        }
        value+=L'\n';
    }
    void build(const Document& doc,ConvertReason error,const RenderControl& control) {
        for (const auto& block:doc.blocks) {
            control.check();
            if (block.kind==Group::Display) {
                append(doc.formulas.at(block.number-1).literal,true);
                value+=L'\n';
            } else if (block.kind==Group::Open && block.value=="li") {
                append(block.ordinal+block.marker+" ");
            } else if (block.kind==Group::Line) line(block,doc,error);
            else if (block.kind==Group::Open || block.kind==Group::Close) {
                const auto edge=table_edge((block.kind==Group::Close?"/":"")+block.value);
                if (edge!=EdgeKind::None) {
                    if (block.value=="table") table=block.kind==Group::Open;
                    mark(edge);
                } else if (!heading(block.value) && !one_of(block.value,"p","ol","ul","li","blockquote","thead","tbody"))
                    throw error;
            } else throw error;
        }
    }
};

Document retry(const Page& page,ConvertReason error) {
    const auto& source=page.input.source;
    const bool markers=marked(source);
    if (!markers && !(page.features.table && source.contains(L'|'))) throw error;
    const auto reference=page.input.markdown.parse(true);
    const bool table=std::ranges::any_of(reference.blocks,[](const Block& block) {
        return block.kind==Group::Open && block.value=="table";
    });
    if (reference.formulas.empty() || (table?!page.features.table:!markers)) throw error;
    Projection projection;
    projection.build(reference,error,page.input.control);
    if (!table && page.features.table && source.contains(L'\t'))
        projection.value=restore_tabs(source,projection.value);
    if (folded(projection.value)==folded(source)) throw error;
    auto doc=match_selection(page,projection.value,&projection.grid);
    if (doc.path!=InputPath::Rich || !same_formulas(reference,doc)) throw error;
    for (std::size_t i=0;i<doc.formulas.size();++i) {
        // Projected offsets are not offsets in the selected Unicode text.
        auto& f=doc.formulas[i];
        f.range=f.confirmed?reference.formulas[i].range:std::nullopt;
        if (!f.range) f.confirmed=false;
        else if (f.native.empty()) {
            if (f.range->begin>=f.range->end || f.range->end>source.size()) mismatch();
            f.literal=text::utf8(source.substr(f.range->begin,f.range->end-f.range->begin));
        }
    }
    return doc;
}
} // namespace

bool same_formulas(const Document& expected,const Document& actual) {
    return std::ranges::equal(expected.formulas,actual.formulas,[](const Formula& a,const Formula& b) {
        return normalized(a.tex)==normalized(b.tex) && a.display==b.display;
    });
}
Document read_selection(const Selection& input) {
    const auto tree=input.parser.parse(input.html,input.range);
    const Page page{input,tree.root(),inspect(tree,input.range,input.control)};
    try { return match_selection(page,input.source); }
    catch (const ConvertReason& error) {
        if (error.code!=ConvertCode::SourceMismatch) throw;
        return retry(page,error);
    }
}
} // namespace texhop::rich
