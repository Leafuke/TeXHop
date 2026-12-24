#pragma once
#include "app/preferences.hpp"

namespace texhop {
// Changes are staged until Apply or OK. An unchanged login checkbox must
// never repair or change a user's startup registration as a side effect.
class SettingsDialog {
public:
    using Apply = std::function<std::wstring(const Preferences&, std::optional<bool>)>;
    SettingsDialog(Preferences current, Login login, Apply on_apply);
    bool show(HWND owner);
    static INT_PTR CALLBACK dispatch(HWND, UINT, WPARAM, LPARAM) noexcept;
private:
    void init();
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
    Preferences draft_;
    Login login_{};
    Apply apply_;
    bool login_touched_{};
};
} // namespace texhop
