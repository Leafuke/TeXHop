#pragma once
#include "app/preferences.hpp"
#include "app/language.hpp"

namespace texhop {
// Changes are staged until Apply or OK. An unchanged login checkbox must
// never repair or change a user's startup registration as a side effect.
class SettingsDialog {
public:
    using Apply = std::function<std::wstring(const Preferences&, std::optional<bool>)>;
    using ApplyLanguage = std::function<bool(Language)>;
    SettingsDialog(Preferences current, Login login, Apply on_apply, ApplyLanguage apply_language = {});
    bool show(HWND owner);
    static INT_PTR CALLBACK dispatch(HWND, UINT, WPARAM, LPARAM) noexcept;
private:
    void init();
    void translate();
    void page(int id);
    void refresh_list();
    void processes();
    void add(std::wstring name);
    void browse();
    void put_keys(const Keys& keys);
    void show_login();
    void apply(bool close);
    void warn(const wchar_t* text) const;
    bool command(int id, int event);
    HWND hwnd_{};
    Preferences saved_, draft_;
    Login login_{};
    Apply apply_;
    ApplyLanguage apply_language_;
    bool login_touched_{};
};
} // namespace texhop
