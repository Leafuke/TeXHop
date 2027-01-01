#pragma once
#include "core/clipboard.hpp"
#include <windows.h>
#include <commctrl.h>
#include <filesystem>
#include <expected>
#include <array>

namespace texhop {
enum class Theme { System, Light, Dark };
enum class Notice { Smart, Each, Issues };
struct Appearance {
    Theme theme{};
    Notice notice{};
    bool introduced{};
    bool operator==(const Appearance&) const = default;
};
Appearance load_appearance(const std::filesystem::path& config) noexcept;
bool save_appearance(const std::filesystem::path& config,Appearance value) noexcept;
bool should_introduce(const std::filesystem::path& config,bool quiet) noexcept;

// The first four slots are part of the fixed settings.v1 format.
inline constexpr int skip_shortcut = 4;
inline constexpr int shortcut_count = skip_shortcut + 1;
using Keys = std::array<WORD, shortcut_count>;
inline constexpr WORD chord(BYTE key, BYTE mods = HOTKEYF_ALT | HOTKEYF_CONTROL | HOTKEYF_SHIFT) {
    return MAKEWORD(key, mods);
}
inline constexpr Keys recommended{chord('M'), chord('R'), chord('P'), chord('A'), chord('S')};
using Scope = SourcePolicy::Scope;
struct Preferences {
    bool automatic{};
    Scope scope{};
    std::vector<std::wstring> excluded, included;
    Keys keys{};
    bool wps{}, wpp{};
    // False when the fifth chord was not loaded, including a legacy conflict.
    // Zero then describes the current session, not a request to clear it.
    bool skip_known{true};
    SourcePolicy policy() const;
    bool operator==(const Preferences&) const = default;
};

bool load_wps(const std::filesystem::path& config) noexcept;
bool save_wps(const std::filesystem::path& config,bool enabled) noexcept;
bool load_wpp(const std::filesystem::path& config) noexcept;
bool save_wpp(const std::filesystem::path& config,bool enabled) noexcept;
bool valid_keys(const Keys& keys) noexcept;
std::wstring shortcut_name(WORD key);
std::filesystem::path user_config();
std::optional<Preferences> load_config(const std::filesystem::path& path) noexcept;
enum class ProfileReview { None, Reloaded, Rebuild };
// On a failed startup read, show a recovered profile as a draft. The session
// stays manual until the user explicitly accepts the sources and mode.
ProfileReview review_profile(const std::filesystem::path& path, Preferences& draft);
bool save_main_config(const std::filesystem::path& path, const Preferences& prefs) noexcept;
enum class SaveError { Write, SkipRollback };
std::expected<void,SaveError> save_config(const std::filesystem::path& path, const Preferences& prefs) noexcept;

// Keep old registrations alive until the whole new set can be registered.
// A chord that changes action can keep the same Win32 ID.
class Hotkeys {
public:
    struct Binding { WORD key{}; int id{}; };
    using Acquire = std::function<bool(int, WORD)>;
    using Release = std::function<void(int)>;
    explicit Hotkeys(HWND window);
    Hotkeys(Acquire acquire, Release release);
    ~Hotkeys();
    Hotkeys(const Hotkeys&) = delete;
    Hotkeys& operator=(const Hotkeys&) = delete;
    bool register_available(const Keys& keys);
    Keys active_keys() const noexcept;
    bool apply(const Keys& keys);
    int action(int id, LPARAM message) const noexcept;
    static UINT modifiers(WORD key) noexcept;
private:
    std::array<Binding, shortcut_count> active_{};
    Acquire acquire_;
    Release release_;
};

enum class Login { Disabled, Enabled, Moved, Unavailable, Blocked, Enforced };
// Only the UI thread advances/cancels an operation. A completion delegate
// may signal on any thread, including inline before advance returns.
struct LoginOperation {
    using Wake=std::function<void()>;
    virtual ~LoginOperation()=default;
    virtual std::optional<Login> advance(const Wake& wake,std::chrono::steady_clock::time_point until) noexcept=0;
    virtual void cancel() noexcept=0;
};
using BeginLogin=std::function<std::shared_ptr<LoginOperation>(std::optional<bool>)>;
#ifdef TEXHOP_STORE
namespace store {
std::filesystem::path config() noexcept;
BeginLogin startup();
}
#endif
std::wstring login_command(std::wstring_view image);
Login classify_login(std::wstring_view command, std::wstring_view target);
Login login_state(HKEY user = HKEY_CURRENT_USER);
bool change_login(bool enable, HKEY user = HKEY_CURRENT_USER);
} // namespace texhop
