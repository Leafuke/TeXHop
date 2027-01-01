#include "core/rich/style.hpp"
#include <charconv>
#include <cmath>

namespace texhop::rich {
namespace {
struct Size {
    double value;
    Text unit;
};
std::optional<Size> size_value(Text value,std::size_t max_digits) {
    std::size_t i{};
    while (i<value.size() && text::digit(value[i])) ++i;
    if (!i || i>max_digits) return {};
    if (i<value.size() && value[i]==L'.') {
        ++i;
        const auto dot=i;
        while (i<value.size() && text::digit(value[i])) ++i;
        if (i==dot) return {};
    }
    const auto digits=text::utf8(value.substr(0,i));
    double result{};
    const auto [end,ec]=std::from_chars(digits.data(),digits.data()+digits.size(),result,std::chars_format::fixed);
    if (ec!=std::errc{} || end!=digits.data()+digits.size()) return {};
    return Size{result,value.substr(i)};
}
void skip_space(Text& value) {
    while (!value.empty() && text::space(value.front())) value.remove_prefix(1);
}
std::string color(Text value) {
    if (value.empty()) return {};
    if (value==L"red") return "#ff0000";
    if (value==L"yellow") return "#ffff00";
    if (value==L"orange") return "#ffa500";
    if (value==L"blue") return "#0000ff";
    if (value==L"green") return "#008000";
    if (value==L"purple") return "#800080";
    if (value==L"black") return "#000000";
    if (value==L"white") return "#ffffff";
    std::string output="#";
    if (value.front()==L'#') {
        if ((value.size()!=4 && value.size()!=7) ||
            value.find_first_not_of(L"0123456789abcdef",1)!=Text::npos) return {};
        for (auto c:value.substr(1)) output.append(value.size()==4?2:1,static_cast<char>(c));
        return output;
    }
    if (!value.ends_with(L')')) return {};
    value.remove_suffix(1);
    if (value.starts_with(L"rgb(")) value.remove_prefix(4);
    else if (value.starts_with(L"rgba(")) value.remove_prefix(5);
    else return {};
    constexpr View digits="0123456789abcdef";
    for (unsigned i=0;i<3;++i) {
        if (i) {
            if (value.empty() || (value.front()!=L',' && value.front()!=L' ')) return {};
            while (!value.empty() && (value.front()==L',' || value.front()==L' ')) value.remove_prefix(1);
        }
        skip_space(value);
        if (value.empty() || !text::digit(value.front())) return {};
        unsigned n{};
        for (unsigned j=0;j<3 && !value.empty() && text::digit(value.front());++j) {
            n=n*10+(value.front()-L'0');
            value.remove_prefix(1);
        }
        if (n>255) return {};
        output+=digits[n/16];
        output+=digits[n%16];
    }
    value=text::trim(value);
    if (!value.empty()) {
        if (value.front()!=L',') return {};
        value.remove_prefix(1);
        skip_space(value);
        if (value!=L"1" && (!value.starts_with(L"1.0") || value.find_first_not_of(L'0',2)!=Text::npos)) return {};
    }
    return output;
}

bool safe_link(Text value) {
    if (value.size()>2048 || !value.starts_with(L"https://")) return false;
    value.remove_prefix(8);
    const auto split=value.find_first_of(L"/?#");
    const auto host=value.substr(0,split);
    if (!host.contains(L'.') || host.starts_with(L'.') || host.ends_with(L'.') || host.contains(L"..")) return false;
    if (host.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")!=Text::npos)
        return false;
    return split==Text::npos || value.find_first_not_of(
        L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./~?&=%+#:@!$,-",split)==Text::npos;
}
void declaration(std::string& css,View key,View value) {
    if (!css.empty()) css+=';';
    css+=key;
    css+=':';
    css+=value;
}
} // namespace

Css::Css(const Node& node) {
    auto source=node.attr("style");
    if (source.size()>16384) limit();
    while (!source.empty()) {
        const auto stop=source.find(L';');
        const auto part=source.substr(0,stop);
        const auto colon=part.find(L':');
        if (colon!=Text::npos && colon) {
            auto name=lower(text::trim(part.substr(0,colon)));
            auto value=lower(text::trim(part.substr(colon+1)));
            if (value.ends_with(L"!important")) {
                value.resize(value.size()-10);
                value.resize(text::trim(value).size());
            }
            items.insert_or_assign(std::move(name),std::move(value));
        }
        if (stop==Text::npos) break;
        source.remove_prefix(stop+1);
    }
}
Text Css::get(Text name,Text fallback) const {
    if (const auto it=items.find(name);it!=items.end()) return it->second;
    return fallback;
}
std::string Css::spacing() const {
    std::string style;
    for (const Text key:{L"margin-top",L"margin-bottom"}) {
        const auto size=size_value(get(key,get(L"margin")),3);
        if (!size) continue;
        const auto [n,unit]=*size;
        if (unit.empty() ? n!=0 : !one_of(unit,L"px",L"pt",L"em",L"rem")) continue;
        const auto pt=n*(unit==L"px"?0.75:unit.ends_with(L"em")?12:1);
        declaration(style,text::utf8(key),pt==0?"0pt":pt<=6?"4pt":"8pt");
    }
    return style.empty()?"":" style=\""+style+"\"";
}
bool hidden(const Node& node,const Css& css) {
    return node.has("hidden") || css.get(L"display")==L"none" || css.get(L"visibility")==L"hidden" ||
           node.attr("aria-hidden")==L"true";
}
Script script(const Node& node,const Css& css) {
    const auto align=css.get(L"vertical-align");
    if (align==L"super") return Script::Sup;
    if (align==L"sub") return Script::Sub;
    if (node.name=="sup") return Script::Sup;
    if (node.name=="sub") return Script::Sub;
    return Script::None;
}

Style Style::inherit(const Node& node,const Css& css) const {
    Style out=*this;
    const auto& name=node.name;
    if (name=="a" && safe_link(node.attr("href"))) out.link=node.attr("href");
    if (one_of(name,"strong","b")) out.bold=true;
    if (one_of(name,"em","i","cite")) out.italic=true;
    if (one_of(name,"u","ins")) out.underline=true;
    if (one_of(name,"s","strike","del")) out.strike=true;
    if (const auto role=rich::script(node,css);role!=Script::None) out.script=role;
    if (name=="mark") out.mark=true;
    const auto weight=css.get(L"font-weight");
    if (one_of(weight,L"bold",L"bolder",L"600",L"700",L"800",L"900",L"1000")) out.bold=true;
    if (one_of(weight,L"normal",L"lighter",L"100",L"200",L"300",L"400",L"500")) out.bold=false;
    const auto font=css.get(L"font-style");
    if (one_of(font,L"italic",L"oblique",L"normal")) out.italic=font!=L"normal";
    auto deco=css.get(L"text-decoration-line");
    if (deco.empty()) deco=css.get(L"text-decoration");
    out.underline|=deco.contains(L"underline");
    out.strike|=deco.contains(L"line-through");
    const auto foreground=css.get(L"color");
    const auto background=css.get(L"background-color");
    auto ink=foreground.empty()?color(lower(node.attr("color"))):color(foreground);
    auto fill=color(background.empty()?css.get(L"background"):background);
    if (!ink.empty()) out.fg=std::move(ink);
    if (!fill.empty()) out.bg=std::move(fill);
    if (rich::heading(name)) out.heading=true;
    if (const auto size=size_value(css.get(L"font-size"),16384)) {
        const auto [n,unit]=*size;
        const double parent=pixels?pixels:16;
        const double px=unit==L"px"?n:unit==L"pt"?n*4/3:unit==L"%"?n*parent/100:
                        unit==L"em"?n*parent:unit==L"rem"?n*16:0;
        if (px>=6 && px<=100) out.pixels=std::round(px);
    }
    if (name=="small" || name=="big") out.pixels=(name=="small"?0.85:1.2)*(out.pixels?out.pixels:16);
    return out;
}

// Only generated tags, fixed colors and two relative sizes reach the output.
// An inherited mark interrupted by a local override will be closed and reopened.
std::vector<Mark> Style::wrappers(const Style& base) const {
    std::vector<Mark> marks;
    if (!link.empty()) marks.push_back({"a"," href=\""+text::escape(text::utf8(link))+"\""});
    if (bold) marks.push_back({"strong"});
    if (italic) marks.push_back({"em"});
    if (underline) marks.push_back({"u"});
    if (strike) marks.push_back({"s"});
    if (script!=Script::None) marks.push_back({script==Script::Sub?"sub":"sup"});
    std::string style;
    const auto local=[](View value,View common) {
        return !value.empty() && value!=common && value!="#000000" && value!="#ffffff";
    };
    if (local(fg,base.fg)) declaration(style,"color",fg);
    if (local(bg,base.bg)) declaration(style,"background-color",bg);
    else if (mark) declaration(style,"background-color","#fff2a8");
    if (pixels && !heading && base.pixels) {
        const auto ratio=pixels/base.pixels;
        if (ratio>1.13) declaration(style,"font-size","120%");
        else if (ratio<0.90) declaration(style,"font-size","85%");
    }
    if (!style.empty()) marks.push_back({"span"," style=\""+style+"\""});
    if (code) marks.push_back({"code"});
    return marks;
}
} // namespace texhop::rich
