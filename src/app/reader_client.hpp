#pragma once
#include "core/reader_protocol.hpp"
#include "core/scheduler.hpp"
#include <windows.h>
#include <wil/resource.h>

namespace texhop::reader {
class Client {
public:
    ~Client();
    void warm() noexcept;
    void close() noexcept;
    bool running() const noexcept {return static_cast<bool>(process_);}
    std::expected<Snapshot,ClipboardError> read(const Request& request,Clock::time_point deadline);
    unsigned restarts() const noexcept {return launches_ ? launches_-1 : 0;}
    DWORD pid() const noexcept {return process_?GetProcessId(process_.get()):0;}
    bool recovering() const noexcept {return failures_!=0;}
private:
    bool start();
    void fault() noexcept;
    wil::unique_handle job_,process_,mapping_,request_,response_,cancel_;
    wil::unique_mapview_ptr<Channel> channel_;
    std::uint64_t generation_{},attempt_{};
    unsigned launches_{},failures_{};
    Clock::time_point retry_{};
};

inline constexpr std::wstring_view option=L"--texhop-reader";
using Read=std::expected<Snapshot,ClipboardError>(*)(const Request&);
int run(bool require_isolation=false,Read injected=nullptr) noexcept;
std::wstring desktop_name();
}
