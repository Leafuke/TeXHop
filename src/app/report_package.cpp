#include "app/report_package.hpp"
#include "core/unicode.hpp"
#include <array>
#include <algorithm>
#include <format>
#include <stdexcept>
#include <wil/resource.h>

namespace texhop::diagnostics {
namespace {
constexpr auto note=
    "TeXHop · 诊断报告 / Diagnostic report\r\n"
    "仅包含所选任务的状态、计数、环境和计时。目标和现象由用户选择。\r\n"
    "如含 cases，文件中的文字和公式均为合成样例。重放不验证实际粘贴效果。\r\n"
    "Selected task data only. Target and symptom are user selections.\r\n"
    "Any cases are synthetic. Replay checks conversion, not clipboard I/O or Office import.\r\n"
    "合成样例只匹配列出的转换字段。缺少原文件时无法验证原始输出。\r\n"
    "Synthetic checks cover listed fields only. Missing originals cannot be compared.\r\n"
    "Developer replay: texhop_selection_test.exe --replay <case directory>\r\n";

std::string build_number() {
    // Only the numeric Windows build. Do not collect machine identifiers,
    // registry strings, paths, profile names or the current process list.
    wchar_t text[32]{};
    DWORD size=sizeof(text);
    if (RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
        L"CurrentBuildNumber",RRF_RT_REG_SZ,nullptr,text,&size)==ERROR_SUCCESS) {
        const std::wstring_view value{text};
        if (!value.empty() && value.size()<=9 && value.front()!=L'0' &&
            value.find_first_not_of(L"0123456789")==value.npos) return to_utf8(value).value();
    }
    return "null";
}

std::string environment() {
    return std::format(R"({{"texhop":"{}","os":"Windows","build":{},"architecture":"x64"}})",
                       TEXHOP_VERSION,build_number());
}

std::string summary_json(Target target,Symptom symptom,std::size_t count,bool extended,std::size_t cases,
                         const std::optional<Activity>& activity,bool raw) {
    constexpr std::array targets{"unspecified","onenote","word","wps","powerpoint","wpp","other"};
    constexpr std::array symptoms{"unspecified","skipped","literal","wrong-math","formatting","editing","slow","other"};
    auto text=std::format(
        R"({{"schema":2,"kind":"{}","target":"{}","symptom":"{}","events":{},"extended":{},"synthetic_cases":{})",
        raw?"original":"sanitized",targets.at(std::size_t(target)),symptoms.at(std::size_t(symptom)),count,extended,cases);
    if (activity) {
        const auto& a=*activity;
        text+=std::format(
            R"(,"session":{{"listening":{},"paused":{},"reader_online":{},"mode":"{}",)"
            R"("notifications":{},"ignored":{},"submitted":{},)"
            R"("replaced_in_queue":{},"completed":{},"evicted":{},"inbox_lost":{},"listener_failed":{},)"
            R"("ignored_self":{},"ignored_duplicate":{},"ignored_inactive":{},"ignored_unavailable":{},"ignored_skip":{}}})",
            a.listening,a.paused,a.reader_online,a.mode==Mode::Auto?"auto":a.mode==Mode::Once?"once":"manual",
            a.notifications,a.ignored,a.submitted,a.replaced,a.completed,a.evicted,a.lost,a.listener_failed,
            a.self,a.duplicate,a.inactive,a.unavailable,a.skipped);
    }
    return text+"}";
}
}

Package::Package(std::span<const Event> chosen,bool extended,std::stop_token stop,std::optional<Activity> activity)
    : count_(chosen.size()),extended_(extended),activity_(activity) {
    if ((!count_ && !activity_) || count_>History::capacity) throw std::invalid_argument("Invalid selection");
    parts_.push_back({"README.txt",note});
    parts_.push_back({"environment.json",environment()});
    parts_.push_back({"summary.json",{}});
    parts_.push_back({"events.json",{}});
    std::string events="[\r\n";
    std::size_t number=0;
    for (const auto& e:chosen) {
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        if (number++) events+=",\r\n";
        events+=details(e);
        if (extended && e.profile) add_example(e,number,stop);
    }
    if (stop.stop_requested()) throw std::runtime_error("Cancelled");
    parts_[3].data=events+"\r\n]";
    configure(Target::Unspecified,Symptom::Unspecified);
}

