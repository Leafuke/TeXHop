#include "app/settings.hpp"
#include "app/theme.hpp"
#include "app/interaction.hpp"
#include <commdlg.h>
#include <tlhelp32.h>
#include <wil/resource.h>
#include <algorithm>
#include <set>
#include <utility>

namespace texhop {
static_assert(IDC_HOTKEY5-IDC_HOTKEY1+1==shortcut_count && IDC_CLEAR5-IDC_CLEAR1+1==shortcut_count);
namespace {
// The native hotkey field uses the Windows language for its empty value.
// Draw inactive fields in the active palette. Keep editing in the native control.
LRESULT CALLBACK hotkey_hint(HWND field, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if (msg==WM_SETFOCUS) ui::editing_key=field;
    if ((msg==WM_KILLFOCUS || msg==WM_NCDESTROY) && ui::editing_key==field) {
        ui::discard_shortcuts();
        ui::editing_key=nullptr;
    }
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(field,hotkey_hint,id);
    if ((msg==WM_PAINT || msg==WM_PRINTCLIENT) && GetFocus()!=field) {
        const auto key=static_cast<WORD>(SendMessageW(field,HKM_GETHOTKEY,0,0));
        const auto colors=ui::colors(GetParent(field));
        PAINTSTRUCT ps{};
        auto dc=msg==WM_PAINT ? BeginPaint(field,&ps) : reinterpret_cast<HDC>(w);
        if (dc) {
            const int state=SaveDC(dc);
            RECT rect{};
            GetClientRect(field,&rect);
            SetDCBrushColor(dc,colors.surface);
            FillRect(dc,&rect,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(field,WM_GETFONT,0,0)));
            SetTextColor(dc,key?colors.ink:colors.secondary);
            SetBkMode(dc,TRANSPARENT);
            rect.left+=MulDiv(3,GetDpiForWindow(field),96);
            const auto label=key?shortcut_name(key):tr(Msg::NotSet);
            DrawTextW(dc,label.c_str(),-1,&rect,DT_LEFT|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            RestoreDC(dc,state);
        }
        if (msg==WM_PAINT) EndPaint(field,&ps);
        return 0;
    }
    const auto result=DefSubclassProc(field,msg,w,l);
    if (msg==WM_KILLFOCUS || msg==WM_SETFOCUS || msg==HKM_SETHOTKEY)
        InvalidateRect(field,nullptr,TRUE);
    return result;
}
}

SettingsDialog::SettingsDialog(Preferences current, Login login, Actions actions, ProfileReview review)
    : saved_(current), draft_(std::move(current)), login_(login), actions_(std::move(actions)),
      appearance_(ui::appearance), review_(review) {}

void SettingsDialog::sync_automatic(bool enabled, bool saved) {
    draft_.automatic=saved_.automatic=enabled;
    retry_save_=!saved;
    if (hwnd_) {
        CheckDlgButton(sheet(IDD_GENERAL),IDC_AUTO,enabled ? BST_CHECKED : BST_UNCHECKED);
        update_apply();
    }
}

Keys SettingsDialog::keys() const {
    auto current=draft_.keys;
    if (const auto page=sheet(IDD_HOTKEYS))
        for (int i=0;i<shortcut_count;++i)
            current[i]=static_cast<WORD>(SendDlgItemMessageW(page,IDC_HOTKEY1+i,HKM_GETHOTKEY,0,0));
    return current;
}

bool SettingsDialog::reviewed() const noexcept {
    return review_!=ProfileReview::None && sheet(IDD_SOURCES) &&
        IsDlgButtonChecked(sheet(IDD_SOURCES),IDC_REVIEW_PROFILE)==BST_CHECKED;
}

bool SettingsDialog::dirty() const {
    if (!hwnd_) return false;
    const auto general=sheet(IDD_GENERAL);
    return reviewed() || login_touched_ || skip_cleared_ || appearance_!=ui::appearance ||
        draft_.scope!=saved_.scope || draft_.excluded!=saved_.excluded || draft_.included!=saved_.included ||
        (IsDlgButtonChecked(general,IDC_WPP)==BST_CHECKED)!=saved_.wpp ||
        (IsDlgButtonChecked(general,IDC_WPS)==BST_CHECKED)!=saved_.wps ||
        (IsDlgButtonChecked(general,IDC_AUTO)==BST_CHECKED)!=saved_.automatic ||
        SendDlgItemMessageW(general,IDC_LANGUAGE,CB_GETCURSEL,0,0)!=static_cast<int>(language) ||
        keys()!=saved_.keys;
}

void SettingsDialog::update_apply() const {
    const auto apply=GetDlgItem(hwnd_,IDC_APPLY);
    // A failed registration or mode write can be retried as-is.
    // It is not an unsaved edit and should not prompt on exit.
    const bool saving=login_change_.has_value();
    const auto enable=!saving && (retry_save_ || dirty());
    EnableWindow(GetDlgItem(hwnd_,IDOK),!saving);
    if (enable!=!!IsWindowEnabled(apply)) {
        if (!enable && GetFocus()==apply) SendMessageW(hwnd_,WM_NEXTDLGCTL,reinterpret_cast<WPARAM>(GetDlgItem(hwnd_,IDOK)),TRUE);
        EnableWindow(apply,enable);
    }
}

INT_PTR CALLBACK SettingsDialog::page_proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) noexcept {
    if (msg==WM_COMMAND) return SendMessageW(GetParent(hwnd),msg,w,l);
    return FALSE;
}

