#include "app/settings.hpp"
#include "ids.h"
#include <commdlg.h>
#include <tlhelp32.h>
#include <wil/resource.h>
#include <algorithm>
#include <set>
#include <utility>

namespace texhop {
SettingsDialog::SettingsDialog(Preferences current, Login login, Apply apply)
    : draft_(std::move(current)), login_(login), apply_(std::move(apply)) {}

bool SettingsDialog::show(HWND owner) {
    return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_SETTINGS),
        owner, dispatch, reinterpret_cast<LPARAM>(this)) != -1;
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
        if (msg == WM_CLOSE) { EndDialog(hwnd, IDCANCEL); return TRUE; }
        if (msg == WM_COMMAND && dialog) return dialog->command(LOWORD(w), HIWORD(w));
    } catch (...) {
        EndDialog(hwnd, -1);
        return TRUE;
    }
    return FALSE;
}

void SettingsDialog::init() {
    const auto icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_HOP));
    SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    CheckDlgButton(hwnd_, IDC_AUTO, draft_.automatic ? BST_CHECKED : BST_UNCHECKED);
    show_login();
    for (const auto text : {L"全局智能", L"黑名单 · 排除以下应用", L"白名单 · 仅允许以下应用"})
        SendDlgItemMessageW(hwnd_, IDC_SCOPE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
    SendDlgItemMessageW(hwnd_, IDC_SCOPE, CB_SETCURSEL, static_cast<WPARAM>(draft_.scope), 0);
    SendDlgItemMessageW(hwnd_, IDC_PROCESS, CB_LIMITTEXT, 255, 0);
    put_keys(draft_.keys);
    page(IDC_GENERAL);
}

void SettingsDialog::show_login() {
    ShowWindow(GetDlgItem(hwnd_, IDC_REPAIR), login_ == Login::Moved &&
        IsDlgButtonChecked(hwnd_, IDC_GENERAL) == BST_CHECKED ? SW_SHOWNA : SW_HIDE);
    CheckDlgButton(hwnd_, IDC_LOGIN, (login_ == Login::Enabled || login_ == Login::Moved) ? BST_CHECKED : BST_UNCHECKED);
    EnableWindow(GetDlgItem(hwnd_, IDC_LOGIN), login_ != Login::Unavailable);
    const auto hint = login_ == Login::Moved ?
        L"检测到旧版路径。可修复为本程序，或取消勾选后应用以移除旧启动项。" :
        login_ == Login::Unavailable ? L"启动项无法安全更新，请检查程序路径或系统权限。" :
        L"只为当前用户注册。自启动与自动转换可分别设置。";
    SetDlgItemTextW(hwnd_, IDC_LOGIN_INFO, hint);
}

void SettingsDialog::page(int id) {
    CheckRadioButton(hwnd_, IDC_GENERAL, IDC_KEYS, id);
    for (int item = 400; item <= 434; ++item) {
        const int group = item < 410 ? IDC_GENERAL : item < 420 ? IDC_APPS : IDC_KEYS;
        if (const auto control = GetDlgItem(hwnd_, item))
            ShowWindow(control, group == id ? SW_SHOWNA : SW_HIDE);
    }
    if (id == IDC_GENERAL && login_ != Login::Moved) ShowWindow(GetDlgItem(hwnd_, IDC_REPAIR), SW_HIDE);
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
        L"所有可识别的应用均可触发。切换到黑名单或白名单后即可编辑。\n来源不明时请使用手动转换。" :
        L"按复制程序的文件名匹配，同名程序和同一浏览器的所有网站共用规则。手动转换不受名单限制。");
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
    MessageBoxW(hwnd_, text, L"随式贴设置", MB_OK | MB_ICONWARNING);
}

void SettingsDialog::add(std::wstring name) {
    if (draft_.scope == Scope::Global) return;
    if (!valid_app(name)) { warn(L"请输入可执行文件名，例如 Code.exe。"); return; }
    auto& list = draft_.scope == Scope::Exclude ? draft_.excluded : draft_.included;
    const auto existing = SendDlgItemMessageW(hwnd_, IDC_NAMES, LB_FINDSTRINGEXACT,
        static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(name.c_str()));
    if (existing != LB_ERR) {
        SendDlgItemMessageW(hwnd_, IDC_NAMES, LB_SETCURSEL, existing, 0);
        return;
    }
    if (list.size() >= 256) { warn(L"每个名单最多可添加 256 个应用。"); return; }
    list.push_back(std::move(name));
    refresh_list();
    SendDlgItemMessageW(hwnd_, IDC_NAMES, LB_SETCURSEL, list.size()-1, 0);
    SetDlgItemTextW(hwnd_, IDC_PROCESS, L"");
}

void SettingsDialog::browse() {
    std::wstring file(32768, L'\0');
    OPENFILENAMEW picker{sizeof(OPENFILENAMEW)};
    picker.hwndOwner = hwnd_;
    picker.lpstrFilter = L"应用程序 (*.exe)\0*.exe\0";
    picker.lpstrFile = file.data();
    picker.nMaxFile = static_cast<DWORD>(file.size());
    picker.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
    if (GetOpenFileNameW(&picker)) add(file.c_str() + picker.nFileOffset);
}

void SettingsDialog::put_keys(const Keys& keys) {
    for (int i = 0; i < 4; ++i) SendDlgItemMessageW(hwnd_, IDC_HOTKEY1+i, HKM_SETHOTKEY, keys[i], 0);
}

void SettingsDialog::apply(bool close) {
    draft_.automatic = IsDlgButtonChecked(hwnd_, IDC_AUTO) == BST_CHECKED;
    for (int i = 0; i < 4; ++i) {
        const auto key = SendDlgItemMessageW(hwnd_, IDC_HOTKEY1+i, HKM_GETHOTKEY, 0, 0);
        draft_.keys[i] = static_cast<WORD>(key);
    }
    if (!valid_keys(draft_.keys)) {
        page(IDC_KEYS);
        warn(L"请用 Ctrl 或 Alt 搭配字母、数字或 F1–F11，避免重复。请保留 Ctrl+C、Ctrl+V、Ctrl+X 和 Ctrl+Alt+V。");
        return;
    }
    std::optional<bool> login;
    if (login_touched_) login = IsDlgButtonChecked(hwnd_, IDC_LOGIN) == BST_CHECKED;
    const auto problem = apply_(draft_, login);
    if (!problem.empty()) { warn(problem.c_str()); return; }
    if (login) {
        login_ = *login ? Login::Enabled : Login::Disabled;
        login_touched_ = false;
        show_login();
    }
    if (close) EndDialog(hwnd_, IDOK);
}

bool SettingsDialog::command(int id, int event) {
    if (id >= IDC_GENERAL && id <= IDC_KEYS && event == BN_CLICKED) { page(id); return true; }
    if (id >= 429 && id <= 432 && event == BN_CLICKED) {
        SendDlgItemMessageW(hwnd_, IDC_HOTKEY1 + (id-429), HKM_SETHOTKEY, 0, 0);
        return true;
    }
    switch (id) {
    case IDC_REPAIR:
        if (login_ == Login::Moved) {
            CheckDlgButton(hwnd_, IDC_LOGIN, BST_CHECKED);
            login_touched_ = true;
            SetDlgItemTextW(hwnd_, IDC_LOGIN_INFO, L"点击「应用」后，登录时会启动当前版本。");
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
    case IDCANCEL: EndDialog(hwnd_, IDCANCEL); break;
    default: return false;
    }
    return true;
}
} // namespace texhop
