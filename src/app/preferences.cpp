#include "app/preferences.hpp"
#include "app/language.hpp"
#include "core/unicode.hpp"
#include <shlobj.h>
#include <wil/resource.h>
#include <algorithm>
#include <sstream>
#include <utility>

namespace texhop {
namespace {
constexpr std::size_t max_apps = 256;
constexpr DWORD max_bytes = 1u << 20;
constexpr wchar_t skip_file[] = L"skip-key.v1";
constexpr wchar_t run_key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t run_value[] = L"TeXHop";

bool same(std::wstring_view a, std::wstring_view b) noexcept {
    return a.size() == b.size() && a.size() < 32768 &&
        CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(),
                             static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}
bool valid_list(const std::vector<std::wstring>& list) {
    if (list.size() > max_apps) return false;
    for (auto i = list.begin(); i != list.end(); ++i) {
        if (!valid_app(*i) || std::any_of(list.begin(), i, [&](const auto& v){return same(v, *i);}))
            return false;
    }
    return true;
}

std::optional<std::string> encode(const Preferences& prefs) {
    if (!valid_keys(prefs.keys) || !valid_list(prefs.excluded) || !valid_list(prefs.included) ||
        prefs.scope > Scope::Include) return {};
    std::wstring s = L"TeXHop-1\n";
    s += prefs.automatic ? L"1 " : L"0 ";
    s += std::to_wstring(static_cast<int>(prefs.scope));
    for (int i=0; i<skip_shortcut; ++i) s += L" " + std::to_wstring(prefs.keys[i]);
    s += L"\n";
    for (const auto* list : {&prefs.excluded, &prefs.included}) {
        s += std::to_wstring(list->size()) + L"\n";
        for (const auto& name : *list) s += name + L"\n";
    }
    s += L"end\n";
    const auto utf = to_utf8(s);
    if (!utf || utf->size() > max_bytes) return {};
    return *utf;
}

std::optional<Preferences> decode(std::string_view data) {
    const auto text = to_utf16(data);
    if (!text || text->contains(L'\0')) return {};
    std::wistringstream in(*text);
    std::wstring line;
    if (!std::getline(in, line) || line != L"TeXHop-1") return {};
    Preferences p;
    int automatic{}, scope{};
    if (!(in >> automatic >> scope) || automatic < 0 || automatic > 1 || scope < 0 || scope > 2)
        return {};
    p.automatic = automatic != 0;
    p.scope = static_cast<Scope>(scope);
    for (int i=0; i<skip_shortcut; ++i) if (!(in >> p.keys[i])) return {};
    for (auto* list : {&p.excluded, &p.included}) {
        std::size_t count{};
        if (!(in >> count) || count > max_apps || in.get() != L'\n') return {};
        for (std::size_t i = 0; i < count; ++i) {
            if (!std::getline(in, line) || !valid_app(line)) return {};
            list->push_back(line);
        }
    }
    // Require a complete, canonical file. Never drop just an invalid blacklist.
    if (encode(p) != data) return {};
    return p;
}

std::wstring target_command() {
    std::wstring path(32768, L'\0');
    const auto n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!n || n >= path.size()) return {};
    path.resize(n);
    return login_command(path);
}
}

SourcePolicy Preferences::policy() const {
    SourcePolicy result;
    result.scope = scope;
    if (scope == Scope::Exclude) result.names = excluded;
    if (scope == Scope::Include) result.names = included;
    return result;
}

bool valid_app(std::wstring_view app) noexcept {
    return app.size() > 4 && app.size() <= 255 && same(app.substr(app.size()-4), L".exe") &&
           app.front() != L' ' && app.find_first_of(L"\\/:*?\"<>|") == app.npos &&
           std::ranges::none_of(app, [](wchar_t c){return c < 32;});
}