INT_PTR CALLBACK SettingsDialog::dispatch(HWND hwnd, UINT msg, WPARAM w, LPARAM l) noexcept try {
    auto* self=reinterpret_cast<SettingsDialog*>(msg==WM_INITDIALOG ? l : GetWindowLongPtrW(hwnd,DWLP_USER));
    if (!self) return FALSE;
    // An STA call may re-enter the tray, close this dialog and open another
    // one. Keep the dispatched instance alive until this stack unwinds.
    [[maybe_unused]] const auto lifetime=self->weak_from_this().lock();
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(hwnd,DWLP_USER,l);
        self->hwnd_=hwnd;
        self->init();
        return TRUE;
    }
    if (msg==WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd,DWLP_USER,0);
        self->login_change_.reset();
        self->hwnd_=nullptr;
        self->pages_={};
        self->startup_.cancel();
        return FALSE;
    }
    if (self->startup_.handles(msg,w)) {
        if (const auto result=self->startup_.receive(msg,w);result && self->hwnd_==hwnd)
            self->finish_login(*result);
        return TRUE;
    }
    if (msg==WM_CLOSE) { DestroyWindow(hwnd); return TRUE; }
    if (msg==WM_SIZE && self->sheet(self->page_)) self->layout();
    if (msg==WM_NOTIFY) {
        const auto& n=*reinterpret_cast<NMHDR*>(l);
        if (n.idFrom==IDC_SETTINGS_TABS && n.code==TCN_SELCHANGE) {
            self->page(IDD_GENERAL+TabCtrl_GetCurSel(n.hwndFrom));
            return TRUE;
        }
    }
    if (msg==WM_COMMAND && self->command(LOWORD(w),HIWORD(w))) {
        if (self->hwnd_) self->update_apply();
        return TRUE;
    }
    return FALSE;
} catch (...) { DestroyWindow(hwnd); return TRUE; }

bool SettingsDialog::navigate(const MSG& msg) {
    if (!hwnd_ || (msg.message!=WM_KEYDOWN && msg.message!=WM_SYSKEYDOWN) ||
        GetAncestor(msg.hwnd,GA_ROOT)!=hwnd_ || ui::editing_key) return false;
    int index=-1;
    if (msg.message==WM_KEYDOWN && msg.wParam==VK_TAB && GetKeyState(VK_CONTROL)<0)
        index=(page_-IDD_GENERAL+(GetKeyState(VK_SHIFT)<0?3:1))%4;
    if (msg.message==WM_SYSKEYDOWN && GetKeyState(VK_MENU)<0) {
        constexpr std::wstring_view access=L"GPSK";
        const auto pos=access.find(static_cast<wchar_t>(msg.wParam));
        if (pos!=access.npos) index=static_cast<int>(pos);
    }
    if (index<0) return false;
    const auto tabs=GetDlgItem(hwnd_,IDC_SETTINGS_TABS);
    SetFocus(tabs);
    TabCtrl_SetCurSel(tabs,index);
    NMHDR change{tabs,IDC_SETTINGS_TABS,TCN_SELCHANGE};
    SendMessageW(hwnd_,WM_NOTIFY,IDC_SETTINGS_TABS,reinterpret_cast<LPARAM>(&change));
    return true;
}

