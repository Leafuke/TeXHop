#pragma once
#include "app/preferences.hpp"

namespace texhop::ui {
// Only the UI thread uses appearance. Worker reports contain no UI resources.
inline thread_local Appearance appearance;
struct Colors {
    COLORREF background, surface, ink, secondary, border, accent, selected, on_accent, good, caution;
    bool dark, contrast;
};
constexpr bool use_dark(Theme theme,bool system_dark,bool contrast) noexcept {
    return !contrast && (theme==Theme::Dark || (theme==Theme::System && system_dark));
}
Colors palette(Theme theme) noexcept;
void attach(HWND dialog,int resource);
void refresh(HWND dialog) noexcept;
void preview_theme(HWND dialog) noexcept;
}
