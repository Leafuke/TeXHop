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
    SourceProof proof{};
    static constexpr LONG_PTR unicode_flag=1<<8;
    static constexpr UINT decided=WM_APP+10;
    static void labels(HWND h) {
        SetWindowTextW(h,tr(Msg::AppTitle));
        const auto flags=GetWindowLongPtrW(h,GWLP_USERDATA);
        const bool unicode=(flags&unicode_flag)!=0;
        const auto risk=static_cast<FormatRisk>(flags&~unicode_flag);
        SetDlgItemTextW(h,IDC_CONFIRM_TITLE,tr(unicode ? Msg::UnicodeTitle : Msg::TextOnlyTitle));
        std::wstring warning;
        if (unicode) warning=tr(Msg::UnicodeWarning);
        if (risk!=FormatRisk::None) {
            if (!warning.empty()) warning+=L"\n";
            warning+=tr(confirmation_warning(risk));
        }
        SetDlgItemTextW(h,IDC_CONFIRM_WARNING,message_text(Msg::TextOnlyWarning,warning).c_str());
        SetDlgItemTextW(h,IDC_CONFIRM_LIMIT,tr(Msg::ConfirmLimit));
        SetDlgItemTextW(h,IDCANCEL,tr(Msg::Cancel));
        SetDlgItemTextW(h,IDOK,tr(unicode ? Msg::ConfirmUnicode : Msg::ConfirmText));
    }
    static INT_PTR CALLBACK dispatch(HWND h,UINT msg,WPARAM w,LPARAM l) noexcept try {
        if (msg==WM_INITDIALOG) {
            const auto& prompt=*reinterpret_cast<const Confirmation*>(l);
            SetWindowLongPtrW(h,DWLP_USER,static_cast<LONG_PTR>(prompt.job));
            SetWindowLongPtrW(h,GWLP_USERDATA,static_cast<LONG_PTR>(prompt.risk) |
                (prompt.proof==SourceProof::UnicodeOnly ? unicode_flag : 0));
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