void SettingsDialog::init() {
    ui::attach(hwnd_,IDD_SETTINGS);
    translate();
    page(IDD_GENERAL);
    if (review_!=ProfileReview::None) page(IDD_SOURCES);
    if (actions_.begin_login) start_login({},false);
    update_apply();
}

void SettingsDialog::translate() {
    SetWindowTextW(hwnd_,tr(Msg::SettingsTitle));
    SetDlgItemTextW(hwnd_,IDOK,tr(Msg::OK));
    SetDlgItemTextW(hwnd_,IDCANCEL,tr(Msg::Cancel));
    SetDlgItemTextW(hwnd_,IDC_APPLY,tr(Msg::Apply));
    const auto tabs=GetDlgItem(hwnd_,IDC_SETTINGS_TABS);
    constexpr Msg names[]{Msg::GeneralTitle,Msg::StyleTitle,Msg::AppsTitle,Msg::KeysTitle};
    for (int i=0;i<4;++i) {
        TCITEMW item{};
        item.mask=TCIF_TEXT;
        item.pszText=const_cast<wchar_t*>(tr(names[i]));
        if (TabCtrl_GetItemCount(tabs)<=i) TabCtrl_InsertItem(tabs,i,&item);
        else TabCtrl_SetItem(tabs,i,&item);
        if (sheet(IDD_GENERAL+i)) translate_page(IDD_GENERAL+i);
    }
}

void SettingsDialog::translate_page(int id) {
    const auto h=sheet(id);
    auto labels=[&](std::initializer_list<std::pair<int,Msg>> fields) {
        for (const auto& [key,text]:fields) SetDlgItemTextW(h,key,tr(text));
    };
    auto combo=[&](int key,std::initializer_list<const wchar_t*> values,int selected) {
        SendDlgItemMessageW(h,key,CB_RESETCONTENT,0,0);
        for (const auto text:values) SendDlgItemMessageW(h,key,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text));
        SendDlgItemMessageW(h,key,CB_SETCURSEL,selected,0);
    };
    switch (id) {
    case IDD_GENERAL:
        labels({{IDC_START_GROUP,Msg::StartGroup},{IDC_WPS_GROUP,Msg::Compatibility},
            {IDC_WPS,Msg::EnableWps},{IDC_WPP,Msg::EnableWpp},{IDC_WPS_HINT,Msg::WpsHint},
            {IDC_AUTO,Msg::EnableAuto},{IDC_LOGIN,Msg::Login},{IDC_REPAIR,Msg::Repair},{IDC_LANGUAGE_LABEL,Msg::Language}});
        combo(IDC_LANGUAGE,{tr(Msg::Follow),L"简体中文",L"English"},int(language));
        show_login();
        break;
    case IDD_APPEARANCE:
        labels({{IDC_THEME_TITLE,Msg::ThemeTitle},{IDC_THEME_SYSTEM,Msg::Follow},{IDC_THEME_LIGHT,Msg::Light},
            {IDC_THEME_DARK,Msg::Dark},{IDC_NOTICE_LABEL,Msg::NoticeLabel},{IDC_NOTICE_SMART,Msg::Smart},
            {IDC_NOTICE_EACH,Msg::Each},{IDC_NOTICE_ISSUES,Msg::Issues}});
        notice_hint();
        break;
    case IDD_SOURCES:
        ShowWindow(GetDlgItem(h,412),review_==ProfileReview::None ? SW_SHOWNA : SW_HIDE);
        ShowWindow(GetDlgItem(h,IDC_REVIEW_PROFILE),review_==ProfileReview::None ? SW_HIDE : SW_SHOWNA);
        SetDlgItemTextW(h,IDC_REVIEW_PROFILE,tr(review_==ProfileReview::Reloaded ? Msg::UseRecovered : Msg::RebuildProfile));
        labels({{410,Msg::SourcesTitle},{412,Msg::SourcesHint},{IDC_ADD,Msg::Add},
            {IDC_BROWSE,Msg::Browse},{IDC_REMOVE,Msg::Remove}});
        combo(IDC_SCOPE,{tr(Msg::AllApps),tr(Msg::Excluded),tr(Msg::Included)},int(draft_.scope));
        refresh_list();
        break;
    case IDD_HOTKEYS:
        labels({{421,Msg::KeyConvert},{422,Msg::KeyRestore},{423,Msg::KeyPause},
            {424,Msg::KeyToggle},{IDC_SKIP_LABEL,Msg::KeySkip},{IDC_SUGGEST,Msg::Suggested},
            {434,saved_.skip_known ? Msg::KeyGuide : Msg::SkipKeyUnreadable}});
        for (int i=0;i<shortcut_count;++i) {
            InvalidateRect(GetDlgItem(h,IDC_HOTKEY1+i),nullptr,FALSE);
            SetDlgItemTextW(h,IDC_CLEAR1+i,tr(Msg::Clear));
        }
        break;
    }
}

