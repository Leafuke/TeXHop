// Render and exercise only a private, invisible copy of the settings dialog.
// No real user preferences, clipboard access, or login changes. --bindings
// additionally checks an ephemeral registry tree and briefly holds a test chord.
#include "app/settings.hpp"
#include "app/theme.hpp"
#include "app/guide.hpp"
#include "app/confirmation.hpp"
#include "app/window_manager.hpp"
#include "app/about.hpp"
#include "app/details.hpp"
#include "app/center.hpp"
#include "app/export_dialog.hpp"
#include "test.hpp"
#include "ids.h"
#include <wil/resource.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <thread>

namespace {
using namespace texhop;
void test_login() {
    // A new volatile key acts as the *root* of the simulated user profile.
    // Never call the startup helpers with their default HKCU during tests.
    const std::wstring path = L"Software\\TeXHop-QA-" + std::to_wstring(GetCurrentProcessId()) +
        L"-" + std::to_wstring(GetTickCount64());
    wil::unique_hkey profile;
    DWORD disposition{};
    CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, REG_OPTION_VOLATILE,
        KEY_ALL_ACCESS, nullptr, profile.put(), &disposition) == ERROR_SUCCESS);
    CHECK(disposition == REG_CREATED_NEW_KEY && profile);
    auto cleanup = wil::scope_exit([&] {
        RegDeleteTreeW(profile.get(), nullptr);
        profile.reset();
        RegDeleteKeyW(HKEY_CURRENT_USER, path.c_str());
    });
    constexpr auto child = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    wil::unique_hkey run;
    CHECK(RegCreateKeyExW(profile.get(), child, 0, nullptr, REG_OPTION_VOLATILE,
        KEY_ALL_ACCESS, nullptr, run.put(), nullptr) == ERROR_SUCCESS);
    CHECK(login_state(profile.get()) == Login::Disabled);
    CHECK(change_login(true, profile.get()) && login_state(profile.get()) == Login::Enabled);
    const auto old = login_command(L"D:\\old location\\TeXHop.exe");
    CHECK(RegSetValueExW(run.get(), L"TeXHop", 0, REG_SZ, reinterpret_cast<const BYTE*>(old.c_str()),
        static_cast<DWORD>((old.size()+1)*sizeof(wchar_t))) == ERROR_SUCCESS);
    CHECK(login_state(profile.get()) == Login::Moved);
    CHECK(change_login(true, profile.get()) && login_state(profile.get()) == Login::Enabled);
    CHECK(change_login(false, profile.get()) && login_state(profile.get()) == Login::Disabled);
    run.reset();
    CHECK(RegDeleteTreeW(profile.get(), nullptr) == ERROR_SUCCESS);
    profile.reset();
    CHECK(RegDeleteKeyW(HKEY_CURRENT_USER, path.c_str()) == ERROR_SUCCESS);
    cleanup.release();

}
void bindings(HWND window) {
    test_login();
    Hotkeys keys(window);
    const Keys initial{chord(VK_F11)};
    CHECK(keys.apply(initial));
    CHECK(!RegisterHotKey(window, 998, MOD_CONTROL | MOD_ALT | MOD_SHIFT, VK_F11));
    CHECK(keys.apply({}));
    CHECK(RegisterHotKey(window, 998, MOD_CONTROL | MOD_ALT | MOD_SHIFT, VK_F11));
    CHECK(!keys.apply(initial));
    CHECK(UnregisterHotKey(window, 998));
    std::puts("OK isolated login add, move, repair, remove and system hotkey collision.");
}
// Measure the actual dialog labels with the dialog's font at three logical
// DPIs. This does not alter the user's monitor scale or open a visible dialog.
void select_tab(HWND dialog,int id) {
    const auto tabs=GetDlgItem(dialog,IDC_SETTINGS_TABS);
    CHECK(tabs && TabCtrl_SetCurSel(tabs,id-IDD_GENERAL)>=0);
    NMHDR change{tabs,IDC_SETTINGS_TABS,TCN_SELCHANGE};
    SendMessageW(dialog,WM_NOTIFY,IDC_SETTINGS_TABS,reinterpret_cast<LPARAM>(&change));
    CHECK(GetWindowLongPtrW(GetDlgItem(dialog,id),GWL_STYLE)&WS_VISIBLE);
}
void measure(HWND dialog) {
    if (auto tabs=GetDlgItem(dialog,IDC_SETTINGS_TABS))
        measure(GetDlgItem(dialog,IDD_GENERAL+TabCtrl_GetCurSel(tabs)));
    LOGFONTW font{};
    const auto original=reinterpret_cast<HFONT>(SendMessageW(dialog,WM_GETFONT,0,0));
    CHECK(original && GetObjectW(original,sizeof(font),&font));
    const auto base=GetDpiForWindow(dialog);
    const auto dc=CreateCompatibleDC(nullptr);
    CHECK(base && dc);
    const auto height=font.lfHeight;
    for (int dpi:{96,144,192}) {
        font.lfHeight=MulDiv(height,dpi,base);
        const auto scaled=CreateFontIndirectW(&font);
        CHECK(scaled);
        auto prev=SelectObject(dc,scaled);
        for (auto item=GetWindow(dialog,GW_CHILD);item;item=GetWindow(item,GW_HWNDNEXT)) {
            wchar_t cls[48]{}, label[512]{};
            GetClassNameW(item,cls,48);
            const bool button=std::wstring_view(cls)==L"Button";
            if (!button && std::wstring_view(cls)!=L"Static") continue;
            if (!GetWindowTextW(item,label,512)) continue;
            if (!button && (GetWindowLongPtrW(item,GWL_STYLE)&SS_TYPEMASK)==SS_ICON) continue;
            RECT area{};
            GetClientRect(item,&area);
            const auto type=GetWindowLongPtrW(item,GWL_STYLE)&BS_TYPEMASK;
            const auto padding=button ? (type==BS_AUTOCHECKBOX || type==BS_AUTORADIOBUTTON ? 22 : 6) : 0;
            const int width=MulDiv(area.right,dpi,base)-MulDiv(padding,dpi,96);
            const int available=MulDiv(area.bottom,dpi,base);
            RECT drawn{0,0,width,0};
            DrawTextW(dc,label,-1,&drawn,DT_CALCRECT|(button?DT_SINGLELINE:DT_WORDBREAK));
            if (drawn.right>width+1 || drawn.bottom>available+1) {
                std::printf("Overflow ID %d at %d: %ldx%ld vs %dx%d\n",
                    GetDlgCtrlID(item),dpi,drawn.right,drawn.bottom,width,available);
                throw std::runtime_error("Dialog text clipping");
            }
        }
        SelectObject(dc,prev);
        DeleteObject(scaled);
    }
    DeleteDC(dc);
}
void check_partial_apply() {
    for (auto lang:{Language::Chinese,Language::English}) {
        select_language(lang);
        Preferences live;
        live.skip_known=false;
        int saves{},logins{},warnings{};
        bool allow_login{},allow_prefs{true};
        SettingsDialog::Actions actions;
        actions.preferences=[&](const Preferences& next) {
            if (!allow_prefs) return std::wstring(tr(Msg::SaveFailed));
            live=next;
            ++saves;
            return std::wstring{};
        };
        actions.login=[&](bool enabled) { ++logins; return enabled && allow_login; };
        actions.warning=[&](const wchar_t*) { ++warnings; };
        SettingsDialog view(live,Login::Disabled,std::move(actions));
        wil::unique_hwnd window(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SETTINGS),
            nullptr,SettingsDialog::dispatch,reinterpret_cast<LPARAM>(&view)));
        CHECK(window && !IsWindowVisible(window.get()));
        const auto general=GetDlgItem(window.get(),IDD_GENERAL);
        auto click=[&](int id){SendDlgItemMessageW(id==IDC_APPLY?window.get():general,id,BM_CLICK,0,0);};
        click(IDC_AUTO);
        click(IDC_LOGIN);
        click(IDC_APPLY);
        CHECK(live.automatic && !live.skip_known && saves==1 && logins==1 && warnings==1 && view.dirty());
        click(IDC_APPLY);
        CHECK(saves==1 && logins==2 && warnings==2 && view.dirty());
        click(IDC_LOGIN);
        CHECK(!view.dirty());
        click(IDC_AUTO);
        CHECK(view.dirty() && IsWindowEnabled(GetDlgItem(window.get(),IDC_APPLY)));
        click(IDC_APPLY);
        CHECK(!live.automatic && !live.skip_known && saves==2 && logins==2 && !view.dirty());
        allow_login=true;
        click(IDC_LOGIN);
        click(IDC_APPLY);
        CHECK(saves==2 && logins==3 && !view.dirty());
        select_tab(window.get(),IDD_HOTKEYS);
        measure(window.get());
        CHECK(!view.dirty());
        SendDlgItemMessageW(GetDlgItem(window.get(),IDD_HOTKEYS),IDC_CLEAR5,BM_CLICK,0,0);
        CHECK(view.dirty());
        allow_prefs=false;
        click(IDC_APPLY);
        CHECK(view.dirty() && !live.skip_known && warnings==3);
        allow_prefs=true;
        SendDlgItemMessageW(window.get(),IDOK,BM_CLICK,0,0);
        CHECK(!view.open() && live.skip_known && !live.keys[skip_shortcut] && saves==3);
        window.release(); // IDOK destroyed the dialog.
    }
    select_language(Language::Chinese);
}
void check_profile_review() {
    for (auto review:{ProfileReview::Rebuild,ProfileReview::Reloaded}) {
        for (auto lang:{Language::Chinese,Language::English}) {
            select_language(lang);
            int saves{},warnings{},languages{};
            SettingsDialog::Actions actions;
            actions.preferences=[&](const Preferences&){++saves;return std::wstring{};};
            actions.warning=[&](const wchar_t*){++warnings;};
            actions.language=[&](Language next){++languages;select_language(next);return true;};
            SettingsDialog view({},Login::Disabled,actions,review);
            wil::unique_hwnd window(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SETTINGS),
                nullptr,SettingsDialog::dispatch,reinterpret_cast<LPARAM>(&view)));
            const auto sources=GetDlgItem(window.get(),IDD_SOURCES);
            const auto general=GetDlgItem(window.get(),IDD_GENERAL);
            CHECK(sources && general && !view.dirty());
            measure(window.get());
            select_tab(window.get(),IDD_GENERAL);
            SendDlgItemMessageW(general,IDC_LANGUAGE,CB_SETCURSEL,int(Language::System),0);
            SendMessageW(window.get(),WM_COMMAND,MAKEWPARAM(IDC_LANGUAGE,CBN_SELCHANGE),0);
            SendDlgItemMessageW(window.get(),IDC_APPLY,BM_CLICK,0,0);
            CHECK(!saves && !warnings && languages==1 && !view.dirty());
            SendDlgItemMessageW(general,IDC_AUTO,BM_CLICK,0,0);
            SendDlgItemMessageW(window.get(),IDOK,BM_CLICK,0,0);
            CHECK(view.open() && !saves && warnings==1 && view.dirty());
            SendDlgItemMessageW(sources,IDC_REVIEW_PROFILE,BM_CLICK,0,0);
            SendDlgItemMessageW(window.get(),IDC_APPLY,BM_CLICK,0,0);
            CHECK(saves==1 && !view.dirty());
            CHECK(!(GetWindowLongPtrW(GetDlgItem(sources,IDC_REVIEW_PROFILE),GWL_STYLE)&WS_VISIBLE));
            SettingsDialog unchanged({},Login::Disabled,std::move(actions),review);
            const auto other=CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SETTINGS),
                nullptr,SettingsDialog::dispatch,reinterpret_cast<LPARAM>(&unchanged));
            CHECK(other && unchanged.open());
            SendDlgItemMessageW(other,IDOK,BM_CLICK,0,0);
            CHECK(saves==1 && !unchanged.open());
        }
    }
    select_language(Language::Chinese);
}
struct SimulatedLogin final : LoginOperation {
    Login result{Login::Disabled};
    Wake signal;
    std::function<void()> reenter;
    int advances{},steps{1};
    bool immediate{},cancelled{};
    std::optional<Login> advance(const Wake& wake,std::chrono::steady_clock::time_point) noexcept override {
        if (++advances<=steps) {
            signal=wake;
            if (reenter) reenter();
            if (immediate) signal();
            return {};
        }
        return result;
    }
    void cancel() noexcept override { cancelled=true; }
};

