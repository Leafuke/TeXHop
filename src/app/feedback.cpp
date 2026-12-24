#include "app/feedback.hpp"
#include <utility>
#include <windowsx.h>

namespace texhop {
LRESULT CALLBACK Toast::dispatch(HWND hwnd, UINT msg, WPARAM w, LPARAM l) noexcept {
    auto* self = reinterpret_cast<Toast*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<Toast*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_PAINT && self) { self->paint(hwnd); return 0; }
    return DefWindowProcW(hwnd, msg, w, l);
}

void Toast::paint(HWND hwnd) noexcept {
    PAINTSTRUCT ps{};
    const auto dc = BeginPaint(hwnd, &ps);
    RECT rect{};
    GetClientRect(hwnd, &rect);
    const int h = rect.bottom;
    SetDCBrushColor(dc, RGB(26, 39, 51));
    FillRect(dc, &rect, GetStockBrush(DC_BRUSH));
    SetBkMode(dc, TRANSPARENT);
    auto font = CreateFontW(-h * 3 / 10, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
    auto old = SelectObject(dc, font);
    SetTextColor(dc, complete_ ? RGB(95, 232, 198) : RGB(252, 188, 87));
    RECT badge{0, 0, h, h};
    DrawTextW(dc, complete_ ? L"✓" : L"π", -1, &badge, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
    rect.left = h;
    SetTextColor(dc, RGB(247, 251, 255));
    DrawTextW(dc, text_.c_str(), -1, &rect, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
    SelectObject(dc, old);
    DeleteObject(font);
    EndPaint(hwnd, &ps);
}

void Toast::show(std::wstring text, bool complete) {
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
        SetLayeredWindowAttributes(window_.get(), 0, 245, LWA_ALPHA);
    }
    const auto hwnd = window_.get();
    text_ = std::move(text);
    complete_ = complete;
    const auto active = GetForegroundWindow();
    MONITORINFO info{sizeof(MONITORINFO)};
    if (!GetMonitorInfoW(MonitorFromWindow(active, MONITOR_DEFAULTTONEAREST), &info)) return;
    const auto dpi = GetDpiForWindow(active);
    const int h = MulDiv(46, dpi ? static_cast<int>(dpi) : 96, 96);
    const int width = (text_.size() > 18 ? 10 : text_.size() > 12 ? 7 : 5) * h;
    const auto r = info.rcWork;
    const auto region = CreateRoundRectRgn(0, 0, width + 1, h + 1, h / 2, h / 2);
    if (region && !SetWindowRgn(hwnd, region, FALSE)) DeleteObject(region);
    SetWindowPos(hwnd, HWND_TOPMOST, r.right - width - h / 2, r.bottom - h * 3 / 2,
                 width, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd, nullptr, FALSE);
}
} // namespace texhop
