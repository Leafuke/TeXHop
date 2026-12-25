#include "app/export_dialog.hpp"
#include "app/language.hpp"
#include "app/interaction.hpp"
#include "app/report_jobs.hpp"
#include "ids.h"
#include "app/theme.hpp"
#include <commdlg.h>
#include <strsafe.h>

namespace texhop {
namespace {
diagnostics::ReportJobs& jobs() {
    static diagnostics::ReportJobs single;
    return single;
}
void fail(HWND hwnd) {
    MessageBoxW(hwnd,tr(Msg::ExportFailed),tr(Msg::ExportTitle),MB_OK|MB_ICONWARNING);
}
}
void ExportDialog::show(HWND owner) {
    ui::ShortcutScope blocked;
    if (DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_EXPORT),owner,dispatch,
        reinterpret_cast<LPARAM>(this))==-1) fail(owner);
}

void ExportDialog::preview() {
    if (!package_) return;
    using namespace diagnostics;
    const auto index=[&](int id) {return SendDlgItemMessageW(window_,id,CB_GETCURSEL,0,0);};
    package_->configure(static_cast<Target>(index(IDC_EXPORT_TARGET)),
                        static_cast<Symptom>(index(IDC_EXPORT_SYMPTOM)));
    auto heading=message_text(Msg::ExportPreview,events_.size(),package_->cases());
    if (!package_->cases() && IsDlgButtonChecked(window_,IDC_EXPORT_EXTENDED)==BST_CHECKED)
        heading=tr(Msg::ExportSummaryOnly);
    SetDlgItemTextW(window_,IDC_PREVIEW_LABEL,heading.c_str());
    const auto content=package_->preview();
    if (!SetDlgItemTextW(window_,IDC_EXPORT_PREVIEW,content.c_str()) ||
        static_cast<std::size_t>(GetWindowTextLengthW(GetDlgItem(window_,IDC_EXPORT_PREVIEW)))!=content.size())
        throw std::runtime_error("Incomplete preview");
    EnableWindow(GetDlgItem(window_,IDOK),TRUE);
}

