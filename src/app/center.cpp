#include "app/center.hpp"
#include <strsafe.h>
#include "app/export_dialog.hpp"
#include "app/interaction.hpp"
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
    case CommitState::Unchanged:
        switch (e.clipboard) {
        case ClipboardError::ReadTimeout: return Msg::RecordTimeout;
        case ClipboardError::NoMath: return Msg::RecordNoMath;
        case ClipboardError::Protected: return Msg::RecordProtected;
        case ClipboardError::SourceDenied: return Msg::RecordFiltered;
        default: break;
        }
        if (processing_failed(e.clipboard)) return Msg::RecordFailed;
        if (e.clipboard==ClipboardError::None && e.profile && e.profile->issue) {
            switch (*e.profile->issue) {
            case ConvertCode::NoMath: case ConvertCode::AlreadyStructured: case ConvertCode::Cancelled: break;
            case ConvertCode::EngineError: case ConvertCode::InvalidStructure: return Msg::RecordFailed;
            default: return Msg::ReviewInput;
            }
        }
        return Msg::RecordSkipped;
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
    view.read_detail=e.read_detail;
    view.risk=e.risk;
    view.limited_restore=e.limited_restore;
    if (e.clipboard==ClipboardError::WpsFailed) return describe(view);
    if (const auto& p=e.profile) {
        view.formulas=p->inlines+p->displays-p->preserved;
        view.conversion={p->preserved,p->literal,p->route,{}};
        if (e.unicode_only) view.conversion.proof=SourceProof::UnicodeOnly;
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
    if (e.clipboard==ClipboardError::NeedsConfirmation)
        return tr(e.unicode_only ? Msg::UnicodeHint : Msg::ManualHint);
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
    if (e.decision_attempted) line+=L"\r\n"+message_text(Msg::DecisionTime,e.confirmation_ms);
    if (e.queue_ms>0) line+=L"\r\n"+message_text(Msg::QueueTime,e.queue_ms);
    if (e.read_detail!=ReadDetail::None)
        line+=L"\r\n"+message_text(Msg::ReaderReason,to_utf16(diagnostics::detail(e.read_detail)).value());
    if (e.relative_ms) line+=L"\r\n"+message_text(Msg::ElapsedFromStart,e.ordinal,*e.relative_ms);
    if (e.first_wps_issue) line+=L"\r\n"+message_text(Msg::WpsNote,e.first_wps_issue,e.wps_literal);
    auto us=[](const std::optional<long long>& t){return t?std::to_wstring(*t):L"—";};
    if (e.selection_us || e.prepare_us)
        line+=L"\r\n"+message_text(Msg::ExtraTimes,us(e.selection_us),us(e.load_us),us(e.render_us),
                                      us(e.validation_us),us(e.prepare_us));
    if (const auto& p=e.profile) {
        constexpr const wchar_t* structures[]{L"TeX",L"HTML + TeX",L"MathML",L"KaTeX",L"MathML + TeX"};
        const auto route=e.unicode_only ? tr(Msg::UnicodePath) : p->route==InputPath::Rich ? tr(Msg::Rich) :
            p->route==InputPath::Reflow ? tr(Msg::SimplePath) : L"Markdown";
        line+=L"\r\n"+message_text(Msg::TechRoute,p->html?L"Unicode + HTML":L"Unicode",
            structures[std::size_t(p->structure)],route);
    }
    return line;
}

namespace {
void enable(HWND h,int id,bool on) {
    const auto button=GetDlgItem(h,id);
    if (!!IsWindowEnabled(button)!=on) EnableWindow(button,on);
}
}

void DiagnosticsDialog::columns() {
    const auto header=ListView_GetHeader(list_);
    const bool initial=Header_GetItemCount(header)==0;
    int i=0;
    for (auto msg:{Msg::RecordTime,Msg::RecordMode,Msg::RecordState,Msg::RecordCount,Msg::RecordTotal}) {
        LVCOLUMNW col{};
        col.mask=LVCF_TEXT|LVCF_FMT|LVCF_SUBITEM;
        col.pszText=const_cast<wchar_t*>(tr(msg));
        col.fmt=i<3?LVCFMT_LEFT:LVCFMT_RIGHT;
        col.iSubItem=i;
        if (initial) ListView_InsertColumn(list_,i,&col);
        else ListView_SetColumn(list_,i,&col);
        ++i;
    }
    width_=0;
}

