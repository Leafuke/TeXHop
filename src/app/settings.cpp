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
        const auto colors=ui::palette(ui::appearance.theme);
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

SettingsDialog::SettingsDialog(Preferences current, Login login, Apply apply, ApplyLanguage choose, ApplyStyle style)
    : saved_(current), draft_(std::move(current)), login_(login), apply_(std::move(apply)),
      apply_language_(std::move(choose)), apply_style_(std::move(style)), appearance_(ui::appearance) {}

void SettingsDialog::sync_automatic(bool enabled, bool saved) {
    draft_.automatic=saved_.automatic=enabled;
    retry_save_=!saved;
    if (hwnd_) CheckDlgButton(hwnd_,IDC_AUTO,enabled ? BST_CHECKED : BST_UNCHECKED);
}

bool SettingsDialog::dirty() const {
    if (!hwnd_) return false;
    auto current=draft_;
    current.wpp=IsDlgButtonChecked(hwnd_,IDC_WPP)==BST_CHECKED;
    current.wps=IsDlgButtonChecked(hwnd_,IDC_WPS)==BST_CHECKED;
    current.automatic=IsDlgButtonChecked(hwnd_,IDC_AUTO)==BST_CHECKED;
    for (int i=0;i<shortcut_count;++i)
        current.keys[i]=static_cast<WORD>(SendDlgItemMessageW(hwnd_,IDC_HOTKEY1+i,HKM_GETHOTKEY,0,0));
    return login_touched_ || current!=saved_ || appearance_!=ui::appearance ||
        SendDlgItemMessageW(hwnd_,IDC_LANGUAGE,CB_GETCURSEL,0,0)!=static_cast<int>(language);
}

INT_PTR CALLBACK SettingsDialog::dispatch(HWND hwnd, UINT msg, WPARAM w, LPARAM l) noexcept {
    auto* dialog = reinterpret_cast<SettingsDialog*>(GetWindowLongPtrW(hwnd, DWLP_USER));
    try {
        if (msg == WM_INITDIALOG) {
            dialog = reinterpret_cast<SettingsDialog*>(l);
            SetWindowLongPtrW(hwnd, DWLP_USER, l);
            dialog->hwnd_ = hwnd;
            dialog->init();
            return TRUE;
        }
        if (msg==WM_NCDESTROY && dialog) dialog->hwnd_=nullptr;
        if (msg == WM_CLOSE) { DestroyWindow(hwnd); return TRUE; }
        if (msg == WM_COMMAND && dialog) return dialog->command(LOWORD(w), HIWORD(w));
    } catch (...) {
        DestroyWindow(hwnd);
        return TRUE;
    }
    return FALSE;
}

void SettingsDialog::init() {
    const auto icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_HOP));
    SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    CheckDlgButton(hwnd_, IDC_WPP, draft_.wpp ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd_, IDC_WPS, draft_.wps ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hwnd_, IDC_AUTO, draft_.automatic ? BST_CHECKED : BST_UNCHECKED);
    CheckRadioButton(hwnd_,IDC_THEME_SYSTEM,IDC_THEME_DARK,IDC_THEME_SYSTEM+int(appearance_.theme));
    translate();
    SendDlgItemMessageW(hwnd_, IDC_PROCESS, CB_LIMITTEXT, 255, 0);
    for(int i=0;i<shortcut_count;++i) SetWindowSubclass(GetDlgItem(hwnd_,IDC_HOTKEY1+i),hotkey_hint,1,0);
    put_keys(draft_.keys);
    ui::attach(hwnd_,IDD_SETTINGS);
}