MSG login_message(HWND window) {
    MSG message{};
    CHECK(PeekMessageW(&message,window,StartupRequest::completed,StartupRequest::completed,PM_REMOVE));
    return message;
}

void check_async_login() {
    using Clock=std::chrono::steady_clock;
    std::shared_ptr<SimulatedLogin> work;
    std::optional<bool> requested;
    int requests{},saves{},warnings{};
    SettingsDialog::Actions actions;
    actions.begin_login=[&](std::optional<bool> change) {
        requested=change;
        ++requests;
        return work=std::make_shared<SimulatedLogin>();
    };
    actions.preferences=[&](const Preferences&) {++saves;return std::wstring{};};
    actions.warning=[&](const wchar_t*) {++warnings;};
    SettingsDialog view({},Login::Unavailable,actions);
    wil::unique_hwnd window(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SETTINGS),
        nullptr,SettingsDialog::dispatch,reinterpret_cast<LPARAM>(&view)));
    const auto h=window.get(),general=GetDlgItem(h,IDD_GENERAL),login=GetDlgItem(general,IDC_LOGIN);
    auto advance=[&] {
        const auto msg=login_message(h);
        DispatchMessageW(&msg);
        return msg.wParam;
    };
    CHECK(h && login && !IsWindowVisible(h) && !IsWindowEnabled(login) && !work->advances);
    CHECK(!requested && requests==1 && IsWindowEnabled(GetDlgItem(general,IDC_AUTO)));
    work->immediate=true;
    const auto first=advance();
    CHECK(work->advances==1 && !IsWindowEnabled(login));
    CHECK(advance()==first && work->advances==2 && IsWindowEnabled(login));
    SendDlgItemMessageW(general,IDC_AUTO,BM_CLICK,0,0);
    SendDlgItemMessageW(general,IDC_LOGIN,BM_CLICK,0,0);
    SendDlgItemMessageW(h,IDOK,BM_CLICK,0,0);
    CHECK(saves==1 && requests==2 && requested==true && view.open());
    CHECK(!IsWindowEnabled(login) && !IsWindowEnabled(GetDlgItem(h,IDOK)));
    SendMessageW(h,WM_COMMAND,IDC_APPLY,0);
    SendMessageW(h,WM_COMMAND,IDOK,0);
    CHECK(requests==2 && saves==1);
    const auto second=advance();
    CHECK(first!=second && work->advances==1);
    SendMessageW(h,StartupRequest::completed,first,0);
    SendMessageW(h,WM_TIMER,first,0);
    CHECK(work->advances==1 && !work->cancelled);
    SendDlgItemMessageW(general,IDC_WPS,BM_CLICK,0,0); // edit after OK, keep it
    work->result=Login::Enabled;
    std::thread(work->signal).join();
    CHECK(work->advances==1 && !IsWindowEnabled(login));
    CHECK(advance()==second && view.open() && view.dirty() && IsWindowEnabled(login));
    SendDlgItemMessageW(h,IDC_APPLY,BM_CLICK,0,0);
    CHECK(saves==2 && requests==2 && !view.dirty());
    SendDlgItemMessageW(general,IDC_LOGIN,BM_CLICK,0,0);
    SendDlgItemMessageW(h,IDC_APPLY,BM_CLICK,0,0);
    CHECK(requested==false && requests==3);
    advance();
    work->result=Login::Enabled; // denial, the user can retry without rewriting preferences
    work->signal();
    advance();
    CHECK(view.dirty() && warnings==1 && IsWindowEnabled(login) && !IsDlgButtonChecked(general,IDC_LOGIN));
    SendDlgItemMessageW(h,IDC_APPLY,BM_CLICK,0,0);
    advance();
    work->result=Login::Enforced;
    work->signal();
    advance();
    CHECK(!view.dirty() && !IsWindowEnabled(login) && IsDlgButtonChecked(general,IDC_LOGIN));
    CHECK(saves==2 && requests==4 && warnings==2);
    measure(h);

    StartupRequest timeout;
    auto late=std::make_shared<SimulatedLogin>();
    CHECK(timeout.start(h,late) && !timeout.start(h,late));
    const auto queued=login_message(h);
    CHECK(!timeout.receive(queued.message,queued.wParam));
    late->signal();
    CHECK(timeout.receive(WM_TIMER,queued.wParam,Clock::now()+StartupRequest::timeout)==Login::Unavailable);
    CHECK(!timeout.pending() && late->cancelled && late->advances==1);
    auto newer=std::make_shared<SimulatedLogin>();
    CHECK(timeout.start(h,newer));
    const auto stale=login_message(h);
    CHECK(!timeout.receive(stale.message,stale.wParam) && !newer->advances);
    late->signal();
    const auto next=login_message(h);
    CHECK(!timeout.receive(next.message,next.wParam) && newer->advances==1);
    timeout.cancel();
    CHECK(newer->cancelled);
    auto expired=std::make_shared<SimulatedLogin>();
    CHECK(timeout.start(h,expired));
    const auto first_stage=login_message(h);
    expired->reenter=[&] {
        (void)timeout.receive(WM_TIMER,first_stage.wParam,Clock::now()+StartupRequest::timeout);
    };
    CHECK(timeout.receive(first_stage.message,first_stage.wParam)==Login::Unavailable);
    CHECK(expired->cancelled && !timeout.pending());
    auto two=std::make_shared<SimulatedLogin>();
    two->steps=2;
    CHECK(timeout.start(h,two));
    const auto begin=login_message(h);
    CHECK(!timeout.receive(begin.message,begin.wParam));
    const auto previous=two->signal;
    previous();
    const auto lookup=login_message(h);
    CHECK(!timeout.receive(lookup.message,lookup.wParam));
    previous(); // An old delegate cannot complete the enable operation.
    CHECK(!timeout.receive(lookup.message,lookup.wParam) && two->advances==2);
    std::thread(two->signal).join();
    const auto enabled=login_message(h);
    CHECK(timeout.receive(enabled.message,enabled.wParam)==two->result && two->advances==3);
    SettingsDialog closing({},Login::Unavailable,std::move(actions));
    auto other=CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SETTINGS),
        nullptr,SettingsDialog::dispatch,reinterpret_cast<LPARAM>(&closing));
    CHECK(other && closing.open());
    auto message=login_message(other);
    DispatchMessageW(&message);
    DestroyWindow(other);
    CHECK(work->cancelled && !closing.open());
    std::thread(work->signal).join();
    CHECK(!PeekMessageW(&message,nullptr,StartupRequest::completed,StartupRequest::completed,PM_REMOVE));
    SettingsDialog::Actions nested;
    auto retiring=std::make_shared<SimulatedLogin>();
    nested.begin_login=[retiring](std::optional<bool>){return retiring;};
    auto active=std::make_shared<SettingsDialog>(Preferences{},Login::Unavailable,nested);
    std::weak_ptr<SettingsDialog> old=active;
    auto create=[&] {
        return CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SETTINGS),
            nullptr,SettingsDialog::dispatch,reinterpret_cast<LPARAM>(active.get()));
    };
    HWND visible=create();
    bool retained{};
    retiring->reenter=[&] {
        DestroyWindow(visible);
        active=std::make_shared<SettingsDialog>(Preferences{},Login::Disabled,SettingsDialog::Actions{});
        visible=create();
        retained=!old.expired();
    };
    message=login_message(visible);
    DispatchMessageW(&message);
    CHECK(retained && old.expired() && active->open() && retiring->cancelled);
    retiring->signal();
    CHECK(!PeekMessageW(&message,nullptr,StartupRequest::completed,StartupRequest::completed,PM_REMOVE));
    CHECK(IsWindowEnabled(GetDlgItem(GetDlgItem(visible,IDD_GENERAL),IDC_LOGIN)));
    DestroyWindow(visible);
    std::puts("OK asynchronous startup, policy changes, generation, timeout and late completion.");
}
void check_navigation() {
    static HWND activated{};
    ui::WindowManager windows([](HWND h){ activated=h; });
    SettingsDialog prefs({},Login::Disabled,{});
    RecentConversion recent;
    DetailsDialog details(recent,[]{return false;});
    diagnostics::History log;
    DiagnosticsDialog center(log);
    CHECK(windows.open(nullptr,IDD_SETTINGS,SettingsDialog::dispatch,&prefs));
    const auto settings=windows.find(IDD_SETTINGS);
    CHECK(settings && !IsWindowVisible(settings));
    CHECK(windows.open(nullptr,IDD_DETAILS,DetailsDialog::dispatch,&details));
    CHECK(windows.open(nullptr,IDD_CENTER,DiagnosticsDialog::dispatch,&center));
    const auto diagnostics=windows.find(IDD_CENTER);
    CHECK(diagnostics && !IsWindowVisible(diagnostics));
    for (int i=0;i<100;++i) {
        auto target=i%2?settings:diagnostics;
        SendMessageW(target,WM_ACTIVATE,WA_ACTIVE,0);
        CHECK(windows.front()==target);
        CHECK(ui::tray_action(WM_CONTEXTMENU,true,true)==ui::TrayAction::Menu);
        CHECK(ui::tray_action(NIN_SELECT,true,true)==ui::TrayAction::Activate);
        CHECK(windows.activate(windows.front()) && activated==target);
        CHECK(windows.open(nullptr,IDD_SETTINGS,SettingsDialog::dispatch,&prefs));
        CHECK(windows.find(IDD_SETTINGS)==settings && activated==settings);
        prefs.sync_automatic(i%2==0,true);
        CHECK(!prefs.dirty());
    }
    EnableWindow(settings,FALSE);
    CHECK(windows.modal());
    EnableWindow(settings,TRUE);
    CHECK(!windows.modal());
    SendMessageW(settings,WM_CLOSE,0,0);
    CHECK(!windows.find(IDD_SETTINGS) && !prefs.open());
    CHECK(windows.find(IDD_CENTER)==diagnostics);
    Guide guide{true,false,false};
    CHECK(windows.open(nullptr,IDD_GUIDE,Guide::dispatch,&guide));
    ui::shortcut_owner=diagnostics;
    CHECK(PostMessageW(diagnostics,WM_HOTKEY,100,0));
    SendMessageW(windows.find(IDD_GUIDE),WM_CLOSE,0,0);
    MSG pending{};
    CHECK(!PeekMessageW(&pending,diagnostics,WM_HOTKEY,WM_HOTKEY,PM_REMOVE));
    ui::shortcut_owner=nullptr;
    windows.close_all();
    CHECK(!windows.find(IDD_CENTER) && !windows.find(IDD_DETAILS));
    std::puts("OK modeless settings, details and diagnostics: 100 activation/menu cycles.");
}
// Time only the synchronous work on the UI thread, without showing a window,
// accessing user preferences or involving the real clipboard.
void benchmark() {
    using namespace std::chrono;
    ui::appearance.theme=Theme::Light;
    diagnostics::History history;
    history.start(Clock::now());
    Report report;
    report.started=Clock::now();
    report.mode=Mode::Auto;
    report.commit.state=CommitState::Published;
    auto append=[&] {
        ++report.commit.job_id;
        CHECK(history.record(report,Clock::now()));
    };
    for (std::size_t i=0;i<diagnostics::History::capacity;++i) append();
    auto run=[](const char* name,int count,auto test) {
        std::vector<double> times;
        for (int n=-5;n<count;++n) {
            const auto elapsed=test();
            if (n>=0) times.push_back(duration<double,std::micro>(elapsed).count());
        }
        std::ranges::sort(times);
        std::printf("%s n=%d us p50=%.2f p95=%.2f\n",name,count,times[count/2],times[count*95/100]);
    };
    auto open=[](int id,DLGPROC proc,auto& view) {
        const auto start=Clock::now();
        wil::unique_hwnd dialog(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(id),
            nullptr,proc,reinterpret_cast<LPARAM>(&view)));
        const auto elapsed=Clock::now()-start;
        CHECK(dialog && !IsWindowVisible(dialog.get()));
        return elapsed;
    };
    run("settings.open",51,[&] {
        SettingsDialog settings({},Login::Disabled,{});
        return open(IDD_SETTINGS,SettingsDialog::dispatch,settings);
    });
    run("diagnostics.open.full",51,[&] {
        DiagnosticsDialog center(history);
        return open(IDD_CENTER,DiagnosticsDialog::dispatch,center);
    });
    DiagnosticsDialog center(history);
    wil::unique_hwnd window(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_CENTER),
        nullptr,DiagnosticsDialog::dispatch,reinterpret_cast<LPARAM>(&center)));
    CHECK(window && !IsWindowVisible(window.get()));
    run("diagnostics.unchanged",501,[&] {
        const auto start=Clock::now();
        center.refresh();
        return Clock::now()-start;
    });
    run("diagnostics.roll",501,[&] {
        append();
        const auto start=Clock::now();
        center.refresh();
        return Clock::now()-start;
    });
}

