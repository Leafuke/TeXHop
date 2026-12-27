#pragma once
#include "app/theme.hpp"
#include "app/interaction.hpp"
#include "app/language.hpp"
#include "ids.h"

namespace texhop {
struct Guide {
    bool once_available{};
    bool automatic{};
    bool paused{};
    static constexpr UINT chosen=WM_APP+9;
    static void labels(HWND dialog,bool is_paused) {
        SetWindowTextW(dialog,tr(Msg::GuideTitle));
        for (const auto& [id,key]:{std::pair{IDC_GUIDE_TITLE,Msg::GuideHeading},
                {IDC_GUIDE_COPY,Msg::GuideCopy},{IDC_GUIDE_PASTE,Msg::GuidePaste},
                {IDC_GUIDE_RESTORE,Msg::GuideRestore},{IDC_GUIDE_PRIVACY,is_paused?Msg::GuidePaused:Msg::GuidePrivacy},
                {IDC_GUIDE_ONCE,Msg::GuideOnce},{IDC_GUIDE_AUTO,Msg::GuideAuto},
                {IDC_GUIDE_MANUAL,Msg::GuideManual},{IDCANCEL,Msg::Close}})
            SetDlgItemTextW(dialog,id,tr(key));
    }
    static INT_PTR CALLBACK dispatch(HWND dialog,UINT message,WPARAM w,LPARAM l) noexcept {
        if (message==WM_INITDIALOG) {
            const auto& state=*reinterpret_cast<Guide*>(l);
            labels(dialog,state.paused);
            EnableWindow(GetDlgItem(dialog,IDC_GUIDE_ONCE),state.once_available);
            EnableWindow(GetDlgItem(dialog,IDC_GUIDE_AUTO),!state.paused && !state.automatic);
            EnableWindow(GetDlgItem(dialog,IDC_GUIDE_MANUAL),!state.paused);
            try { ui::attach(dialog,IDD_GUIDE); } catch (...) { DestroyWindow(dialog); }
            return TRUE;
        }
        // Quick start is modeless. Do not replay a queued hotkey after a
        // mode was just chosen, or after the user closed the guide.
        if (message==WM_NCDESTROY) ui::discard_shortcuts();
        if (message==WM_CLOSE) {DestroyWindow(dialog);return TRUE;}
        if (message==WM_COMMAND && HIWORD(w)==BN_CLICKED) {
            const auto id=LOWORD(w);
            if (id==IDCANCEL || (id>=IDC_GUIDE_ONCE && id<=IDC_GUIDE_MANUAL &&
                IsWindowEnabled(GetDlgItem(dialog,id)))) {
                if (id!=IDCANCEL) PostMessageW(GetWindow(dialog,GW_OWNER),chosen,id,0);
                DestroyWindow(dialog);
                return TRUE;
            }
        }
        return FALSE;
    }
};
}
