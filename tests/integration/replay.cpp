// Offline only. Treat report contents as data. Never evaluate a script,
// follow filenames from a manifest or print original user data.
#include "app/capture.hpp"
#include <quickjs.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>

namespace {
using namespace texhop;
namespace fs=std::filesystem;
using Fields=std::map<std::string,std::string>;

std::string load(const fs::path& path,std::size_t max=16384) {
    const auto attributes=GetFileAttributesW(path.c_str());
    if (attributes==INVALID_FILE_ATTRIBUTES || (attributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))
        throw std::invalid_argument("missing or invalid file");
    const auto size=fs::file_size(path);
    if (size>max) throw std::length_error("oversized");
    std::string text(static_cast<std::size_t>(size),'\0');
    std::ifstream stream(path,std::ios::binary);
    stream.exceptions(std::ios::badbit|std::ios::failbit);
    stream.read(text.data(),static_cast<std::streamsize>(size));
    return text;
}

// Only the small manifest, settings and flat expectation objects need parsing.
// Canonicalize scalar values individually so formatting and key order do not matter.
class Json {
    std::unique_ptr<JSRuntime,decltype(&JS_FreeRuntime)> runtime_{JS_NewRuntime(),JS_FreeRuntime};
    std::unique_ptr<JSContext,decltype(&JS_FreeContext)> context_{nullptr,JS_FreeContext};
    void fields(JSValueConst object,Fields& result,bool nested=false) {
        JSContext* ctx=context_.get();
        JSPropertyEnum* keys{};
        std::uint32_t count{};
        if (!JS_IsObject(object) || JS_IsArray(object) ||
            JS_GetOwnPropertyNames(ctx,&keys,&count,object,JS_GPN_STRING_MASK|JS_GPN_ENUM_ONLY)<0)
            throw std::invalid_argument("object expected");
        auto release=wil::scope_exit([&]{JS_FreePropertyEnum(ctx,keys,count);});
        for (std::uint32_t i=0;i<count;++i) {
            std::size_t length{};
            const auto atom=keys[i].atom;
            const auto* key=JS_AtomToCStringLen(ctx,&length,atom);
            if (!key) throw std::invalid_argument("invalid name");
            auto drop=wil::scope_exit([&]{JS_FreeCString(ctx,key);});
            std::string name(key,length);
            const auto value=JS_GetProperty(ctx,object,atom);
            auto free_value=wil::scope_exit([&]{JS_FreeValue(ctx,value);});
            if (!nested && name=="files") { fields(value,result,true);continue; }
            if (JS_IsException(value) || JS_IsObject(value) || (!nested && name.contains('.')))
                throw std::invalid_argument("invalid field");
            const auto scalar=JS_JSONStringify(ctx,value,JS_UNDEFINED,JS_UNDEFINED);
            auto release_scalar=wil::scope_exit([&]{JS_FreeValue(ctx,scalar);});
            if (JS_IsException(scalar)) throw std::invalid_argument("invalid value");
            const auto* str=JS_ToCString(ctx,scalar);
            if (!str) throw std::invalid_argument("invalid scalar");
            auto free_text=wil::scope_exit([&]{JS_FreeCString(ctx,str);});
            result.emplace(nested?"files."+name:name,str);
        }
    }
public:
    Json() {
        if (!runtime_) throw std::bad_alloc();
        JS_SetMemoryLimit(runtime_.get(),8u<<20);
        JS_SetMaxStackSize(runtime_.get(),512u<<10);
        context_.reset(JS_NewContext(runtime_.get()));
        if (!context_) throw std::bad_alloc();
    }
    Fields parse(const std::string& text) {
        auto* ctx=context_.get();
        const auto object=JS_ParseJSON(ctx,text.c_str(),text.size(),"metadata");
        auto release=wil::scope_exit([&]{JS_FreeValue(ctx,object);});
        if (JS_IsNull(object)) return {{"$","null"}};
        Fields result;
        fields(object,result);
        return result;
    }
};

bool flag(const Fields& options,const char* key) {
    const auto& value=options.at(key);
    if (value!="true" && value!="false") throw std::invalid_argument("expected boolean");
    return value=="true";
}

bool compare(const Fields& actual,const Fields& wanted) {
    for (const auto& [name,value]:actual)
        if (!wanted.contains(name) || wanted.at(name)!=value)
            std::printf("DIFFERENT field: %s (actual %s)\n",name.c_str(),value.c_str());
    if (wanted.size()!=actual.size()) std::puts("Field count differs.");
    return wanted==actual;
}

void set_html(Snapshot& s,const std::string& bytes) {
    auto b=std::as_bytes(std::span(bytes.data(),bytes.size()));
    s.html_backup.assign(b.begin(),b.end());
}

int synthetic(const fs::path& dir,Json& json) {
    Snapshot s;
    s.original=to_utf16(load(dir/"input.txt",1u<<20)).value();
    if (fs::exists(dir/"input.cfhtml")) set_html(s,load(dir/"input.cfhtml",max_cf_html_bytes));
    const bool verify=fs::exists(dir/"expected.json");
    Fields wanted;
    Limits limits;
    if (verify) {
        wanted=json.parse(load(dir/"expected.json"));
        if (wanted.contains("writer") || wanted.contains("slides")) {
            limits.wps=flag(wanted,"writer");
            limits.wpp=flag(wanted,"slides");
        }
    }
    const auto review=inspection::inspect(s,{},limits);
    if (verify) {
        if (!review || !compare(json.parse(inspection::expectation(*review)),wanted)) {
            std::puts("Synthetic result differs from expected.json.");
            return 8;
        }
        std::puts("Synthetic result matches expected.json. Only the listed conversion fields were checked.");
    }
    if (!limits.native_math()) std::puts("WPS generation: NOT VERIFIED");
    std::puts(inspection::describe(review).c_str());
    return review?0:4;
}

enum class File { Missing, Omitted, Included };
int original(const fs::path& dir,Json& json) {
    using namespace diagnostics;
    const auto manifest=json.parse(load(dir/"manifest.json"));
    if (manifest.at("schema")!="2" || manifest.at("kind")!=R"("original")") {
        std::puts("NOT VERIFIED: unsupported case schema.");
        return 9;
    }
    const bool other=manifest.at("texhop")!=std::string("\"")+TEXHOP_VERSION+"\"";
    if (other) std::puts("Version differs. Byte differences alone do not establish a regression.");
    const auto options=json.parse(load(dir/"options.json"));
    const bool current=options.contains("plain_eligible");
    if (current!=options.contains("unicode_only") || current!=options.contains("manual_confirmed"))
        throw std::invalid_argument("Incomplete candidate fields");
    const auto wanted=json.parse(load(dir/"expected.json"));
    std::array<File,part_count> files{};
    for (std::size_t i=0;i<files.size();++i) {
        const auto& tag=manifest.at(std::string("files.")+part_names[i]);
        if (tag==R"("included")") files[i]=File::Included;
        else if (tag==R"("omitted")") files[i]=File::Omitted;
        else if (tag!=R"("absent")") throw std::invalid_argument("invalid attachment status");
        if ((files[i]==File::Included)!=fs::exists(dir/part_names[i])) {
            std::printf("INCOMPLETE: manifest and file disagree: %s\n",part_names[i]);
            return 1;
        }
    }
    if (files[0]!=File::Included || files[1]==File::Omitted) {
        std::puts("NOT VERIFIED: incomplete original input. Cannot replay the original route.");
        return 9;
    }
    Snapshot sample{};
    sample.original=to_utf16(load(dir/"input.txt",1u<<20)).value();
    if (files[1]==File::Included) set_html(sample,load(dir/"input.cfhtml",max_cf_html_bytes));
    Limits limits;
    limits.wps=flag(options,"wps");
    limits.wpp=flag(options,"wpp");
    limits.compare_sources=flag(options,"plain_fallback");
    const auto skip=flag(options,"dedicated_math") ? ClipboardError::AlreadyStructured :
                    input_status(sample,limits.native_math());
    std::printf("Input decision: %s\n",reason(skip));
    if (options.at("input_skip")!=std::string("\"")+reason(skip)+"\"") {
        std::puts("DIFFERENT input decision.");
        return 8;
    }
    if (skip!=ClipboardError::None) {
        if (wanted!=Fields{{"$","null"}} || std::any_of(files.begin()+3,files.end(),[](File f){return f!=File::Missing;}))
            return 8;
        std::puts("MATCH: original skip. Conversion output: NOT GENERATED.");
        return 0;
    }
    if (wanted==Fields{{"$","null"}}) {
        std::puts("NOT VERIFIED: no original conversion profile.");
        return 9;
    }
    const auto input=prepare_selection(sample);
    if (!input) return 8;
    const auto until=Clock::now()+limits.conversion_timeout;
    auto result=input->convert(limits);
    const bool unicode=result && result->report().proof==SourceProof::UnicodeOnly;
    bool eligible=false;
    if (limits.compare_sources && result) {
        limits.conversion_timeout=std::chrono::duration_cast<std::chrono::milliseconds>(until-Clock::now());
        if (limits.conversion_timeout.count()<=0) return 8;
        result=input->plain_candidate(*result,limits);
        eligible=result.has_value();
    }
    if (current) {
        const bool confirmed=flag(options,"manual_confirmed");
        if (flag(options,"plain_eligible")!=eligible || flag(options,"unicode_only")!=unicode ||
            (confirmed && (options.at("mode")!=R"("manual")" || (input->rich && !eligible)))) {
            std::puts("DIFFERENT candidate decision.");
            return 8;
        }
        std::printf("Plain candidate: %s. Source: %s. User action: NOT VERIFIED.\n",
                    eligible ? "eligible" : "none",unicode ? "Unicode only" : "no Unicode override");
    } else {
        std::puts("Legacy report: candidate eligibility and user confirmation NOT VERIFIED.");
    }
    auto profile=inspection::profile(*input,result,limits);
    bool same=compare(json.parse(inspection::expectation(profile)),wanted);
    std::printf("Conversion fields: %s\n",same?"MATCH":"DIFFERENT");
    std::printf("WPS editable=%zu additional_literal=%zu first=%zu\n",profile.native_count,
                profile.native_literal,profile.first_native);
    std::array<std::string_view,3> generated{};
    if (result) generated={result->html(),result->wps(),result->wpp()};
    for (std::size_t i=0;i<generated.size();++i) {
        const auto* name=part_names[i+3];
        const auto tag=files[i+3];
        const char* status;
        if (tag==File::Omitted) status="NOT VERIFIED (omitted)";
        else if (tag==File::Missing && generated[i].empty()) status="NOT GENERATED";
        else if (tag==File::Included && !generated[i].empty() && load(dir/name,8u<<20)==generated[i]) status="MATCH";
        else {same=false;status="DIFFERENT";}
        std::printf("%s: %s\n",name,status);
    }
    return same?0:8;
}
}

int replay_report(const std::filesystem::path& dir) try {
    Json json;
    std::puts("Clipboard I/O, timing, private formats and Office import: NOT VERIFIED");
    if (fs::exists(dir/"manifest.json")) return original(dir,json);
    if (fs::exists(dir/"options.json") || fs::exists(dir/"formats.json") ||
        fs::exists(dir/"output.html") || fs::exists(dir/"output.docx") || fs::exists(dir/"output.wpp.zip")) {
        std::puts("INCOMPLETE: missing original manifest.");
        return 1;
    }
    return synthetic(dir,json);
} catch (...) {
    std::puts("INCOMPLETE: invalid, oversized or missing report file.");
    return 1;
}
