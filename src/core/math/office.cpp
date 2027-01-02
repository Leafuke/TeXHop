#include "core/math/office.hpp"
#include "core/text.hpp"
#include <algorithm>
#include <span>

namespace texhop::math {
namespace {
using Text=std::wstring_view;
using View=std::string_view;

struct Environment {
    Text name,body;
};
Environment outer(Text tex) {
    tex=text::trim(tex);
    if (!tex.starts_with(L"\\begin{")) return {};
    tex.remove_prefix(7);
    const auto end=tex.find(L'}');
    if (end==Text::npos || end>9) return {};
    const auto name=tex.substr(0,end);
    tex.remove_prefix(end+1);
    const auto close=L"\\end{"+std::wstring{name}+L"}";
    if (!tex.ends_with(close)) return {};
    return {name,tex.substr(0,tex.size()-close.size())};
}
bool has_command(Text body,Text name) {
    for (auto pos=body.find(name);pos!=Text::npos;pos=body.find(name,pos+1)) {
        const auto after=pos+name.size();
        if (after==body.size()) return true;
        const auto c=body[after];
        if (!text::alpha(c) && !text::digit(c) && c!=L'_') return true;
    }
    return false;
}

std::optional<View> consume(View& body,View begin,View end) {
    if (!body.starts_with(begin)) return {};
    body.remove_prefix(begin.size());
    const auto stop=body.find(end);
    if (stop==View::npos) return {};
    const auto result=body.substr(0,stop);
    body.remove_prefix(stop+end.size());
    return result;
}

struct Table {
    std::vector<std::vector<View>> rows;
    std::size_t width{};
    // Require exact consecutive rows and cells. Don't infer structure by
    // scanning arbitrary text for '=' or by trimming blank coordinates.
    bool read(View body,const RenderControl& control) {
        std::size_t count{};
        while (!body.empty()) {
            control.check();
            auto row=consume(body,"<mtr>","</mtr>");
            if (!row || row->empty()) return false;
            auto& cells=rows.emplace_back();
            while (!row->empty()) {
                const auto cell=consume(*row,"<mtd>","</mtd>");
                if (!cell) return false;
                if (++count>budget::xml_nodes) text::reject(ConvertCode::LimitExceeded);
                cells.push_back(*cell);
            }
            width=std::max(width,cells.size());
        }
        return !rows.empty();
    }
};

void fence(std::string& out,View part) {
    constexpr View key="fence=\"true\"";
    const auto at=part.find(key);
    if (at==View::npos) { out+=part; return; }
    out+=part.substr(0,at+key.size());
    out+=" stretchy=\"true\"";
    out+=part.substr(at+key.size());
}

bool integral(View part) {
    constexpr View sign="<mo>∫</mo>";
    if (part==sign) return true;
    for (View tag:{"<msub>","<msup>","<msubsup>","<munder>","<mover>","<munderover>"})
        if (part.starts_with(tag) && part.substr(tag.size()).starts_with(sign)) return true;
    return false;
}

bool atom(View part) {
    return part.starts_with("<mi>") || part.starts_with("<mi ") || part.starts_with("<mn>") ||
           part.starts_with("<msup>") || part.starts_with("<msub>") || part.starts_with("<msubsup>") ||
           part.starts_with("<mfrac>") || part.starts_with("<msqrt>") || part.starts_with("<mrow>");
}

// Collect insertions against the verified bytes. Never reserialize tokens or
// move a sign across a comma. Unmatched and mixed delimiters stay untouched.
struct Groups {
    View markup;
    std::vector<std::pair<std::size_t,bool>> edits;

