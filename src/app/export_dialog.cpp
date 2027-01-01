#include "app/export_dialog.hpp"
#include "app/language.hpp"
#include "app/interaction.hpp"
#include "app/report_jobs.hpp"
#include "ids.h"
#include "app/theme.hpp"
#include <commdlg.h>
#include "core/unicode.hpp"
#include <algorithm>
#include <strsafe.h>

namespace texhop {
namespace {
diagnostics::ReportJobs& jobs() {
    static diagnostics::ReportJobs single;
    return single;
}
void fail(HWND hwnd) {
    MessageBoxW(hwnd,tr(Msg::ExportFailed),tr(GetDlgItem(hwnd,IDC_RAW_CONFIRM)?Msg::RawTitle:Msg::ExportTitle),MB_OK|MB_ICONWARNING);
}
}
void ExportDialog::show(HWND owner) {
    ui::ShortcutScope blocked;
    if (DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(capture_?IDD_RAW_EXPORT:IDD_EXPORT),owner,dispatch,
        reinterpret_cast<LPARAM>(this))==-1) fail(owner);
}

diagnostics::Choices ExportDialog::choices() const {
    diagnostics::Choices selected{};
    for (int i=0;i<static_cast<int>(selected.size());++i)
        selected[i]=IsDlgButtonChecked(window_,IDC_RAW_CHOICE+i)==BST_CHECKED;
    return selected;
}

diagnostics::RawPackage ExportDialog::raw_package(std::shared_ptr<const diagnostics::Original> original) const {
    using namespace diagnostics;
    const auto index=[&](int id) {return SendDlgItemMessageW(window_,id,CB_GETCURSEL,0,0);};
    return {std::move(original),choices(),static_cast<Target>(index(IDC_EXPORT_TARGET)),
            static_cast<Symptom>(index(IDC_EXPORT_SYMPTOM))};
}

bool ExportDialog::raw_clock() {
    const auto now=Clock::now();
    const auto data=capture_->original(now);
    if (!data) {
        SetDlgItemTextW(window_,IDC_EXPORT_PREVIEW,L"");
        SetDlgItemTextW(window_,IDC_RAW_CLOCK,tr(Msg::CaptureExpired));
        EnableWindow(GetDlgItem(window_,IDOK),FALSE);
        if (!choosing_ && !saving_.valid()) EndDialog(window_,IDCANCEL);
        return false;
    }
    const auto seconds=std::chrono::ceil<std::chrono::seconds>(capture_->deadline()-now).count();
    std::size_t bytes{};
    const auto selected=choices();
    for (std::size_t i=0;i<selected.size();++i)
        if (selected[i] && data->files[i]) bytes+=data->files[i]->size();
    SetDlgItemTextW(window_,IDC_RAW_CLOCK,message_text(Msg::RawTtl,seconds,(bytes+1023)/1024).c_str());
    return true;
}

void ExportDialog::raw_controls(bool enabled) {
    for (int id=IDC_RAW_CHOICE;id<=IDC_RAW_NEXT;++id) EnableWindow(GetDlgItem(window_,id),enabled);
}

