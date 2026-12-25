#pragma once
#include "app/theme.hpp"
#include "app/language.hpp"
#include "ids.h"

namespace texhop {
struct Guide {
    bool once_available{};
    bool automatic{};
    bool paused{};
    static INT_PTR CALLBACK dispatch(HWND dialog,UINT message,WPARAM w,LPARAM l) noexcept {
        if (message==WM_INITDIALOG) {
            const auto& state=*reinterpret_cast<Guide*>(l);
            SetWindowTextW(dialog,tr(Msg::GuideTitle));
            for (const auto& [id,key]:{std::pair{IDC_GUIDE_TITLE,Msg::GuideHeading},
                    {IDC_GUIDE_COPY,Msg::GuideCopy},{IDC_GUIDE_PASTE,Msg::GuidePaste},
                    {IDC_GUIDE_RESTORE,Msg::GuideRestore},{IDC_GUIDE_PRIVACY,state.paused?Msg::GuidePaused:Msg::GuidePrivacy},
                    {IDC_GUIDE_ONCE,Msg::GuideOnce},{IDC_GUIDE_AUTO,Msg::GuideAuto},
                    {IDC_GUIDE_MANUAL,Msg::GuideManual},{IDCANCEL,Msg::Close}})
                SetDlgItemTextW(dialog,id,tr(key));
            EnableWindow(GetDlgItem(dialog,IDC_GUIDE_ONCE),state.once_available);
            EnableWindow(GetDlgItem(dialog,IDC_GUIDE_AUTO),!state.paused && !state.automatic);
            EnableWindow(GetDlgItem(dialog,IDC_GUIDE_MANUAL),!state.paused);
            try { ui::attach(dialog,IDD_GUIDE); } catch (...) { EndDialog(dialog,IDCANCEL); }
            return TRUE;
        }
        if (message==WM_CLOSE) {EndDialog(dialog,IDCANCEL);return TRUE;}
        if (message==WM_COMMAND && HIWORD(w)==BN_CLICKED) {
            const auto id=LOWORD(w);
            if (id==IDCANCEL || (id>=IDC_GUIDE_ONCE && id<=IDC_GUIDE_MANUAL &&
                IsWindowEnabled(GetDlgItem(dialog,id)))) {
                EndDialog(dialog,id);
                return TRUE;
            }
        }
        return FALSE;
    }
};
}
