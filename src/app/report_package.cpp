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
    constexpr std::array targets{"unspecified","onenote","word","wps","powerpoint","wpp","other"};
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

bool Package::save(const std::filesystem::path& path,std::stop_token stop) const noexcept try {
    if (path.empty() || _wcsicmp(path.extension().c_str(),L".zip")!=0 ||
        path.filename().native().contains(L':')) return false;
    const auto bytes=stored_zip(parts_,stop);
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