LRESULT CALLBACK count_writes(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) {
    if (msg==WM_SETTEXT || msg==LVM_SETITEMCOUNT) ++*reinterpret_cast<unsigned*>(data);
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(hwnd,count_writes,id);
    return DefSubclassProc(hwnd,msg,w,l);
}

void check_history_view() {
    using namespace std::chrono;
    diagnostics::History log;
    const auto start=Clock::now();
    log.start(start);
    Report sample;
    sample.started=start;
    auto add=[&] {
        ++sample.commit.job_id;
        sample.elapsed=milliseconds(sample.commit.job_id);
        CHECK(log.record(sample,Clock::now()));
    };
    for (std::size_t i=0;i<log.capacity;++i) add();
    unsigned writes{};
    DiagnosticsDialog center(log);
    wil::unique_hwnd h(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_CENTER),
        nullptr,DiagnosticsDialog::dispatch,reinterpret_cast<LPARAM>(&center)));
    CHECK(h && !IsWindowVisible(h.get()));
    const auto list=GetDlgItem(h.get(),IDC_RECORD_LIST);
    CHECK(ListView_GetItemCount(list)==200 && (GetWindowLongPtrW(list,GWL_STYLE)&LVS_OWNERDATA));
    CHECK(ListView_GetExtendedListViewStyle(list)&LVS_EX_DOUBLEBUFFER);
    CHECK(ListView_GetNextItem(list,-1,LVNI_SELECTED)==199);
    for (int id:{IDC_RECORD_LIST,IDC_RECORD_INFO,IDC_RECORD_TECH_TEXT,IDC_TRACE_STATUS,IDC_RECORD_HELP,IDC_RECORD_TOGGLE})
        CHECK(SetWindowSubclass(GetDlgItem(h.get(),id),count_writes,3,reinterpret_cast<DWORD_PTR>(&writes)));
    for (int i=0;i<100;++i) center.refresh();
    CHECK(writes==0);
    ListView_SetItemState(list,1,LVIS_SELECTED,LVIS_SELECTED);
    const auto frozen=center.selected();
    CHECK(frozen.size()==2 && frozen[0].ordinal==2 && frozen[1].ordinal==200);
    add();
    CHECK(center.selected().empty()); // A stale view cannot export the row at the old index.
    center.refresh();
    CHECK(ListView_GetNextItem(list,-1,LVNI_SELECTED)==0);
    CHECK(ListView_GetNextItem(list,-1,LVNI_FOCUSED)==198);
    CHECK(center.selected().size()==2 && center.selected()[0].ordinal==2 && center.selected()[1].ordinal==200);
    add();
    center.refresh();
    CHECK(center.selected().size()==1 && center.selected()[0].ordinal==200);
    select_language(Language::English);
    center.translate();
    CHECK(center.selected().size()==1 && center.selected()[0].ordinal==200);
    for (std::size_t i=0;i<log.capacity;++i) add();
    center.refresh();
    CHECK(center.selected().empty() && ListView_GetSelectedCount(list)==0);
    CHECK(frozen[0].ordinal==2 && frozen[1].ordinal==200);
    log.expire(start+minutes(16));
    center.refresh();
    CHECK(ListView_GetItemCount(list)==0 && !IsWindowEnabled(GetDlgItem(h.get(),IDC_RECORD_EXPORT)));
    select_language(Language::Chinese);
    std::puts("OK virtual history, no redundant writes, stable selection, eviction and snapshot.");
}

