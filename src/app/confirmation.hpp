#pragma once
#include "app/language.hpp"
#include "app/theme.hpp"
#include "ids.h"

namespace texhop {
// Only a task ID crosses the window boundary. Never pass text or a handle
// borrowed from the clipboard to a dialog or its message queue.
struct Confirmation {
    static constexpr UINT decided=WM_APP+10;
    static void labels(HWND h) {
        SetWindowTextW(h,tr(Msg::TextOnlyTitle));
        SetDlgItemTextW(h,IDC_CONFIRM_WARNING,tr(Msg::TextOnlyWarning));
        SetDlgItemTextW(h,IDCANCEL,tr(Msg::Cancel));
        SetDlgItemTextW(h,IDOK,tr(Msg::ConfirmText));
    }
    static INT_PTR CALLBACK dispatch(HWND h,UINT msg,WPARAM w,LPARAM l) noexcept try {
        if (msg==WM_INITDIALOG) {
            SetWindowLongPtrW(h,DWLP_USER,l);
            labels(h);
            ui::attach(h,IDD_CONFIRM_TEXT);
            return TRUE;
        }
        if (msg==WM_CLOSE || (msg==WM_COMMAND && (LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL))) {
            const auto id=GetWindowLongPtrW(h,DWLP_USER);
            const auto owner=GetWindow(h,GW_OWNER);
            const bool accept=msg==WM_COMMAND && LOWORD(w)==IDOK;
            DestroyWindow(h);
            PostMessageW(owner,decided,static_cast<WPARAM>(id),accept);
            return TRUE;
        }
        return FALSE;
    } catch (...) { DestroyWindow(h); return TRUE; }
};
}
