#include "core/math/office.hpp"
#include "core/text.hpp"
#include <algorithm>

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
} // namespace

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