void check_resources() {
    const auto proc=GetCurrentProcess();
    DWORD gdi{},user{},handles{};
    for (int i=0;i<=100;++i) {
        ui::appearance.theme=Theme(i%3);
        {
            SettingsDialog settings({},Login::Disabled,{});
            Guide state{true,false,false};
            RecentConversion recent;
            DetailsDialog details(recent,[]{ return false; });
            diagnostics::History history;
            DiagnosticsDialog center(history);
            ExportDialog exporter({diagnostics::Event{}});
            const auto create=[](int id,DLGPROC callback,auto& view) {
                wil::unique_hwnd window(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(id),
                    nullptr,callback,reinterpret_cast<LPARAM>(&view)));
                CHECK(window && !IsWindowVisible(window.get()));
                return window;
            };
            auto guide=create(IDD_GUIDE,Guide::dispatch,state);
            auto about=create(IDD_ABOUT,about_proc,state);
            Confirmation prompt{42,FormatRisk::Object};
            auto confirm=create(IDD_CONFIRM_TEXT,Confirmation::dispatch,prompt);
            auto prefs=create(IDD_SETTINGS,SettingsDialog::dispatch,settings);
            auto detail=create(IDD_DETAILS,DetailsDialog::dispatch,details);
            auto diag=create(IDD_CENTER,DiagnosticsDialog::dispatch,center);
            auto preview=create(IDD_EXPORT,ExportDialog::dispatch,exporter);
            for (int id:{IDD_APPEARANCE,IDD_SOURCES,IDD_HOTKEYS}) select_tab(prefs.get(),id);
            SendDlgItemMessageW(diag.get(),IDC_RECORD_TOGGLE,BM_CLICK,0,0);
            for (int refresh=0;refresh<5;++refresh) details.refresh();
            SendMessageW(prefs.get(),WM_THEMECHANGED,0,0);
            SendMessageW(diag.get(),WM_SETTINGCHANGE,0,0);
        }
        if (i%10==0) {
            DWORD now{};
            CHECK(GetProcessHandleCount(proc,&now));
            const auto g=GetGuiResources(proc,GR_GDIOBJECTS);
            const auto u=GetGuiResources(proc,GR_USEROBJECTS);
            std::printf("closed_sets=%d GDI=%lu USER=%lu Handles=%lu\n",i+1,g,u,now);
            if (!i) { gdi=g; user=u; handles=now; }
            else CHECK(g<=gdi+2 && u<=user+2 && now<=handles+4);
        }
    }
}