    void wrap(View first,View last) {
        edits.emplace_back(first.data()-markup.data(),true);
        edits.emplace_back(last.data()+last.size()-markup.data(),false);
    }
    void coordinates(std::span<const View> parts) {
        const auto before=edits.size();
        std::size_t start{};
        for (std::size_t i=0;i<=parts.size();++i) {
            if (i<parts.size() && parts[i]!=R"(<mo separator="true">,</mo>)") continue;
            if (i==start || (i==parts.size() && !start)) {
                edits.resize(before);
                return;
            }
            if (i-start==2 && parts[start]=="<mo>−</mo>" && atom(parts[start+1]))
                wrap(parts[start],parts[start+1]);
            start=i+1;
        }
    }
    void row(std::span<View> parts) {
        std::vector<std::size_t> opens;
        std::size_t size{};
        for (View part:parts) {
            const bool op=part.starts_with("<mo>") || part.starts_with("<mo ");
            if (op && part.ends_with(">(</mo>")) opens.push_back(size);
            else if (op && part.ends_with(">)</mo>") && !opens.empty()) {
                const auto open=opens.back();
                opens.pop_back();
                const auto body=parts.subspan(open+1,size-open-1);
                if (open && !body.empty() && integral(parts[open-1])) wrap(parts[open],part);
                coordinates(body);
                // A nested pair is opaque to the surrounding comma list.
                size=open;
                part={};
            } else if (part==alignment_marker || (op &&
                       (part.contains("fence=") || part.ends_with(">[</mo>") || part.ends_with(">]</mo>") ||
                        part.ends_with(">{</mo>") || part.ends_with(">}</mo>")))) opens.clear();
            parts[size++]=part;
        }
    }
};
} // namespace

std::optional<std::string> group_for_word(View markup,const RenderControl& control) {
    if (!markup.contains(">(</mo>") || (!markup.contains("<mo>∫</mo>") &&
        !(markup.contains("<mo>−</mo>") && markup.contains(R"(<mo separator="true">,</mo>)")))) return {};
    // Input is the bounded, validated MathML serialization. Keep spans of
    // direct siblings only, including self-closing spaces as separate items.
    struct Frame { std::size_t start,first; bool row; };
    std::vector<Frame> stack;
    std::vector<View> siblings;
    Groups groups{markup,{}};
    std::size_t nodes{};
    for (std::size_t pos=0;(pos=markup.find('<',pos))!=View::npos;) {
        const auto end=markup.find('>',pos);
        if (end==View::npos) return {};
        const View tag=markup.substr(pos,end-pos+1);
        Frame frame{pos,siblings.size(),tag=="<mrow>"};
        pos=end+1;
        if (tag.starts_with("</")) {
            if (stack.empty()) return {};
            frame=stack.back();
            stack.pop_back();
            if (frame.row) {
                groups.row(std::span{siblings}.subspan(frame.first));
                siblings.resize(frame.first);
            }
        } else {
            if (nodes%256==0) control.check();
            if (++nodes>budget::xml_nodes || stack.size()>=budget::math_depth)
                text::reject(ConvertCode::LimitExceeded);
            if (!tag.ends_with("/>")) { stack.push_back(frame); continue; }
        }
        if (!stack.empty() && stack.back().row) siblings.push_back(markup.substr(frame.start,pos-frame.start));
    }
    auto& edits=groups.edits;
    if (!stack.empty() || edits.empty()) return {};
    const auto bytes=markup.size()+edits.size()/2*View{"<mrow></mrow>"}.size();
    if (bytes>budget::output_bytes || nodes+edits.size()/2>budget::xml_nodes)
        text::reject(ConvertCode::LimitExceeded);
    control.check();
    std::ranges::sort(edits);
    std::string out;
    out.reserve(bytes);
    std::size_t from{};
    for (const auto& [at,open]:edits) {
        out+=markup.substr(from,at-from);
        out+=open?"<mrow>":"</mrow>";
        from=at;
    }
    out+=markup.substr(from);
    return out;
}

std::wstring prepare(Text tex,bool display) {
    if (!display || !tex.contains(L"\\begin{")) return std::wstring{tex};
    const auto [name,body]=outer(tex);
    Text replacement;
    if (name==L"align" || name==L"align*") replacement=L"aligned";
    else if (name==L"gather" || name==L"gather*") replacement=L"gathered";
    else return std::wstring{tex};
    // Outside a LaTeX document there is no equation counter. Keep explicit
    // tags and labels intact for the strict renderer to handle or reject.
    if (has_command(body,L"\\tag") || has_command(body,L"\\label")) return std::wstring{tex};
    std::wstring out=L"\\begin{";
    out+=replacement;
    out+=L'}';
    out+=body;
    out+=L"\\end{";
    out+=replacement;
    out+=L'}';
    return out;
}

std::optional<std::string> for_word(Text tex,View markup,const RenderControl& control) {
    constexpr View table="<mtable ";
    const auto first=markup.find(table);
    if (first==View::npos || first!=markup.rfind(table)) return {};
    const auto name=outer(tex).name;
    const bool pair=name==L"cases" || name==L"aligned";
    const bool matrix=name==L"matrix" || (name.size()==7 && name.ends_with(L"matrix") &&
                                           Text{L"pbBvV"}.contains(name.front()));
    if (!pair && !matrix) return {};
    const auto open=markup.find('>',first);
    const auto end=markup.find("</mtable>",first);
    if (open==View::npos || end==View::npos || end<=open) return {};
    Table grid;
    if (!grid.read(markup.substr(open+1,end-open-1),control)) return {};
    if (pair && std::ranges::any_of(grid.rows,[](const auto& row){return row.size()!=2;})) return {};
    // Ragged matrices can become much wider when padded. Check before allocating.
    if (!pair && grid.width>budget::xml_nodes/grid.rows.size()) text::reject(ConvertCode::LimitExceeded);
    std::string out;
    out.reserve(markup.size());
    fence(out,markup.substr(0,first));
    out+=pair ? View{"<mtable columnalign=\"center\">"} : markup.substr(first,open+1-first);
    for (const auto& row:grid.rows) {
        control.check();
        out+="<mtr>";
        if (pair) {
            out+="<mtd><mrow>";
            out+=row[0];
            out+=alignment_marker;
            out+=row[1];
            out+="</mrow></mtd>";
        } else {
            for (auto cell:row) {
                out+="<mtd>";
                out+=cell;
                out+="</mtd>";
            }
            for (auto n=row.size();n<grid.width;++n) out+="<mtd><mrow></mrow></mtd>";
        }
        out+="</mtr>";
        if (out.size()>budget::output_bytes) text::reject(ConvertCode::LimitExceeded);
    }
    fence(out,markup.substr(end));
    if (out==markup) return {};
    return out;
}
} // namespace texhop::math
