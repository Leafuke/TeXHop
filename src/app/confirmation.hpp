#pragma once
#include "app/result.hpp"
#include "app/theme.hpp"
#include "ids.h"

namespace texhop {
// Copy only the job ID and risk category during synchronous dialog creation.
// The snapshot and the conversion result remain with the worker.
struct Confirmation {
    std::uint64_t job;
    FormatRisk risk;
    static constexpr UINT decided=WM_APP+10;
    static void labels(HWND h) {
        SetWindowTextW(h,tr(Msg::AppTitle));
        SetDlgItemTextW(h,IDC_CONFIRM_TITLE,tr(Msg::TextOnlyTitle));
        const auto risk=static_cast<FormatRisk>(GetWindowLongPtrW(h,GWLP_USERDATA));
        SetDlgItemTextW(h,IDC_CONFIRM_WARNING,message_text(Msg::TextOnlyWarning,tr(confirmation_warning(risk))).c_str());
        SetDlgItemTextW(h,IDC_CONFIRM_LIMIT,tr(Msg::ConfirmLimit));
        SetDlgItemTextW(h,IDCANCEL,tr(Msg::Cancel));
        SetDlgItemTextW(h,IDOK,tr(Msg::ConfirmText));
    }
    static INT_PTR CALLBACK dispatch(HWND h,UINT msg,WPARAM w,LPARAM l) noexcept try {
        if (msg==WM_INITDIALOG) {
            const auto& prompt=*reinterpret_cast<const Confirmation*>(l);
            SetWindowLongPtrW(h,DWLP_USER,static_cast<LONG_PTR>(prompt.job));
            SetWindowLongPtrW(h,GWLP_USERDATA,static_cast<LONG_PTR>(prompt.risk));
            SendDlgItemMessageW(h,IDC_CONFIRM_ICON,STM_SETICON,
                reinterpret_cast<WPARAM>(LoadIconW(nullptr,IDI_WARNING)),0);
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
