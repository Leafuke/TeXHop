#include "core/validate.hpp"
#include "core/omml/tree.hpp"
#include "core/unicode.hpp"

#include <windows.h>
#include <shlwapi.h>
#include <xmllite.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <string>
#include <vector>

namespace texhop {
namespace {
using Text = std::wstring_view;
constexpr Text math_ns = L"http://www.w3.org/1998/Math/MathML";
constexpr auto html_tags = std::to_array<Text>({
    L"p", L"h1", L"h2", L"h3", L"h4", L"h5", L"h6", L"em", L"strong", L"s",
    L"ol", L"ul", L"li", L"blockquote", L"pre", L"code", L"br", L"hr",
    L"u", L"sub", L"sup", L"span", L"tfoot", L"a",
    L"table", L"thead", L"tbody", L"tr", L"th", L"td"
});
constexpr auto math_tags = std::to_array<Text>({
    L"mrow", L"mtable", L"mtr", L"mtd", L"mi", L"mn", L"mo", L"mtext",
    L"mspace", L"msup", L"msub", L"msubsup", L"mover", L"munder", L"munderover",
    L"msqrt", L"mroot", L"mfrac", L"menclose", L"mstyle", L"mpadded", L"mphantom", L"maligngroup"
});
constexpr auto math_attrs = std::to_array<Text>({
    L"mathvariant", L"mathsize", L"mathcolor", L"mathbackground", L"displaystyle",
    L"scriptlevel", L"accent", L"accentunder", L"separator", L"fence", L"stretchy",
    L"largeop", L"lspace", L"rspace", L"minsize", L"maxsize", L"width", L"height",
    L"depth", L"voffset", L"linethickness", L"notation", L"columnalign", L"columnlines",
    L"columnspacing", L"rowlines", L"rowspacing", L"rowalign", L"linebreak",
    L"form", L"symmetric", L"movablelimits", L"align", L"columnspan", L"rowspan"
});

struct Element {
    std::wstring name;
    unsigned children{};
    bool math{};
    bool content{};
    bool token() const {
        return name == L"mi" || name == L"mn" || name == L"mo" || name == L"mtext";
    }
    bool complete() const {
        if (!math) return true;
        if (name == L"maligngroup") return children == 0 && !content;
        if (name == L"math") return children == 1 && content;
        if (name == L"mfrac" || name == L"mroot" || name == L"msup" || name == L"msub" ||
            name == L"mover" || name == L"munder") return children == 2;
        if (name == L"msubsup" || name == L"munderover") return children == 3;
        if (name == L"msqrt" || name == L"menclose") return children && content;
        if (name == L"mtr" || name == L"mtable") return children != 0;
        return !token() || children == 0;
    }
};

bool close_tag(std::vector<Element>& stack) {
    if (stack.empty() || !stack.back().complete()) return false;
    const bool content = stack.back().content;
    stack.pop_back();
    if (!stack.empty()) {
        Element& parent = stack.back();
        if ((parent.name == L"mfrac" || parent.name == L"mroot") && !content) return false;
        parent.content |= content;
    }
    return true;
}

// These are the only CSS declarations emitted by the rich document writer.
// No general CSS grammar, URLs, arbitrary numbers or escaped declarations.
bool valid_style(Text text) noexcept {
    if (text.empty() || text.size() > 72 || text.back() == L';') return false;
    unsigned seen{};
    while (!text.empty()) {
        const auto sep = text.find(L';');
        const auto part = text.substr(0, sep);
        unsigned bit{};
        if (part == L"font-size:85%" || part == L"font-size:120%") bit = 4;
        else {
            if (part.starts_with(L"color:#")) bit = 1;
            else if (part.starts_with(L"background-color:#")) bit = 2;
            else return false;
            const auto rgb = part.substr(part.find(L'#') + 1);
            if (rgb.size() != 6 || rgb.find_first_not_of(L"0123456789abcdef") != Text::npos)
                return false;
        }
        if (seen & bit) return false;
        seen |= bit;
        if (sep == Text::npos) break;
        text.remove_prefix(sep+1);
    }
    return true;
}

bool valid_spacing(Text value) noexcept {
    unsigned used{};
    while (!value.empty()) {
        const auto pos=value.find(L';');
        auto part=value.substr(0,pos);
        unsigned bit{};
        if (part.starts_with(L"margin-top:")) { bit=1; part.remove_prefix(11); }
        else if (part.starts_with(L"margin-bottom:")) { bit=2; part.remove_prefix(14); }
        else return false;
        if ((used&bit) || (part!=L"0pt" && part!=L"4pt" && part!=L"8pt")) return false;
        used|=bit;
        if (pos==Text::npos) return true;
        value.remove_prefix(pos+1);
    }
    return false;
}

bool safe_link(Text href) noexcept {
    if (href.size() > 2048 || !href.starts_with(L"https://")) return false;
    href.remove_prefix(8);
    const auto split = href.find_first_of(L"/?#");
    const auto host = href.substr(0,split);
    constexpr Text letters = L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-";
    if (!host.contains(L'.') || host.starts_with(L'.') || host.ends_with(L'.') ||
        host.contains(L"..") || host.find_first_not_of(letters) != Text::npos) return false;
    return split == Text::npos || href.substr(split).find_first_not_of(
        L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./~?&=%+#:@!$,-") == Text::npos;
}

bool attributes(IXmlReader* reader, const Element& e, bool& display) {
    bool has_namespace = false;
    HRESULT hr = reader->MoveToFirstAttribute();
    if (hr == S_FALSE) return e.name != L"math" && e.name != L"span" && e.name != L"a";
    while (hr == S_OK) {
        const wchar_t* name{};
        const wchar_t* value{};
        if (FAILED(reader->GetQualifiedName(&name, nullptr)) ||
            FAILED(reader->GetValue(&value, nullptr)) || !name || !value) return false;
        Text key{name}, data{value};
        if (data.size() > 4096) return false;
        if (e.name == L"math") {
            if (key == L"xmlns" && data == math_ns) has_namespace = true;
            else if (key == L"display" && data == L"block") display = true;
            else return false;
        } else if (e.math) {
            if (e.name == L"maligngroup") return false;
            if (std::ranges::find(math_attrs, key) == math_attrs.end()) return false;
            if (data.find_first_of(L"<>:;\\()") != Text::npos) return false;
        } else if (e.name == L"a") {
            if (key != L"href" || !safe_link(data)) return false;
        } else if (e.name == L"span") {
            if (key != L"style" || !valid_style(data)) return false;
        } else if (e.name == L"p" || (e.name.size()==2 && e.name[0]==L'h' && e.name[1]>=L'1' && e.name[1]<=L'6')) {
            if (key!=L"style" || !valid_spacing(data)) return false;
        } else if (e.name == L"td" || e.name == L"th") {
            if ((key != L"rowspan" && key != L"colspan") || data.empty() || data[0] == L'0' ||
                data.size() > 3 || data.find_first_not_of(L"0123456789") != Text::npos) return false;
        } else if (!((e.name==L"ol" && key==L"start") || (e.name==L"li" && key==L"value")) ||
                   data.empty() || data.size()>9 ||
                   data.find_first_not_of(L"0123456789") != Text::npos) return false;
        hr = reader->MoveToNextAttribute();
    }
    return hr == S_FALSE && reader->MoveToElement() == S_OK && (e.name != L"math" || has_namespace);
}

// The only XML accepted here is our own generated XHTML subset. External
// CF_HTML is inspected separately, never forwarded to this reader or re-emitted.
bool open_tag(IXmlReader* reader, std::vector<Element>& stack,
              std::size_t& inlines, std::size_t& displays) {
    const bool empty = reader->IsEmptyElement() != FALSE;
    const wchar_t* name{};
    const wchar_t* uri{};
    if (FAILED(reader->GetQualifiedName(&name, nullptr)) || !name) return false;
    Element e{std::wstring{name}};
    if (FAILED(reader->GetNamespaceUri(&uri, nullptr))) return false;
    const Text ns = uri ? Text{uri} : Text{};
    bool display = false;
    if (stack.empty()) {
        if (e.name != L"texhop-root" || !ns.empty()) return false;
    } else {
        auto& parent = stack.back();
        ++parent.children;
        if (parent.token() || parent.name == L"mspace" || parent.name == L"br" ||
            parent.name == L"hr") return false;
        if (parent.math) {
            if (ns != math_ns || std::ranges::find(math_tags, e.name) == math_tags.end()) return false;
            if ((parent.name == L"mtable" && e.name != L"mtr") ||
                (parent.name == L"mtr" && e.name != L"mtd") ||
                (e.name == L"mtr" && parent.name != L"mtable") ||
                (e.name == L"mtd" && parent.name != L"mtr")) return false;
            if (e.name == L"maligngroup" && (!empty || parent.name != L"mrow" ||
                stack.size() < 4 || stack[stack.size()-2].name != L"mtd")) return false;
            e.math = true;
        } else if (e.name == L"math") {
            if (ns != math_ns || std::ranges::any_of(stack, [](const Element& it) {
                    return it.name == L"pre" || it.name == L"code";
                })) return false;
            e.math = true;
        } else if (!ns.empty() || std::ranges::find(html_tags, e.name) == html_tags.end()) {
            return false;
        } else if (((parent.name == L"ul" || parent.name == L"ol") != (e.name == L"li")) ||
                   ((parent.name == L"tr") != (e.name == L"td" || e.name == L"th")) ||
                   ((e.name == L"tbody" || e.name == L"thead" || e.name == L"tfoot") &&
                      parent.name != L"table") ||
                   (e.name == L"tr" && parent.name != L"thead" && parent.name != L"tbody" &&
                      parent.name != L"tfoot" && parent.name != L"table")) {
            return false;
        } else if (e.name == L"p" &&
                   std::ranges::any_of(stack, [](const Element& it) { return it.name == L"p"; })) {
            return false;
        }
    }
    if (!attributes(reader, e, display)) return false;
    if (e.name == L"math") {
        if (display && std::ranges::any_of(stack, [](const Element& it) {
                return it.name == L"p";
            })) return false;
        if (display) ++displays;
        else ++inlines;
    }
    stack.push_back(std::move(e));
    return !empty || close_tag(stack);
}
// Keep node pointers only on the open ancestor path. A child vector never
// grows while a pointer to any of its elements remains on the path.
struct Capture {
    std::vector<omml::Node*> path;
    std::size_t remaining=budget::xml_nodes;
    omml::Node* child() {
        omml::budget(remaining!=0);
        --remaining;
        return &path.back()->children.emplace_back();
    }
    void start(IXmlReader* reader,Text name,bool empty) {
        auto* node=child();
        node->tag=to_utf8(name).value();
        auto hr=reader->MoveToFirstAttribute();
        const bool attributes_present=hr==S_OK;
        while (hr==S_OK) {
            const wchar_t *key{},*value{};
            if (FAILED(reader->GetQualifiedName(&key,nullptr)) || !key ||
                FAILED(reader->GetValue(&value,nullptr)) || !value)
                throw ConvertReason{ConvertCode::InvalidStructure,{},{}};
            if (Text(key)!=L"xmlns") node->attrs.emplace_back(to_utf8(key).value(),to_utf8(value).value());
            hr=reader->MoveToNextAttribute();
        }
        omml::require(hr==S_FALSE);
        if (attributes_present) omml::require(reader->MoveToElement()==S_OK);
        if (!empty) path.push_back(node);
    }
    void text(IXmlReader* reader, bool math) {
        const wchar_t* s{};
        UINT n{};
        if (FAILED(reader->GetValue(&s,&n)) || !s) throw ConvertReason{ConvertCode::InvalidStructure,{},{}};
        if (math && path.back()->tag!="mi" && path.back()->tag!="mn" &&
            path.back()->tag!="mo" && path.back()->tag!="mtext") return;
        auto* node=math ? path.back() : child();
        node->text+=to_utf8(Text{s,n}).value();
    }
};
} // namespace

std::expected<void, ConvertCode> validate_fragment(const RenderOutput& output,
                                                   const RenderControl& control,omml::Node* tree) {
    constexpr auto invalid = std::unexpected(ConvertCode::InvalidStructure);
    if (output.html.empty() || !(output.inline_count || output.display_count) ||
        output.html.size() > budget::output_bytes || output.html.find('\0') != std::string::npos ||
        !valid_utf8(output.html)) return invalid;
    constexpr std::string_view begin="<texhop-root>", end="</texhop-root>";
    std::string xml;
    xml.reserve(begin.size()+output.html.size()+end.size());
    xml += begin;
    xml += output.html;
    xml += end;
    using Microsoft::WRL::ComPtr;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(xml.data()),
                                   static_cast<UINT>(xml.size())));
    ComPtr<IXmlReader> reader;
    if (!stream || FAILED(CreateXmlReader(IID_PPV_ARGS(&reader), nullptr)) ||
        FAILED(reader->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit)) ||
        FAILED(reader->SetProperty(XmlReaderProperty_MaxElementDepth, budget::math_depth)) ||
        FAILED(reader->SetInput(stream.Get()))) return std::unexpected(ConvertCode::EngineError);

    std::vector<Element> stack;
    Capture capture;
    if (tree) capture.path.push_back(tree);
    std::size_t inlines{}, displays{};
    XmlNodeType kind{};
    HRESULT hr{};
    while ((hr = reader->Read(&kind)) == S_OK) {
        if (auto why = control.interruption()) return std::unexpected(*why);
        switch (kind) {
        case XmlNodeType_Element: {
            const bool empty=reader->IsEmptyElement()!=FALSE;
            if (!open_tag(reader.Get(), stack, inlines, displays)) return invalid;
            if (tree) {
                const wchar_t* name{};
                if (FAILED(reader->GetQualifiedName(&name,nullptr)) || !name) return invalid;
                capture.start(reader.Get(),name,empty);
            }
            break;
        }
        case XmlNodeType_EndElement:
            if (!close_tag(stack)) return invalid;
            if (tree) capture.path.pop_back();
            break;
        case XmlNodeType_Whitespace:
            if (tree && !stack.empty()) capture.text(reader.Get(),stack.back().math);
            break;
        case XmlNodeType_Text: {
            if (stack.empty()) return invalid;
            auto& parent = stack.back();
            if (parent.math && !parent.token()) return invalid;
            if (tree) capture.text(reader.Get(),parent.math);
            const wchar_t* value{};
            UINT size{};
            if (FAILED(reader->GetValue(&value, &size))) return invalid;
            if (value && size && std::ranges::any_of(Text{value, size}, [](wchar_t c) {
                    return !std::iswspace(c);
                })) parent.content = true;
            break;
        }
        default: return invalid;
        }
    }
    if (hr != S_FALSE || !stack.empty() || inlines != output.inline_count ||
        displays != output.display_count) return invalid;
    return {};
}
} // namespace texhop