void capture(HWND dialog, const char* name) {
    RECT r{};
    GetClientRect(dialog, &r);
    const int width = r.right, height = r.bottom;
    const auto dc = CreateCompatibleDC(nullptr);
    CHECK(dc);
    BITMAPINFO info{};
    auto& h = info.bmiHeader;
    h.biSize = sizeof(h);
    h.biWidth = width; h.biHeight = height;
    h.biPlanes = 1; h.biBitCount = 32;
    void* data{};
    const auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &data, nullptr, 0);
    CHECK(bitmap && data);
    const auto old = SelectObject(dc, bitmap);
    // Rendering msctls_hotkey32 via WM_PRINT on an invisible parent
    // produces blank controls. Show without activation entirely outside
    // the virtual screen for the synchronous paint, then hide immediately.
    RECT outer{};
    GetWindowRect(dialog, &outer);
    const auto style = GetWindowLongPtrW(dialog, GWL_EXSTYLE);
    SetWindowLongPtrW(dialog, GWL_EXSTYLE, style | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
    SetWindowPos(dialog, nullptr, GetSystemMetrics(SM_XVIRTUALSCREEN) - (outer.right-outer.left) - 200,
                 GetSystemMetrics(SM_YVIRTUALSCREEN), 0, 0,
                 SWP_NOZORDER | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
    RedrawWindow(dialog, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    // Let the themed radio buttons finish the transition before printing.
    Sleep(220);
    bool painted=false;
    for(int attempt=0;attempt<4 && !painted;++attempt) {
        if (attempt) Sleep(60);
        RedrawWindow(dialog,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        // A fully off-screen window can have an empty compositor surface.
        // Settings controls can also paint only partially through DWM.
        // Use synchronous painting while the off-screen window is visible.
        if (GetDlgItem(dialog,IDC_SETTINGS_TABS) || GetDlgItem(dialog,IDC_EXPORT_SUMMARY) || attempt==3) {
            SendMessageW(dialog,WM_ERASEBKGND,reinterpret_cast<WPARAM>(dc),0);
            SendMessageW(dialog,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
            for (auto item=GetWindow(GetWindow(dialog,GW_CHILD),GW_HWNDLAST);item;item=GetWindow(item,GW_HWNDPREV)) {
                if (!IsWindowVisible(item)) continue;
                RECT bounds{};
                GetWindowRect(item,&bounds);
                MapWindowPoints(nullptr,dialog,reinterpret_cast<POINT*>(&bounds),2);
                const auto saved=SaveDC(dc);
                IntersectClipRect(dc,bounds.left,bounds.top,bounds.right,bounds.bottom);
                SetViewportOrgEx(dc,bounds.left,bounds.top,nullptr);
                SendMessageW(item,WM_PRINT,reinterpret_cast<WPARAM>(dc),
                    PRF_NONCLIENT|PRF_CLIENT|PRF_ERASEBKGND|PRF_CHILDREN);
                RestoreDC(dc,saved);
            }
        } else if (!PrintWindow(dialog,dc,PW_CLIENTONLY|PW_RENDERFULLCONTENT)) continue;
        GdiFlush();
        const auto pixels=static_cast<DWORD*>(data);
        for(int i=1;i<width*height;++i) {
            if ((pixels[i]&0xffffff)!=(pixels[0]&0xffffff)) { painted=true; break; }
        }
    }
    ShowWindow(dialog, SW_HIDE);
    CHECK(painted);
    GdiFlush();
    BITMAPFILEHEADER header{};
    header.bfType = 0x4D42;
    header.bfOffBits = sizeof(header) + sizeof(h);
    header.bfSize = header.bfOffBits + width * height * 4;
    std::ofstream file(name, std::ios::binary);
    file.write(reinterpret_cast<const char*>(&header), sizeof(header));
    file.write(reinterpret_cast<const char*>(&h), sizeof(h));
    file.write(static_cast<const char*>(data), width * height * 4);
    CHECK(file.good());
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

void original_report(Language lang) {
    using namespace diagnostics;
    Snapshot source;
    source.original=LR"(样例 $x$ 和 $\phantom{x}+a$)";
    source.html_backup=encode_cf_html(R"(<p>样例 $x$ 和 $\phantom{x}+a$</p>)").value();
    source.format_names.append(L"CF_UNICODETEXT");
    source.format_names.append(L"HTML Format");
    const auto input=prepare_selection(source).value();
    Limits limits;
    limits.wps=limits.wpp=true;
    const auto result=input.convert(limits);
    CHECK(result && result->report().first_wps_issue==2);
    Report r;
    r.commit.job_id=1;
    r.commit.state=CommitState::Published;
    r.read_attempted=r.render_attempted=r.publish_attempted=true;
    r.commit.has_text=r.commit.has_new_html=r.commit.has_wps=r.commit.has_wpp=true;
    r.wps_requested=r.wpp_requested=true;
    r.conversion=result->report();
    r.profile=inspection::profile(input,result,limits);
    CaptureSession session;
    auto now=Clock::now();
    CHECK(session.arm(1,now));
    session.observe(2,false,now);
    auto ticket=session.bind(Mode::Manual,2,now).lock();
    ticket->data.input(source);
    ticket->data.output(*result);
    ticket->finish(r);
    auto data=session.original(Clock::now());
    CHECK(data);
    ExportDialog dialog(session);
    wil::unique_hwnd view(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_RAW_EXPORT),
        nullptr,ExportDialog::dispatch,reinterpret_cast<LPARAM>(&dialog)));
    CHECK(view && !IsWindowEnabled(GetDlgItem(view.get(),IDOK)));
    auto check=[&](int id) {SendDlgItemMessageW(view.get(),id,BM_CLICK,0,0);};
    for (int i=0;i<static_cast<int>(part_count);++i) {
        const int id=IDC_RAW_CHOICE+i;
        CHECK(IsDlgButtonChecked(view.get(),id)==BST_UNCHECKED && IsWindowEnabled(GetDlgItem(view.get(),id)));
        check(id);
        CHECK(IsDlgButtonChecked(view.get(),id)==BST_CHECKED);
        CHECK(GetWindowTextLengthW(GetDlgItem(view.get(),IDC_EXPORT_PREVIEW))>0);
    }
    check(IDC_RAW_CONFIRM);
    CHECK(IsWindowEnabled(GetDlgItem(view.get(),IDOK)));
    check(IDC_RAW_CHOICE+1);
    CHECK(!IsWindowEnabled(GetDlgItem(view.get(),IDOK)) && IsDlgButtonChecked(view.get(),IDC_RAW_CONFIRM)==BST_UNCHECKED);
    check(IDC_RAW_CHOICE+1);
    measure(view.get());
    capture(view.get(),lang==Language::Chinese?"raw.bmp":"raw-en.bmp");
    ui::appearance.theme=Theme::Dark;
    ui::refresh(view.get());
    capture(view.get(),lang==Language::Chinese?"raw-dark.bmp":"raw-en-dark.bmp");
    ui::appearance.theme=Theme::Light;
    if (lang==Language::Chinese) {
        Choices selected{};
        selected.fill(true);
        CHECK(RawPackage(data,selected,Target::Wps,Symptom::Literal).save("raw.zip"));
        // The replay tool checks eligibility, never infers consent from a
        // second conversion attempt, and never accesses a clipboard.
        for (bool accepted:{false,true}) {
            Snapshot example;
            example.original=accepted ? L"A\tB\r\n$x$\t" : L"$x$ and y";
            example.html_backup=encode_cf_html(accepted ?
                "<table><tr><td>A</td><td>B</td></tr><tr><td colspan='2'>$x$</td></tr></table>" :
                "<p><code>$x$</code> and <span data-math-source='y'>y</span><img></p>").value();
            const auto sample=prepare_selection(example).value();
            const auto checked=sample.convert(limits);
            CHECK(checked && (checked->report().proof==SourceProof::UnicodeOnly)==accepted);
            const auto candidate=sample.plain_candidate(*checked,limits);
            CHECK(candidate.has_value()==accepted);
            Report event;
            event.plain_fallback=true;
            event.plain_eligible=event.manual_confirmed=accepted;
            event.wps_requested=event.wpp_requested=true;
            event.profile=inspection::profile(sample,candidate,limits);
            auto payload=std::make_shared<Original>();
            payload->input(example);
            if (candidate) {
                event.conversion=candidate->report();
                payload->output(*candidate);
            }
            payload->event=summarize(event);
            Choices files{};
            for (std::size_t i=0;i<files.size();++i) files[i]=payload->files[i].has_value();
            CHECK(RawPackage(payload,files,Target::Wps,Symptom::Literal).save(accepted ? "unicode.zip" : "rejected.zip"));
        }
        selected[1]=false;
        CHECK(RawPackage(data,selected,Target::Wps,Symptom::Literal).save("partial.zip"));
        selected.fill(false);
        CHECK(RawPackage(data,selected,Target::Wps,Symptom::Literal).save("summary-only.zip"));
        selected[0]=selected[1]=true;
        CHECK(RawPackage(data,selected,Target::Wps,Symptom::Literal).save("input-only.zip"));
        auto plain=std::make_shared<Original>();
        Snapshot unrecognized{};
        unrecognized.original=L"synthetic plain text";
        unrecognized.skipped=input_status(unrecognized,false);
        plain->input(unrecognized);
        plain->event.clipboard=unrecognized.skipped;
        plain->event.read_ms=0;
        selected[1]=false;
        CHECK(RawPackage(plain,selected,Target::Word,Symptom::Skipped).save("no-math.zip"));
        std::vector<Event> events(200,data->event);
        ExportDialog bulk(std::move(events));
        wil::unique_hwnd many(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_EXPORT),
            nullptr,ExportDialog::dispatch,reinterpret_cast<LPARAM>(&bulk)));
        CHECK(many);
        const auto edit=GetDlgItem(many.get(),IDC_EXPORT_PREVIEW);
        CHECK(GetWindowTextLengthW(edit)>100000);
        SendMessageW(edit,EM_SETSEL,81,82);
        const auto start=Clock::now();
        for (int i=0;i<50;++i) {
            SendDlgItemMessageW(many.get(),IDC_EXPORT_TARGET,CB_SETCURSEL,1+i%3,0);
            SendMessageW(many.get(),WM_COMMAND,MAKEWPARAM(IDC_EXPORT_TARGET,CBN_SELCHANGE),0);
        }
        CHECK(SendMessageW(edit,EM_GETSEL,0,0)==MAKELONG(81,82));
        const auto ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        std::printf("200 entries, 50 changes, average_ms=%.4f\n",ms/50);
        SendMessageW(edit,EM_SETSEL,0,0);
        capture(many.get(),"large.bmp");
    }
}
}

