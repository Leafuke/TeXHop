#pragma once

#include "core/cf_html.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace texhop {

enum class Mode { Manual, Once, Auto, Restore };

// Set only while executing read(), never retained by the scheduler.
enum class ReadDetail { None, SourceUnknown, Excluded, NotListed, PolicyInvalid,
                        Start, Signal, Exit, Wait, Protocol, Internal };
struct CaptureTicket;
constexpr std::size_t max_format_units=16384;
struct FormatNames {
    std::wstring names; // bounded sequence of NUL-terminated names, in enumeration order
    bool incomplete{};
    void append(std::wstring_view name) noexcept {
        if (incomplete) return;
        if (name.empty() || names.size()+name.size()+1>max_format_units) { incomplete=true; return; }
        try { names.reserve(names.size()+name.size()+1); names.append(name); names.push_back(0); }
        catch (...) { incomplete=true; }
    }
};

// Immutable rules travel with the job. A settings change cancels old jobs.
inline constexpr std::size_t max_source_apps=256;
inline constexpr std::size_t max_app_units=255;
bool valid_app(std::wstring_view name) noexcept;
struct SourcePolicy {
    enum class Scope { Global, Exclude, Include };
    Scope scope{};
    std::vector<std::wstring> names;
    [[nodiscard]] bool allows(std::wstring_view name) const noexcept;
    bool operator==(const SourcePolicy&) const = default;
};
struct Request {
    std::uint64_t job_id{};
    Mode mode{Mode::Manual};
    std::uint32_t request_seq{};
    std::optional<std::chrono::steady_clock::time_point> deadline;
    std::stop_token stop;
    std::shared_ptr<const SourcePolicy> sources{};
    std::chrono::steady_clock::time_point submitted{};
    bool wps{}, wpp{};
    std::weak_ptr<CaptureTicket> ticket{};
    bool collect{};
    ReadDetail* read_detail{};
    bool native_math() const noexcept {return wps || wpp;}
};

enum class ClipboardError {
    None, Busy, Stale, Cancelled, Expired, OwnWrite, Protected, Unsupported,
    AlreadyStructured, SourceDenied, NoMath, InvalidText, InvalidHtml, TooLarge, ReadFailed,
    PrepareFailed, EmptyFailed, HtmlFailed, TextFailed, CloseFailed,
    MissingText, Embedded, NeedsConfirmation, ConfirmationExpired, Declined,
    ReadTimeout, ReaderFailed, ServicePaused, TaskTimeout, ConversionTimeout, Superseded, WpsFailed
};

enum class FormatRisk { None, Formatting, Chat, Additional, Object };
struct Snapshot {
    std::uint64_t job_id{};
    std::uint32_t request_seq{};
    std::uint32_t snapshot_seq{};
    std::wstring original;
    std::wstring source_exe; // Optional basename, never an executable path.
    CfHtmlBytes html_backup;
    bool history_requested{};
    bool cloud_requested{};

    std::uintptr_t owner{};
    std::uint32_t format_mask{};
    FormatRisk risk{};
    ClipboardError skipped{}; // An authorized input may be readable but ineligible for conversion.
    FormatNames format_names;
    bool text_present{true}, dedicated{}, capture_allowed{};
    bool manual_only{}; // A prepared candidate needs explicit consent independently of format_mask.
    [[nodiscard]] bool limited_backup() const noexcept;
    [[nodiscard]] bool needs_confirmation() const noexcept {return manual_only || risk!=FormatRisk::None;}
    [[nodiscard]] bool has_html() const noexcept { return !html_backup.empty(); }
};

// Shared by the reader and offline replay, after the source and format checks.
ClipboardError input_status(const Snapshot& snapshot,bool native_math) noexcept;

enum class CommitState { Unchanged, Published, Restored, TextOnly, Unconfirmed };
struct CommitResult {
    std::uint64_t job_id{};
    ClipboardError error{ClipboardError::None};
    CommitState state{CommitState::Unchanged};
    std::uint32_t written_seq{};
    bool has_html{};
    bool has_text{};
    bool has_marker{};
    bool has_history{};
    bool has_cloud{};
    bool close_failed{};
    bool has_new_html{};
    std::chrono::steady_clock::duration preparation{};
    bool has_wps{}, has_wpp{}, prepared{};
    bool native_published() const noexcept {return has_wps || has_wpp;}
};

class ClipboardPort;
using SessionId = std::array<std::byte, 16>;

// Bound to a single worker. Retry only failed opens. No open session or
// transferred block may cross a retry boundary.
class Clipboard {
public:
    explicit Clipboard(std::unique_ptr<ClipboardPort> port,
                       std::optional<SessionId> session = std::nullopt) noexcept;
    virtual ~Clipboard();
    Clipboard(const Clipboard&) = delete;
    Clipboard& operator=(const Clipboard&) = delete;

    [[nodiscard]] bool self_write(const Request& request) const noexcept;
    [[nodiscard]] std::expected<Snapshot, ClipboardError> read(const Request& request) noexcept;

    // Called once, with the clipboard open and version checked. The controller
    // synchronously verifies the active job, stop and deadline and transitions to
    // committing. No cancellation is observed beyond this boundary.
    [[nodiscard]] CommitResult commit(const Request& request, const Snapshot& snapshot,
                                      std::string_view html,
                                      const std::function<bool()>& enter_commit,
                                      const std::function<bool()>& retry_busy = {}, bool confirmed=false,
                                      std::string_view wps={}, std::string_view wpp={}) noexcept;

    [[nodiscard]] CommitResult restore(const Request& request, const Snapshot& original,
        const std::function<bool()>& enter_commit) noexcept;

protected:
    [[nodiscard]] CommitResult publish_fixture(std::wstring_view original,
                                               std::string_view html) noexcept;

private:
    std::unique_ptr<ClipboardPort> port_;
    std::optional<SessionId> session_;
    std::uint32_t last_write_{};
    std::uint64_t last_job_{};
    bool restored_{};
};

} // namespace texhop