void ExportDialog::prepare(bool extended) {
    KillTimer(window_,1);
    stop_.request_stop();
    stop_=std::stop_source{};
    pending_={};
    package_.reset();
    EnableWindow(GetDlgItem(window_,IDOK),FALSE);
    if (!extended) {
        package_.emplace(events_,false);
        preview();
        return;
    }
    SetDlgItemTextW(window_,IDC_PREVIEW_LABEL,tr(Msg::ExportPreparing));
    SetDlgItemTextW(window_,IDC_EXPORT_PREVIEW,L"");
    pending_=jobs().submit([events=events_,stop=stop_.get_token()] {
        return diagnostics::Package(events,true,stop);
    });
    if (!SetTimer(window_,1,50,nullptr)) throw std::runtime_error("No timer");
}
void ExportDialog::save() {
    if (!package_) return;
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t path[32768]{};
    StringCchPrintfW(path,std::size(path),L"TeXHop-Diagnostics-%04u%02u%02u-%02u%02u%02u.zip",
        now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond);
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner=window_;
    dialog.lpstrFile=path;
    dialog.nMaxFile=static_cast<DWORD>(std::size(path));
    dialog.lpstrFilter=tr(Msg::ExportFilter);
    dialog.lpstrDefExt=L"zip";
    dialog.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT;
    if (!GetSaveFileNameW(&dialog)) {
        if (CommDlgExtendedError()) fail(window_);
        return;
    }
    if (!SetTimer(window_,1,50,nullptr)) { fail(window_); return; }
    for (int id:{IDC_EXPORT_TARGET,IDC_EXPORT_SYMPTOM,IDC_EXPORT_EXTENDED,IDOK})
        EnableWindow(GetDlgItem(window_,id),FALSE);
    SetDlgItemTextW(window_,IDC_PREVIEW_LABEL,tr(Msg::ExportSaving));
    saving_=jobs().submit([package=*package_,file=std::filesystem::path(path),stop=stop_.get_token()] {
        return package.save(file,stop);
    });
}
INT_PTR CALLBACK ExportDialog::dispatch(HWND hwnd,UINT msg,WPARAM w,LPARAM l) noexcept try {
    auto* self=reinterpret_cast<ExportDialog*>(GetWindowLongPtrW(hwnd,DWLP_USER));
    if (msg==WM_INITDIALOG) {
        self=reinterpret_cast<ExportDialog*>(l);
        SetWindowLongPtrW(hwnd,DWLP_USER,l);
        self->window_=hwnd;
        SetWindowTextW(hwnd,tr(Msg::ExportTitle));
        SetDlgItemTextW(hwnd,IDC_EXPORT_NOTICE,tr(Msg::ExportNotice));
        SetDlgItemTextW(hwnd,IDC_TARGET_LABEL,tr(Msg::ExportTarget));
        SetDlgItemTextW(hwnd,IDC_SYMPTOM_LABEL,tr(Msg::ExportSymptom));
        SetDlgItemTextW(hwnd,IDC_EXPORT_EXTENDED,tr(Msg::ExportExtend));
        SetDlgItemTextW(hwnd,IDOK,tr(Msg::ExportSave));
        SetDlgItemTextW(hwnd,IDCANCEL,tr(Msg::Cancel));
        for (auto name:{tr(Msg::NotSpecified),L"OneNote",L"Word",tr(Msg::WpsWriter),L"PowerPoint",tr(Msg::WpsPresentation),tr(Msg::Other)})
            SendDlgItemMessageW(hwnd,IDC_EXPORT_TARGET,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        for (auto key:{Msg::NotSpecified,Msg::SkippedCopy,Msg::StillSource,Msg::WrongMath,
                       Msg::Formatting,Msg::NotEditable,Msg::Slow,Msg::Other})
            SendDlgItemMessageW(hwnd,IDC_EXPORT_SYMPTOM,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(tr(key)));
        SendDlgItemMessageW(hwnd,IDC_EXPORT_TARGET,CB_SETCURSEL,0,0);
        SendDlgItemMessageW(hwnd,IDC_EXPORT_SYMPTOM,CB_SETCURSEL,0,0);
        SendDlgItemMessageW(hwnd,IDC_EXPORT_PREVIEW,EM_SETLIMITTEXT,0,0);
        ui::attach(hwnd,IDD_EXPORT);
        self->prepare(false);
        return TRUE;
    }
    if (!self) return FALSE;
    if (msg==WM_DESTROY) self->stop_.request_stop();
    if (self->saving_.valid()) {
        if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
            self->stop_.request_stop();
            EnableWindow(GetDlgItem(hwnd,IDCANCEL),FALSE);
            return TRUE;
        }
        if (msg==WM_COMMAND) return TRUE;
        if (msg==WM_TIMER && w==1 && self->saving_.wait_for(std::chrono::milliseconds(0))==
                std::future_status::ready) {
            KillTimer(hwnd,1);
            if (self->saving_.get()) EndDialog(hwnd,IDOK);
            else if (self->stop_.stop_requested()) EndDialog(hwnd,IDCANCEL);
            else {
                for (int id:{IDC_EXPORT_TARGET,IDC_EXPORT_SYMPTOM,IDC_EXPORT_EXTENDED})
                    EnableWindow(GetDlgItem(hwnd,id),TRUE);
                self->preview();
                fail(hwnd);
            }
            return TRUE;
        }
        return FALSE;
    }
    if (msg==WM_TIMER && w==1 && self->pending_.valid() &&
        self->pending_.wait_for(std::chrono::milliseconds(0))==std::future_status::ready) {
        KillTimer(hwnd,1);
        if (IsDlgButtonChecked(hwnd,IDC_EXPORT_EXTENDED)==BST_CHECKED) {
            self->package_=self->pending_.get();
            self->preview();
        }
        return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
        self->stop_.request_stop();
        EndDialog(hwnd,IDCANCEL);
        return TRUE;
    }
    if (msg!=WM_COMMAND) return FALSE;
    switch (LOWORD(w)) {
    case IDC_EXPORT_TARGET: case IDC_EXPORT_SYMPTOM:
        if (HIWORD(w)==CBN_SELCHANGE) self->preview();
        return TRUE;
    case IDC_EXPORT_EXTENDED:
        self->prepare(IsDlgButtonChecked(hwnd,IDC_EXPORT_EXTENDED)==BST_CHECKED);
        return TRUE;
    case IDOK: self->save(); return TRUE;
    default: return FALSE;
    }
} catch (...) {
    fail(hwnd);
    EndDialog(hwnd,0);
    return TRUE;
}
} // namespace texhop
