#include "core/omml/tree.hpp"
#include <algorithm>
#include <array>

namespace texhop::omml {
namespace {
using View=std::string_view;
using Children=std::span<const Node>;
bool one_of(View v,std::initializer_list<View> names) {
    return std::ranges::find(names,v)!=names.end();
}
bool single(View s) {
    return !s.empty() && std::ranges::count_if(s,[](unsigned char c){return (c&0xc0)!=0x80;})==1;
}
bool large(View s) {
    return one_of(s,{"∫","∬","∭","∮","∯","∰","∑","∏","∐","⋂","⋃","⋀","⋁","⨁","⨂","⨀","⨆","⨄"});
}
View accent(View s) {
    if (s=="^" || s=="ˆ") return "̂";
    if (s=="~" || s=="˜") return "̃";
    if (s=="ˉ" || s=="¯") return "̄";
    if (s=="→") return "⃗";
    if (s=="←") return "⃖";
    if (s=="˙") return "̇";
    if (s=="¨") return "̈";
    if (s=="ˇ") return "̌";
    if (s=="˘") return "̆";
    return s;
}
class Writer : public Buffer {
    const engine::Context& control;
    void property(View name,View value) {
        add("<m:");add(name);add(" m:val=\"");text(value);add("\"/>");
    }
    void run(View value,View style={},bool normal=false) {
        if (value.empty()) return;
        add("<m:r>");
        if (normal || !style.empty()) {
            add("<m:rPr>");
            if (normal) add("<m:nor/>");
            else {
                View font;
                if (style.contains("script")) font="script";
                else if (style.contains("fraktur")) font="fraktur";
                else if (style.contains("sans-serif")) font="sans-serif";
                else if (style=="double-struck" || style=="monospace") font=style;
                if (!font.empty()) property("scr",font);
                if (style.contains("bold")) property("sty",style.contains("italic")?"bi":"b");
                else if (style.contains("italic")) property("sty","i");
                else if (style=="normal" || !font.empty()) property("sty","p");
                else throw Unsupported{};
            }
            add("</m:rPr>");
        }
        add("<m:t xml:space=\"preserve\">");text(value);add("</m:t></m:r>");
    }
    void arg(View tag,const Node& n,View style) {
        add("<m:");add(tag);add(">");write(n,style);add("</m:");add(tag);add(">");
    }
    void nary(const Node& n,View style,const Node* operand) {
        const bool bare=n.tag=="mo";
        const auto& base=bare ? n : n.children.front();
        const bool under=n.tag.starts_with("munder") || n.tag=="mover";
        const bool sub=!bare && n.tag!="msup" && n.tag!="mover";
        const bool sup=!bare && n.tag!="msub" && n.tag!="munder";
        add("<m:nary><m:naryPr>");
        property("chr",base.text);property("limLoc",under?"undOvr":"subSup");
        property("grow","1");property("subHide",sub?"0":"1");property("supHide",sup?"0":"1");
        add("</m:naryPr>");
        if (sub) arg("sub",n.children[1],style); else add("<m:sub/>");
        if (sup) arg("sup",n.children.back(),style); else add("<m:sup/>");
        if (operand) arg("e",*operand,style); else add("<m:e/>");
        add("</m:nary>");
    }
    static bool is_nary(const Node& n) {
        if (n.tag=="mo") return large(n.text);
        return one_of(n.tag,{"msub","msup","msubsup","munder","mover","munderover"}) &&
            n.children.front().tag=="mo" && large(n.children.front().text);
    }
    // WPS Presentation shows an empty placeholder if an integral's vector
    // is emitted as a sibling of the operator instead of inside its operand.
    static bool vector_operand(const Node& op,const Node& next) {
        const auto& base=op.tag=="mo" ? op : op.children.front();
        const auto& c=next.children;
        return base.text=="∫" && next.tag=="mover" && next.attr("accent")=="true" &&
            c.size()==2 && c[0].tag=="mi" && single(c[0].text) &&
            c[1].tag=="mo" && accent(c[1].text)=="⃗";
    }
    void sequence(Children nodes,View style) {
        for (std::size_t i=0;i<nodes.size();++i) {
            const auto& n=nodes[i];
            if (is_nary(n)) {
                // Only bind an explicit first operand. Never swallow an
                // adjacent operator, sign, differential or another integral.
                const Node* operand=nullptr;
                if (i+1<nodes.size() && (vector_operand(n,nodes[i+1]) ||
                    one_of(nodes[i+1].tag,{"mi","mn","mfrac","msqrt","mroot","msup","msub","msubsup"})) &&
                    !is_nary(nodes[i+1])) operand=&nodes[++i];
                nary(n,style,operand);
            } else write(n,style);
        }
    }
    void row(Children nodes,View style) {
        if (nodes.size()<2) {sequence(nodes,style);return;}
        const auto& first=nodes.front();
        const auto& last=nodes.back();
        const bool left=first.tag=="mo" && first.attr("fence")=="true";
        const bool right=last.tag=="mo" && last.attr("fence")=="true";
        if ((!left && !right) || (left && !single(first.text)) || (right && !single(last.text))) {
            sequence(nodes,style);
            return;
        }
        add("<m:d><m:dPr>");property("begChr",left?View(first.text):View{});
        property("endChr",right?View(last.text):View{});property("grow","1");
        add("</m:dPr><m:e>");
        sequence(nodes.subspan(left?1:0,nodes.size()-unsigned(left)-unsigned(right)),style);
        add("</m:e></m:d>");
    }
    void table(const Node& n,View style) {
        // The boundary is structural. Do not try to rediscover it from '='.
        std::vector<std::vector<Children>> rows;
        std::size_t width{};
        bool grouped=false;
        if (!n.attr("columnlines").empty() || !n.attr("rowlines").empty()) throw Unsupported{};
        for (const auto& r:n.children) {
            auto& cells=rows.emplace_back();
            for (const auto& td:r.children) {
                if (!td.attr("columnspan").empty() || !td.attr("rowspan").empty()) throw Unsupported{};
                Children contents=td.children;
                if (contents.size()==1 && contents[0].tag=="mrow") {
                    Children inner=contents[0].children;
                    const auto pos=std::ranges::find(inner,"maligngroup",&Node::tag);
                    if (pos!=inner.end()) {
                        if (r.children.size()!=1) throw Unsupported{};
                        const auto cut=std::size_t(pos-inner.begin());
                        cells.push_back(inner.first(cut));
                        contents=inner.subspan(cut+1);
                        grouped=true;
                    }
                }
                cells.push_back(contents);
            }
            width=(std::max)(width,cells.size());
        }
        if (!width || width>64 || width*rows.size()>16384) throw Unsupported{};
        auto columns=grouped?View("right left"):n.attr("columnalign");
        const bool cases=columns=="left left";
        add("<m:m><m:mPr><m:plcHide m:val=\"1\"/>");
        if (width==2 && (cases || columns=="right left")) {
            property("cGpRule","3");property("cGp",cases?"250":"100");
        }
        add("<m:mcs>");
        View align="center";
        for (std::size_t i=0;i<width;++i) {
            if (!columns.empty()) {
                auto sp=columns.find(' ');
                align=columns.substr(0,sp);
                if (!one_of(align,{"left","right","center"})) throw Unsupported{};
                columns=sp==View::npos ? View{} : columns.substr(sp+1);
            }
            add("<m:mc><m:mcPr><m:count m:val=\"1\"/>");property("mcJc",align);
            add("</m:mcPr></m:mc>");
        }
        add("</m:mcs></m:mPr>");
        for (const auto& r:rows) {
            check(control);
            add("<m:mr>");
            for (std::size_t i=0;i<width;++i) {
                add("<m:e>");
                if (i<r.size()) sequence(r[i],style);
                add("</m:e>");
            }
            add("</m:mr>");
        }
        add("</m:m>");
    }
    void limits(const Node& n,View style) {
        const auto& c=n.children;
        const bool over=n.tag=="mover";
        if ((over || n.tag=="munder") && c[1].tag=="mo" &&
            (n.attr(over?"accent":"accentunder")=="true" || c[1].text=="‾")) {
            auto sym=accent(c[1].text);
            if (sym=="‾" || sym=="_" || sym=="̲") {
                add("<m:bar><m:barPr>");property("pos",over?"top":"bot");add("</m:barPr>");
                arg("e",c[0],style);add("</m:bar>");
            } else if (over && single(sym)) {
                add("<m:acc><m:accPr>");property("chr",sym);add("</m:accPr>");
                arg("e",c[0],style);add("</m:acc>");
            } else throw Unsupported{};
            return;
        }
        if (n.tag=="munderover") add("<m:limUpp><m:e>");
        add(over?"<m:limUpp>":"<m:limLow>");
        arg("e",c[0],style);arg("lim",c[1],style);
        add(over?"</m:limUpp>":"</m:limLow>");
        if (n.tag=="munderover") {add("</m:e>");arg("lim",c[2],style);add("</m:limUpp>");}
    }
public:
    explicit Writer(const engine::Context& ctx):control(ctx) {}
    void write(const Node& n,View style={}) {
        check(control);
        const auto& tag=n.tag;
        const auto& c=n.children;
        if (const auto variant=n.attr("mathvariant");!variant.empty()) {
            if (!one_of(variant,{"normal","bold","italic","bold-italic","double-struck","monospace",
                "fraktur","bold-fraktur","script","bold-script","sans-serif","bold-sans-serif",
                "sans-serif-italic","sans-serif-bold-italic"})) throw Unsupported{};
            style=variant;
        }
        if (tag=="math" || tag=="mrow" || tag=="mstyle") row(c,style);
        else if (is_nary(n)) nary(n,style,nullptr);
        else if (tag=="mi" || tag=="mo" || tag=="mn" || tag=="mtext") {
            if (style.empty() && tag=="mi" && !single(n.text)) style="normal";
            run(n.text,style,tag=="mtext" && style.empty());
        } else if (tag=="mspace") {
            auto width=n.attr("width");
            if (width=="2em") run("  ",{},true);
            else if (width=="1em") run(" ",{},true);
            else if (!width.starts_with("-")) run(" ",{},true);
        } else if (tag=="mfrac") {
            auto thickness=n.attr("linethickness");
            add("<m:f><m:fPr>");
            property("type",one_of(thickness,{"0","0px","0pt","0em"})?"noBar":"bar");
            add("</m:fPr>");arg("num",c[0],style);arg("den",c[1],style);add("</m:f>");
        } else if (tag=="mroot" || tag=="msqrt") {
            const bool square=tag=="msqrt";
            add("<m:rad><m:radPr>");property("degHide",square?"1":"0");add("</m:radPr>");
            if (square) {add("<m:deg/><m:e>");sequence(c,style);add("</m:e>");}
            else {arg("deg",c[1],style);arg("e",c[0],style);}
            add("</m:rad>");
        } else if (tag=="msub" || tag=="msup" || tag=="msubsup") {
            const bool sub=tag!="msup",sup=tag!="msub";
            add(sub?(sup?"<m:sSubSup>":"<m:sSub>"):"<m:sSup>");
            arg("e",c[0],style);
            if (sub) arg("sub",c[1],style);
            if (sup) arg("sup",c.back(),style);
            add(sub?(sup?"</m:sSubSup>":"</m:sSub>"):"</m:sSup>");
        } else if (tag=="mover" || tag=="munder" || tag=="munderover") limits(n,style);
        else if (tag=="mtable") table(n,style);
        else if (tag=="menclose" && n.attr("notation")=="box") {
            add("<m:borderBox><m:e>");sequence(c,style);add("</m:e></m:borderBox>");
        } else throw Unsupported{};
    }
};
} // namespace

std::string equation(const Node& math,const engine::Context& control) {
    Writer out(control);
    const bool display=math.attr("display")=="block";
    if (display) out.add("<m:oMathPara>");
    out.add("<m:oMath>");
    out.write(math);
    if (!out.xml.contains("<m:t ")) throw Unsupported{};
    out.add("</m:oMath>");
    if (display) out.add("</m:oMathPara>");
    return std::move(out.xml);
}
} // namespace texhop::omml
