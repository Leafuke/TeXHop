#include "core/format_policy.hpp"
#include "core/unicode.hpp"
#include <windows.h>
#include <cstring>

namespace texhop {
std::uint32_t ClipboardFormats::mask() const noexcept {
    std::uint32_t result{};
    for (bool bit:{text,html,history,cloud,excluded,dedicated_math,unknown,chromium_token,
                   chromium_url,rtf,qq,wechat,chat_metadata,embedded,
                   metafile,files,chat_object}) result=(result<<1)|static_cast<std::uint32_t>(bit);
    return result;
}

bool Snapshot::limited_backup() const noexcept {
    // Matching another representation can allow conversion, but does not
    // make that representation part of the text/HTML backup.
    static const auto extra=ClipboardFormats{.unknown=true,.rtf=true,.qq=true,.wechat=true,.metafile=true}.mask();
    return (format_mask & extra)!=0;
}

void classify_registered(ClipboardFormats& f,std::wstring_view name) noexcept {
    // Compare complete registered names or the MIME type before its slash.
    const auto equal=[](std::wstring_view value,std::wstring_view key) {
        const auto size=static_cast<int>(key.size());
        return value.size()==key.size() &&
               CompareStringOrdinal(value.data(),size,key.data(),size,TRUE)==CSTR_EQUAL;
    };
    const auto is=[&](std::wstring_view key) { return equal(name,key); };
    if (const auto slash=name.find(L'/');slash!=name.npos) {
        const auto type=name.substr(0,slash);
        if (equal(type,L"image") || equal(type,L"audio") || equal(type,L"video")) {
            f.embedded=true;
            return;
        }
    }
    // Firefox adds the source URL even to plain text. Never fetch its value.
    if (is(L"text/x-moz-url-priv")) return;
    // These accompanying OLE formats do not require opening or reading any data.
    if (is(L"DataObject") || is(L"Ole Private Data") || is(L"EnterpriseDataProtectionId")) return;
    if (is(L"Rich Text Format")) f.rtf=true;
    else if (is(L"WeChat_RichEdit_Format")) f.wechat=true;
    else if (is(L"QQ_Unicode_RichEdit_Format")) f.qq=true;
    else if (is(L"x-application-mimetype-xwechat")) f.chat_metadata=true;
    else if (is(L"QQ_MultiMsg_RichEdit_Format") || is(L"QQ_RichEdit_Format")) f.chat_object=true;
    else if (is(L"application/mathml+xml")) f.dedicated_math=true;
    else if (is(L"PNG") || is(L"JFIF") ||
             is(L"Embedded Object") || is(L"Native")) f.embedded=true;
    else if (is(L"FileNameW") || is(L"FileName") || is(L"FileContents") ||
             is(L"FileGroupDescriptorW") || is(L"FileGroupDescriptor")) f.files=true;
    // Office internal copies, OLE descriptors and future formats are not
    // evidence of an object on their own. Never fetch their payloads.
    else f.unknown=true;
}

ClipboardError preflight(const ClipboardFormats& f,Mode) noexcept {
    using enum ClipboardError;
    if (f.excluded) return Protected;
    if (f.dedicated_math) return AlreadyStructured;
    if (f.files || ((f.embedded || f.metafile) && !f.text)) return Embedded;
    if (!f.text) return f.unknown ? Unsupported : MissingText;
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

// In the absence of a second verifiable representation, accept only an
// exact unstyled literal. RTF is never a source of text or equations.
std::optional<bool> plain_rtf(std::string_view s,std::wstring_view original) {
    if (!s.starts_with("{\\rtf1\\ansi ") || !s.ends_with('}')) return std::nullopt;
    s.remove_prefix(sizeof("{\\rtf1\\ansi ")-1);
    if (s.empty()) return std::nullopt;
    s.remove_suffix(1);
    std::wstring content;
    while (!s.empty()) {
        if (s.front()=='\\') {
            s.remove_prefix(1);
            if (s.empty() || !std::string_view("\\{}").contains(s.front())) return std::nullopt;
        } else if (s.front()<' ' || s.front()>'~' || s.front()=='{' || s.front()=='}') return std::nullopt;
        content+=static_cast<wchar_t>(s.front());
        s.remove_prefix(1);
    }
    return original==content;
}

// For styled copies rely on the HTML parser for text correspondence. Screen
// the bounded RTF for object destinations without interpreting or retaining it.
FormatRisk rtf_risk(ClipboardPort& port,bool html,std::wstring_view original) {
    using enum FormatRisk;
    auto bytes=port.copy(ClipboardFormat::Rtf,1u<<20);
    if (!bytes || bytes->empty()) return Formatting;
    std::string_view s(reinterpret_cast<const char*>(bytes->data()),bytes->size());
    while (!s.empty() && (!s.back() || std::string_view(" \r\n\t").contains(s.back()))) s.remove_suffix(1);
    if (const auto matches=plain_rtf(s,original)) return *matches ? None : Formatting;
    if (!html || !s.starts_with("{\\rtf1") || !s.ends_with('}') || s.contains('\0')) return Formatting;
    int depth=0;
    for (std::size_t i=0;i<s.size();) {
        const char c=s[i++];
        if (c=='{') ++depth;
        if (c=='}' && --depth==0 && i!=s.size()) return Formatting;
        if (c!='\\') continue;
        const auto start=i;
        while (i<s.size() && ((s[i]>='a' && s[i]<='z') || (s[i]>='A' && s[i]<='Z'))) ++i;
        if (i==start) { ++i; continue; } // Escaped brace or backslash.
        const auto word=s.substr(start,i-start);
        if (word=="pict" || word=="object" || word=="objdata" || word=="bin" ||
            word=="shp" || word=="mmath" || word=="field") return Object;
    }
    return depth ? Formatting : Additional;
}
}

FormatRisk assess_formats(ClipboardPort& port,const ClipboardFormats& f,std::wstring_view text) {
    using enum FormatRisk;
    if (f.embedded || text.find_first_of(L"\ufffc\ufffd")!=text.npos) return Object;
    if (f.chat_object || ((f.qq || f.wechat || f.chat_metadata) && text.find_first_of(L"@\u2005\u200b")!=text.npos) ||
        (f.qq && !text_copy(port,ClipboardFormat::QQ,text)) ||
        (f.wechat && !text_copy(port,ClipboardFormat::WeChat,text))) return Chat;
    if (f.rtf) {
        const auto risk=rtf_risk(port,f.html,text);
        if (risk!=None) return risk;
    }
    // A matching chat/RTF text copy also corroborates ordinary text. A
    // metafile preview still requires a verified, object-free HTML selection.
    if (f.metafile || (f.unknown && !(f.rtf || f.qq || f.wechat))) return Additional;
    return None;
}
} // namespace texhop