void Package::add_example(const Event& event,std::size_t number,std::stop_token stop) {
    const auto& profile=*event.profile;
    // Never advertise the generic replay as proof of a native fallback.
    if (event.wps_requested!=profile.writer || event.wpp_requested!=profile.slides ||
        event.wps_count!=profile.native_count || event.wps_literal!=profile.native_literal ||
        event.first_wps_issue!=profile.first_native || event.plain_fallback) return;
    const auto sample=inspection::synthesize(profile,stop);
    if (!sample) return;
    const auto prefix=std::format("cases/case-{:03}/",number);
    parts_.push_back({prefix+"input.txt",to_utf8(sample->original).value()});
    if (sample->has_html()) {
        const auto& bytes=sample->html_backup;
        // CF_HTML offsets exclude the allocator's trailing terminator.
        const auto length=bytes.size()-static_cast<std::size_t>(bytes.back()==std::byte{});
        parts_.push_back({prefix+"input.cfhtml",std::string(reinterpret_cast<const char*>(bytes.data()),length)});
    }
    parts_.push_back({prefix+"expected.json",inspection::expectation(profile)});
    ++cases_;
}

void Package::configure(Target target,Symptom symptom) {
    parts_[2].data=summary_json(target,symptom,count_,extended_,cases_,activity_,false);
}
std::wstring Package::summary() const {
    return to_utf16(parts_[2].data).value();
}

std::wstring Package::preview(bool omit_summary) const {
    std::wstring text;
    for (const auto& [name,data]:parts_) {
        if (omit_summary && name=="summary.json") continue;
        text+=L"—— "+to_utf16(name).value()+L" ——\r\n";
        text+=to_utf16(data).value()+L"\r\n\r\n";
    }
    return text;
}