void SettingsDialog::show_login() {
    const auto h=sheet(IDD_GENERAL);
    const bool busy=startup_.pending();
    const bool retry=login_==Login::Unavailable && actions_.begin_login;
    ShowWindow(GetDlgItem(h,IDC_REPAIR),!busy && (login_==Login::Moved || retry) ? SW_SHOWNA:SW_HIDE);
    SetDlgItemTextW(h,IDC_REPAIR,tr(retry ? Msg::LoginRetry : Msg::Repair));
    if (!login_touched_)
        CheckDlgButton(h,IDC_LOGIN,(login_==Login::Enabled || login_==Login::Moved || login_==Login::Enforced)?BST_CHECKED:BST_UNCHECKED);
    EnableWindow(GetDlgItem(h,IDC_LOGIN),!busy &&
        (login_==Login::Enabled || login_==Login::Disabled || login_==Login::Moved));
    SetDlgItemTextW(h,IDC_LOGIN_INFO,tr(busy ? (login_change_?Msg::LoginSaving:Msg::LoginChecking) :
        retry ? Msg::LoginUnknown : login_==Login::Moved?Msg::Moved:
        login_==Login::Blocked || login_==Login::Enforced?Msg::StartupManaged:
        login_==Login::Unavailable?Msg::Unavailable:Msg::LoginHint));
}

void SettingsDialog::start_login(std::optional<bool> change,bool close) {
    if (startup_.pending()) return;
    login_change_=change;
    close_after_login_=close;
    std::shared_ptr<LoginOperation> operation;
    try { operation=actions_.begin_login(change); } catch (...) {}
    if (!startup_.start(hwnd_,std::move(operation))) {
        finish_login(Login::Unavailable);
        return;
    }
    show_login();
    update_apply();
}

void SettingsDialog::finish_login(Login result) {
    const auto change=std::exchange(login_change_,std::nullopt);
    const bool close=std::exchange(close_after_login_,false);
    login_=result;
    const bool applied=!change || result==(*change ? Login::Enabled : Login::Disabled);
    // If Windows reports an opposite but editable value, preserve the
    // unchecked/checked draft for a retry. A managed or unknown state wins.
    login_touched_=!applied && (result==Login::Enabled || result==Login::Disabled);
    show_login();
    update_apply();
    if (!applied) warn(tr(Msg::LoginSave));
    else if (close && !dirty() && !retry_save_) DestroyWindow(hwnd_);
}

void SettingsDialog::notice_hint() {
    constexpr Msg hints[]{Msg::SmartHint,Msg::EachHint,Msg::IssuesHint};
    SetDlgItemTextW(sheet(IDD_APPEARANCE),IDC_NOTICE_HINT,tr(hints[int(appearance_.notice)]));
}

void SettingsDialog::layout() {
    const auto tabs=GetDlgItem(hwnd_,IDC_SETTINGS_TABS);
    RECT r{};
    GetClientRect(tabs,&r);
    TabCtrl_AdjustRect(tabs,FALSE,&r);
    MapWindowPoints(tabs,hwnd_,reinterpret_cast<POINT*>(&r),2);
    SetWindowPos(sheet(page_),HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_SHOWWINDOW);
}