void DiagnosticsDialog::layout() {
    // Positions are in dialog units. Keep the list and the current selection
    // stationary when expanding details, including after a DPI change.
    const LONG shift=expanded_?94:0;
    RECT client{},outer{},size{0,0,366,220+shift};
    GetClientRect(window_,&client);
    GetWindowRect(window_,&outer);
    MapDialogRect(window_,&size);
    const auto height=outer.bottom-outer.top-client.bottom+size.bottom;
    MONITORINFO monitor{sizeof(monitor)};
    auto y=outer.top;
    if (GetMonitorInfoW(MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST),&monitor))
        y=std::max(monitor.rcWork.top,std::min(y,monitor.rcWork.bottom-height));
    SetWindowPos(window_,nullptr,outer.left,y,outer.right-outer.left,height,SWP_NOZORDER|SWP_NOACTIVATE);
    for (const int id:{IDC_RECORD_CLEAR,IDC_RECORD_EXPORT,IDOK}) {
        RECT r{0,194+shift,0,0};
        MapDialogRect(window_,&r);
        RECT pos{};
        const auto control=GetDlgItem(window_,id);
        GetWindowRect(control,&pos);
        MapWindowPoints(nullptr,window_,reinterpret_cast<POINT*>(&pos),2);
        SetWindowPos(control,nullptr,pos.left,r.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    }
    for (const int id:{IDC_RECORD_TECH_TEXT,IDC_TRACE_STATUS})
        ShowWindow(GetDlgItem(window_,id),expanded_?SW_SHOWNA:SW_HIDE);
    SetDlgItemTextW(window_,IDC_RECORD_TECH,tr(expanded_?Msg::RecordCollapse:Msg::RecordTech));
}

void DiagnosticsDialog::display(NMLVDISPINFOW& request) const noexcept {
    const auto& item=request.item;
    if (!(item.mask&LVIF_TEXT) || !item.pszText || item.cchTextMax<=0) return;
    const auto text=item.pszText;
    const auto size=static_cast<std::size_t>(item.cchTextMax);
    *text=0;
    const auto& entries=history_.entries();
    if (static_cast<std::size_t>(item.iItem)>=entries.size() || entries.front().id!=first_) return;
    const auto& row=entries[item.iItem];
    const auto& e=row.event;
    switch (item.iSubItem) {
    case 0: StringCchPrintfW(text,size,L"%02d:%02d:%02d",row.local.wHour,row.local.wMinute,row.local.wSecond); break;
    case 1: StringCchCopyW(text,size,tr(mode_label(e.mode))); break;
    case 2: StringCchCopyW(text,size,tr(state_label(e))); break;
    case 3:
        if (const auto& p=e.profile;p && p->published_candidate)
            StringCchPrintfW(text,size,L"%zu",static_cast<std::size_t>(p->inlines+p->displays+p->literal));
        else StringCchCopyW(text,size,L"—");
        break;
    case 4: StringCchPrintfW(text,size,L"%lld ms",e.total_ms); break;
    }
}

std::vector<Event> DiagnosticsDialog::selected() const {
    std::vector<Event> events;
    const auto& rows=history_.entries();
    if (rows.empty() || rows.front().id!=first_) return events;
    events.reserve(ListView_GetSelectedCount(list_));
    for (int i=ListView_GetNextItem(list_,-1,LVNI_SELECTED);i>=0;i=ListView_GetNextItem(list_,i,LVNI_SELECTED))
        if (static_cast<std::size_t>(i)<rows.size()) events.push_back(rows[i].event);
    return events;
}

void DiagnosticsDialog::selection() {
    if (syncing_) return;
    const auto count=ListView_GetSelectedCount(list_);
    enable(window_,IDC_RECORD_EXPORT,count || history_.session());
    const auto& entries=history_.entries();
    std::wstring line,details;
    const int index=count==1?ListView_GetNextItem(list_,-1,LVNI_SELECTED):-1;
    if (count>1) line=message_text(Msg::RecordChosen,count);
    else if (static_cast<std::size_t>(index)<entries.size() && entries.front().id==first_) {
        const auto& e=entries[index].event;
        line=explanation(e);
        const auto tip=advice(e);
        if (!tip.empty()) line+=L"\r\n"+tip;
        if (expanded_) details=timing_text(e)+L"\r\n"+technical(e);
    } else line=tr(entries.empty()?Msg::RecordEmpty:Msg::RecordSelect);
    SetDlgItemTextW(window_,IDC_RECORD_INFO,line.c_str());
    if (expanded_) SetDlgItemTextW(window_,IDC_RECORD_TECH_TEXT,details.c_str());
}

