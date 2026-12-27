#include "app/feedback.hpp"
#include "app/theme.hpp"
#include <utility>
#include <algorithm>
#include <windowsx.h>

namespace texhop {
namespace {
HFONT tip_font(int unit) noexcept {
    return CreateFontW(-unit*3/10,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
}
}
LRESULT CALLBACK Toast::dispatch(HWND hwnd, UINT msg, WPARAM w, LPARAM l) noexcept {
    auto* self = reinterpret_cast<Toast*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<Toast*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg==WM_SETTINGCHANGE || msg==WM_THEMECHANGED || msg==WM_SYSCOLORCHANGE)
        InvalidateRect(hwnd,nullptr,TRUE);
    if (msg == WM_PAINT && self) { self->paint(hwnd); return 0; }
    return DefWindowProcW(hwnd, msg, w, l);
}

void Toast::paint(HWND hwnd) noexcept {
    PAINTSTRUCT ps{};
    const auto dc = BeginPaint(hwnd, &ps);
    RECT rect{};
    GetClientRect(hwnd, &rect);
    const int h = rect.bottom;
    const auto colors=ui::palette(ui::appearance.theme);
    SetDCBrushColor(dc,colors.surface);
    FillRect(dc, &rect, GetStockBrush(DC_BRUSH));
    SetBkMode(dc, TRANSPARENT);
    auto old = SelectObject(dc,font_.get());
    SetTextColor(dc,issue_?colors.caution:complete_?colors.good:colors.accent);
    RECT badge{0, 0, unit_, h};
    DrawTextW(dc, issue_?L"!":complete_ ? L"✓" : L"π", -1, &badge, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
    rect.left = unit_;
    rect.right -= unit_/3;
    SetTextColor(dc,colors.ink);
    RECT bounds=rect;
    DrawTextW(dc,text_.c_str(),-1,&bounds,DT_WORDBREAK|DT_CALCRECT|DT_NOPREFIX);
    rect.top=(std::max)(0L,(h-bounds.bottom)/2);
    DrawTextW(dc,text_.c_str(),-1,&rect,DT_WORDBREAK|DT_LEFT|DT_NOPREFIX);
    SelectObject(dc, old);
    EndPaint(hwnd, &ps);
}

void Toast::show(std::wstring text, bool complete, bool issue) {
    issue_=issue;
    if (!window_) {
        const auto instance = GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.lpfnWndProc = dispatch;
        wc.hInstance = instance;
        wc.lpszClassName = L"TeXHop.Progress";
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
        window_.reset(CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW |
            WS_EX_TRANSPARENT | WS_EX_TOPMOST, wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1,
            nullptr, nullptr, instance, this));
        if (!window_) return;
        SetLayeredWindowAttributes(window_.get(), 0, 255, LWA_ALPHA);
    }
    const auto hwnd = window_.get();
    text_ = std::move(text);
    complete_ = complete;
    const auto active = GetForegroundWindow();
    MONITORINFO info{sizeof(MONITORINFO)};
    if (!GetMonitorInfoW(MonitorFromWindow(active, MONITOR_DEFAULTTONEAREST), &info)) return;
    const auto dpi = GetDpiForWindow(active);
    const auto unit=MulDiv(46,dpi ? static_cast<int>(dpi) : 96,96);
    if (!font_ || unit!=unit_) {
        font_.reset(tip_font(unit));
        if (!font_) return;
        unit_=unit;
    }
    const auto r = info.rcWork;
    const int maxWidth=(std::min)(unit_*13,int(r.right-r.left)-unit_);
    const auto dc=GetDC(hwnd);
    if (!dc) return;
    const auto previous=SelectObject(dc,font_.get());
    RECT bounds{0,0,maxWidth-unit_-unit_/3,0};
    DrawTextW(dc,text_.c_str(),-1,&bounds,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
    SelectObject(dc,previous);
    ReleaseDC(hwnd,dc);
    const int width=(std::min)(maxWidth,int(bounds.right)+unit_+unit_/3+2);
    const int h=(std::max)(unit_,int(bounds.bottom)+unit_/2);
    const auto region = CreateRoundRectRgn(0, 0, width + 1, h + 1, unit_ / 2, unit_ / 2);
    if (region && !SetWindowRgn(hwnd, region, FALSE)) DeleteObject(region);
    SetWindowPos(hwnd, HWND_TOPMOST, r.right - width - h / 2, r.bottom - h * 3 / 2,
                 width, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd, nullptr, FALSE);
}
} // namespace texhop