// The template for an unopened page costs no controls, handles or process enumeration.
void SettingsDialog::page(int id) {
    if (id<IDD_GENERAL || id>IDD_HOTKEYS) return;
    auto& h=pages_[id-IDD_GENERAL];
    if (!h) {
        h=CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(id),hwnd_,page_proc,0);
        if (!h) throw std::runtime_error("Cannot create settings page");
        SetWindowLongPtrW(h,GWLP_ID,id);
        if (id==IDD_GENERAL) {
            CheckDlgButton(h,IDC_WPP,draft_.wpp?BST_CHECKED:BST_UNCHECKED);
            CheckDlgButton(h,IDC_WPS,draft_.wps?BST_CHECKED:BST_UNCHECKED);
            CheckDlgButton(h,IDC_AUTO,draft_.automatic?BST_CHECKED:BST_UNCHECKED);
        } else if (id==IDD_APPEARANCE) {
            CheckRadioButton(h,IDC_THEME_SYSTEM,IDC_THEME_DARK,IDC_THEME_SYSTEM+int(appearance_.theme));
            CheckRadioButton(h,IDC_NOTICE_SMART,IDC_NOTICE_ISSUES,IDC_NOTICE_SMART+int(appearance_.notice));
        } else if (id==IDD_SOURCES) {
            SendDlgItemMessageW(h,IDC_PROCESS,CB_LIMITTEXT,max_app_units,0);
        } else if (id==IDD_HOTKEYS) {
            for (int i=0;i<shortcut_count;++i) SetWindowSubclass(GetDlgItem(h,IDC_HOTKEY1+i),hotkey_hint,1,0);
            put_keys(draft_.keys);
        }
        translate_page(id);
        ui::attach(h,id);
    }
    const auto tabs=GetDlgItem(hwnd_,IDC_SETTINGS_TABS);
    if (TabCtrl_GetCurSel(tabs)!=id-IDD_GENERAL) TabCtrl_SetCurSel(tabs,id-IDD_GENERAL);
    if (page_!=id) ShowWindow(sheet(page_),SW_HIDE);
    page_=id;
    layout();
}

void SettingsDialog::refresh_list() {
    const auto sources=sheet(IDD_SOURCES);
    const bool active = draft_.scope != Scope::Global;
    const bool exclude = draft_.scope == Scope::Exclude;
    SendDlgItemMessageW(sources, IDC_NAMES, LB_RESETCONTENT, 0, 0);
    for (int id = IDC_PROCESS; id <= IDC_REMOVE; ++id)
        EnableWindow(GetDlgItem(sources, id), active);
    if (active) {
        const auto& list = exclude ? draft_.excluded : draft_.included;
        for (const auto& value : list)
            SendDlgItemMessageW(sources, IDC_NAMES, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value.c_str()));
    }
    SetDlgItemTextW(sources, IDC_SCOPE_HINT, !active ?
        tr(Msg::GlobalHint) :
        tr(Msg::ListHint));
}