bool valid_keys(const Keys& keys) noexcept {
    for (auto i = keys.begin(); i != keys.end(); ++i) {
        if (!*i) continue;
        const auto vk = LOBYTE(*i);
        const auto mods = HIBYTE(*i);
        if (!(mods & (HOTKEYF_CONTROL | HOTKEYF_ALT)) ||
            (mods & ~(HOTKEYF_CONTROL | HOTKEYF_SHIFT | HOTKEYF_ALT)) ||
            !((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') ||
              (vk >= VK_F1 && vk < VK_F12)) ||
            (mods == HOTKEYF_CONTROL && (vk == 'C' || vk == 'V' || vk == 'X')) ||
            (vk == 'V' && mods == (HOTKEYF_CONTROL | HOTKEYF_ALT)) ||
            std::find(keys.begin(), i, *i) != i) return false;
    }
    return true;
}

std::wstring shortcut_name(WORD key) {
    if (!key) return {};
    std::wstring label;
    const auto mods=HIBYTE(key), vk=LOBYTE(key);
    if (mods&HOTKEYF_CONTROL) label+=L"Ctrl+";
    if (mods&HOTKEYF_ALT) label+=L"Alt+";
    if (mods&HOTKEYF_SHIFT) label+=L"Shift+";
    if (vk>=VK_F1 && vk<VK_F12) label+=L"F"+std::to_wstring(vk-VK_F1+1);
    else label+=wchar_t(vk);
    return label;
}

std::filesystem::path user_config() {
#ifdef TEXHOP_STORE
    return store::config();
#else
    wil::unique_cotaskmem_string folder;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, folder.put()))) return {};
    return std::filesystem::path(folder.get()) / L"TeXHop" / L"settings.v1";
#endif
}

// A missing or invalid value means "unassigned". An I/O failure does not
// tell us whether a binding exists and must not be mistaken for a clear.
static std::optional<WORD> load_skip_key(const std::filesystem::path& config) noexcept try {
    const auto path=config.parent_path()/skip_file;
    wil::unique_hfile file(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    char data[7]{};
    DWORD n{};
    if (!file) {
        const auto error=GetLastError();
        if (error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND) return 0;
        return {};
    }
    if (!ReadFile(file.get(),data,sizeof(data),&n,nullptr)) return {};
    if (n!=6 || std::string_view(data,4)!="THK1") return 0;
    return MAKEWORD(data[4],data[5]);
} catch (...) { return {}; }

std::optional<Preferences> load_config(const std::filesystem::path& path) noexcept try {
    if (path.empty()) return {};
    wil::unique_hfile file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file) {
        const auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
            Preferences defaults;
            // An orphaned side file must not activate a shortcut on its own.
            defaults.skip_known=load_skip_key(path)==0;
            return defaults;
        }
        return {};
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.get(), &size) || size.QuadPart <= 0 || size.QuadPart > max_bytes) return {};
    std::string bytes(static_cast<std::size_t>(size.QuadPart), '\0');
    DWORD n{};
    if (!ReadFile(file.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr) ||
        n != bytes.size()) return {};
    auto prefs=decode(bytes);
    if (prefs) {
        const auto key=load_skip_key(path);
        prefs->skip_known=key.has_value();
        prefs->keys[skip_shortcut]=key.value_or(0);
        // An older version may have reused this chord for one of its four actions.
        if (!valid_keys(prefs->keys)) {
            const auto last=prefs->keys.end()-1;
            if (std::find(prefs->keys.begin(),last,*last)!=last) prefs->skip_known=false;
            *last=0;
        }
    }
    return prefs;
} catch (...) { return {}; }