static bool save_parts(std::span<const ZipView> parts,const std::filesystem::path& path,std::stop_token stop) noexcept try {
    if (path.empty() || _wcsicmp(path.extension().c_str(),L".zip")!=0 ||
        path.filename().native().contains(L':')) return false;
    const auto bytes=zip_views(parts,stop);
    if (bytes.size()>MAXDWORD) return false;
    const auto temp=path.parent_path()/std::format(L"TeXHop-{}-{}.tmp",GetCurrentProcessId(),GetTickCount64());
    wil::unique_hfile file(CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
    if (!file) return false;
    auto cleanup=wil::scope_exit([&] {file.reset(); DeleteFileW(temp.c_str());});
    DWORD written{};
    if (!WriteFile(file.get(),bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr) ||
        written!=bytes.size() || !FlushFileBuffers(file.get())) return false;
    file.reset();
    // Move is the commit point. Cancellation before it leaves the target intact.
    if (stop.stop_requested()) return false;
    if (!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return false;
    cleanup.release();
    return true;
} catch (...) {return false;}
bool Package::save(const std::filesystem::path& path,std::stop_token stop) const noexcept try {
    std::vector<ZipView> parts;
    for (const auto& p:parts_) parts.push_back({p.name,p.data});
    return save_parts(parts,path,stop);
} catch (...) {return false;}

namespace {
constexpr auto raw_note=
    "随式贴 · 原始诊断包（未加密）。可能含正文、网址和选区外内容，请勿公开提交。\r\n"
    "仅重放所附输入和转换。无法验证原剪贴板写入或目标应用导入。\r\n"
    "Private, unencrypted report. May contain text, URLs and content outside the selection.\r\n"
    "Do not post publicly. Clipboard writes and Office import cannot be replayed.\r\n"
    "Extract locally. Run texhop_selection_test.exe --replay cases/case-001\r\n";
constexpr auto folder="cases/case-001/";
}

RawPackage::RawPackage(std::shared_ptr<const Original> original,Choices chosen,Target target,Symptom symptom)
    :original_(std::move(original)),chosen_(chosen) {
    if (!original_) throw std::invalid_argument("Missing capture");
    const auto& e=original_->event;
    const std::string prefix=folder;
    auto manifest=std::format(R"({{"schema":2,"kind":"original","texhop":"{}","files":{{)",TEXHOP_VERSION);
    for (std::size_t i=0;i<part_count;++i) {
        const auto& f=original_->files[i];
        if (!f && chosen_[i]) throw std::invalid_argument("Unavailable attachment");
        if (i) manifest+=',';
        manifest+=std::format(R"("{}":"{}")",part_names[i],!f?"absent":chosen_[i]?"included":"omitted");
    }
    manifest+="}}";
    const auto options=std::format(
        R"({{"wps":{},"wpp":{},"plain_fallback":{},"plain_eligible":{},"unicode_only":{},"manual_confirmed":{},)"
        R"("dedicated_math":{},"input_skip":"{}","mode":"{}"}})",
        e.wps_requested,e.wpp_requested,e.plain_fallback,e.plain_eligible,e.unicode_only,e.manual_confirmed,
        original_->dedicated_math,
        reason(original_->input_skip),e.mode==Mode::Auto?"auto":e.mode==Mode::Once?"once":"manual");
    meta_={{"README.txt",raw_note},{"environment.json",environment()},
           {"summary.json",summary_json(target,symptom,1,false,0,{},true)},
           {"events.json","["+details(e)+"]"},{prefix+"manifest.json",std::move(manifest)},
           {prefix+"options.json",options},{prefix+"expected.json",e.profile?inspection::expectation(*e.profile):"null"}};
}
std::wstring RawPackage::preview() const {
    std::wstring text;
    for (const auto& [name,data]:meta_)
        text+=L"—— "+to_utf16(name).value()+L" ——\r\n"+to_utf16(data).value()+L"\r\n\r\n";
    return text;
}
bool RawPackage::save(const std::filesystem::path& path,std::stop_token stop) const noexcept try {
    std::vector<ZipView> items;
    for (const auto& p:meta_) items.push_back({p.name,p.data});
    std::array<std::string,part_count> names;
    for (std::size_t i=0;i<part_count;++i) if (chosen_[i]) {
        names[i]=std::string(folder)+part_names[i];
        items.push_back({names[i],original_->files[i].value()});
    }
    return save_parts(items,path,stop);
} catch (...) {return false;}

namespace {
// This parses only the fixed store-only ZIPs just generated by our two writers.
// No disk paths are used. All members, including relationship targets, are shown.
std::vector<ZipView> xml_members(std::string_view data) {
    std::vector<ZipView> parts;
    auto word=[&](std::size_t offset) {
        return std::size_t(static_cast<unsigned char>(data[offset]))+
               (std::size_t(static_cast<unsigned char>(data[offset+1]))<<8);
    };
    while (data.starts_with("PK\x03\x04")) {
        if (data.size()<30 || word(8)!=0) throw std::runtime_error("Invalid local header");
        const auto size=word(18)+(word(20)<<16);
        const auto start=30+word(26)+word(28);
        if (start>data.size() || size>data.size()-start) throw std::runtime_error("Incomplete member");
        parts.push_back({data.substr(30,word(26)),data.substr(start,size)});
        data.remove_prefix(start+size);
    }
    if (parts.empty() || !data.starts_with("PK\x01\x02")) throw std::runtime_error("Incomplete output");
    return parts;
}

constexpr std::size_t block=8192;
std::size_t boundary(std::string_view text,std::size_t offset) {
    if (offset>=text.size()) return text.size();
    for (unsigned i=0;i<3 && offset && (static_cast<unsigned char>(text[offset])&0xc0)==0x80;++i) --offset;
    return offset;
}
std::wstring visible(std::string_view bytes) {
    if (const auto text=to_utf16(bytes)) {
        std::wstring value;
        for (wchar_t c:*text) {
            if ((c<32 && c!='\r' && c!='\n' && c!='\t') || (c>=0x202a && c<=0x202e) || (c>=0x2066 && c<=0x2069))
                value+=std::format(L"\\u{:04x}",static_cast<unsigned>(c));
            else {
                if (c=='\n' && !value.ends_with(L'\r')) value+=L'\r';
                value+=c;
            }
        }
        return value;
    }
    std::wstring hex;
    for (unsigned char byte:bytes) hex+=std::format(L"{:02X} ",byte);
    return hex;
}
}
PreviewPage preview_part(const Original& original,Part part,std::size_t page) {
    const auto i=static_cast<std::size_t>(part);
    const auto& file=original.files.at(i).value();
    const auto members=part==Part::Writer || part==Part::Slides ? xml_members(file) :
                       std::vector<ZipView>{{part_names[i],file}};
    PreviewPage result;
    for (const auto& [name,data]:members) {
        const auto count=std::max<std::size_t>(1,(data.size()+block-1)/block);
        if (result.pages<=page && page<result.pages+count) {
            const auto start=(page-result.pages)*block;
            const auto a=boundary(data,start),b=boundary(data,start+block);
            result.text=std::format(L"{}  [{}..{})\r\n",to_utf16(name).value(),a,b);
            if (part==Part::Web && original.selection) {
                const auto [first,last]=*original.selection;
                result.text+=std::format(L"Selection UTF-8 [{}..{})\r\n",first,last);
                const auto x=std::clamp(first,a,b),y=std::clamp(last,a,b);
                result.text+=visible(data.substr(a,x-a));
                if (first>=a && first<b) result.text+=L"\r\n── StartSelection ──\r\n";
                result.text+=visible(data.substr(x,y-x));
                if (last>a && last<=b) result.text+=L"\r\n── EndSelection ──\r\n";
                result.text+=visible(data.substr(y,b-y));
            } else result.text+=visible(data.substr(a,b-a));
        }
        result.pages+=count;
    }
    return result;
}
} // namespace texhop::diagnostics
