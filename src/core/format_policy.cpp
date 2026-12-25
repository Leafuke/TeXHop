#include "core/format_policy.hpp"
#include "core/unicode.hpp"
#include <windows.h>
#include <cstring>

namespace texhop {
std::uint32_t ClipboardFormats::mask() const noexcept {
    std::uint32_t result{};
    for (bool bit:{text,html,history,cloud,excluded,dedicated_math,unsupported,chromium_token,
                   chromium_url,rtf,qq,wechat,chat_metadata,embedded,
                   office,files,chat_object}) result=result*2+bit;
    return result;
}

void classify_registered(ClipboardFormats& f,std::wstring_view name) noexcept {
    // Windows registers names case-insensitively. Match whole names only.
    const auto is=[name](std::wstring_view key) {
        const auto size=static_cast<int>(key.size());
        return name.size()==key.size() &&
               CompareStringOrdinal(name.data(),size,key.data(),size,TRUE)==CSTR_EQUAL;
    };
    // These accompanying OLE formats do not require opening or reading any data.
    if (is(L"DataObject") || is(L"Ole Private Data") || is(L"EnterpriseDataProtectionId")) return;
    if (is(L"Rich Text Format")) f.rtf=true;
    else if (is(L"WeChat_RichEdit_Format")) f.wechat=true;
    else if (is(L"QQ_Unicode_RichEdit_Format")) f.qq=true;
    else if (is(L"x-application-mimetype-xwechat")) f.chat_metadata=true;
    else if (is(L"QQ_MultiMsg_RichEdit_Format") || is(L"QQ_RichEdit_Format")) f.chat_object=true;
    else if (is(L"OneNote 2007 Internal") || is(L"OneNote 2010 Internal") ||
             is(L"Object Descriptor") || is(L"Link Source Descriptor") ||
             is(L"Rich Text Format Without Objects") || is(L"RichEdit Text and Objects") ||
             is(L"Embed Source") || is(L"Native") || is(L"OwnerLink") ||
             is(L"Link Source") || is(L"Art::GVML ClipFormat")) f.office=true;
    else if (is(L"PNG") || is(L"JFIF") || is(L"image/png")) f.embedded=true;
    else if (is(L"FileNameW") || is(L"FileName") || is(L"FileContents") ||
             is(L"FileGroupDescriptorW")) f.files=true;
    else f.unsupported=true;
}

ClipboardError preflight(const ClipboardFormats& f,Mode) noexcept {
    using enum ClipboardError;
    if (f.excluded) return Protected;
    if (f.dedicated_math) return AlreadyStructured;
    if (f.unsupported) return Unsupported;
    if (f.files || (f.embedded && !f.text)) return Embedded;
    if (!f.text) return MissingText;
    return None;
}

namespace {
std::wstring normalize(std::wstring_view s) {
    std::wstring out;
    out.reserve(s.size());
    for (std::size_t i=0;i<s.size();++i) {
        if (s[i]==L'\r') {
            if (i+1<s.size() && s[i+1]==L'\n') ++i;
            out+=L'\n';
        } else out+=s[i];
    }
    return out;
}

// Accept only an exact sequence of unstyled text nodes. No general XML
// parsing, markup expansion, file access or retention of the private payload.
bool text_copy(ClipboardPort& port,ClipboardFormat kind,std::wstring_view original) {
    const auto bytes=port.copy(kind,2u<<20);
    if (!bytes || bytes->empty()) return false;
    auto raw=std::string_view(reinterpret_cast<const char*>(bytes->data()),bytes->size());
    std::wstring xml;
    if (raw.starts_with("\xff\xfe") || (raw.size()>1 && raw[1]=='\0')) {
        if (raw.size()%2) return false;
        xml.resize(raw.size()/2);
        std::memcpy(xml.data(),raw.data(),raw.size());
    } else {
        auto decoded=to_utf16(raw);
        if (!decoded) return false;
        xml=std::move(*decoded);
    }
    std::wstring_view s=xml;
    if (s.starts_with(L'\ufeff')) s.remove_prefix(1);
    while (s.ends_with(L'\0')) s.remove_suffix(1);
    const auto consume=[&](std::wstring_view prefix) {
        if (!s.starts_with(prefix)) return false;
        s.remove_prefix(prefix.size());
        return true;
    };
    const bool qq=kind==ClipboardFormat::QQ;
    if (!consume(qq?L"<QQRichEditFormat>":L"<WeChatRichEditFormat>")) return false;
    std::wstring content;
    while (consume(L"<EditElement type=\"0\"><![CDATA[")) {
        const auto end=s.find(L"]]>");
        if (end==s.npos) return false;
        content+=s.substr(0,end);
        s.remove_prefix(end+3);
        if (!consume(L"</EditElement>")) return false;
    }
    return consume(qq?L"</QQRichEditFormat>":L"</WeChatRichEditFormat>") && s.empty() &&
           !content.empty() && normalize(content)==normalize(original);
}

// Accept the literal ASCII subset only. Styles, fields, objects, unrecognised
// controls and alternate encodings require explicit user consent.
bool plain_rtf(ClipboardPort& port,std::wstring_view original) {
    auto bytes=port.copy(ClipboardFormat::Rtf,1u<<20);
    if (!bytes || bytes->empty()) return false;
    std::string_view s(reinterpret_cast<const char*>(bytes->data()),bytes->size());
    while (s.ends_with('\0')) s.remove_suffix(1);
    if (!s.starts_with("{\\rtf1\\ansi ") || !s.ends_with('}')) return false;
    s.remove_prefix(sizeof("{\\rtf1\\ansi ")-1);
    if (s.empty()) return false;
    s.remove_suffix(1);
    std::wstring content;
    while (!s.empty()) {
        if (s.front()=='\\') {
            s.remove_prefix(1);
            if (s.empty() || !std::string_view("\\{}").contains(s.front())) return false;
        } else if (s.front()<' ' || s.front()>'~' || s.front()=='{' || s.front()=='}') return false;
        content+=static_cast<wchar_t>(s.front());
        s.remove_prefix(1);
    }
    return original==content;
}
}

FormatRisk assess_formats(ClipboardPort& port,const ClipboardFormats& f,std::wstring_view text) {
    using enum FormatRisk;
    if (f.embedded || text.find_first_of(L"\ufffc\ufffd")!=text.npos) return Object;
    if (f.office) return Office;
    if (f.chat_object || ((f.qq || f.wechat || f.chat_metadata) && text.find_first_of(L"@\u2005\u200b")!=text.npos) ||
        (f.qq && !text_copy(port,ClipboardFormat::QQ,text)) ||
        (f.wechat && !text_copy(port,ClipboardFormat::WeChat,text))) return Chat;
    return f.rtf && !plain_rtf(port,text) ? Formatting : None;
}
} // namespace texhop