void DiagnosticsDialog::translate() {
    if (!window_) return;
    SetWindowTextW(window_,tr(Msg::Center));
    SetDlgItemTextW(window_,IDC_RECORD_CLEAR,tr(Msg::RecordClear));
    SetDlgItemTextW(window_,IDC_RECORD_EXPORT,tr(Msg::Export));
    SetDlgItemTextW(window_,IDC_RECORD_TECH,tr(expanded_?Msg::RecordCollapse:Msg::RecordTech));
    SetDlgItemTextW(window_,IDOK,tr(Msg::Close));
    columns();
    remaining_=-1;
    activity_.reset();
    capture_status_.reset();
    refresh();
    InvalidateRect(list_,nullptr,FALSE);
}

void DiagnosticsDialog::capture_status(Clock::time_point now,bool recording) {
    using State=diagnostics::CaptureSession::State;
    if (capture_) capture_->poll(now);
    const auto state=capture_?capture_->state():State::Idle;
    const auto left=capture_ && (capture_->watching() || state==State::Ready)?
        std::chrono::ceil<std::chrono::seconds>(capture_->deadline()-now).count():0;
    const bool skip=history_.activity.skip_pending && capture_ && !capture_->active();
    const CaptureStatus current{state,left,skip,history_.activity.paused,recording,
                                history_.activity.scope_invalid,capture_?capture_->rejected():nullptr};
    if (capture_status_==current) return;
    const bool buttons=!capture_status_ || capture_status_->state!=state ||
        capture_status_->skip!=skip || capture_status_->paused!=current.paused ||
        capture_status_->scope_invalid!=current.scope_invalid;
    capture_status_=current;
    const bool ready=state==State::Ready,active=capture_ && capture_->active();
    if (buttons) {
        const auto action=ready?Msg::CaptureReview:active?Msg::CaptureCancel:Msg::CaptureStart;
        SetDlgItemTextW(window_,IDC_CAPTURE_ACTION,tr(action));
        enable(window_,IDC_CAPTURE_ACTION,active || (capture_ && arm_ && !current.paused && !skip && !current.scope_invalid));
        SetDlgItemTextW(window_,IDC_CAPTURE_DISCARD,tr(Msg::CaptureDiscard));
        ShowWindow(GetDlgItem(window_,IDC_CAPTURE_DISCARD),ready?SW_SHOWNA:SW_HIDE);
        RECT r{10,29,ready?268L:356L,51};
        MapDialogRect(window_,&r);
        MoveWindow(GetDlgItem(window_,IDC_RECORD_HELP),r.left,r.top,r.right-r.left,r.bottom-r.top,TRUE);
    }
    std::wstring info;
    switch (state) {
    case State::Ready: {
        const auto data=capture_->original(now);
        if (!data) return;
        std::size_t bytes{};
        for (const auto& item:data->files) if (item) bytes+=item->size();
        info=message_text(Msg::CaptureReady,(bytes+1023)/1024,left);
        break;
    }
    case State::Waiting: info=message_text(Msg::CaptureWait,left);break;
    case State::Selected: info=message_text(Msg::CaptureSelected,left);break;
    case State::Running: info=tr(Msg::CaptureWorking);break;
    case State::Expired: info=tr(Msg::CaptureExpired);break;
    case State::Rejected: {
        const std::string_view why=capture_->rejected();
        const std::wstring reason=why=="protected"?tr(Msg::Protected):
            why=="source-denied"?tr(Msg::Denied):why=="cancelled"?tr(Msg::Cancelled):
            why=="read-timeout"?tr(Msg::ReadTimeout):to_utf16(why).value();
        info=message_text(Msg::CaptureReject,reason);
        break;
    }
    default: info=tr(recording?Msg::RecordPrivacy:Msg::RecordStopped);break;
    }
    if (current.scope_invalid && !active) info=tr(Msg::ReviewScope);
    SetDlgItemTextW(window_,IDC_RECORD_HELP,skip?tr(Msg::SkipCapture):info.c_str());
}