void SettingsDialog::translate() {
    SetWindowTextW(hwnd_,tr(Msg::SettingsTitle));
    for(int i=0;i<shortcut_count;++i) {
        InvalidateRect(GetDlgItem(hwnd_,IDC_HOTKEY1+i),nullptr,TRUE);
        SetDlgItemTextW(hwnd_,IDC_CLEAR1+i,tr(Msg::Clear));
    }
    static constexpr std::pair<int,Msg> labels[]{
        {IDC_GENERAL,Msg::General},{IDC_APPS,Msg::Apps},{IDC_KEYS,Msg::Keys},
        {IDC_WPS,Msg::EnableWps},{IDC_WPP,Msg::EnableWpp},{IDC_WPS_HINT,Msg::WpsHint},
        {IDC_AUTO,Msg::EnableAuto},{401,Msg::AutoHint},{IDC_LOGIN,Msg::Login},
        {IDC_REPAIR,Msg::Repair},{406,Msg::PauseHint},{IDC_STYLE,Msg::Appearance},
        {IDC_THEME_TITLE,Msg::ThemeTitle},{IDC_THEME_SYSTEM,Msg::Follow},{IDC_THEME_LIGHT,Msg::Light},
        {IDC_THEME_DARK,Msg::Dark},{IDC_NOTICE_LABEL,Msg::NoticeLabel},{IDC_PREVIEW_TITLE,Msg::NoticePreview},
        {IDC_LANGUAGE_LABEL,Msg::Language},{410,Msg::SourcesTitle},{412,Msg::SourcesHint},
        {IDC_ADD,Msg::Add},{IDC_BROWSE,Msg::Browse},{IDC_REMOVE,Msg::Remove},
        {420,Msg::KeyHint},{421,Msg::KeyConvert},{422,Msg::KeyRestore},{423,Msg::KeyPause},
        {424,Msg::KeyToggle},{IDC_SKIP_LABEL,Msg::KeySkip},
        {IDC_SUGGEST,Msg::Suggested},{434,Msg::KeyGuide},{IDOK,Msg::OK},{IDCANCEL,Msg::Cancel},
        {IDC_APPLY,Msg::Apply}
    };
    for (const auto& [id,msg] : labels) SetDlgItemTextW(hwnd_,id,tr(msg));
    auto combo=[&](int id, std::initializer_list<const wchar_t*> values, WPARAM selected) {
        SendDlgItemMessageW(hwnd_,id,CB_RESETCONTENT,0,0);
        for (const auto text:values)
            SendDlgItemMessageW(hwnd_,id,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text));
        SendDlgItemMessageW(hwnd_,id,CB_SETCURSEL,selected,0);
    };
    combo(IDC_SCOPE,{tr(Msg::AllApps),tr(Msg::Excluded),tr(Msg::Included)},static_cast<WPARAM>(draft_.scope));
    combo(IDC_LANGUAGE,{tr(Msg::Follow),L"简体中文",L"English"},static_cast<WPARAM>(language));
    combo(IDC_NOTICE,{tr(Msg::Smart),tr(Msg::Each),tr(Msg::Issues)},int(appearance_.notice));
    sample();
    refresh_list();
    show_login();
    page(page_);
}

void SettingsDialog::show_login() {
    ShowWindow(GetDlgItem(hwnd_, IDC_REPAIR), login_ == Login::Moved &&
        IsDlgButtonChecked(hwnd_, IDC_GENERAL) == BST_CHECKED ? SW_SHOWNA : SW_HIDE);
    CheckDlgButton(hwnd_, IDC_LOGIN, (login_ == Login::Enabled || login_ == Login::Moved) ? BST_CHECKED : BST_UNCHECKED);
    EnableWindow(GetDlgItem(hwnd_, IDC_LOGIN), login_ != Login::Unavailable);
    const auto hint = login_ == Login::Moved ?
        tr(Msg::Moved) :
        login_ == Login::Unavailable ? tr(Msg::Unavailable) :
        tr(Msg::LoginHint);
    SetDlgItemTextW(hwnd_, IDC_LOGIN_INFO, hint);
}

void SettingsDialog::sample() {
    const auto n=int(appearance_.notice);
    constexpr Msg hints[]{Msg::SmartHint,Msg::EachHint,Msg::IssuesHint};
    SetDlgItemTextW(hwnd_,IDC_NOTICE_HINT,tr(hints[n]));
    const auto line=n==2 ? std::wstring(tr(Msg::IssueSample)) :
        message_text(Msg::ReadyTip,quantity(n==0?36:1,Msg::ConvertedOne,Msg::ConvertedMany));
    SetDlgItemTextW(hwnd_,IDC_NOTICE_SAMPLE,line.c_str());
}