static bool replace_file(const std::filesystem::path& path, std::string_view data) noexcept try {
    if (data.empty() || path.empty()) return false;
    std::filesystem::create_directories(path.parent_path());
    auto temp = path;
    temp += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64());
    wil::unique_hfile file(CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file) return false;
    DWORD n{};
    const bool saved = WriteFile(file.get(), data.data(), static_cast<DWORD>(data.size()), &n, nullptr)
        && n == data.size() && FlushFileBuffers(file.get());
    file.reset();
    if (saved && MoveFileExW(temp.c_str(), path.c_str(),
                            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(temp.c_str());
    return false;
} catch (...) { return false; }

// Separate from settings.v1, which legacy versions round-trip byte for byte.
static bool save_skip_key(const std::filesystem::path& config, WORD key) noexcept try {
    const char data[]{'T','H','K','1',static_cast<char>(LOBYTE(key)),static_cast<char>(HIBYTE(key))};
    return replace_file(config.parent_path()/skip_file,{data,sizeof(data)});
} catch (...) { return false; }

bool save_main_config(const std::filesystem::path& path, const Preferences& prefs) noexcept try {
    const auto data=encode(prefs);
    return data && replace_file(path,*data);
} catch (...) { return false; }

std::expected<void,SaveError> save_config(const std::filesystem::path& path, const Preferences& prefs) noexcept try {
    constexpr auto failed=std::unexpected(SaveError::Write);
    if (path.empty()) return failed;
    const auto data=encode(prefs);
    if (!data) return failed;
    const auto next=prefs.keys[skip_shortcut];
    if (!prefs.skip_known && !next) {
        if (!replace_file(path,*data)) return failed;
        return {};
    }
    const auto before=load_skip_key(path);
    if (!before || (*before!=next && !save_skip_key(path,next))) return failed;
    if (replace_file(path,*data)) return {};
    if (*before!=next && !save_skip_key(path,*before)) return std::unexpected(SaveError::SkipRollback);
    return failed;
} catch (...) { return std::unexpected(SaveError::Write); }

static bool read_flag(const std::filesystem::path& config,const wchar_t* name,std::string_view on) noexcept try {
    if (config.empty()) return false;
    const auto path=config.parent_path()/name;
    wil::unique_hfile file(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    char data[5]{};
    DWORD n{};
    return file && ReadFile(file.get(),data,sizeof(data),&n,nullptr) && n==4 &&
           std::string_view(data,n)==on;
} catch (...) { return false; }

bool load_wps(const std::filesystem::path& config) noexcept {
    return read_flag(config,L"wps.v1","THW1");
}
bool load_wpp(const std::filesystem::path& config) noexcept {
    return read_flag(config,L"wpp.v1","THP1");
}
bool save_wpp(const std::filesystem::path& config,bool enabled) noexcept try {
    return !config.empty() && replace_file(config.parent_path()/L"wpp.v1",enabled?"THP1":"THP0");
} catch (...) { return false; }

bool save_wps(const std::filesystem::path& config,bool enabled) noexcept try {
    return !config.empty() && replace_file(config.parent_path()/L"wps.v1",enabled?"THW1":"THW0");
} catch (...) { return false; }

Appearance load_appearance(const std::filesystem::path& config) noexcept try {
    if (config.empty()) return {};
    const auto path=config.parent_path()/L"appearance.v1";
    wil::unique_hfile file(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    char data[7]{};
    DWORD n{};
    if (!file || !ReadFile(file.get(),data,sizeof(data),&n,nullptr) || n!=6 ||
        std::string_view(data,3)!="TH1" || data[3]<'0' || data[3]>'2' || data[4]<'0' ||
        data[4]>'2' || (data[5]!='0' && data[5]!='1')) return {};
    return {Theme(data[3]-'0'),Notice(data[4]-'0'),data[5]=='1'};
} catch (...) { return {}; }

bool save_appearance(const std::filesystem::path& config,Appearance value) noexcept try {
    if (config.empty() || unsigned(value.theme)>2 || unsigned(value.notice)>2) return false;
    std::string data="TH1";
    data+=char('0'+int(value.theme));
    data+=char('0'+int(value.notice));
    data+=value.introduced?'1':'0';
    return replace_file(config.parent_path()/L"appearance.v1",data);
} catch (...) { return false; }

bool should_introduce(const std::filesystem::path& config,bool quiet) noexcept try {
    if (quiet || config.empty()) return false;
    const auto folder=config.parent_path();
    return !std::filesystem::exists(config) && !std::filesystem::exists(folder/L"language.v1") &&
        !std::filesystem::exists(folder/L"appearance.v1") &&
        !std::filesystem::exists(folder/L"wps.v1") && !std::filesystem::exists(folder/L"wpp.v1") &&
        !std::filesystem::exists(folder/skip_file);
} catch (...) { return false; }

Language load_language(const std::filesystem::path& config) noexcept try {
    if (config.empty()) return Language::System;
    const auto file=config.parent_path()/L"language.v1";
    wil::unique_hfile handle(CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    char buffer[16]{};
    DWORD n{};
    if (handle && ReadFile(handle.get(),buffer,sizeof(buffer),&n,nullptr)) {
        const std::string_view value{buffer,n};
        if (value=="zh-CN") return Language::Chinese;
        if (value=="en") return Language::English;
    }
    return Language::System;
} catch (...) { return Language::System; }

bool save_language(const std::filesystem::path& config, Language choice) noexcept try {
    if (config.empty()) return false;
    const auto file=config.parent_path()/L"language.v1";
    switch (choice) {
    case Language::Chinese: return replace_file(file,"zh-CN");
    case Language::English: return replace_file(file,"en");
    case Language::System: return replace_file(file,"system");
    }
    return false;
} catch (...) { return false; }

UINT Hotkeys::modifiers(WORD key) noexcept {
    const BYTE flags = HIBYTE(key);
    return ((flags & HOTKEYF_CONTROL) ? MOD_CONTROL : 0u) |
           ((flags & HOTKEYF_ALT) ? MOD_ALT : 0u) |
           ((flags & HOTKEYF_SHIFT) ? MOD_SHIFT : 0u);
}

Hotkeys::Hotkeys(HWND hwnd) : Hotkeys(
    [hwnd](int id, WORD key) {
        return RegisterHotKey(hwnd, id, modifiers(key) | MOD_NOREPEAT, LOBYTE(key)) != FALSE;
    }, [hwnd](int id) { UnregisterHotKey(hwnd, id); }) {}
Hotkeys::Hotkeys(Acquire acquire, Release release)
    : acquire_(std::move(acquire)), release_(std::move(release)) {}
Hotkeys::~Hotkeys() {
    for (auto b : active_) if (b.key) release_(b.id);
}

Keys Hotkeys::active_keys() const noexcept {
    Keys result{};
    for (std::size_t i=0;i<active_.size();++i) result[i]=active_[i].key;
    return result;
}

// At startup an unavailable chord must not take other shortcuts offline.
// User-initiated changes still commit the complete set or none of it.
bool Hotkeys::register_available(const Keys& keys) {
    if (!valid_keys(keys)) return false;
    Keys available{};
    for (std::size_t i=0;i<keys.size();++i) {
        if (!keys[i]) continue;
        available[i]=keys[i];
        if (!apply(available)) available[i]=0;
    }
    return available==keys;
}

bool Hotkeys::apply(const Keys& keys) {
    if (!valid_keys(keys)) return false;
    decltype(active_) next{};
    auto present = [](const auto& list, int id) {
        return std::ranges::any_of(list, [&](Binding b){ return b.id == id; });
    };
    int id = 100;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (!keys[i]) continue;
        auto old = std::ranges::find(active_, keys[i], &Binding::key);
        if (old != active_.end()) next[i] = *old;
        else {
            while (present(active_, id)) ++id;
            if (!acquire_(id, keys[i])) {
                for (auto b : next) if (b.key && !present(active_, b.id)) release_(b.id);
                return false;
            }
            next[i] = {keys[i], id++};
        }
    }
    for (auto b : active_) if (b.key && !present(next, b.id)) release_(b.id);
    active_ = next;
    return true;
}

int Hotkeys::action(int id, LPARAM message) const noexcept {
    for (int i = 0; i < shortcut_count; ++i) {
        const auto b = active_[i];
        if (b.key && id == b.id && HIWORD(message) == LOBYTE(b.key) &&
            (static_cast<UINT>(LOWORD(message)) & ~static_cast<UINT>(MOD_NOREPEAT)) == modifiers(b.key)) return i;
    }
    return -1;
}

std::wstring login_command(std::wstring_view image) {
    if (image.empty() || image.contains(L'"') || image.contains(L'\0')) return {};
    return L"\"" + std::wstring(image) + L"\" --quiet";
}

Login classify_login(std::wstring_view command, std::wstring_view target) {
    if (target.empty() || target.size() >= 260) return Login::Unavailable;
    if (command.empty()) return Login::Disabled;
    if (same(command, target)) return Login::Enabled;
    constexpr std::wstring_view suffix = L"\\TeXHop.exe\" --quiet";
    if (command.front() == L'"' && command.size() > suffix.size() &&
        same(command.substr(command.size()-suffix.size()), suffix)) return Login::Moved;
    return Login::Unavailable;
}

Login login_state(HKEY user) {
#ifdef TEXHOP_STORE
    if (user==HKEY_CURRENT_USER) return store::startup();
#endif
    const auto target = target_command();
    wchar_t value[512]{};
    DWORD size = sizeof(value);
    const auto error = RegGetValueW(user, run_key, run_value, RRF_RT_REG_SZ, nullptr, value, &size);
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
        return classify_login({}, target);
    if (error != ERROR_SUCCESS || !value[0]) return Login::Unavailable;
    return classify_login(value, target);
}

bool change_login(bool enable, HKEY user) {
#ifdef TEXHOP_STORE
    if (user==HKEY_CURRENT_USER) return store::set_startup(enable);
#endif
    const auto previous = login_state(user);
    if (previous == Login::Unavailable) return false;
    if (previous == (enable ? Login::Enabled : Login::Disabled)) return true;
    if (enable) {
        const auto target = target_command();
        if (target.empty() || target.size() >= 260) return false;
        if (RegSetKeyValueW(user, run_key, run_value, REG_SZ, target.c_str(),
            static_cast<DWORD>((target.size() + 1) * sizeof(wchar_t))) != ERROR_SUCCESS) return false;
    } else if (RegDeleteKeyValueW(user, run_key, run_value) != ERROR_SUCCESS) return false;
    return login_state(user) == (enable ? Login::Enabled : Login::Disabled);
}
} // namespace texhop
