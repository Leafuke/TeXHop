#pragma once
#include <windows.h>

namespace texhop::ui {
// The tray and all modal windows share one message thread. Keep registrations
// alive to avoid races with other programs while an accelerator is inhibited.
enum class Access { Normal, Settings, Blocked };
inline thread_local HWND shortcut_owner{};
inline thread_local Access access=Access::Normal;
inline thread_local HWND editing_key{};

inline bool allowed(int action) noexcept {
    return action>=0 && action<4 && !editing_key && access!=Access::Blocked &&
           (access!=Access::Settings || action!=3);
}
inline void discard_shortcuts() noexcept {
    if (!shortcut_owner) return;
    MSG msg{};
    while (PeekMessageW(&msg,shortcut_owner,WM_HOTKEY,WM_HOTKEY,PM_REMOVE)) {
        // WM_QUIT ignores the filter. Leave it for the main message loop.
        if (msg.message==WM_QUIT) { PostQuitMessage(static_cast<int>(msg.wParam)); break; }
    }
}
class ShortcutScope {
public:
    explicit ShortcutScope(Access state=Access::Blocked) noexcept : before_(access) {
        access=state;
    }
    ~ShortcutScope() {
        if (access!=Access::Normal) discard_shortcuts();
        access=before_;
    }
    ShortcutScope(const ShortcutScope&)=delete;
    ShortcutScope& operator=(const ShortcutScope&)=delete;
private:
    Access before_;
};
}