void SettingsDialog::page(int id) {
    page_=id;
    CheckRadioButton(hwnd_, IDC_GENERAL, IDC_STYLE, id);
    constexpr Msg titles[]{Msg::GeneralTitle,Msg::AppsTitle,Msg::KeysTitle,Msg::StyleTitle};
    SetDlgItemTextW(hwnd_,IDC_PAGE_TITLE,tr(titles[id-IDC_GENERAL]));
    for (int item = IDC_WPP; item <= IDC_NOTICE_SAMPLE; ++item) {
        const int group = item < 410 ? IDC_GENERAL : item < 420 ? IDC_APPS :
                          item < 440 ? IDC_KEYS : IDC_STYLE;
        if (const auto control = GetDlgItem(hwnd_, item))
            ShowWindow(control, group == id ? SW_SHOWNA : SW_HIDE);
    }
    if (id == IDC_GENERAL && login_ != Login::Moved) ShowWindow(GetDlgItem(hwnd_, IDC_REPAIR), SW_HIDE);
    RedrawWindow(hwnd_,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
    if (id == IDC_APPS) {
        refresh_list();
        if (draft_.scope != Scope::Global) processes();
    }
}

void SettingsDialog::refresh_list() {
    const bool active = draft_.scope != Scope::Global;
    const bool exclude = draft_.scope == Scope::Exclude;
    SendDlgItemMessageW(hwnd_, IDC_NAMES, LB_RESETCONTENT, 0, 0);
    for (int id = IDC_PROCESS; id <= IDC_REMOVE; ++id)
        EnableWindow(GetDlgItem(hwnd_, id), active);
    if (active) {
        const auto& list = exclude ? draft_.excluded : draft_.included;
        for (const auto& value : list)
            SendDlgItemMessageW(hwnd_, IDC_NAMES, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value.c_str()));
    }
    SetDlgItemTextW(hwnd_, IDC_SCOPE_HINT, !active ?
        tr(Msg::GlobalHint) :
        tr(Msg::ListHint));
}

