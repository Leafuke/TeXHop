#include "app/report_package.hpp"
#include "core/unicode.hpp"
#include <array>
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

std::uint32_t crc32(std::string_view bytes) noexcept {
    static constexpr auto table=[] {
        std::array<std::uint32_t,256> lookup{};
        for (std::uint32_t i=0;i<256;++i) {
            auto v=i;
            for (int bit=0;bit<8;++bit) v=(v>>1)^((v&1u)?0xedb88320u:0u);
            lookup[i]=v;
        }
        return lookup;
    }();
    auto c=0xffffffffu;
    for (unsigned char byte:bytes) c=table[(c^byte)&255u]^(c>>8);
    return ~c;
}
}

Package::Package(std::span<const Event> chosen,bool extended,std::stop_token stop)
    : count_(chosen.size()),extended_(extended) {
    if (!count_ || count_>History::capacity) throw std::invalid_argument("Invalid selection");
    parts_.push_back({"README.txt",note});
    parts_.push_back({"environment.json",std::format(
        R"({{"texhop":"{}","os":"Windows","build":{},"architecture":"x64"}})",
        TEXHOP_VERSION,build_number())});
    parts_.push_back({"summary.json",{}});
    parts_.push_back({"events.json",{}});
    std::string events="[\r\n";
    std::size_t number=0;
    for (const auto& e:chosen) {
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        if (number++) events+=",\r\n";
        events+=details(e);
        if (extended && e.profile) add_example(*e.profile,number,stop);
    }
    if (stop.stop_requested()) throw std::runtime_error("Cancelled");
    parts_[3].data=events+"\r\n]";
    configure(Target::Unspecified,Symptom::Unspecified);
}

void Package::add_example(const inspection::Profile& profile,std::size_t number,std::stop_token stop) {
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
    constexpr std::array targets{"unspecified","onenote","word","other"};
    constexpr std::array symptoms{"unspecified","skipped","literal","wrong-math","formatting","editing","slow","other"};
    parts_[2].data=std::format(
        R"({{"schema":1,"target":"{}","symptom":"{}","events":{},"extended":{},"synthetic_cases":{}}})",
        targets.at(std::size_t(target)),symptoms.at(std::size_t(symptom)),count_,extended_,cases_);
}

std::wstring Package::preview() const {
    std::wstring text;
    for (const auto& [name,data]:parts_) {
        text+=L"—— "+to_utf16(name).value()+L" ——\r\n";
        text+=to_utf16(data).value()+L"\r\n\r\n";
    }
    return text;
}

// Only stored ZIP32 entries. Sizes and CRCs are known up front. No directory
// traversal, filesystem enumeration, subprocess, timestamps or extra fields.
std::string Package::archive(std::stop_token stop) const {
    std::string out,central;
    const auto word=[](std::string& s,std::size_t x) {
        if (x>0xffffu) throw std::length_error("ZIP16");
        s.push_back(static_cast<char>(x&255));
        s.push_back(static_cast<char>(x>>8));
    };
    const auto dword=[&](std::string& s,std::size_t x) {
        word(s,x&65535u);
        word(s,x>>16);
    };
    for (const auto& [name,data]:parts_) {
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        std::string common;
        word(common,20);
        word(common,0x0800); // UTF-8
        word(common,0);
        word(common,0);
        word(common,0x21); // 1980-01-01
        dword(common,crc32(data));
        dword(common,data.size());
        dword(common,data.size());
        word(common,name.size());
        word(common,0);
        dword(central,0x02014b50);
        word(central,20);
        central+=common;
        central.append(10,'\0');
        dword(central,out.size());
        central+=name;
        dword(out,0x04034b50);
        out+=common;
        out+=name;
        out+=data;
    }
    const auto offset=out.size();
    out+=central;
    dword(out,0x06054b50);
    dword(out,0);
    word(out,parts_.size());
    word(out,parts_.size());
    dword(out,central.size());
    dword(out,offset);
    word(out,0);
    return out;
}

bool Package::save(const std::filesystem::path& path,std::stop_token stop) const noexcept try {
    if (path.empty() || _wcsicmp(path.extension().c_str(),L".zip")!=0 ||
        path.filename().native().contains(L':')) return false;
    const auto bytes=archive(stop);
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
} // namespace texhop::diagnostics
