#include "app/center.hpp"
#include "app/export_dialog.hpp"
#include "app/result.hpp"
#include "core/unicode.hpp"
#include "ids.h"
#include "app/theme.hpp"
#include <algorithm>

namespace texhop {
namespace {
using diagnostics::Event;
Msg mode_label(Mode mode) {
    switch (mode) {
    case Mode::Once: return Msg::Once;
    case Mode::Auto: return Msg::Auto;
    case Mode::Restore: return Msg::RecordRestore;
    default: return Msg::Manual;
    }
}
Msg state_label(const Event& e) {
    switch(e.state) {
    case CommitState::Published:
        return (e.profile && e.profile->literal) || e.wps_literal || e.clipboard==ClipboardError::WpsFailed
            ? Msg::RecordPartial : Msg::RecordOK;
    case CommitState::Restored: return Msg::RecordRestored;
    case CommitState::Unchanged: return processing_failed(e.clipboard) ? Msg::RecordFailed : Msg::RecordSkipped;
    default: return Msg::RecordFailed;
    }
}

std::wstring explanation(const Event& e) {
    Report view;
    view.commit.state=e.state;
    view.commit.error=e.clipboard;
    view.commit.has_wps=e.wps_published;
    view.commit.has_wpp=e.wpp_published;
    view.wps_requested=e.wps_requested;
    view.wpp_requested=e.wpp_requested;
    view.mode=e.mode;
    view.risk=e.risk;
    view.limited_restore=e.limited_restore;
    if (e.clipboard==ClipboardError::WpsFailed) return describe(view);
    if (const auto& p=e.profile) {
        view.formulas=p->inlines+p->displays-p->preserved;
        view.conversion={p->preserved,p->literal,p->route,{}};
        view.conversion.wps_count=e.wps_count;
        view.conversion.wps_literal=e.wps_literal;
        if (p->issue) {
            ConvertReason issue{*p->issue,{},{},p->conflict};
            if (p->first) issue.formula_number=p->first;
            if (e.state==CommitState::Published)
                return conversion_line(view,true)+L" · "+problem_text(issue);
            if (!e.write_ms && e.clipboard==ClipboardError::None) view.conversion_error=issue;
        }
    }
    return describe(view);
}
}

std::wstring advice(const Event& e) {
    if (e.clipboard==ClipboardError::NeedsConfirmation) return tr(Msg::ManualHint);
    if (e.limited_restore) return tr(Msg::BackupLimits);
    if (e.clipboard==ClipboardError::TooLarge) return tr(Msg::AdviseLimit);
    if (e.clipboard==ClipboardError::SourceDenied) return tr(Msg::AdviseScope);
    if (e.clipboard!=ClipboardError::None || e.mode==Mode::Restore) return {};
    if (e.profile && e.profile->issue) {
        switch (*e.profile->issue) {
        case ConvertCode::SourceMismatch: return tr(Msg::AdviseSource);
        case ConvertCode::LimitExceeded: return tr(Msg::AdviseLimit);
        case ConvertCode::UnclosedDelimiter: case ConvertCode::ParseFailed:
        case ConvertCode::ForbiddenCommand: return tr(Msg::AdviseSyntax);
        case ConvertCode::UnsupportedRich: case ConvertCode::InvalidStructure: return tr(Msg::AdviseSelection);
        default: break;
        }
    }
    return e.state==CommitState::Published ? tr(Msg::AdvisePaste) : L"";
}
std::wstring timing_text(const Event& e) {
    auto ms=[](std::optional<long long> v) { return v ? std::to_wstring(*v) : L"—"; };
    auto line=message_text(Msg::Timing,e.total_ms,ms(e.read_ms),ms(e.convert_ms),ms(e.write_ms));
    if (e.read_retries || e.write_retries)
        line+=L"\r\n"+message_text(Msg::Retries,e.read_retries,e.write_retries);
    return line;
}
std::wstring technical(const Event& e) {
    const auto issue=e.profile ? e.profile->issue : std::nullopt;
    auto line=message_text(Msg::TechCodes,to_utf16(diagnostics::stage(e)).value(),
        to_utf16(diagnostics::reason(e.clipboard)).value(),
        issue ? to_utf16(inspection::label(*issue)).value() : L"—");
    if (e.startup)
        line+=L"\r\n"+message_text(Msg::StartupTimesLabel,e.startup->config_ms,e.startup->shell_ms,e.startup->ready_ms);
    if (e.reader_restarted) line+=std::wstring(L"\r\n")+tr(Msg::ReaderRestarted);
    if (e.confirmation_ms) line+=L"\r\n"+message_text(Msg::DecisionTime,e.confirmation_ms);
    if (e.queue_ms>0) line+=L"\r\n"+message_text(Msg::QueueTime,e.queue_ms);
    if (const auto& p=e.profile) {
        constexpr const wchar_t* structures[]{L"TeX",L"HTML + TeX",L"MathML",L"KaTeX",L"MathML + TeX"};
        const auto route=p->route==InputPath::Rich ? tr(Msg::Rich) :
            p->route==InputPath::Reflow ? tr(Msg::SimplePath) : L"Markdown";
        line+=L"\r\n"+message_text(Msg::TechRoute,p->html?L"Unicode + HTML":L"Unicode",
            structures[std::size_t(p->structure)],route);
    }
    return line;
}

std::vector<Event> DiagnosticsDialog::selected() const {
    std::vector<Event> events;
    const auto list=GetDlgItem(window_,IDC_RECORD_LIST);
    const int count=static_cast<int>(SendMessageW(list,LB_GETCOUNT,0,0));
    const auto& rows=history_.entries();
    for (int i=0;i<count;++i) if (SendMessageW(list,LB_GETSEL,i,0)>0) {
        auto id=static_cast<std::uint64_t>(SendMessageW(list,LB_GETITEMDATA,i,0));
        const auto it=std::ranges::find(rows,id,&diagnostics::Entry::id);
        if (it!=rows.end()) events.push_back(it->event);
    }
    return events;
}

void DiagnosticsDialog::selection() {
    const auto chosen=selected();
    EnableWindow(GetDlgItem(window_,IDC_RECORD_EXPORT),!chosen.empty());
    std::wstring line;
    if (chosen.empty()) line=tr(history_.entries().empty()?Msg::RecordEmpty:Msg::RecordSelect);
    else if (chosen.size()>1) line=message_text(Msg::RecordChosen,chosen.size());
    else {
        const auto& e=chosen.front();
        line=explanation(e)+L"\r\n"+timing_text(e)+L"\r\n"+technical(e);
        const auto tip=advice(e);
        if (!tip.empty()) line+=L"\r\n"+tip;
    }
    SetDlgItemTextW(window_,IDC_RECORD_INFO,line.c_str());
}
void DiagnosticsDialog::translate() {
    auto hwnd=window_;
    if (!hwnd) return;
    SetWindowTextW(hwnd,tr(Msg::Center));
    SetDlgItemTextW(hwnd,IDC_RECORD_HELP,tr(Msg::RecordPrivacy));
    SetDlgItemTextW(hwnd,IDC_RECORD_CLEAR,tr(Msg::RecordClear));
    SetDlgItemTextW(hwnd,IDC_RECORD_EXPORT,tr(Msg::Export));
    SetDlgItemTextW(hwnd,IDOK,tr(Msg::Close));
    for (auto [id,key] : {std::pair{IDC_RECORD_TIME,Msg::RecordTime},{IDC_RECORD_MODE,Msg::RecordMode},
        {IDC_RECORD_STATE,Msg::RecordState},{IDC_RECORD_COUNT,Msg::RecordCount},{IDC_RECORD_TOTAL,Msg::RecordTotal}})
        SetDlgItemTextW(hwnd,id,tr(key));
    auto list=GetDlgItem(hwnd,IDC_RECORD_LIST);
    std::vector<LRESULT> selected_ids;
    for (int i=0;i<SendMessageW(list,LB_GETCOUNT,0,0);++i)
        if (SendMessageW(list,LB_GETSEL,i,0)>0)
            selected_ids.push_back(SendMessageW(list,LB_GETITEMDATA,i,0));
    SendMessageW(list,LB_RESETCONTENT,0,0);
    refresh();
    for (int i=0;i<SendMessageW(list,LB_GETCOUNT,0,0);++i)
        if (std::ranges::find(selected_ids,SendMessageW(list,LB_GETITEMDATA,i,0))!=selected_ids.end())
            SendMessageW(list,LB_SETSEL,TRUE,i);
    selection();
}
void DiagnosticsDialog::refresh() {
    if (!window_) return;
    const auto now=Clock::now();
    history_.expire(now);
    const auto& entries=history_.entries();
    const auto left=history_.remaining(now).count();
    const auto time=std::format(L"{:02}:{:02}",left/60,left%60);
    const auto label=left ? message_text(Msg::RecordActive,time,entries.size()) :
        message_text(Msg::RecordIdle,entries.size());
    SetDlgItemTextW(window_,IDC_RECORD_STATUS,label.c_str());
    SetDlgItemTextW(window_,IDC_RECORD_TOGGLE,tr(left?Msg::RecordStop:Msg::RecordStart));
    EnableWindow(GetDlgItem(window_,IDC_RECORD_CLEAR),!entries.empty());
    const auto list=GetDlgItem(window_,IDC_RECORD_LIST);
    // Remove expired rows in place so a new copy never changes the selection.
    auto count=SendMessageW(list,LB_GETCOUNT,0,0);
    bool changed=false;
    while (count>0 && (entries.empty() ||
        static_cast<std::uint64_t>(SendMessageW(list,LB_GETITEMDATA,0,0))!=entries.front().id)) {
        count=SendMessageW(list,LB_DELETESTRING,0,0);
        changed=true;
    }
    for (auto i=static_cast<std::size_t>(count);i<entries.size();++i) {
        const auto& [id,stamp,local,event]=entries[i];
        const auto& p=event.profile;
        const auto n=p && p->published_candidate ? std::to_wstring(p->inlines+p->displays+p->literal) : L"—";
        const auto name=std::format(L"{:02}:{:02}:{:02}\t{}\t{}\t{}\t{} ms",local.wHour,local.wMinute,
            local.wSecond,tr(mode_label(event.mode)),tr(state_label(event)),n,event.total_ms);
        const auto index=SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
        if (index<0) break;
        SendMessageW(list,LB_SETITEMDATA,index,static_cast<LPARAM>(id));
        changed=true;
    }
    if (changed) selection();
}

INT_PTR CALLBACK DiagnosticsDialog::dispatch(HWND hwnd,UINT message,WPARAM w,LPARAM l) noexcept try {
    auto* self=reinterpret_cast<DiagnosticsDialog*>(GetWindowLongPtrW(hwnd,DWLP_USER));
    if (message==WM_INITDIALOG) {
        self=reinterpret_cast<DiagnosticsDialog*>(l);
        self->window_=hwnd;
        SetWindowLongPtrW(hwnd,DWLP_USER,l);
        self->translate();
        const int tabs[]{60,117,237,297};
        SendDlgItemMessageW(hwnd,IDC_RECORD_LIST,LB_SETTABSTOPS,4,reinterpret_cast<LPARAM>(tabs));
        if (!SetTimer(hwnd,1,1000,nullptr)) { DestroyWindow(hwnd); return TRUE; }
        ui::attach(hwnd,IDD_CENTER);
        self->refresh();
        self->selection();
        return TRUE;
    }
    if (!self) return FALSE;
    if (message==WM_NCDESTROY) self->window_=nullptr;
    if (message==WM_TIMER) { self->refresh(); return TRUE; }
    if (message==WM_CLOSE || (message==WM_COMMAND && (LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL))) {
        DestroyWindow(hwnd);
        return TRUE;
    }
    if (message!=WM_COMMAND) return FALSE;
    auto& log=self->history_;
    const auto now=Clock::now();
    switch (LOWORD(w)) {
    case IDC_RECORD_TOGGLE: if (log.active(now)) log.stop(); else log.start(now); break;
    case IDC_RECORD_CLEAR: log.clear(now); break;
    case IDC_RECORD_EXPORT: {
        self->refresh();
        auto chosen=self->selected();
        if (!chosen.empty()) ExportDialog(std::move(chosen)).show(hwnd);
        break;
    }
    case IDC_RECORD_LIST: if (HIWORD(w)==LBN_SELCHANGE) self->selection(); break;
    default: return FALSE;
    }
    self->refresh();
    return TRUE;
} catch (...) { DestroyWindow(hwnd); return TRUE; }
} // namespace texhop
