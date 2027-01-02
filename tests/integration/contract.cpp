// Offline driver for synthetic fixtures, linked only with the converter.
// Each request is 12 little-endian u32 fields followed by UTF-16LE and UTF-8
// byte strings. Lengths (even the selection endpoints) are bytes on the wire.
#include "engine/js_host.hpp"
#include <array>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <iostream>
#include <stdexcept>

namespace {
using namespace texhop;
using std::cout;
using u32=std::uint32_t;
struct Header {
    u32 version,id,flags,input_limit,formula_count,formula_bytes,output_limit;
    u32 begin,end,text_bytes,html_bytes,fault;
    bool valid() const {
        return version==1 && id && flags<8 && fault<=16 &&
            input_limit<=budget::input_bytes && formula_count<=budget::formula_count &&
            formula_bytes<=budget::formula_bytes && output_limit<=budget::output_bytes &&
            text_bytes%2==0 && text_bytes<=2*budget::input_bytes && html_bytes<=max_cf_html_bytes &&
            begin<=end && end<=html_bytes && ((flags&4) ? begin<end : !html_bytes);
    }
};
static_assert(sizeof(Header)==48 && sizeof(wchar_t)==2);

void quote(std::string_view value) {
    constexpr auto hex="0123456789abcdef";
    cout.put('"');
    for (unsigned char c:value) {
        if (c<32) cout<<"\\u00"<<hex[c>>4]<<hex[c&15];
        else {
            if (c=='"' || c=='\\') cout.put('\\');
            cout.put(static_cast<char>(c));
        }
    }
    cout.put('"');
}

void write(const ConvertReason& why) {
    constexpr std::array codes{"NoMath","InvalidInput","AmbiguousTable","UnclosedDelimiter","ParseFailed",
        "ForbiddenCommand","InvalidStructure","LimitExceeded","Cancelled","EngineError",
        "AlreadyStructured","SourceMismatch","UnsupportedRich","WpsUnsupported"};
    constexpr std::array conflicts{"","Sign","Exponent","Subscript","Value"};
    cout<<R"({"code":")"<<codes.at(static_cast<unsigned>(why.code))<<'"';
    if (why.input_byte) cout<<R"(,"inputByte":)"<<*why.input_byte;
    if (why.formula_number) cout<<R"(,"formulaNumber":)"<<*why.formula_number;
    if (why.conflict!=Conflict::None) cout<<R"(,"conflict":")"<<conflicts.at(static_cast<unsigned>(why.conflict))<<'"';
    cout<<'}';
}

void write(const RenderOutput& out) {
    const auto& r=out.report;
    cout<<R"({"html":)";
    quote(out.html);
    cout<<R"(,"inlineCount":)"<<out.inline_count<<R"(,"displayCount":)"<<out.display_count
        <<R"(,"literal":)"<<r.literal<<R"(,"preserved":)"<<r.preserved
        <<R"(,"total":)"<<out.inline_count+out.display_count+r.literal
        <<R"(,"route":)"<<static_cast<unsigned>(r.path)<<R"(,"hasObjects":)"<<r.has_objects
        <<R"(,"unverified":)"<<(r.proof==SourceProof::UnicodeOnly);
    if (r.first_issue) { cout<<R"(,"firstIssue":)"; write(*r.first_issue); }
    if (!out.wps_html.empty()) { cout<<R"(,"wpsHtml":)"; quote(out.wps_html); }
    if (!out.sources.empty()) {
        cout<<R"(,"sources":[)";
        for (const auto& src:out.sources) {
            if (&src!=out.sources.data()) cout<<',';
            cout<<R"({"number":)"<<src.number<<R"(,"source":)";
            quote(src.literal);
            cout<<'}';
        }
        cout<<']';
    }
    if (!out.occurrences.empty()) {
        cout<<R"(,"occurrences":[)";
        for (const auto& item:out.occurrences) {
            if (&item!=out.occurrences.data()) cout<<',';
            cout<<R"({"begin":)"<<item.range.begin<<R"(,"end":)"<<item.range.end
                <<R"(,"display":)"<<item.display<<R"(,"literal":)"<<item.literal<<R"(,"tex":)";
            quote(item.tex);
            cout<<'}';
        }
        cout<<']';
    }
    cout<<'}';
}