void SettingsDialog::processes() {
    if (SendDlgItemMessageW(hwnd_, IDC_PROCESS, CB_GETCOUNT, 0, 0) > 0) return;
    wil::unique_hfile snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W entry{sizeof(PROCESSENTRY32W)};
    if (!snap || !Process32FirstW(snap.get(), &entry)) return;
    std::set<std::wstring> names;
    do {
        if (entry.th32ProcessID != GetCurrentProcessId() && valid_app(entry.szExeFile))
            names.emplace(entry.szExeFile);
    } while (Process32NextW(snap.get(), &entry));
    for (const auto& name : names)
        SendDlgItemMessageW(hwnd_, IDC_PROCESS, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
}

void SettingsDialog::warn(const wchar_t* text) const {
    ui::ShortcutScope blocked;
    MessageBoxW(hwnd_, text, tr(Msg::SettingsTitle), MB_OK | MB_ICONWARNING);
}

void SettingsDialog::add(std::wstring name) {
    if (draft_.scope == Scope::Global) return;
    if (!valid_app(name)) { warn(tr(Msg::BadApp)); return; }
    auto& list = draft_.scope == Scope::Exclude ? draft_.excluded : draft_.included;
    const auto existing = SendDlgItemMessageW(hwnd_, IDC_NAMES, LB_FINDSTRINGEXACT,
        static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(name.c_str()));
    if (existing != LB_ERR) {
        SendDlgItemMessageW(hwnd_, IDC_NAMES, LB_SETCURSEL, existing, 0);
        return;
    }
    if (list.size() >= 256) { warn(tr(Msg::ListFull)); return; }
    list.push_back(std::move(name));
    refresh_list();
    SendDlgItemMessageW(hwnd_, IDC_NAMES, LB_SETCURSEL, list.size()-1, 0);
    SetDlgItemTextW(hwnd_, IDC_PROCESS, L"");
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

void SettingsDialog::put_keys(const Keys& keys) {
    for (int i = 0; i < shortcut_count; ++i) SendDlgItemMessageW(hwnd_, IDC_HOTKEY1+i, HKM_SETHOTKEY, keys[i], 0);
}

void SettingsDialog::apply(bool close) {
    ui::ShortcutScope blocked;
    draft_.wpp = IsDlgButtonChecked(hwnd_, IDC_WPP) == BST_CHECKED;
    draft_.wps = IsDlgButtonChecked(hwnd_, IDC_WPS) == BST_CHECKED;
    draft_.automatic = IsDlgButtonChecked(hwnd_, IDC_AUTO) == BST_CHECKED;
    for (int i = 0; i < shortcut_count; ++i) {
        const auto key = SendDlgItemMessageW(hwnd_, IDC_HOTKEY1+i, HKM_GETHOTKEY, 0, 0);
        draft_.keys[i] = static_cast<WORD>(key);
    }
    if (!valid_keys(draft_.keys)) {
        page(IDC_KEYS);
        warn(tr(Msg::InvalidKeys));
        return;
    }
    std::optional<bool> login;
    if (login_touched_) login = IsDlgButtonChecked(hwnd_, IDC_LOGIN) == BST_CHECKED;
    const auto index=SendDlgItemMessageW(hwnd_,IDC_LANGUAGE,CB_GETCURSEL,0,0);
    if (index<0 || index>2) { warn(tr(Msg::LangSave)); return; }
    const auto choice=static_cast<Language>(index);
    const bool changed=retry_save_ || login.has_value() || draft_!=saved_;
    const bool style_changed=appearance_!=ui::appearance;
    if (changed || (choice==language && !style_changed)) {
        const auto problem=apply_(draft_,login);
        if (!problem.empty()) { warn(problem.c_str()); return; }
        saved_=draft_;
        retry_save_=false;
    }
    if (login) {
        login_ = *login ? Login::Enabled : Login::Disabled;
        login_touched_ = false;
        show_login();
    }
    if (choice!=language) {
        if (!apply_language_ || !apply_language_(choice)) {
            warn(tr(changed ? Msg::LangPartial : Msg::LangSave));
            return;
        }
        translate();
    }
    if (style_changed) {
        if (!apply_style_ || !apply_style_(appearance_)) { warn(tr(Msg::StyleSave)); return; }
        ui::appearance=appearance_;
        ui::refresh(hwnd_);
    }
    if (close) DestroyWindow(hwnd_);
}

bool SettingsDialog::command(int id, int event) {
    if (id>=IDC_THEME_SYSTEM && id<=IDC_THEME_DARK && event==BN_CLICKED) {
        appearance_.theme=Theme(id-IDC_THEME_SYSTEM);
        ui::preview_theme(hwnd_);
        return true;
    }
    if (id==IDC_NOTICE && event==CBN_SELCHANGE) {
        const auto n=SendDlgItemMessageW(hwnd_,id,CB_GETCURSEL,0,0);
        if (n>=0 && n<=2) { appearance_.notice=Notice(n); sample(); }
        return true;
    }
    if (id >= IDC_GENERAL && id <= IDC_STYLE && event == BN_CLICKED) { page(id); return true; }
    if (id >= IDC_CLEAR1 && id <= IDC_CLEAR5 && event == BN_CLICKED) {
        SendDlgItemMessageW(hwnd_, IDC_HOTKEY1 + (id-IDC_CLEAR1), HKM_SETHOTKEY, 0, 0);
        return true;
    }
    switch (id) {
    case IDC_REPAIR:
        if (login_ == Login::Moved) {
            CheckDlgButton(hwnd_, IDC_LOGIN, BST_CHECKED);
            login_touched_ = true;
            SetDlgItemTextW(hwnd_, IDC_LOGIN_INFO, tr(Msg::RepairHint));
        }
        break;
    case IDC_LOGIN: if (event == BN_CLICKED) login_touched_ = true; break;
    case IDC_SCOPE:
        if (event == CBN_SELCHANGE) {
            const auto sel = SendDlgItemMessageW(hwnd_, IDC_SCOPE, CB_GETCURSEL, 0, 0);
            if (sel < 0 || sel > 2) break;
            draft_.scope = static_cast<Scope>(sel);
            refresh_list();
            if (draft_.scope != Scope::Global) processes();
        }
        break;
    case IDC_ADD: {
        wchar_t name[256]{};
        GetDlgItemTextW(hwnd_, IDC_PROCESS, name, 256);
        add(name);
        break;
    }
    case IDC_BROWSE: browse(); break;
    case IDC_REMOVE: {
        const auto index = SendDlgItemMessageW(hwnd_, IDC_NAMES, LB_GETCURSEL, 0, 0);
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
