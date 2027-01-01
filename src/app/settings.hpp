#pragma once
#include "app/preferences.hpp"
#include "ids.h"
#include "app/language.hpp"

namespace texhop {
// Changes are staged until Apply or OK. An unchanged login checkbox must
// never repair or change a user's startup registration as a side effect.
class SettingsDialog {
public:
    struct Actions {
        std::function<std::wstring(const Preferences&)> preferences;
        std::function<bool(bool)> login;
        std::function<bool(Language)> language;
        std::function<bool(Appearance)> style;
        std::function<void(const wchar_t*)> warning;
    };
    SettingsDialog(Preferences current, Login login, Actions actions, ProfileReview review=ProfileReview::None);
    void sync_automatic(bool enabled, bool saved);
    bool dirty() const;
    bool navigate(const MSG& msg);
    bool open() const noexcept { return hwnd_!=nullptr; }
    static INT_PTR CALLBACK dispatch(HWND, UINT, WPARAM, LPARAM) noexcept;
private:
    void init();
    void translate();
    static INT_PTR CALLBACK page_proc(HWND,UINT,WPARAM,LPARAM) noexcept;
    HWND sheet(int id) const noexcept { return pages_[id-IDD_GENERAL]; }
    void page(int id);
    void layout();
    void translate_page(int id);
    void notice_hint();
    Keys keys() const;
    void update_apply() const;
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
    Actions actions_;
    Appearance appearance_;
    std::array<HWND,4> pages_{};
    int page_{IDD_GENERAL};
    bool login_touched_{}, retry_save_{}, skip_cleared_{};
    ProfileReview review_{};
    bool reviewed() const noexcept;
};
} // namespace texhop