struct Observations {
    std::size_t progress{},renders{};
    std::vector<std::string> pages;
};

RenderResult convert(const Header& h,std::wstring_view input,std::string_view page,Observations& seen) try {
    const auto text=to_utf8(input);
    if (!text || !valid_utf8(page) || text->contains('\0') || page.contains('\0') ||
        (!page.empty() && text->empty())) return std::unexpected(ConvertReason{ConvertCode::InvalidInput});
    if (text->size()>h.input_limit) return std::unexpected(ConvertReason{ConvertCode::LimitExceeded});
    Limits limits;
    limits.max_input_bytes=h.input_limit;
    limits.max_output_bytes=h.output_limit;
    limits.max_formulas=h.formula_count;
    limits.max_formula_bytes=h.formula_bytes;
    limits.enable_single_dollar=(h.flags&1)!=0;
    limits.wps=(h.flags&2)!=0;
    const DecodedHtml html{page,page,page.substr(h.begin,h.end-h.begin)};
    const std::function<void()> report=[&] { ++seen.progress; };
    RenderControl control{{},RenderClock::now()+limits.conversion_timeout,&report,(h.flags&4)?&html:nullptr};
    engine::Engine js(limits,control);
    js.load_scripts(control);
    js.load_source(700);
    const auto observe=js.function("observe");
    JSValue args[]{JS_NewUint32(js.ctx(),h.fault)};
    const engine::Value calls(js.ctx(),JS_Call(js.ctx(),observe.get(),JS_UNDEFINED,1,args));
    auto result=engine::render_loaded(js,*text,limits,control);
    if (calls.property("changed").number().value()!=(h.fault?1u:0u)) throw std::runtime_error("unused fault");
    seen.renders=calls.property("render").number().value();
    const auto source=calls.property("source");
    const auto size=source.property("length").number().value();
    if (size>8) throw std::runtime_error("source parse count");
    for (u32 i=0;i<size;++i) {
        const engine::Value name(js.ctx(),JS_GetPropertyUint32(js.ctx(),source.get(),i));
        seen.pages.push_back(name.string(32));
    }
    return result;
} catch (const ConvertReason& why) {
    return std::unexpected(why);
} catch (const engine::JsFailure& error) {
    return std::unexpected(ConvertReason{error.code});
}

bool one(const Header& h) {
    std::wstring input(h.text_bytes/2,L'\0');
    std::string page(h.html_bytes,'\0');
    if (!std::cin.read(reinterpret_cast<char*>(input.data()),h.text_bytes) ||
        !std::cin.read(page.data(),h.html_bytes)) return false;
    Observations seen;
    const auto result=convert(h,input,page,seen);
    cout<<R"({"id":)"<<h.id<<R"(,"calls":{"onMath":)"<<seen.progress
        <<R"(,"render":)"<<seen.renders<<R"(,"source":[)";
    for (const auto& name:seen.pages) {
        if (&name!=seen.pages.data()) cout<<',';
        quote(name);
    }
    cout<<R"(]},"result":)";
    if (result) write(*result);
    else write(result.error());
    cout<<"}\n"<<std::flush;
    return cout.good();
}
} // namespace

int main() try {
    if (_setmode(_fileno(stdin),_O_BINARY)<0 || _setmode(_fileno(stdout),_O_BINARY)<0) return 2;
    Header h{};
    u32 next=1;
    while (std::cin.read(reinterpret_cast<char*>(&h),sizeof h))
        if (!h.valid() || h.id!=next++ || !one(h)) return 2;
    return std::cin.eof() && !std::cin.gcount() ? 0 : 2;
} catch (...) { return 3; }
