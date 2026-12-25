#pragma once
#include "app/theme.hpp"
#include "app/language.hpp"
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "ids.h"

namespace texhop {
inline INT_PTR CALLBACK about_proc(HWND dlg, UINT msg, WPARAM w, LPARAM) noexcept {
    if (msg == WM_INITDIALOG) {
        try {
            ui::attach(dlg,IDD_ABOUT);
            SetWindowTextW(dlg,tr(Msg::AboutTitle));
            SetDlgItemTextW(dlg,IDC_ABOUT_HELP,tr(Msg::AboutHelp));
            SetDlgItemTextW(dlg,IDC_ABOUT_PRIVACY,tr(Msg::AboutPrivacy));
            SetDlgItemTextW(dlg,IDC_ABOUT_LICENSE,tr(Msg::Notices));
            SetDlgItemTextW(dlg,IDOK,tr(Msg::Close));
            const auto source = to_utf16(resource(IDR_NOTICES));
            if (source) {
                std::wstring text;
                for (wchar_t c : *source) {
                    if (c == L'\r') continue;
                    if (c == L'\n') text += L'\r';
                    text += c;
                }
                SetDlgItemTextW(dlg, IDC_NOTICES, text.c_str());
            }
        } catch (...) { EndDialog(dlg, 0); }
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL))) {
        EndDialog(dlg, 0);
        return TRUE;
    }
    return FALSE;
}

} // namespace texhop
