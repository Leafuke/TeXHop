#include "win32/clipboard.hpp"
#include "core/format_policy.hpp"

#include <bcrypt.h>
#include <ole2.h>
#include <wil/resource.h>

#include <cstring>
#include <utility>

namespace texhop {
bool classify_standard(ClipboardFormats& f,UINT id) noexcept {
    switch (id) {
    case CF_UNICODETEXT: f.text=true; break;
    case CF_TEXT: case CF_OEMTEXT: case CF_LOCALE: f.legacy_text=true; break;
    case CF_HDROP: f.files=true; break;
    case CF_DIB: case CF_DIBV5: case CF_BITMAP: case CF_PALETTE:
    case CF_METAFILEPICT: case CF_ENHMETAFILE: f.embedded=true; break;
    default: return false;
    }
    return true;
}
namespace {
using Format = ClipboardFormat;

std::optional<SessionId> random_session() noexcept {
    SessionId session{};
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(session.data()),
                        static_cast<ULONG>(session.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        return std::nullopt;
    return session;
}

class GlobalBlock final : public ClipboardBlock {
public:
    GlobalBlock(UINT id, wil::unique_hglobal block) noexcept : id_(id), block_(std::move(block)) {}

    bool publish() noexcept override {
        if (!block_ || !SetClipboardData(id_, block_.get())) return false;
        (void)block_.release();
        return true;
    }

private:
    UINT id_;
    wil::unique_hglobal block_;
};

class WindowsPort final : public ClipboardPort {
public:
    explicit WindowsPort(HWND window) noexcept : window_(window) {}

    ClipboardError open() noexcept override {
        if (!window_ || GetWindowThreadProcessId(window_, nullptr) != GetCurrentThreadId())
            return ClipboardError::ReadFailed;
        session_ = wil::open_clipboard(window_);
        return session_ ? ClipboardError::None : ClipboardError::Busy;
    }

    bool close() noexcept override {
        // Close explicitly to report failure. WIL covers unwinding before here.
        if (!session_) return false;
        session_.release();
        return CloseClipboard() != FALSE;
    }

    std::uint32_t sequence() noexcept override { return GetClipboardSequenceNumber(); }
    std::uint32_t published_sequence(std::uint32_t before_close) noexcept override {
        const auto seq = GetClipboardSequenceNumber();
        return seq && own_window() ? seq : before_close;
    }
    bool own_window() noexcept override { return GetClipboardOwner() == window_; }
    std::uintptr_t owner_id() noexcept override {
        return reinterpret_cast<std::uintptr_t>(GetClipboardOwner());
    }
    bool personal() noexcept override {
        // OLE must open the clipboard itself. The caller rechecks version,
        // owner and complete format policy after we reacquire it.
        if (!close()) return false;
        bool ok=false;
        if (SUCCEEDED(OleInitialize(nullptr))) {
            IDataObject* data{};
            PWSTR enterprise{},source{},target{},description{};
            auto hr=OleGetClipboardWithEnterpriseInfo(&data,&enterprise,&source,&target,&description);
            ok=hr==S_OK && data && enterprise && !*enterprise;
            if (data) data->Release();
            for (auto value:{enterprise,source,target,description}) CoTaskMemFree(value);
            OleUninitialize();
        }
        return open()==ClipboardError::None && ok;
    }
    std::wstring source_name() override {
        const auto owner = GetClipboardOwner();
        DWORD pid{};
        if (!owner || !GetWindowThreadProcessId(owner, &pid) || !pid) return {};
        wil::unique_handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
        if (!process) return {};
        std::wstring path(32768, L'\0');
        DWORD len = static_cast<DWORD>(path.size()), verified{};
        if (!QueryFullProcessImageNameW(process.get(), 0, path.data(), &len) ||
            !GetWindowThreadProcessId(owner, &verified) || verified != pid ||
            GetClipboardOwner() != owner) return {};
        path.resize(len);
        return path.substr(path.find_last_of(L"\\/") + 1);
    }
    bool empty() noexcept override { return EmptyClipboard() != FALSE; }

    std::expected<ClipboardFormats, ClipboardError> formats() noexcept override {
        ClipboardFormats result;
        UINT id{};
        for (;;) {
            SetLastError(ERROR_SUCCESS);
            id = EnumClipboardFormats(id);
            if (!id) {
                if (GetLastError() != ERROR_SUCCESS) return std::unexpected(ClipboardError::ReadFailed);
                return result;
            }
            if (id == exclude_) result.excluded = true;
            else if (id == history_) result.history = true;
            else if (id == cloud_) result.cloud = true;
            else if (id == math_ || id == presentation_) result.dedicated_math = true;
            else if (id == html_) result.html = true;
            else if (id == chromium_token_) result.chromium_token = true;
            else if (id == chromium_url_) result.chromium_url = true;
            else if (!classify_standard(result,id)) {
                wchar_t name[256]{};
                if (!GetClipboardFormatNameW(id,name,256)) result.unsupported=true;
                else classify_registered(result,name);
            }
        }
    }

    std::expected<std::vector<std::byte>, ClipboardError>
    copy(Format format, std::size_t max_bytes) override {
        const auto id = format_id(format);
        if (!id) return std::unexpected(ClipboardError::ReadFailed);
        const auto borrowed = static_cast<HGLOBAL>(GetClipboardData(id));
        if (!borrowed) return std::unexpected(ClipboardError::ReadFailed);
        const auto size = GlobalSize(borrowed);
        if (!size) return std::unexpected(ClipboardError::ReadFailed);
        if (size > max_bytes) return std::unexpected(ClipboardError::TooLarge);
        wil::unique_hglobal_locked lock(borrowed);
        if (!lock.get()) return std::unexpected(ClipboardError::ReadFailed);
        const auto* begin = static_cast<const std::byte*>(lock.get());
        auto payload = clipboard_payload(format, {begin, size});
        return std::vector<std::byte>(payload.begin(), payload.end());
    }

    std::unique_ptr<ClipboardBlock>
    prepare(Format format, std::span<const std::byte> bytes) noexcept override try {
        const auto id = format_id(format);
        if (!id || bytes.empty()) return {};
        wil::unique_hglobal block(GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes.size()));
        if (!block) return {};
        wil::unique_hglobal_locked lock(block.get());
        if (!lock.get()) return {};
        std::memcpy(lock.get(), bytes.data(), bytes.size());
        // For our own singly locked allocation, zero + NO_ERROR is success.
        SetLastError(ERROR_SUCCESS);
        (void)lock.release();
        if (GlobalUnlock(block.get()) || GetLastError() != ERROR_SUCCESS) return {};
        return std::make_unique<GlobalBlock>(id, std::move(block));
    } catch (...) {
        return {};
    }

private:
    UINT format_id(Format format) const noexcept {
        switch (format) {
        case Format::Text: return CF_UNICODETEXT;
        case Format::Html: return html_;
        case Format::History: return history_;
        case Format::Cloud: return cloud_;
        case Format::Marker: return marker_;
        case Format::QQ: return RegisterClipboardFormatW(L"QQ_Unicode_RichEdit_Format");
        case Format::WeChat: return RegisterClipboardFormatW(L"WeChat_RichEdit_Format");
        case Format::Rtf: return RegisterClipboardFormatW(L"Rich Text Format");
        }
        return 0;
    }

    HWND window_;
    wil::unique_close_clipboard_call session_{false};
    const UINT html_ = RegisterClipboardFormatW(L"HTML Format");
    const UINT marker_ = RegisterClipboardFormatW(L"TeXHop.Source.v1");
    const UINT exclude_ = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    const UINT history_ = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    const UINT cloud_ = RegisterClipboardFormatW(L"CanUploadToCloudClipboard");
    const UINT math_ = RegisterClipboardFormatW(L"MathML");
    const UINT presentation_ = RegisterClipboardFormatW(L"MathML Presentation");
    // Exact registered IDs, never a blanket rule for Chromium or private data.
    const UINT chromium_token_ = RegisterClipboardFormatW(L"Chromium internal source RFH token");
    const UINT chromium_url_ = RegisterClipboardFormatW(L"Chromium internal source URL");
};

} // namespace

WinClipboard::WinClipboard(HWND worker_window)
    : Clipboard(std::make_unique<WindowsPort>(worker_window), random_session()) {}

} // namespace texhop