void ExportDialog::raw_preview(bool reset,bool initialize) {
    using namespace diagnostics;
    if (!raw_clock()) return;
    const auto data=capture_->original(Clock::now());
    if (!data) return;
    const auto file=GetDlgItem(window_,IDC_RAW_FILE);
    if (initialize) {
        SetDlgItemTextW(window_,IDC_RAW_LABEL,tr(Msg::RawLabel));
        SetDlgItemTextW(window_,IDC_RAW_CONFIRM,tr(Msg::RawConfirm));
        SetDlgItemTextW(window_,IDC_RAW_PREV,tr(Msg::PrevPage));
        SetDlgItemTextW(window_,IDC_RAW_NEXT,tr(Msg::NextPage));
        SendMessageW(file,CB_RESETCONTENT,0,0);
        SendMessageW(file,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(tr(Msg::RawSummary)));
        SendMessageW(file,CB_SETCURSEL,0,0);
        constexpr Msg names[]{Msg::RawText,Msg::RawWeb,Msg::RawFormats,Msg::RawHtml,Msg::WpsWriter,Msg::WpsPresentation};
        const bool written[]{false,false,false,data->event.new_html,data->event.wps_published,data->event.wpp_published};
        for (int i=0;i<static_cast<int>(part_count);++i) {
            const auto& bytes=data->files[i];
            auto label=std::wstring(tr(names[i]))+L" · ";
            if (bytes) {
                label+=std::format(L"{} KiB",(bytes->size()+1023)/1024);
                if (i>=3) label+=std::wstring(L" · ")+tr(written[i]?Msg::RawWritten:Msg::RawUnwritten);
                const auto name=to_utf16(part_names[i]).value();
                auto pos=SendMessageW(file,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
                if (pos<0) throw std::runtime_error("Preview unavailable");
                SendMessageW(file,CB_SETITEMDATA,pos,i);
            } else label+=tr(Msg::RawAbsent);
            SetDlgItemTextW(window_,IDC_RAW_CHOICE+i,label.c_str());
            EnableWindow(GetDlgItem(window_,IDC_RAW_CHOICE+i),bytes.has_value());
        }
    }
    if (reset) CheckDlgButton(window_,IDC_RAW_CONFIRM,BST_UNCHECKED);
    const auto selected=choices();
    const bool full=selected[0] && (!data->files[1] || selected[1]);
    SetDlgItemTextW(window_,IDC_PREVIEW_LABEL,tr(full?Msg::RawFull:Msg::RawPartial));
    const auto index=SendMessageW(file,CB_GETCURSEL,0,0);
    const auto content=index>0 ?
        preview_part(*data,static_cast<Part>(SendMessageW(file,CB_GETITEMDATA,index,0)),page_) :
        PreviewPage{raw_package(data).preview(),1};
    if (!SetDlgItemTextW(window_,IDC_EXPORT_PREVIEW,content.text.c_str()) ||
        static_cast<std::size_t>(GetWindowTextLengthW(GetDlgItem(window_,IDC_EXPORT_PREVIEW)))!=content.text.size())
        throw std::runtime_error("Incomplete preview");
    SetDlgItemTextW(window_,IDC_RAW_PAGE,std::format(L"{} / {}",page_+1,content.pages).c_str());
    EnableWindow(GetDlgItem(window_,IDC_RAW_PREV),page_>0);
    EnableWindow(GetDlgItem(window_,IDC_RAW_NEXT),page_+1<content.pages);
    EnableWindow(GetDlgItem(window_,IDOK),IsDlgButtonChecked(window_,IDC_RAW_CONFIRM)==BST_CHECKED);
}

void ExportDialog::preview(bool change) {
    if (capture_) {raw_preview(true);return;}
    if (!package_) return;
    using namespace diagnostics;
    const auto index=[&](int id) {return SendDlgItemMessageW(window_,id,CB_GETCURSEL,0,0);};
    package_->configure(static_cast<Target>(index(IDC_EXPORT_TARGET)),
                        static_cast<Symptom>(index(IDC_EXPORT_SYMPTOM)));
    auto heading=message_text(Msg::ExportPreview,events_.size(),package_->cases());
    if (!package_->cases() && IsDlgButtonChecked(window_,IDC_EXPORT_EXTENDED)==BST_CHECKED)
        heading=tr(Msg::ExportSummaryOnly);
    SetDlgItemTextW(window_,IDC_PREVIEW_LABEL,heading.c_str());
    const bool split=events_.size()>12;
    if (split) {
        SetDlgItemTextW(window_,IDC_EXPORT_SUMMARY,package_->summary().c_str());
        if (change) return; // Large events and examples have not changed.
    }
    const auto content=package_->preview(split);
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
        package_.emplace(events_,false,std::stop_token{},activity_);
        preview();
        return;
    }
    SetDlgItemTextW(window_,IDC_PREVIEW_LABEL,tr(Msg::ExportPreparing));
    SetDlgItemTextW(window_,IDC_EXPORT_PREVIEW,L"");
    SetDlgItemTextW(window_,IDC_EXPORT_SUMMARY,L"");
    pending_=jobs().submit([events=events_,stop=stop_.get_token(),activity=activity_] {
        return diagnostics::Package(events,true,stop,activity);
    });
    if (!SetTimer(window_,1,50,nullptr)) throw std::runtime_error("No timer");
}
void ExportDialog::save() {
    if (capture_) {
        if (!raw_clock() || IsDlgButtonChecked(window_,IDC_RAW_CONFIRM)!=BST_CHECKED) return;
    } else if (!package_) return;
    SYSTEMTIME now{};
    GetLocalTime(&now);
    std::wstring path(32768,L'\0');
    StringCchPrintfW(path.data(),path.size(),capture_?L"TeXHop-Raw-%04u%02u%02u-%02u%02u%02u.zip":L"TeXHop-Diagnostics-%04u%02u%02u-%02u%02u%02u.zip",
        now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond);
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner=window_;
    dialog.lpstrFile=path.data();
    dialog.nMaxFile=static_cast<DWORD>(std::size(path));
    dialog.lpstrFilter=tr(Msg::ExportFilter);
    dialog.lpstrDefExt=L"zip";
    dialog.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT;
    choosing_=true;
    const auto saved=GetSaveFileNameW(&dialog);
    const auto error=saved?0:CommDlgExtendedError();
    choosing_=false;
    if (capture_ && !raw_clock()) return;
    if (!saved) {
        if (error) fail(window_);
        return;
    }
    if (!SetTimer(window_,1,50,nullptr)) { fail(window_); return; }
    for (int id:{IDC_EXPORT_TARGET,IDC_EXPORT_SYMPTOM,IDC_EXPORT_EXTENDED,IDOK})
        EnableWindow(GetDlgItem(window_,id),FALSE);
    SetDlgItemTextW(window_,IDC_PREVIEW_LABEL,tr(Msg::ExportSaving));
    auto submit=[&](auto package) {
        return jobs().submit([p=std::move(package),file=std::filesystem::path(path.c_str()),stop=stop_.get_token()] {
            return p.save(file,stop);
        });
    };
    if (capture_) {
        const auto data=capture_->original(Clock::now());
        if (!data) {EndDialog(window_,IDCANCEL);return;}
        raw_controls(false);
        saving_=submit(raw_package(data));
    } else saving_=submit(*package_);
}
INT_PTR CALLBACK ExportDialog::dispatch(HWND hwnd,UINT msg,WPARAM w,LPARAM l) noexcept try {
    auto* self=reinterpret_cast<ExportDialog*>(GetWindowLongPtrW(hwnd,DWLP_USER));
    if (msg==WM_INITDIALOG) {
        self=reinterpret_cast<ExportDialog*>(l);
        SetWindowLongPtrW(hwnd,DWLP_USER,l);
        self->window_=hwnd;
        SetWindowTextW(hwnd,tr(self->capture_?Msg::RawTitle:Msg::ExportTitle));
        SetDlgItemTextW(hwnd,IDC_EXPORT_NOTICE,tr(self->capture_?Msg::RawNotice:Msg::ExportNotice));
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
        ui::attach(hwnd,self->capture_?IDD_RAW_EXPORT:IDD_EXPORT);
        if (self->capture_) {
            if (!SetTimer(hwnd,2,500,nullptr)) throw std::runtime_error("No expiry timer");
            self->raw_preview(true,true);
        } else {
            if (self->events_.size()>12) {
                RECT r{14,168,387,265};
                MapDialogRect(hwnd,&r);
                MoveWindow(GetDlgItem(hwnd,IDC_EXPORT_PREVIEW),r.left,r.top,r.right-r.left,r.bottom-r.top,FALSE);
                ShowWindow(GetDlgItem(hwnd,IDC_EXPORT_SUMMARY),SW_SHOWNA);
            }
            self->prepare(false);
        }
        return TRUE;
    }
    if (!self) return FALSE;
    if (msg==WM_DESTROY) self->stop_.request_stop();
    if (msg==WM_TIMER && w==2 && self->capture_) {self->raw_clock();return TRUE;}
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
            if (self->saving_.get()) {
                if (self->capture_) self->capture_->discard();
                EndDialog(hwnd,IDOK);
            }
            else if (self->stop_.stop_requested()) EndDialog(hwnd,IDCANCEL);
            else {
                for (int id:{IDC_EXPORT_TARGET,IDC_EXPORT_SYMPTOM,IDC_EXPORT_EXTENDED})
                    EnableWindow(GetDlgItem(hwnd,id),TRUE);
                if (self->capture_) {
                    if (!self->raw_clock()) return TRUE;
                    self->page_=0;
                    self->raw_controls(true);
                    self->raw_preview(true,true);
                } else self->preview();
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
    if (self->capture_) {
        const auto id=LOWORD(w);
        if (id>=IDC_RAW_CHOICE && id<IDC_RAW_FILE && HIWORD(w)==BN_CLICKED) {
            const auto combo=GetDlgItem(hwnd,IDC_RAW_FILE);
            for (int i=1;i<SendMessageW(combo,CB_GETCOUNT,0,0);++i)
                if (SendMessageW(combo,CB_GETITEMDATA,i,0)==id-IDC_RAW_CHOICE)
                    SendMessageW(combo,CB_SETCURSEL,i,0);
            self->page_=0;
            self->raw_preview(true);
            return TRUE;
        }
        if (id==IDC_RAW_CONFIRM && HIWORD(w)==BN_CLICKED) {self->raw_preview(false);return TRUE;}
        if (id==IDC_RAW_FILE && HIWORD(w)==CBN_SELCHANGE) {
            self->page_=0;
            self->raw_preview(false);
            return TRUE;
        }
        if ((id==IDC_RAW_PREV || id==IDC_RAW_NEXT) && HIWORD(w)==BN_CLICKED) {
            if (id==IDC_RAW_NEXT) ++self->page_;
            else if (self->page_) --self->page_;
            self->raw_preview(false);
            return TRUE;
        }
    }
    switch (LOWORD(w)) {
    case IDC_EXPORT_TARGET: case IDC_EXPORT_SYMPTOM:
        if (HIWORD(w)==CBN_SELCHANGE) self->preview(true);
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