void SettingsDialog::processes() {
    const auto sources=sheet(IDD_SOURCES);
    if (SendDlgItemMessageW(sources, IDC_PROCESS, CB_GETCOUNT, 0, 0) > 0) return;
    wil::unique_hfile snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W entry{sizeof(PROCESSENTRY32W)};
    if (!snap || !Process32FirstW(snap.get(), &entry)) return;
    std::set<std::wstring> names;
    do {
        if (entry.th32ProcessID != GetCurrentProcessId() && valid_app(entry.szExeFile))
            names.emplace(entry.szExeFile);
    } while (Process32NextW(snap.get(), &entry));
    for (const auto& name : names)
        SendDlgItemMessageW(sources, IDC_PROCESS, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
}

void SettingsDialog::warn(const wchar_t* text) const {
    if (actions_.warning) return actions_.warning(text);
    ui::ShortcutScope blocked;
    MessageBoxW(hwnd_, text, tr(Msg::SettingsTitle), MB_OK | MB_ICONWARNING);
}

void SettingsDialog::add(std::wstring name) {
    if (draft_.scope == Scope::Global) return;
    if (!valid_app(name)) { warn(tr(Msg::BadApp)); return; }
    auto& list = draft_.scope == Scope::Exclude ? draft_.excluded : draft_.included;
    const auto existing = SendDlgItemMessageW(sheet(IDD_SOURCES), IDC_NAMES, LB_FINDSTRINGEXACT,
        static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(name.c_str()));
    if (existing != LB_ERR) {
        SendDlgItemMessageW(sheet(IDD_SOURCES), IDC_NAMES, LB_SETCURSEL, existing, 0);
        return;
    }
    if (list.size() >= max_source_apps) { warn(tr(Msg::ListFull)); return; }
    list.push_back(std::move(name));
    refresh_list();
    SendDlgItemMessageW(sheet(IDD_SOURCES), IDC_NAMES, LB_SETCURSEL, list.size()-1, 0);
    SetDlgItemTextW(sheet(IDD_SOURCES), IDC_PROCESS, L"");
}

void SettingsDialog::browse() {
    ui::ShortcutScope blocked;
    std::wstring file(32768, L'\0');
    OPENFILENAMEW picker{sizeof(OPENFILENAMEW)};
    picker.hwndOwner = hwnd_;
    picker.lpstrFilter = tr(Msg::Files);
    picker.lpstrFile = file.data();
    picker.nMaxFile = static_cast<DWORD>(file.size());
    picker.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
    if (GetOpenFileNameW(&picker)) add(file.c_str() + picker.nFileOffset);
}

void SettingsDialog::put_keys(const Keys& values) {
    for (int i=0;i<shortcut_count;++i) SendDlgItemMessageW(sheet(IDD_HOTKEYS),IDC_HOTKEY1+i,HKM_SETHOTKEY,values[i],0);
}

void SettingsDialog::apply(bool close) {
    if (login_change_) return;
    ui::ShortcutScope blocked;
    const auto general=sheet(IDD_GENERAL);
    draft_.wpp=IsDlgButtonChecked(general,IDC_WPP)==BST_CHECKED;
    draft_.wps=IsDlgButtonChecked(general,IDC_WPS)==BST_CHECKED;
    draft_.automatic=IsDlgButtonChecked(general,IDC_AUTO)==BST_CHECKED;
    draft_.keys=keys();
    draft_.skip_known=saved_.skip_known || skip_cleared_ || draft_.keys[skip_shortcut]!=0;
    if (!valid_keys(draft_.keys)) {
        page(IDD_HOTKEYS);
        warn(tr(Msg::InvalidKeys));
        return;
    }
    std::optional<bool> login;
    if (login_touched_) login = IsDlgButtonChecked(general, IDC_LOGIN) == BST_CHECKED;
    const auto index=SendDlgItemMessageW(general,IDC_LANGUAGE,CB_GETCURSEL,0,0);
    if (index<0 || index>2) { warn(tr(Msg::LangSave)); return; }
    const auto choice=static_cast<Language>(index);
    const bool changed=retry_save_ || draft_!=saved_ || reviewed();
    const bool style_changed=appearance_!=ui::appearance;
    if (changed) {
        if (review_!=ProfileReview::None && !reviewed()) {
            page(IDD_SOURCES);
            warn(tr(Msg::ReviewScope));
            return;
        }
        if (!actions_.preferences) { warn(tr(Msg::SaveFailed)); return; }
        const auto problem=actions_.preferences(draft_);
        if (!problem.empty()) { warn(problem.c_str()); return; }
        // The tray and disk already reflect these changes even if a later
        // operation fails. Retrying login must not re-register hotkeys.
        saved_=draft_;
        retry_save_=false;
        skip_cleared_=false;
        if (review_!=ProfileReview::None) {
            review_=ProfileReview::None;
            translate_page(IDD_SOURCES);
        }
        if (sheet(IDD_HOTKEYS)) translate_page(IDD_HOTKEYS);
    }
    if (login && !actions_.begin_login) {
        if (!actions_.login || !actions_.login(*login)) { warn(tr(Msg::LoginSave)); return; }
        login_ = *login ? Login::Enabled : Login::Disabled;
        login_touched_ = false;
        show_login();
    }
    if (choice!=language) {
        if (!actions_.language || !actions_.language(choice)) {
            warn(tr(changed || (login && !actions_.begin_login) ? Msg::LangPartial : Msg::LangSave));
            return;
        }
        translate();
    }
    if (style_changed) {
        if (!actions_.style || !actions_.style(appearance_)) { warn(tr(Msg::StyleSave)); return; }
        ui::appearance=appearance_;
        ui::refresh(hwnd_);
        for (auto h:pages_) if (h) ui::refresh(h);
    }
    if (login && actions_.begin_login) start_login(login,close);
    else if (close) DestroyWindow(hwnd_);
}

bool SettingsDialog::command(int id, int event) {
    if (id>=IDC_THEME_SYSTEM && id<=IDC_THEME_DARK && event==BN_CLICKED) {
        appearance_.theme=Theme(id-IDC_THEME_SYSTEM);
        return true;
    }
    if (id>=IDC_NOTICE_SMART && id<=IDC_NOTICE_ISSUES && event==BN_CLICKED) {
        appearance_.notice=Notice(id-IDC_NOTICE_SMART);
        notice_hint();
        return true;
    }
    if (id>=IDC_HOTKEY1 && id<=IDC_HOTKEY5) return event==EN_CHANGE;
    if (id >= IDC_CLEAR1 && id <= IDC_CLEAR5 && event == BN_CLICKED) {
        if (id==IDC_CLEAR5 && !saved_.skip_known) skip_cleared_=true;
        SendDlgItemMessageW(sheet(IDD_HOTKEYS), IDC_HOTKEY1 + (id-IDC_CLEAR1), HKM_SETHOTKEY, 0, 0);
        return true;
    }
    const auto general=sheet(IDD_GENERAL),sources=sheet(IDD_SOURCES);
    switch (id) {
    case IDC_WPS: case IDC_WPP: case IDC_AUTO: case IDC_REVIEW_PROFILE: return event==BN_CLICKED;
    case IDC_LANGUAGE: return event==CBN_SELCHANGE;
    case IDC_PROCESS:
        if (event==CBN_DROPDOWN) processes();
        return false;
    case IDC_REPAIR:
        if (startup_.pending()) break;
        if (actions_.begin_login && login_==Login::Unavailable) {
            start_login({},false);
            break;
        }
        if (login_ == Login::Moved) {
            CheckDlgButton(general, IDC_LOGIN, BST_CHECKED);
            login_touched_ = true;
            SetDlgItemTextW(general, IDC_LOGIN_INFO, tr(Msg::RepairHint));
        }
        break;
    case IDC_LOGIN:
        if (event==BN_CLICKED && !startup_.pending() && IsWindowEnabled(GetDlgItem(general,IDC_LOGIN)))
            login_touched_=(IsDlgButtonChecked(general,IDC_LOGIN)==BST_CHECKED)!=(login_==Login::Enabled || login_==Login::Moved);
        break;
    case IDC_SCOPE:
        if (event == CBN_SELCHANGE) {
            const auto sel = SendDlgItemMessageW(sources, IDC_SCOPE, CB_GETCURSEL, 0, 0);
            if (sel < 0 || sel > 2) break;
            draft_.scope = static_cast<Scope>(sel);
            refresh_list();
        }
        break;
    case IDC_ADD: {
        wchar_t name[max_app_units+1]{};
        GetDlgItemTextW(sources, IDC_PROCESS, name, static_cast<int>(std::size(name)));
        add(name);
        break;
    }
    case IDC_BROWSE: browse(); break;
    case IDC_REMOVE: {
        const auto index = SendDlgItemMessageW(sources, IDC_NAMES, LB_GETCURSEL, 0, 0);
        auto& list = draft_.scope == Scope::Exclude ? draft_.excluded : draft_.included;
        if (index >= 0 && static_cast<std::size_t>(index) < list.size()) {
            list.erase(list.begin() + index);
            refresh_list();
        }
        break;
    }
    case IDC_SUGGEST: put_keys(recommended); break;
    case IDC_APPLY: apply(false); break;
    case IDOK: apply(true); break;
    case IDCANCEL: DestroyWindow(hwnd_); break;
    default: return false;
    }
    return true;
}
} // namespace texhop
