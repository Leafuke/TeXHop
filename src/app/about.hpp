#pragma once
#include "app/theme.hpp"
#include "app/language.hpp"
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "ids.h"
#include <shellapi.h>

namespace texhop {
inline void about_page(HWND dlg, int page) {
    std::wstring body;
    if (page == IDC_ABOUT_INFO) {
        body = std::wstring(tr(Msg::AboutHelp)) + L"\n\n" + tr(Msg::AboutPrivacy);
    } else {
        const auto policy = active_language == Language::Chinese ? IDR_PRIVACY_ZH : IDR_PRIVACY_EN;
        const auto id = page == IDC_ABOUT_PRIVACY ? policy :
                        page == IDC_ABOUT_LICENSE ? IDR_LICENSE : IDR_NOTICES;
        if (auto text = to_utf16(resource(id))) body = std::move(*text);
    }
    // The multiline edit control uses CRLF regardless of checkout settings.
    std::wstring display;
    for (wchar_t ch : body) {
        if (ch == L'\r') continue;
        if (ch == L'\n') display += L'\r';
        display += ch;
    }
    CheckRadioButton(dlg, IDC_ABOUT_INFO, IDC_ABOUT_THIRD, page);
    SetDlgItemTextW(dlg, IDC_NOTICES, display.c_str());
}

inline void about_labels(HWND dlg) {
    SetWindowTextW(dlg, tr(Msg::AboutTitle));
    for (auto [id,key] : {std::pair{IDC_ABOUT_INFO, Msg::AboutOverview},
                  {IDC_ABOUT_PRIVACY, Msg::AboutPolicy}, {IDC_ABOUT_THIRD, Msg::Notices},
                  {IDC_ABOUT_GUIDE, Msg::AboutGuide}, {IDC_ABOUT_ISSUE, Msg::AboutIssue},
                  {IDOK, Msg::Close}})
        SetDlgItemTextW(dlg, id, tr(key));
    SetDlgItemTextW(dlg, IDC_ABOUT_LICENSE, L"Apache-2.0");
}

inline INT_PTR CALLBACK about_proc(HWND dlg, UINT msg, WPARAM w, LPARAM) noexcept try {
    if (msg == WM_INITDIALOG) {
        ui::attach(dlg, IDD_ABOUT);
        about_labels(dlg);
        about_page(dlg, IDC_ABOUT_INFO);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL))) {
        DestroyWindow(dlg);
        return TRUE;
    }
    if (msg != WM_COMMAND || HIWORD(w) != BN_CLICKED) return FALSE;
    const int id = LOWORD(w);
    if (id >= IDC_ABOUT_INFO && id <= IDC_ABOUT_THIRD) {
        about_page(dlg,id);
        return TRUE;
    }
    const wchar_t* link{};
    switch (id) {
    case IDC_ABOUT_HOME: link = L"https://github.com/Leafuke/TeXHop"; break;
    case IDC_ABOUT_GUIDE:
        link = active_language == Language::Chinese ?
            L"https://github.com/Leafuke/TeXHop/blob/main/docs/user/README.md" :
            L"https://github.com/Leafuke/TeXHop/blob/main/docs/user/README.en.md";
        break;
    case IDC_ABOUT_ISSUE: link = L"https://github.com/Leafuke/TeXHop/issues/new/choose"; break;
    default: return FALSE;
    }
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(dlg,L"open",link,nullptr,nullptr,SW_SHOWNORMAL)) <= 32)
        MessageBoxW(dlg,tr(Msg::AboutFailed),L"TeXHop",MB_OK | MB_ICONWARNING);
    return TRUE;
} catch (...) {
    DestroyWindow(dlg);
    return TRUE;
}
} // namespace texhop
