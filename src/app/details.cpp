#include "app/details.hpp"
#include "app/center.hpp"
#include "app/export_dialog.hpp"
#include "ids.h"
#include "app/theme.hpp"

namespace texhop {
namespace {
std::wstring route(const Report& r) {
    const Msg action=r.mode==Mode::Once ? Msg::Once : r.mode==Mode::Auto ? Msg::Auto : Msg::Manual;
    std::wstring result=tr(action);
    result+=L" · ";
    if (!r.rendered && !r.conversion_error) result+=tr(Msg::NoSource);
    else if (r.conversion.proof==SourceProof::UnicodeOnly) result+=tr(Msg::UnicodePath);
    else if (r.conversion.path==InputPath::Reflow) result+=tr(Msg::SimplePath);
    else if (r.rich_input) result+=tr(r.rendered ? Msg::Rich : Msg::RichInput);
    else result+=L"Markdown";
    return result;
}
std::wstring notes(const Report& r) {
    if (r.commit.state!=CommitState::Published || r.commit.error==ClipboardError::WpsFailed) return describe(r);
    std::wstring line;
    if (r.conversion.first_issue)
        line=message_text(Msg::ProblemNote,problem_text(*r.conversion.first_issue),tr(Msg::KeptSource));
    if (r.commit.native_published()) {
        if (!line.empty()) line+=L"\n";
        line+=message_text(Msg::WpsCount,r.conversion.wps_count);
        if (r.conversion.wps_literal)
            line+=L" · "+message_text(Msg::WpsNote,r.conversion.first_wps_issue,r.conversion.wps_literal);
    }
    if (r.conversion.path==InputPath::Reflow) {
        if (!line.empty()) line+=L"\n";
        line+=tr(r.conversion.proof==SourceProof::UnicodeOnly ? Msg::UnicodeUsed : Msg::Reflow);
    }
    return line.empty() ? tr(Msg::CanPaste) : line;
}
}
INT_PTR CALLBACK DetailsDialog::dispatch(HWND dialog,UINT msg,WPARAM w,LPARAM l) noexcept {
    auto* self=reinterpret_cast<DetailsDialog*>(GetWindowLongPtrW(dialog,DWLP_USER));
    try {
        if (msg==WM_INITDIALOG) {
            self=reinterpret_cast<DetailsDialog*>(l);
            SetWindowLongPtrW(dialog,DWLP_USER,l);
            self->window_=dialog;
            self->expanded_=false;
            ui::attach(dialog,IDD_DETAILS);
            self->refresh();
            return TRUE;
        }
        if (msg==WM_NCDESTROY && self) self->window_=nullptr;
        if (msg==WM_CLOSE || (msg==WM_COMMAND && (LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL))) {
            DestroyWindow(dialog);
            return TRUE;
        }
        if (msg==WM_COMMAND && LOWORD(w)==IDC_RECORD_EXPORT && self) {
            if (auto* report=self->recent_.get()) ExportDialog({diagnostics::summarize(*report)}).show(dialog);
            return TRUE;
        }
        if (msg==WM_COMMAND && LOWORD(w)==IDC_DETAIL_TECH && self) {
            self->expanded_=!self->expanded_;
            self->refresh();
            return TRUE;
        }
        if (msg==WM_COMMAND && LOWORD(w)==IDC_DETAIL_RESTORE && self) {
            const auto* r=self->recent_.get();
            if (r && r->commit.error==ClipboardError::NeedsConfirmation && self->retry_) self->retry_();
            else if (r && self->can_restore_() && self->restore_) self->restore_();
            else self->refresh();
            return TRUE;
        }
    } catch (...) { DestroyWindow(dialog); }
    return FALSE;
}
void DetailsDialog::refresh() {
    if (!window_) return;
    const auto* r=recent_.get();
    const bool written=r && r->commit.state==CommitState::Published;
    const bool warn=r && (r->commit.state==CommitState::Unconfirmed || r->commit.state==CommitState::TextOnly);
    const int icon=warn ? IDI_TEXHOP_WARNING : written ? IDI_AUTO : IDI_HOP;
    SendDlgItemMessageW(window_,IDC_DETAIL_ICON,STM_SETICON,reinterpret_cast<WPARAM>(
        LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(icon))),0);
    SetWindowTextW(window_,tr(Msg::LastTitle));
    const auto heading=!r ? Msg::NoRecent : warn ? Msg::RestoreAlert :
        !written ? (r->commit.state==CommitState::Restored ? Msg::WriteFailed : Msg::Skipped) :
        r->commit.error==ClipboardError::WpsFailed ? Msg::WpsPartial :
        (r->conversion.literal || r->conversion.wps_literal) ? Msg::Partial : Msg::Updated;
    SetDlgItemTextW(window_,IDC_DETAIL_TITLE,tr(heading));
    SetDlgItemTextW(window_,IDC_DETAIL_HELP,tr(Msg::NoRecentHelp));
    ShowWindow(GetDlgItem(window_,IDC_DETAIL_HELP),r ? SW_HIDE : SW_SHOWNA);
    SetDlgItemTextW(window_,IDOK,tr(Msg::Close));
    SetDlgItemTextW(window_,IDC_RECORD_EXPORT,tr(Msg::Export));
    ShowWindow(GetDlgItem(window_,IDC_RECORD_EXPORT),r ? SW_SHOWNA : SW_HIDE);
    const auto restore=GetDlgItem(window_,IDC_DETAIL_RESTORE);
    const bool retry=r && r->commit.error==ClipboardError::NeedsConfirmation && retry_;
    SetWindowTextW(restore,tr(retry?Msg::RetryConvert:r && r->limited_restore?Msg::RestoreBackup:Msg::DetailRestore));
    ShowWindow(restore,written || retry ? SW_SHOWNA : SW_HIDE);
    EnableWindow(restore,retry || (written && can_restore_()));
    auto field=[&](int index, Msg key, const std::wstring& value) {
        const int visible=value.empty() ? SW_HIDE : SW_SHOWNA;
        SetDlgItemTextW(window_,IDC_DETAIL_FIRST_LABEL+index,tr(key));
        SetDlgItemTextW(window_,IDC_DETAIL_FIRST_VALUE+index,value.c_str());
        ShowWindow(GetDlgItem(window_,IDC_DETAIL_FIRST_LABEL+index),visible);
        ShowWindow(GetDlgItem(window_,IDC_DETAIL_FIRST_VALUE+index),visible);
    };
    field(0,Msg::DetailSource,r ? r->source_exe : L"");
    field(1,Msg::DetailPath,r ? route(*r) : L"");
    field(2,Msg::DetailCounts,written ? message_text(Msg::Breakdown,r->formulas,
        r->conversion.preserved,r->conversion.literal) : L"");
    if (!r) expanded_=false;
    const auto event=r ? diagnostics::summarize(*r) : diagnostics::Event{};
    field(3,Msg::DetailTime,r ? timing_text(event) : L"");
    SetDlgItemTextW(window_,IDC_DETAIL_HINT,r ? advice(event).c_str() : L"");
    SetDlgItemTextW(window_,IDC_DETAIL_TECH,tr(expanded_?Msg::HideTech:Msg::ShowTech));
    ShowWindow(GetDlgItem(window_,IDC_DETAIL_TECH),r ? SW_SHOWNA : SW_HIDE);
    SetDlgItemTextW(window_,IDC_DETAIL_TECH_TEXT,expanded_ ? technical(event).c_str() : L"");
    ShowWindow(GetDlgItem(window_,IDC_DETAIL_TECH_TEXT),expanded_ ? SW_SHOWNA : SW_HIDE);
    RECT area{0,0,342,expanded_ ? 332L : 268L},outer{},client{};
    MapDialogRect(window_,&area);
    GetWindowRect(window_,&outer);
    GetClientRect(window_,&client);
    SetWindowPos(window_,nullptr,0,0,outer.right-outer.left,
        outer.bottom-outer.top-client.bottom+area.bottom,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    field(4,Msg::DetailIssue,r ? notes(*r) : L"");
}
} // namespace texhop