void DiagnosticsDialog::trace() {
    if (!expanded_) return;
    const auto& a=history_.activity;
    if (activity_==a && session_==history_.session()) return;
    activity_=a;
    session_=history_.session();
    const auto status=message_text(Msg::MonitorStatus,tr(mode_label(a.mode)),
        tr(a.paused?Msg::Paused:a.listener_failed?Msg::ListenFailed:a.listening?Msg::Listening:Msg::NotListening),
        tr(a.reader_online?Msg::ReaderRunning:Msg::ReaderIdle));
    SetDlgItemTextW(window_,IDC_TRACE_STATUS,session_?
        message_text(Msg::TraceState,status,a.notifications,a.ignored,a.submitted,a.replaced,a.completed).c_str():status.c_str());
}

void DiagnosticsDialog::sync_rows() {
    const auto& rows=history_.entries();
    const auto start=rows.empty()?0:rows.front().id;
    const auto count=static_cast<int>(rows.size());
    if (start==first_ && rows_==count && width_) return;
    // History is a contiguous ordinal range. Only an evicted prefix changes
    // existing indices. Never transfer a selection to the replacement row.
    const bool shifted=rows_ && start!=first_;
    const bool initial=!width_;
    const auto removed=shifted && count && start>=first_?std::min<std::uint64_t>(start-first_,rows_):0;
    const auto delta=static_cast<int>(removed);
    const bool first_batch=!rows_ && count;
    syncing_=true;
    if (shifted) {
        const int focus=ListView_GetNextItem(list_,-1,LVNI_FOCUSED);
        const auto top=ListView_GetTopIndex(list_);
        std::array<int,diagnostics::History::capacity> keep{};
        int n=0;
        for (int i=ListView_GetNextItem(list_,-1,LVNI_SELECTED);i>=0;i=ListView_GetNextItem(list_,i,LVNI_SELECTED))
            if (i>=delta && i-delta<count) keep[n++]=i-delta;
        const auto mark=ListView_GetSelectionMark(list_);
        if (focus>=0 || ListView_GetSelectedCount(list_))
            ListView_SetItemState(list_,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
        for (int i=0;i<n;++i) ListView_SetItemState(list_,keep[i],LVIS_SELECTED,LVIS_SELECTED);
        if (focus>=delta && focus-delta<count) ListView_SetItemState(list_,focus-delta,LVIS_FOCUSED,LVIS_FOCUSED);
        if (mark>=0) ListView_SetSelectionMark(list_,mark>=delta && mark-delta<count?mark-delta:-1);
        if (top>0 && delta>0) {
            RECT row{};
            if (ListView_GetItemRect(list_,0,&row,LVIR_BOUNDS))
                ListView_Scroll(list_,0,-std::min(top,delta)*(row.bottom-row.top));
        }
    }
    first_=start;
    if (rows_!=count) {
        rows_=count;
        ListView_SetItemCountEx(list_,count,LVSICF_NOINVALIDATEALL|LVSICF_NOSCROLL);
    }
    if (shifted) InvalidateRect(list_,nullptr,FALSE);
    RECT client{};
    GetClientRect(list_,&client);
    if (client.right && width_!=client.right) {
        width_=client.right;
        constexpr int edges[]{0,18,33,68,83,100};
        for (int i=0;i<5;++i)
            ListView_SetColumnWidth(list_,i,width_*edges[i+1]/100-width_*edges[i]/100);
    }
    if (first_batch) {
        ListView_SetItemState(list_,count-1,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
        ListView_SetSelectionMark(list_,count-1);
        ListView_EnsureVisible(list_,count-1,FALSE);
    }
    syncing_=false;
    if (initial || shifted || first_batch) selection();
}

void DiagnosticsDialog::refresh() {
    if (!window_) return;
    const auto now=Clock::now();
    history_.expire(now);
    const auto left=history_.remaining(now).count();
    const auto count=history_.entries().size();
    if (left!=remaining_ || static_cast<int>(count)!=rows_) {
        const auto label=left ? message_text(Msg::RecordActive,std::format(L"{:02}:{:02}",left/60,left%60),count)
                              : message_text(Msg::RecordIdle,count);
        SetDlgItemTextW(window_,IDC_RECORD_STATUS,label.c_str());
        if (remaining_<0 || !!left!=!!remaining_)
            SetDlgItemTextW(window_,IDC_RECORD_TOGGLE,tr(left?Msg::RecordStop:Msg::RecordStart));
        remaining_=left;
    }
    capture_status(now,left>0);
    trace();
    sync_rows();
    enable(window_,IDC_RECORD_CLEAR,count || history_.activity.available() || (capture_ && capture_->active()));
    enable(window_,IDC_RECORD_EXPORT,history_.session() || ListView_GetSelectedCount(list_)!=0);
}

INT_PTR CALLBACK DiagnosticsDialog::dispatch(HWND hwnd,UINT message,WPARAM w,LPARAM l) noexcept try {
    auto* self=reinterpret_cast<DiagnosticsDialog*>(GetWindowLongPtrW(hwnd,DWLP_USER));
    if (message==WM_INITDIALOG) {
        self=reinterpret_cast<DiagnosticsDialog*>(l);
        self->window_=hwnd;
        self->list_=GetDlgItem(hwnd,IDC_RECORD_LIST);
        self->first_=0;
        self->rows_=0;
        self->expanded_=self->syncing_=false;
        SetWindowLongPtrW(hwnd,DWLP_USER,l);
        ListView_SetExtendedListViewStyle(self->list_,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
        ui::attach(hwnd,IDD_CENTER);
        self->translate();
        return TRUE;
    }
    if (!self) return FALSE;
    if (message==WM_NCDESTROY) self->window_=self->list_=nullptr;
    if (message==WM_NOTIFY && reinterpret_cast<NMHDR*>(l)->hwndFrom==self->list_) {
        const auto& n=*reinterpret_cast<const NMHDR*>(l);
        if (n.code==LVN_GETDISPINFOW) self->display(*reinterpret_cast<NMLVDISPINFOW*>(l));
        if (n.code==LVN_ODSTATECHANGED) self->selection();
        if (n.code==LVN_ITEMCHANGED) {
            const auto& change=*reinterpret_cast<const NMLISTVIEW*>(l);
            if ((change.uNewState^change.uOldState)&LVIS_SELECTED) self->selection();
        }
    }
    if (message==WM_DPICHANGED) {
        self->width_=0;
        PostMessageW(hwnd,WM_APP+1,0,0);
    }
    if (message==WM_APP+1) { self->sync_rows(); return TRUE; }
    if (message==WM_CLOSE || (message==WM_COMMAND && (LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL))) {
        DestroyWindow(hwnd);
        return TRUE;
    }
    if (message!=WM_COMMAND) return FALSE;
    auto& log=self->history_;
    const auto now=Clock::now();
    switch (LOWORD(w)) {
    case IDC_RECORD_TECH:
        self->expanded_=!self->expanded_;
        self->layout();
        self->selection();
        break;
    case IDC_RECORD_TOGGLE: if (log.active(now)) log.stop(); else log.start(now); break;
    case IDC_RECORD_CLEAR: {
        ui::ShortcutScope blocked;
        if (MessageBoxW(hwnd,tr(Msg::ConfirmClear),tr(Msg::Center),MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON2)==IDOK) {
            log.clear(Clock::now());
            if (self->capture_) self->capture_->discard();
        }
        break;
    }
    case IDC_CAPTURE_DISCARD:
        if (self->capture_) self->capture_->discard();
        break;
    case IDC_CAPTURE_ACTION: {
        auto* capture=self->capture_;
        if (!capture) break;
        capture->poll(now);
        if (capture->state()==diagnostics::CaptureSession::State::Ready) {
            ExportDialog(*capture).show(hwnd);
        } else if (capture->active()) {
            capture->discard();
        } else if (self->arm_ && !capture->active() && !log.activity.skip_pending && !log.activity.scope_invalid) {
            ui::ShortcutScope blocked;
            if (MessageBoxW(hwnd,tr(Msg::CapturePrompt),tr(Msg::CaptureTitle),
                    MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)==IDYES && !self->arm_())
                MessageBoxW(hwnd,tr(Msg::CapturePromptFail),tr(Msg::CaptureTitle),MB_OK|MB_ICONWARNING);
        }
        break;
    }
    case IDC_RECORD_EXPORT: {
        self->refresh();
        auto chosen=self->selected();
        if (log.session()) ExportDialog(std::move(chosen),log.activity).show(hwnd);
        else if (!chosen.empty()) ExportDialog(std::move(chosen)).show(hwnd);
        break;
    }
    default: return FALSE;
    }
    self->refresh();
    return TRUE;
} catch (...) { DestroyWindow(hwnd); return TRUE; }
} // namespace texhop