int main(int argc, char** argv) try {
    if (argc == 2 && std::string_view(argv[1]) == "--login-test") {
        test_login();
        std::puts("OK isolated startup add, detect moved path, repair and remove.");
        return 0;
    }
    if (argc != 2) return 2;
    INITCOMMONCONTROLSEX init{sizeof(INITCOMMONCONTROLSEX), ICC_HOTKEY_CLASS|ICC_TAB_CLASSES|ICC_LISTVIEW_CLASSES};
    CHECK(InitCommonControlsEx(&init));
    select_language(Language::Chinese);
    if (std::string_view(argv[1])=="--ui-bench") { benchmark(); return 0; }
    if (std::string_view(argv[1])!="--hidden" && std::string_view(argv[1])!="--bindings") return 2;
    if (std::string_view(argv[1])=="--hidden") {
        check_partial_apply();
        check_profile_review();
        check_async_login();
        check_navigation();
        check_history_view();
        check_resources();
    }
    CHECK(!ui::use_dark(Theme::Dark,true,true) && !ui::use_dark(Theme::Light,true,false));
    CHECK(ui::use_dark(Theme::System,true,false) && !ui::use_dark(Theme::System,false,false));
    for (auto lang:{Language::Chinese,Language::English}) {
        select_language(lang);
        for (auto theme:{Theme::Light,Theme::Dark}) {
            ui::appearance.theme=theme;
            const std::string suffix=std::string(lang==Language::English?"-en":"")+(theme==Theme::Dark?"-dark":"")+".bmp";
            Guide state{true,false,false};
            wil::unique_hwnd guide(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_GUIDE),
                nullptr,Guide::dispatch,reinterpret_cast<LPARAM>(&state)));
            CHECK(guide && IsWindowEnabled(GetDlgItem(guide.get(),IDC_GUIDE_ONCE)));
            measure(guide.get());
            capture(guide.get(),("guide"+suffix).c_str());
            Confirmation prompt{42,FormatRisk::Object};
            wil::unique_hwnd confirm(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_CONFIRM_TEXT),
                nullptr,Confirmation::dispatch,reinterpret_cast<LPARAM>(&prompt)));
            CHECK(confirm && !IsWindowVisible(confirm.get()));
            CHECK(LOWORD(SendMessageW(confirm.get(),DM_GETDEFID,0,0))==IDCANCEL);
            CHECK(GetWindowLongPtrW(confirm.get(),DWLP_USER)==42);
            wchar_t loss[512]{};
            GetDlgItemTextW(confirm.get(),IDC_CONFIRM_WARNING,loss,512);
            CHECK(std::wstring_view(loss).starts_with(tr(Msg::LossObject)));
            for (auto risk:{FormatRisk::Formatting,FormatRisk::Chat,FormatRisk::Additional,FormatRisk::Object}) {
                SetWindowLongPtrW(confirm.get(),GWLP_USERDATA,static_cast<LONG_PTR>(risk));
                Confirmation::labels(confirm.get());
                GetDlgItemTextW(confirm.get(),IDC_CONFIRM_WARNING,loss,512);
                CHECK(std::wstring_view(loss).starts_with(tr(confirmation_warning(risk))));
                measure(confirm.get());
            }
            capture(confirm.get(),("confirm"+suffix).c_str());
            for (auto risk:{FormatRisk::None,FormatRisk::Object,FormatRisk::Chat,FormatRisk::Additional,FormatRisk::Formatting}) {
                Confirmation choice{43,risk,SourceProof::UnicodeOnly};
                wil::unique_hwnd unicode(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_CONFIRM_TEXT),
                    nullptr,Confirmation::dispatch,reinterpret_cast<LPARAM>(&choice)));
                CHECK(unicode && LOWORD(SendMessageW(unicode.get(),DM_GETDEFID,0,0))==IDCANCEL);
                GetDlgItemTextW(unicode.get(),IDC_CONFIRM_WARNING,loss,512);
                CHECK(std::wstring_view(loss).contains(L"Unicode"));
                if (risk!=FormatRisk::None) CHECK(std::wstring_view(loss).contains(tr(confirmation_warning(risk))));
                GetDlgItemTextW(unicode.get(),IDOK,loss,512);
                CHECK(std::wstring_view(loss)==tr(Msg::ConfirmUnicode));
                measure(unicode.get());
            }
            wil::unique_hwnd about(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_ABOUT),
                nullptr,about_proc,0));
            CHECK(about && GetWindowTextLengthW(GetDlgItem(about.get(),IDC_NOTICES))>0);
            measure(about.get());
            capture(about.get(),("about"+suffix).c_str());
            for (auto [page, expected] : {std::pair{IDC_ABOUT_PRIVACY,lang==Language::Chinese?IDR_PRIVACY_ZH:IDR_PRIVACY_EN},
                                         {IDC_ABOUT_LICENSE,IDR_LICENSE},{IDC_ABOUT_THIRD,IDR_NOTICES}}) {
                SendDlgItemMessageW(about.get(),page,BM_CLICK,0,0);
                CHECK(IsDlgButtonChecked(about.get(),page)==BST_CHECKED);
                const auto box=GetDlgItem(about.get(),IDC_NOTICES);
                std::wstring actual(GetWindowTextLengthW(box)+1,L'\0');
                actual.resize(GetWindowTextW(box,actual.data(),static_cast<int>(actual.size())));
                std::erase(actual,L'\r');
                const auto wanted=to_utf16(resource(expected));
                CHECK(wanted && !wanted->empty() && actual==*wanted);
            }
            SendDlgItemMessageW(about.get(),IDC_ABOUT_INFO,BM_CLICK,0,0);
            CHECK(IsDlgButtonChecked(about.get(),IDC_ABOUT_INFO)==BST_CHECKED);
        }
    }
    select_language(Language::Chinese);
    ui::appearance.theme=Theme::Light;
    int changes{},styles{};
    ui::appearance={Theme::Light,Notice::Smart,false};
    Preferences applied;
    int count{};
    std::optional<bool> login;
    SettingsDialog::Actions actions;
    actions.preferences=[&](const Preferences& prefs) {
        applied = prefs;
        login.reset();
        ++count;
        return std::wstring{};
    };
    actions.login=[&](bool enabled) { login=enabled; return true; };
    actions.language=[&](Language next) { ++changes; select_language(next); return true; };
    actions.style=[&](Appearance){ ++styles; return true; };
    SettingsDialog view({}, Login::Disabled, std::move(actions));
    wil::unique_hwnd window(CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_SETTINGS),
        nullptr, SettingsDialog::dispatch, reinterpret_cast<LPARAM>(&view)));
    const auto dialog = window.get();
    CHECK(dialog && !IsWindowVisible(dialog));
    const auto tabs=GetDlgItem(dialog,IDC_SETTINGS_TABS);
    CHECK(tabs && TabCtrl_GetItemCount(tabs)==4);
    auto active=[&]{return GetDlgItem(dialog,IDD_GENERAL+TabCtrl_GetCurSel(tabs));};
    CHECK(active() && !GetDlgItem(dialog,IDD_HOTKEYS) && !GetDlgItem(dialog,IDD_SOURCES));
    CHECK(!GetDlgItem(dialog,IDD_APPEARANCE) && !IsWindowEnabled(GetDlgItem(dialog,IDC_APPLY)));
    CHECK(!view.dirty());
    view.sync_automatic(false,false);
    CHECK(IsWindowEnabled(GetDlgItem(dialog,IDC_APPLY)) && !view.dirty());
    SendDlgItemMessageW(dialog,IDC_APPLY,BM_CLICK,0,0);
    CHECK(count==1 && !view.dirty() && !IsWindowEnabled(GetDlgItem(dialog,IDC_APPLY)));
    count=0;
    select_tab(dialog,IDD_HOTKEYS);
    SendDlgItemMessageW(active(),IDC_HOTKEY1,HKM_SETHOTKEY,recommended[0],0);
    view.sync_automatic(true,true);
    CHECK(IsDlgButtonChecked(GetDlgItem(dialog,IDD_GENERAL),IDC_AUTO)==BST_CHECKED && view.dirty());
    CHECK(SendDlgItemMessageW(active(),IDC_HOTKEY1,HKM_GETHOTKEY,0,0)==recommended[0]);
    SendDlgItemMessageW(active(),IDC_HOTKEY1,HKM_SETHOTKEY,0,0);
    view.sync_automatic(false,true);
    CHECK(!view.dirty());
    if (std::string_view(argv[1]) == "--bindings") {
        bindings(dialog);
        return 0;
    }
    select_tab(dialog,IDD_GENERAL);
    auto click = [&](int id){
        if (id>=IDD_GENERAL && id<=IDD_HOTKEYS) select_tab(dialog,id);
        else SendDlgItemMessageW(id==IDC_APPLY?dialog:active(),id,BM_CLICK,0,0);
    };
    auto visible = [&](int id){ return (GetWindowLongPtrW(GetDlgItem(active(),id), GWL_STYLE) & WS_VISIBLE) != 0; };
    CHECK(visible(IDC_AUTO) && !visible(IDC_SCOPE) && !visible(IDC_HOTKEY1) && !visible(IDC_HOTKEY5));
    CHECK(visible(IDC_LANGUAGE) && visible(IDC_WPS) && visible(IDC_WPP) && visible(IDC_WPS_HINT));
    CHECK(IsDlgButtonChecked(active(),IDC_WPP)==BST_UNCHECKED);
    click(IDC_WPP);
    CHECK(view.dirty());
    click(IDC_WPP);
    CHECK(!view.dirty());
    CHECK(IsDlgButtonChecked(active(),IDC_WPS)==BST_UNCHECKED);
    click(IDC_WPS);
    CHECK(view.dirty());
    click(IDC_WPS);
    CHECK(!view.dirty());
    measure(dialog);
    click(IDD_APPEARANCE);
    CHECK(visible(IDC_NOTICE_SMART) && !visible(IDC_LANGUAGE));
    measure(dialog);
    capture(dialog,"appearance.bmp");
    click(IDC_THEME_DARK);
    click(IDC_NOTICE_ISSUES);
    CHECK(IsWindowEnabled(GetDlgItem(dialog,IDC_APPLY)));
    CHECK(!styles && ui::appearance.theme==Theme::Light && ui::appearance.notice==Notice::Smart);
    click(IDC_APPLY);
    CHECK(styles==1 && !count && ui::appearance.theme==Theme::Dark && ui::appearance.notice==Notice::Issues);
    capture(dialog,"appearance-dark.bmp");
    click(IDD_GENERAL);
    capture(dialog,"general-dark.bmp");
    click(IDD_APPEARANCE);
    click(IDC_THEME_LIGHT);
    click(IDC_APPLY);
    CHECK(styles==2 && !count);
    click(IDD_GENERAL);
    click(IDC_AUTO);
    click(IDC_LOGIN);
    click(IDC_WPS);
    click(IDC_WPP);
    capture(dialog, "general.bmp");
    click(IDD_SOURCES);
    CHECK(visible(IDC_SCOPE) && !visible(IDC_AUTO) && !visible(IDC_HOTKEY1));
    SendDlgItemMessageW(active(), IDC_SCOPE, CB_SETCURSEL, 1, 0);
    SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_SCOPE, CBN_SELCHANGE), 0);
    CHECK(SendDlgItemMessageW(active(),IDC_PROCESS,CB_GETCOUNT,0,0)==0);
    SendMessageW(active(),WM_COMMAND,MAKEWPARAM(IDC_PROCESS,CBN_DROPDOWN),0);
    CHECK(SendDlgItemMessageW(active(), IDC_PROCESS, CB_GETCOUNT, 0, 0) > 0);
    SendDlgItemMessageW(active(), IDC_PROCESS, CB_SHOWDROPDOWN, FALSE, 0);
    SetDlgItemTextW(active(), IDC_PROCESS, L"Code.exe");
    click(IDC_ADD);
    CHECK(SendDlgItemMessageW(active(), IDC_NAMES, LB_GETCOUNT, 0, 0) == 1);
    capture(dialog, "sources.bmp");
    click(IDD_HOTKEYS);
    CHECK(visible(IDC_HOTKEY1) && visible(IDC_HOTKEY5) && visible(IDC_CLEAR5) && visible(IDC_SKIP_LABEL));
    CHECK(!visible(IDC_SCOPE) && !visible(IDC_AUTO));
    auto skip_key=[&]{return SendDlgItemMessageW(GetDlgItem(dialog,IDD_HOTKEYS),IDC_HOTKEY5,HKM_GETHOTKEY,0,0);};
    CHECK(skip_key()==0);
    click(IDC_SUGGEST);
    CHECK(skip_key()==recommended[skip_shortcut]);
    measure(dialog);
    capture(dialog, "hotkeys.bmp");
    CHECK(count == 0);
    click(IDC_APPLY);
    CHECK(applied.wps && applied.wpp && !visible(IDC_WPS) && !visible(IDC_WPP));
    CHECK(count == 1 && login.value_or(false) && applied.keys == recommended && applied.automatic);
    CHECK(applied.scope == Scope::Exclude && applied.excluded == std::vector<std::wstring>{L"Code.exe"});
    click(IDC_CLEAR5);
    CHECK(skip_key()==0 && applied.keys[skip_shortcut]!=0 && view.dirty());
    SendDlgItemMessageW(active(),IDC_HOTKEY5,HKM_SETHOTKEY,chord(VK_F9,HOTKEYF_ALT),0);
    CHECK(skip_key()==chord(VK_F9,HOTKEYF_ALT) && view.dirty());
    click(IDC_CLEAR1);
    click(IDD_SOURCES);
    SendDlgItemMessageW(active(), IDC_NAMES, LB_SETCURSEL, 0, 0);
    click(IDC_REMOVE);
    click(IDC_APPLY);
    CHECK(count == 2 && !login && applied.keys[0] == 0 && applied.excluded.empty());
    CHECK(applied.keys[skip_shortcut]==chord(VK_F9,HOTKEYF_ALT) && !view.dirty());
    CHECK(!IsWindowVisible(dialog));
    CHECK(!visible(IDC_LANGUAGE));
    click(IDD_GENERAL);
    CHECK(visible(IDC_LANGUAGE) && active()==GetDlgItem(dialog,IDD_GENERAL));
    SendDlgItemMessageW(active(),IDC_LANGUAGE,CB_SETCURSEL,2,0);
    SendMessageW(active(),WM_COMMAND,MAKEWPARAM(IDC_LANGUAGE,CBN_SELCHANGE),0);
    CHECK(language==Language::Chinese && changes==0);
    click(IDC_APPLY);
    CHECK(count==2 && changes==1 && language==Language::English);
    wchar_t title[64]{};
    GetWindowTextW(dialog,title,64);
    CHECK(std::wstring_view(title)==L"TeXHop Settings");
    measure(dialog);
    CHECK(active()==GetDlgItem(dialog,IDD_GENERAL));
    CHECK(IsDlgButtonChecked(active(),IDC_WPS)==BST_CHECKED && !view.dirty());
    CHECK(IsDlgButtonChecked(active(),IDC_WPP)==BST_CHECKED);
    capture(dialog,"general-en.bmp");
    click(IDD_APPEARANCE);
    measure(dialog);
    capture(dialog,"appearance-en.bmp");
    click(IDD_SOURCES);
    measure(dialog);
    CHECK(active()==GetDlgItem(dialog,IDD_SOURCES));
    capture(dialog,"sources-en.bmp");
    click(IDD_HOTKEYS);
    CHECK(active()==GetDlgItem(dialog,IDD_HOTKEYS));
    CHECK(skip_key()==chord(VK_F9,HOTKEYF_ALT));
    wchar_t skip_text[64]{};
    GetDlgItemTextW(active(),IDC_SKIP_LABEL,skip_text,64);
    CHECK(std::wstring_view(skip_text)==L"Skip next copy");
    measure(dialog);
    capture(dialog,"hotkeys-en.bmp");
    click(IDD_APPEARANCE);
    click(IDC_THEME_DARK);
    click(IDC_APPLY);
    click(IDD_HOTKEYS);
    capture(dialog,"hotkeys-en-dark.bmp");
    click(IDD_SOURCES);
    capture(dialog,"sources-en-dark.bmp");
    click(IDD_APPEARANCE);
    capture(dialog,"appearance-en-dark.bmp");
    click(IDC_THEME_LIGHT);
    click(IDC_APPLY);
    click(IDD_GENERAL);
    SendDlgItemMessageW(active(),IDC_LANGUAGE,CB_SETCURSEL,1,0);
    SendMessageW(active(),WM_COMMAND,MAKEWPARAM(IDC_LANGUAGE,CBN_SELCHANGE),0);
    click(IDC_APPLY);
    CHECK(count==2 && changes==2 && language==Language::Chinese);
    RecentConversion recent;
    bool canRestore=false;
    DetailsDialog status(recent,[&]{return canRestore;});
    wil::unique_hwnd detail(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_DETAILS),
        nullptr,DetailsDialog::dispatch,reinterpret_cast<LPARAM>(&status)));
    CHECK(detail && !IsWindowVisible(detail.get()));
    const auto button=GetDlgItem(detail.get(),IDC_DETAIL_RESTORE);
    CHECK(button && !(GetWindowLongPtrW(button,GWL_STYLE)&WS_VISIBLE));
    capture(detail.get(),"empty.bmp");
    Report sample;
    sample.commit.job_id=7;
    sample.commit.state=CommitState::Published;
    sample.sequence=8;
    sample.source_exe=L"Codex.exe";
    sample.formulas=12;
    sample.mode=Mode::Auto;
    sample.rich_input=sample.rendered=true;
    sample.read_attempted=sample.render_attempted=sample.publish_attempted=true;
    sample.profile=inspection::Profile{true,inspection::Structure::Attribute,inspection::Layout::List,
        InputPath::Rich,12,3,3,1,8,ConvertCode::ParseFailed,Conflict::None,true};
    sample.elapsed=std::chrono::milliseconds(38);
    sample.read_time=std::chrono::milliseconds(11);
    sample.render_time=std::chrono::milliseconds(24);
    sample.publish_time=std::chrono::milliseconds(3);
    sample.conversion={3,1,InputPath::Rich,ConvertReason{ConvertCode::ParseFailed,{},8}};
    CHECK(recent.accept(sample,7,8));
    canRestore=true;
    for(auto lang:{Language::Chinese,Language::English}) {
        select_language(lang);
        status.refresh();
        CHECK(IsWindowEnabled(button) && (GetWindowLongPtrW(button,GWL_STYLE)&WS_VISIBLE));
        measure(detail.get());
        capture(detail.get(),lang==Language::English ? "details-en.bmp":"details.bmp");
        SendDlgItemMessageW(detail.get(),IDC_DETAIL_TECH,BM_CLICK,0,0);
        CHECK(GetWindowTextLengthW(GetDlgItem(detail.get(),IDC_DETAIL_TECH_TEXT))>0);
        measure(detail.get());
        capture(detail.get(),lang==Language::English ? "tech-en.bmp":"tech.bmp");
        SendDlgItemMessageW(detail.get(),IDC_DETAIL_TECH,BM_CLICK,0,0);
        diagnostics::History log;
        original_report(lang);
        diagnostics::CaptureSession demo;
        DiagnosticsDialog center(log,&demo,[]{return false;});
        wil::unique_hwnd diag(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_CENTER),
            nullptr,DiagnosticsDialog::dispatch,reinterpret_cast<LPARAM>(&center)));
        CHECK(diag && !log.active(Clock::now()));
        log.activity.skip_pending=true;
        center.refresh();
        CHECK(!IsWindowEnabled(GetDlgItem(diag.get(),IDC_CAPTURE_ACTION)));
        measure(diag.get());
        log.activity.skip_pending=false;
        log.activity.scope_invalid=true;
        center.refresh();
        CHECK(!IsWindowEnabled(GetDlgItem(diag.get(),IDC_CAPTURE_ACTION)));
        measure(diag.get());
        log.activity.scope_invalid=false;
        center.refresh();
        CHECK(IsWindowEnabled(GetDlgItem(diag.get(),IDC_CAPTURE_ACTION)));
        measure(diag.get());
        SendDlgItemMessageW(diag.get(),IDC_RECORD_TOGGLE,BM_CLICK,0,0);
        log.activity.listening=true;
        log.activity.reader_online=true;
        log.activity.mode=Mode::Auto;
        log.activity.notifications=7;
        log.activity.ignored=1;
        log.activity.submitted=6;
        auto record=sample;
        record.started=Clock::now();
        for (auto n:{3u,0u,12u,2u}) {
            auto item=record;
            item.mode=n==12?Mode::Manual:Mode::Auto;
            item.elapsed=std::chrono::milliseconds(2+4*n);
            if (n) {
                item.profile=inspection::Profile{true,inspection::Structure::Attribute,inspection::Layout::Paragraph,
                    InputPath::Rich,n,0,0,0,0,{},Conflict::None,true};
                item.read_time=std::chrono::milliseconds(1);
                item.render_time=std::chrono::milliseconds(n*4);
                item.publish_time=std::chrono::milliseconds(1);
            } else {
                item.profile.reset();
                item.read_time=item.elapsed;
                item.render_attempted=item.publish_attempted=false;
                item.commit.state=CommitState::Unchanged;
                item.commit.error=ClipboardError::NoMath;
            }
            CHECK(log.record(item,Clock::now()));
        }
        auto partial=record;
        record.commit.state=CommitState::Unchanged;
        record.commit.error=ClipboardError::Protected;
        record.elapsed=record.read_time=std::chrono::milliseconds(1);
        record.profile.reset();
        record.render_attempted=record.publish_attempted=false;
        CHECK(log.record(record,Clock::now()));
        CHECK(log.record(partial,Clock::now()));
        center.refresh();
        const auto list=GetDlgItem(diag.get(),IDC_RECORD_LIST);
        CHECK(ListView_GetItemCount(list)==6 && Header_GetItemCount(ListView_GetHeader(list))==5);
        CHECK(ListView_GetSelectedCount(list)==1 && center.selected().front().ordinal==6);
        const auto tech=GetDlgItem(diag.get(),IDC_RECORD_TECH_TEXT);
        CHECK(!(GetWindowLongPtrW(tech,GWL_STYLE)&WS_VISIBLE) && GetWindowTextLengthW(tech)==0);
        CHECK(GetWindowTextLengthW(GetDlgItem(diag.get(),IDC_RECORD_INFO))>0);
        measure(diag.get());
        capture(diag.get(),lang==Language::English ? "center-en.bmp":"center.bmp");
        CHECK(IsWindowEnabled(GetDlgItem(diag.get(),IDC_RECORD_EXPORT)));
        SendMessageW(diag.get(),WM_COMMAND,IDC_RECORD_TECH,0);
        CHECK((GetWindowLongPtrW(tech,GWL_STYLE)&WS_VISIBLE) && GetWindowTextLengthW(tech)>0);
        wchar_t metrics[256]{};
        GetDlgItemTextW(diag.get(),IDC_TRACE_STATUS,metrics,256);
        CHECK(std::wstring_view(metrics).find(L'7')!=std::wstring_view::npos);
        measure(diag.get());
        capture(diag.get(),lang==Language::English?"center-tech-en.bmp":"center-tech.bmp");
        SendMessageW(diag.get(),WM_COMMAND,IDC_RECORD_TECH,0);
        CHECK(!(GetWindowLongPtrW(tech,GWL_STYLE)&WS_VISIBLE));
        ListView_SetItemState(list,1,LVIS_SELECTED,LVIS_SELECTED);
        CHECK(ListView_GetSelectedCount(list)==2);
        center.translate();
        CHECK(ListView_GetSelectedCount(list)==2);
        ListView_SetItemState(list,1,0,LVIS_SELECTED);
        auto conflict=record;
        conflict.profile=inspection::Profile{true,inspection::Structure::Attribute,inspection::Layout::Paragraph,
            InputPath::Rich,0,0,0,0,2,ConvertCode::SourceMismatch,Conflict::Exponent,false};
        conflict.commit.error=ClipboardError::None;
        conflict.render_attempted=true;
        std::vector reports{diagnostics::summarize(conflict),diagnostics::summarize(record)};
        ExportDialog exporter(reports);
        wil::unique_hwnd preview(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_EXPORT),
            nullptr,ExportDialog::dispatch,reinterpret_cast<LPARAM>(&exporter)));
        CHECK(preview && IsWindowEnabled(GetDlgItem(preview.get(),IDOK)));
        measure(preview.get());
        SendDlgItemMessageW(preview.get(),IDC_EXPORT_TARGET,CB_SETCURSEL,1,0);
        SendDlgItemMessageW(preview.get(),IDC_EXPORT_SYMPTOM,CB_SETCURSEL,3,0);
        // Replace an in-flight extended preview several times. Superseded
        // futures must not publish data or re-enable a stale Save action.
        for (int flip=0;flip<7;++flip) {
            SendDlgItemMessageW(preview.get(),IDC_EXPORT_EXTENDED,BM_CLICK,0,0);
            CHECK(!!IsWindowEnabled(GetDlgItem(preview.get(),IDOK))==(flip%2==1));
        }
        for (int i=0;i<200 && !IsWindowEnabled(GetDlgItem(preview.get(),IDOK));++i) {
            Sleep(20);
            SendMessageW(preview.get(),WM_TIMER,1,0);
        }
        CHECK(IsWindowEnabled(GetDlgItem(preview.get(),IDOK)));
        wchar_t shown[8192]{};
        GetDlgItemTextW(preview.get(),IDC_EXPORT_PREVIEW,shown,8192);
        diagnostics::Package expected(reports,true);
        expected.configure(diagnostics::Target::OneNote,diagnostics::Symptom::WrongMath);
        CHECK(expected.preview()==shown && expected.cases()==1);
        CHECK(expected.save(lang==Language::English ? "diagnostics-en.zip" : "diagnostics.zip"));
        measure(preview.get());
        capture(preview.get(),lang==Language::English ? "export-en.bmp":"export.bmp");
        ui::appearance.theme=Theme::Dark;
        for (auto sub:{detail.get(),diag.get(),preview.get()}) ui::refresh(sub);
        capture(detail.get(),lang==Language::English?"details-en-dark.bmp":"details-dark.bmp");
        capture(diag.get(),lang==Language::English?"center-en-dark.bmp":"center-dark.bmp");
        capture(preview.get(),lang==Language::English?"export-en-dark.bmp":"export-dark.bmp");
        ui::appearance.theme=Theme::Light;
        ui::refresh(detail.get());
        SendDlgItemMessageW(preview.get(),IDC_EXPORT_EXTENDED,BM_CLICK,0,0);
        SendDlgItemMessageW(preview.get(),IDC_EXPORT_EXTENDED,BM_CLICK,0,0);
        preview.reset();
        CHECK(IsWindow(diag.get()) && log.active(Clock::now()));
        CHECK(log.entries().size()==6);
        // After the modeless preview loses focus the hidden button cannot
        // reliably take a simulated mouse click. Exercise its notification.
        CHECK(IsWindowEnabled(GetDlgItem(diag.get(),IDC_RECORD_TOGGLE)));
        SendMessageW(diag.get(),WM_COMMAND,MAKEWPARAM(IDC_RECORD_TOGGLE,BN_CLICKED),
                     reinterpret_cast<LPARAM>(GetDlgItem(diag.get(),IDC_RECORD_TOGGLE)));
        CHECK(!log.active(Clock::now()) && log.entries().size()==6);
        log.clear(Clock::now());
        center.refresh();
        CHECK(log.entries().empty() && !ListView_GetItemCount(list));
    }
    canRestore=false;
    status.refresh();
    CHECK(!IsWindowEnabled(button));
    CHECK(recent.expire(9));
    status.refresh();
    CHECK(!(GetWindowLongPtrW(button,GWL_STYLE)&WS_VISIBLE));
    CHECK(GetWindowTextLengthW(GetDlgItem(detail.get(),IDC_DETAIL_FIRST_VALUE))==0);
    sample.rendered=false;
    sample.source_exe.clear();
    sample.commit.state=CommitState::Unchanged;
    sample.conversion_error=ConvertReason{ConvertCode::SourceMismatch,{},2,Conflict::Sign};
    sample.profile->issue=ConvertCode::SourceMismatch;
    sample.publish_attempted=false;
    CHECK(recent.accept(sample,7,8));
    status.refresh();
    CHECK(!IsWindowEnabled(button));
    measure(detail.get());
    capture(detail.get(),"mismatch-en.bmp");
    std::puts("OK languages, logical DPI 96/144/192, independent language apply.");
    std::puts("OK hidden general, source filtering, preset, clear, staged Apply, no OS changes.");
    return 0;
} catch (const std::exception& ex) {std::fprintf(stderr,"%s\n",ex.what()); return 1;}
