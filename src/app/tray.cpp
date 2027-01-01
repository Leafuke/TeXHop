#include "app/worker.hpp"
#include "app/reader_client.hpp"
#include "app/details.hpp"
#include "app/center.hpp"
#include "app/feedback.hpp"
#include "app/settings.hpp"
#include "app/theme.hpp"
#include "app/guide.hpp"
#include "app/about.hpp"
#include "app/interaction.hpp"
#include "app/window_manager.hpp"
#include "app/confirmation.hpp"
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "ids.h"

#include <windowsx.h>
#include <shellapi.h>
#include <strsafe.h>
#include "app/inbox.hpp"
#include <algorithm>
#include <memory>
#include <string>
#ifdef TEXHOP_STORE
#include <roapi.h>
#endif

namespace texhop {
namespace {
constexpr UINT tray_message = WM_APP + 1;
constexpr UINT results_message = WM_APP + 2;
constexpr UINT parsed_message = WM_APP + 3;
constexpr UINT startup_message = WM_APP + 4;
constexpr UINT_PTR show_timer = 3;
constexpr UINT_PTR hide_timer = 4;
constexpr UINT_PTR arm_timer = 1;
constexpr UINT_PTR shell_timer = 2;
constexpr UINT_PTR diagnostic_timer = 5;
constexpr UINT_PTR stage_timer = 6;
constexpr UINT_PTR auto_retry_timer = 7;
constexpr wchar_t window_class[] = L"TeXHop.Tray";

enum Command : UINT { Convert = 1, Arm, Pause, About, Exit, Toggle, Restore, Settings, Details, Diagnostics, StartGuide,
                      Skip, CancelSkip, CancelArm };

class Tray final {
public:
    int run(HINSTANCE instance, bool quiet, bool idle_test,Clock::time_point launched) {
        launched_=launched;
        INITCOMMONCONTROLSEX controls{sizeof(INITCOMMONCONTROLSEX), ICC_HOTKEY_CLASS|ICC_TAB_CLASSES|ICC_LISTVIEW_CLASSES};
        if (!InitCommonControlsEx(&controls)) return 1;
        WNDCLASSW wc{};
        wc.lpfnWndProc = dispatch;
        wc.hInstance = instance;
        wc.lpszClassName = window_class;
        if (!RegisterClassW(&wc)) return 1;
        taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");
        // A hidden top-level window receives TaskbarCreated after Explorer restarts.
        if (!CreateWindowExW(WS_EX_TOOLWINDOW, window_class, tr(Msg::AppTitle), WS_POPUP, 0, 0, 0, 0,
                             nullptr, nullptr, instance, this)) return 1;
        fallback_.reset(CreateEventW(nullptr,FALSE,FALSE,nullptr));
        if (!fallback_) return 1;
        worker_ = std::make_unique<Worker>([this](Report report) noexcept {
            if (inbox_.push(std::move(report)) && !PostMessageW(hwnd_,results_message,0,0))
                SetEvent(fallback_.get());
        }, nullptr, nullptr, [this](std::uint64_t id) {
            PostMessageW(hwnd_, parsed_message, static_cast<WPARAM>(id), 0);
        });
        ui::shortcut_owner=hwnd_;
        hotkeys_ = std::make_unique<Hotkeys>(hwnd_);
        const auto config_start=Clock::now();
        if (!idle_test) {
            config_ = user_config();
            ui::appearance=load_appearance(config_);
            if (auto saved = load_config(config_)) prefs_ = *saved;
            else {
                config_invalid_ = true;
                prefs_.skip_known=false;
            }
            prefs_.wps=load_wps(config_);
            prefs_.wpp=load_wpp(config_);
        }
        sources_ = std::make_shared<SourcePolicy>(config_invalid_ ?
            SourcePolicy{SourcePolicy::Scope::Include,{}} : prefs_.policy());
        status_ = tr(status_key_);
        startup_.config_ms=elapsed_ms(config_start,Clock::now());
        if (prefs_.automatic) start_auto();
        const auto before_icon=Clock::now();
        add_icon();
        startup_.shell_ms=elapsed_ms(before_icon,Clock::now());
        if (config_invalid_) {
            set_status(Msg::Unreadable, true, true);
        } else if (!hotkeys_->register_available(prefs_.keys)) {
            set_status(Msg::HotkeyLost, true, true);
        } else if (!prefs_.skip_known) {
            set_status(Msg::SkipKeyUnreadable, true, true);
        } else if (has_icon_ && !quiet && (!prefs_.automatic || listening_)) {
            if (should_introduce(config_,quiet)) {
#ifdef TEXHOP_STORE
                // Store launches should be discoverable even with tray notifications off.
                quick_start();
                if (windows_.find(IDD_GUIDE)) {
                    ui::appearance.introduced=true;
                    save_appearance(config_,ui::appearance);
                }
#else
                if (notify(tr(Msg::GuideIntro),false)) {
                    guide_tip_=true;
                    ui::appearance.introduced=true;
                    save_appearance(config_,ui::appearance);
                }
#endif
            } else if (!ui::appearance.introduced)
                notify(prefs_.automatic ? tr(Msg::AutoIntro) : tr(Msg::ManualIntro),false);
        }

        PostMessageW(hwnd_,startup_message,0,0);
        MSG msg{};
        // Modal loops consume the ordinary posted message. If Windows refuses
        // it (for example a full queue), the main loop still wakes on the event.
        HANDLE fallback=fallback_.get();
        for (;;) {
            const auto wait=MsgWaitForMultipleObjectsEx(1,&fallback,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if (wait==WAIT_FAILED) return 1;
            if (wait==WAIT_OBJECT_0) SendMessageW(hwnd_,results_message,0,0);
            if (!PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) continue;
            if (msg.message==WM_QUIT) return failed_ ? 1 : 0;
            if ((settings_ && settings_->navigate(msg)) || windows_.translate(msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

private:
    static long long elapsed_ms(Clock::time_point from,Clock::time_point to) {
        return std::chrono::round<std::chrono::milliseconds>(to-from).count();
    }
    static LRESULT CALLBACK dispatch(HWND window, UINT msg, WPARAM w, LPARAM l) noexcept {
        auto* self = reinterpret_cast<Tray*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<Tray*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            self->hwnd_ = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (self) {
            try { return self->message(msg, w, l); }
            catch (...) { self->failed_ = true; self->quit(); return 0; }
        }
        return DefWindowProcW(window, msg, w, l);
    }

    NOTIFYICONDATAW data() const noexcept {
        NOTIFYICONDATAW icon{};
        icon.cbSize = sizeof(icon);
        icon.hWnd = hwnd_;
        icon.uID = 1;
        return icon;
    }
    bool skipping() const noexcept { return prefs_.automatic && gate_.armed(); }
    bool auto_unavailable() const noexcept { return prefs_.automatic && !paused_ && !listening_; }
    // Reports from an earlier copy may arrive while the next copy is armed.
    const wchar_t* tray_status() const noexcept {
        if (auto_unavailable() && !working_ && !error_)
            return tr(retry_delay_ms_ ? Msg::ListenRetry : Msg::ListenFailed);
        return gate_.armed() ? armed_status_.c_str() : status_.c_str();
    }
    void update_deadline() {
        if (!gate_.armed()) return;
        // A fixed local deadline stays useful even while Explorer holds a menu
        // open. Only the steady-clock gate decides whether the copy qualifies.
        const auto left=std::chrono::duration_cast<std::chrono::system_clock::duration>(gate_.deadline()-Clock::now());
        armed_status_=pending_copy_text(skipping(),std::chrono::system_clock::now()+left);
    }
    void update_icon(NOTIFYICONDATAW& icon) const noexcept {
        icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
        icon.uCallbackMessage = tray_message;
        const int id = paused_ ? IDI_PAUSED : gate_.armed() ? IDI_ARMED : working_ ? IDI_WORKING :
            (error_ || auto_unavailable()) ? IDI_TEXHOP_WARNING : prefs_.automatic ? IDI_AUTO : IDI_HOP;
        icon.hIcon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id),
            IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        StringCchPrintfW(icon.szTip, std::size(icon.szTip), L"TeXHop · %s · %s",
            paused_ ? tr(Msg::Paused) : prefs_.automatic ? tr(Msg::Auto) : tr(Msg::Manual), tray_status());
    }
    void add_icon() noexcept {
        auto icon = data();
        update_icon(icon);
        has_icon_ = Shell_NotifyIconW(NIM_ADD, &icon) != FALSE;
        if (has_icon_) {
            KillTimer(hwnd_, shell_timer);
            icon.uVersion = NOTIFYICON_VERSION_4;
            modern_=Shell_NotifyIconW(NIM_SETVERSION, &icon)!=FALSE;
        } else {
            SetTimer(hwnd_, shell_timer, 2000, nullptr);
        }
    }
    bool notify(const wchar_t* info, bool warning) noexcept {
        guide_tip_=false;
        auto icon = data();
        icon.uFlags = NIF_INFO;
        icon.dwInfoFlags = (warning ? NIIF_WARNING : NIIF_INFO) | NIIF_NOSOUND;
        StringCchCopyW(icon.szInfoTitle, std::size(icon.szInfoTitle), tr(Msg::AppTitle));
        StringCchCopyW(icon.szInfo, std::size(icon.szInfo), info);
        return Shell_NotifyIconW(NIM_MODIFY, &icon)!=FALSE;
    }
    void set_status(Msg key, bool announce = true, bool warning = false) {
        status_key_=key;
        result_status_=false;
        display(tr(key),announce,warning);
    }
    void refresh_icon() noexcept {
        if (!has_icon_) return;
        auto icon = data();
        update_icon(icon);
        Shell_NotifyIconW(NIM_MODIFY, &icon);
    }
    void display(std::wstring status, bool announce, bool warning) {
        error_ = warning;
        status_ = std::move(status);
        refresh_icon();
        if (announce) notify(status_.c_str(), warning);
    }
    void cancel_auto_retry() noexcept {
        if (retry_delay_ms_) KillTimer(hwnd_,auto_retry_timer);
        retry_delay_ms_=0;
    }
    void schedule_auto_retry() noexcept {
        const UINT delay=retry_delay_ms_ ? std::min(2u*retry_delay_ms_,15000u) : 1000u;
        if (SetTimer(hwnd_,auto_retry_timer,delay,nullptr)) retry_delay_ms_=delay;
        else cancel_auto_retry();
    }
    void enable_auto_listener() noexcept {
        cancel_auto_retry();
        // A zero baseline leaves the gate waiting for the first nonzero update.
        // Never submit the contents present at registration or recovery.
        auto_gate_.start(GetClipboardSequenceNumber());
        listening_=true;
        worker_->prewarm();
    }
    // Manual and paused sessions also use this watcher to expire old results.
    bool watch() noexcept {
        if (!registered_) {
            registered_ = AddClipboardFormatListener(hwnd_) != FALSE;
            history_.activity.listener_failed=!registered_;
        }
        // A manual job or capture may restore the shared watcher before the timer.
        if (registered_ && retry_delay_ms_ && auto_unavailable()) {
            enable_auto_listener();
            refresh_icon();
        }
        return registered_;
    }
    void sync_watcher() noexcept {
        if (!quitting_ && (listening_ || recent_.get() || current_ || capture_.watching())) {
            watch();
        } else if (registered_) {
            RemoveClipboardFormatListener(hwnd_);
            registered_=false;
        }
    }
    bool arm_capture() {
        if (quitting_ || paused_ || current_ || skipping() || config_invalid_ ||
            !SetTimer(hwnd_,diagnostic_timer,1000,nullptr) || !watch()) return false;
        const bool ok=capture_.arm(GetClipboardSequenceNumber(),Clock::now());
        sync_watcher();
        return ok;
    }
    void update_status() noexcept {
        history_.activity.listening=listening_;
        history_.activity.paused=paused_;
        history_.activity.scope_invalid=config_invalid_;
        history_.activity.skip_pending=skipping();
        history_.activity.mode=prefs_.automatic?Mode::Auto:gate_.armed()?Mode::Once:Mode::Manual;
        history_.activity.reader_online=worker_ && worker_->reader_pid()!=0;
    }
    void update_diagnostics() {
        update_status();
        if (windows_.find(IDD_CENTER)) center_.refresh();
        else {
            const auto now=Clock::now();
            history_.expire(now);
            capture_.poll(now);
        }
    }
    void expire_summary(DWORD seq) {
        if (!recent_.expire(seq)) return;
        if (result_status_ && !working_) {
            set_status(paused_ ? Msg::PauseStatus : prefs_.automatic ? Msg::AutoReady : Msg::ManualReady,false);
            toast_.hide();
        }
        details_.refresh();
        sync_watcher();
    }
    void disarm() noexcept {
        gate_.reset();
        KillTimer(hwnd_, arm_timer);
        history_.activity.skip_pending=false;
    }
    void stop_listening() noexcept {
        if (retry_delay_ms_) history_.activity.listener_failed=false;
        cancel_auto_retry();
        listening_ = false;
        sync_watcher();
        disarm();
    }
    void dismiss() noexcept {
        KillTimer(hwnd_,stage_timer);
        if (auto h=windows_.find(IDD_CONFIRM_TEXT)) DestroyWindow(h);
        confirm_seq_=0;
        waiting_=false;
        KillTimer(hwnd_, show_timer);
        KillTimer(hwnd_, hide_timer);
        feedback_.reset();
        working_ = false;
        toast_.hide();
    }
    void invalidate(bool preserve_wait=false) noexcept {
        if (!preserve_wait || capture_.state()!=diagnostics::CaptureSession::State::Waiting)
            capture_.cancel_pending();
        current_ = 0;
        stop_listening();
        dismiss();
        if (worker_) worker_->cancel();
    }
    void start_auto() {
        if (watch()) enable_auto_listener();
        else schedule_auto_retry();
        // tray_status() covers the idle text with the retry warning until connected.
        set_status(Msg::AutoReady, false);
    }
    bool settings_current() const noexcept {
        return !config_invalid_ && !mode_unsaved_ && hotkeys_->active_keys()==prefs_.keys;
    }
    void sync_settings(bool saved) {
        mode_unsaved_=!saved;
        if (settings_) settings_->sync_automatic(prefs_.automatic,settings_current());
    }
    void toggle() {
        if (config_invalid_) {
            set_status(Msg::ReviewScope, true, true);
            return;
        }
        invalidate();
        prefs_.automatic = !prefs_.automatic;
        if (prefs_.automatic) start_auto();
        else set_status(Msg::NowManual, false);
        const bool saved=save_main_config(config_,prefs_);
        sync_settings(saved);
        if (!saved) set_status(Msg::ModeNotSaved, true, true);
    }
    std::wstring apply_preferences(const Preferences& next) {
        auto policy = std::make_shared<SourcePolicy>(next.policy());
        const auto previous=hotkeys_->active_keys();
        if (!hotkeys_->apply(next.keys))
            return tr(Msg::KeyConflict);
        const bool writer_changed=prefs_.wps!=next.wps, slides_changed=prefs_.wpp!=next.wpp;
        const bool writer_ok=!writer_changed || save_wps(config_,next.wps);
        const bool slides_ok=writer_ok && (!slides_changed || save_wpp(config_,next.wpp));
        const bool skip_changed=next.skip_known!=prefs_.skip_known ||
                                next.keys[skip_shortcut]!=prefs_.keys[skip_shortcut];
        std::expected<void,SaveError> saved;
        if (!slides_ok) saved=std::unexpected(SaveError::Write);
        else if (skip_changed) saved=save_config(config_,next);
        else if (!save_main_config(config_,next)) saved=std::unexpected(SaveError::Write);
        if (!saved) {
            const bool rolled_back = hotkeys_->apply(previous);
            const bool writer_restored=!writer_changed || !writer_ok || save_wps(config_,prefs_.wps);
            const bool slides_restored=!slides_changed || !slides_ok || save_wpp(config_,prefs_.wpp);
            if (saved.error()==SaveError::SkipRollback) return tr(Msg::SkipKeyRollback);
            if (!writer_restored || !slides_restored) return tr(Msg::WpsRollback);
            return rolled_back ? tr(Msg::SaveFailed) :
                tr(Msg::KeyRollback);
        }
        const bool changed = config_invalid_ || writer_changed || slides_changed ||
                             prefs_.automatic != next.automatic || *sources_ != *policy;
        config_invalid_ = false;
        mode_unsaved_=false;
        prefs_ = next;
        if (changed) {
            // Don't let an already queued copy survive a scope change.
            invalidate();
            sources_ = std::move(policy);
            if (paused_) set_status(Msg::PausedSettings, false);
            else if (prefs_.automatic) start_auto();
            else set_status(Msg::ManualReady, false);
        } else if (status_key_==Msg::SkipKeyUnreadable && next.skip_known && !current_ && !result_status_) {
            set_status(paused_ ? Msg::PauseStatus : prefs_.automatic ? Msg::AutoReady : Msg::ManualReady,false);
        }
        update_guide();
        return {};
    }
    void settings() {
        if (config_.empty() || windows_.activate(windows_.find(IDD_SETTINGS))) return;
        auto draft=prefs_;
        const auto review=config_invalid_ ? review_profile(config_,draft) : ProfileReview::None;
        SettingsDialog::Actions actions;
        actions.preferences=[this,review](const Preferences& value) -> std::wstring {
            if (config_invalid_ && review==ProfileReview::Rebuild && load_config(config_))
                return tr(Msg::ProfileRecovered);
            return apply_preferences(value);
        };
#ifdef TEXHOP_STORE
        const auto initial=Login::Unavailable;
        actions.begin_login=startup_task_;
#else
        const auto initial=login_state();
        actions.login=[](bool enabled) { return change_login(enabled); };
#endif
        actions.language=[this](Language choice) {
            if (!save_language(config_,choice)) return false;
            select_language(choice);
            update_deadline();
            details_.refresh();
            center_.translate();
            if (auto h=windows_.find(IDD_ABOUT)) {
                int page=IDC_ABOUT_INFO;
                for (int item=IDC_ABOUT_INFO;item<=IDC_ABOUT_THIRD;++item)
                    if (IsDlgButtonChecked(h,item)==BST_CHECKED) page=item;
                about_labels(h);
                about_page(h,page);
            }
            if (auto h=windows_.find(IDD_GUIDE)) Guide::labels(h,paused_);
            if (auto h=windows_.find(IDD_CONFIRM_TEXT)) Confirmation::labels(h);
            SetWindowTextW(hwnd_,tr(Msg::AppTitle));
            const auto* report=recent_.get();
            display(result_status_ && report ? describe(*report) : std::wstring(tr(status_key_)),false,error_);
            if (toast_.visible()) {
                if (working_) toast_.show(tr(status_key_),false);
                else if (report) show_result(*report,true);
                else toast_.hide();
            }
            return true;
        };
        actions.style=[this](Appearance appearance) {
            if (!save_appearance(config_,appearance)) return false;
            toast_.hide();
            ui::appearance=appearance;
            windows_.visit([](int id,HWND h){if (id!=IDD_SETTINGS) ui::refresh(h);});
            return true;
        };
        settings_=std::make_shared<SettingsDialog>(std::move(draft),initial,std::move(actions),review);
        if (!config_invalid_) settings_->sync_automatic(prefs_.automatic,settings_current());
        if (!windows_.open(hwnd_,IDD_SETTINGS,SettingsDialog::dispatch,settings_.get()))
            set_status(Msg::SettingsFailed,true,true);
    }
    void pause() {
        invalidate();
        paused_ = !paused_;
        if (paused_) set_status(Msg::PauseStatus, false);
        else if (prefs_.automatic) start_auto();
        else set_status(Msg::ResumeManual, false);
    }
    bool can_restore() const noexcept {
        const auto seq = worker_->recovery_sequence();
        const auto owner = worker_->window();
        return seq && owner && seq == GetClipboardSequenceNumber() && GetClipboardOwner() == owner;
    }
    void restore() {
        if (!can_restore()) { set_status(Msg::StaleOriginal, false); return; }
        submit(Mode::Restore, worker_->recovery_sequence());
    }
    void show_result(const Report& report,bool slow) {
        const auto cue=automatic_cue(report,ui::appearance.notice,slow,GetClipboardSequenceNumber());
        if (cue==Cue::Silent || cue==Cue::Critical) { toast_.hide(); return; }
        std::wstring text;
        if (cue==Cue::Failed) {
            if (report.conversion_error) text=std::wstring(tr(Msg::Unchanged))+L"\n"+describe(report);
            else text=describe(report);
            const auto next=advice(diagnostics::summarize(report));
            if (!next.empty()) text+=L"\n"+next;
        } else if (cue==Cue::Changed) {
            text=conversion_line(report,true);
            if (report.conversion.first_issue) text+=L"\n"+problem_text(*report.conversion.first_issue);
        } else text=message_text(Msg::ReadyTip,conversion_line(report,true));
        if (report.sequence!=GetClipboardSequenceNumber()) { toast_.hide(); return; }
        toast_.show(std::move(text),cue==Cue::Ready,cue!=Cue::Ready);
        if (!SetTimer(hwnd_,hide_timer,cue==Cue::Ready?1400:3600,nullptr)) toast_.hide();
    }
    void show_progress() {
        if (!feedback_.slow(current_, Clock::now())) return;
        KillTimer(hwnd_, show_timer);
        if (ui::appearance.notice!=Notice::Issues) toast_.show(tr(Msg::Progress), false);
    }
    void math_found(std::uint64_t id) {
        if (quitting_ || !id || id != current_) return;
        feedback_.parsed(id);
        working_ = true;
        set_status(Msg::Progress, false);
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(feedback_.deadline() - Clock::now());
        if (left.count() <= 0) show_progress();
        else SetTimer(hwnd_, show_timer, static_cast<UINT>(left.count()), nullptr);
    }
    bool arm_next() {
        constexpr auto timeout=std::chrono::duration_cast<std::chrono::milliseconds>(OnceGate::timeout);
        if (listening_ && gate_.arm(GetClipboardSequenceNumber(),Clock::now()) &&
            SetTimer(hwnd_,arm_timer,static_cast<UINT>(timeout.count()),nullptr)) {
            update_deadline();
            return true;
        }
        disarm();
        return false;
    }
    void arm(bool enable) {
        if (prefs_.automatic || paused_ || gate_.armed()==enable) return;
        if (enable && config_invalid_) { set_status(Msg::ReviewScope,true,true); return; }
        invalidate(enable);
        if (!enable) { set_status(Msg::OnceCanceled); return; }
        listening_ = watch();
        if (!arm_next()) {
            capture_.cancel_pending();
            stop_listening();
            set_status(Msg::ListenFailed);
            return;
        }
        worker_->prewarm();
        set_status(Msg::OnceReady);
    }
    void finish_skip(Msg status) {
        disarm();
        set_status(status,status!=Msg::SkipDone || ui::appearance.notice!=Notice::Issues);
        update_diagnostics();
    }
    void expire_wait(Clock::time_point now) {
        if (!gate_.armed() || now<gate_.deadline()) return;
        if (prefs_.automatic) finish_skip(Msg::SkipExpired);
        else {
            capture_.cancel_pending();
            stop_listening();
            set_status(Msg::OnceExpired);
            update_guide();
        }
    }
    void skip_next(bool enable) {
        if (!prefs_.automatic || paused_ || !listening_ || skipping()==enable) return;
        if (!enable) { finish_skip(Msg::SkipCanceled); return; }
        // Leave the current conversion and the automatic listener running.
        if (!arm_next()) { set_status(Msg::SkipFailed,true,true); return; }
        const bool cancel_capture=capture_.watching();
        if (cancel_capture) capture_.cancel_pending();
        set_status(cancel_capture ? Msg::SkipCaptureCanceled : Msg::SkipReady);
        update_diagnostics();
    }
    void submit(Mode mode, DWORD seq, std::optional<Clock::time_point> until = {}) {
        if (!prefs_.automatic && listening_) stop_listening();
        dismiss();
        const auto now=Clock::now();
        if (prefs_.automatic && mode == Mode::Manual && seq) {
            // A manual hotkey can beat the clipboard notification. Do not let
            // a request for that new version roll over to a later copy.
            if (skipping() && gate_.observe(seq,worker_->window() && GetClipboardOwner()==worker_->window(),now)
                !=OnceGate::Decision::Ignore) {
                disarm();
                update_diagnostics();
            }
            auto_gate_.start(seq);
        }
        if (capture_.state()==diagnostics::CaptureSession::State::Running) capture_.cancel_pending();
        if (mode==Mode::Manual && capture_.watching())
            capture_.observe(seq,worker_->window() && GetClipboardOwner()==worker_->window(),now);
        const auto ticket=capture_.bind(mode,seq,now);
        bool replaced{};
        current_ = worker_->submit(mode,seq,{.deadline=until,.sources=sources_,.wps=prefs_.wps,
                                              .wpp=prefs_.wpp,.ticket=ticket},&replaced);
        if (current_ && history_.active(now)) {
            ++history_.activity.submitted;
            if (replaced) ++history_.activity.replaced;
        }
        mode_ = mode;
        if (current_ && mode!=Mode::Restore) SetTimer(hwnd_,stage_timer,500,nullptr);
        sync_watcher();
        if (!current_) { worker_->cancel(); set_status(Msg::VersionLost, false); return; }
        if (mode == Mode::Auto) {
            feedback_.begin(current_, Clock::now());
            set_status(Msg::AutoReady, false);
        } else {
            working_ = true;
            set_status(mode == Mode::Restore ? Msg::Restoring : Msg::Working, false);
        }
    }
    void clipboard_event() {
        if (quitting_) return;
        const DWORD seq = GetClipboardSequenceNumber();
        const auto now=Clock::now();
        const bool tracing=history_.active(now);
        const auto before=history_.activity.submitted;
        const bool inactive=paused_ || !listening_;
        bool self=false,unavailable=!seq,skipped=false;
        if (tracing) ++history_.activity.notifications;
        auto tally=wil::scope_exit([&] {
            if (!tracing || history_.activity.submitted!=before) return;
            auto& a=history_.activity;
            ++a.ignored;
            if (inactive) ++a.inactive;
            else if (unavailable) ++a.unavailable;
            else if (self) ++a.self;
            else if (skipped) ++a.skipped;
            else ++a.duplicate;
        });
        if (capture_.watching()) {
            const auto own=worker_->window();
            capture_.observe(seq,own && own==GetClipboardOwner(),now);
        }
        expire_summary(seq);
        if (confirm_seq_ && seq!=confirm_seq_) {
            worker_->cancel_stale(current_,seq);
            dismiss();
        }
        if (!listening_ && current_ && (mode_==Mode::Manual || mode_==Mode::Once))
            worker_->cancel_stale(current_,seq);
        if (paused_ || !listening_) return;
        const auto owner = GetClipboardOwner();
        const bool own = owner && worker_->window() == owner && GetClipboardOwner() == owner;
        self=own;
        if (prefs_.automatic) {
            expire_wait(now);
            const bool captured=current_ && !own && worker_->captured_version(current_,seq);
            const auto decision=auto_gate_.observe(seq,own,captured,gate_,now);
            switch (decision) {
            case AutoGate::Decision::Ignore: break;
            case AutoGate::Decision::Convert: submit(Mode::Auto,seq); break;
            case AutoGate::Decision::Skip:
            case AutoGate::Decision::Unavailable:
                // No replacement job will otherwise cancel the stale request.
                current_ = 0;
                worker_->cancel();
                dismiss();
                capture_.cancel_pending();
                skipped=decision==AutoGate::Decision::Skip;
                if (skipped) finish_skip(Msg::SkipDone);
                else {
                    disarm();
                    set_status(Msg::VersionLost,false);
                    update_diagnostics();
                }
                break;
            }
            return;
        }
        const auto deadline = gate_.deadline();
        switch (gate_.observe(seq, own, Clock::now())) {
        case OnceGate::Decision::Ignore: return;
        case OnceGate::Decision::Take: submit(Mode::Once, seq, deadline); return;
        case OnceGate::Decision::Expired: unavailable=true; capture_.cancel_pending(); stop_listening(); set_status(Msg::OnceExpired); return;
        case OnceGate::Decision::Unavailable:
            stop_listening(); set_status(Msg::VersionLost); return;
        }
    }
    void update_stage() {
        if (!current_ || quitting_) return;
        const auto phase=worker_->phase(current_);
        if (phase==Phase::Confirming || phase==Phase::Idle) return;
        const Msg key=phase==Phase::Queued?Msg::WaitingJob:phase==Phase::Recovering?Msg::Recovering:
            phase==Phase::Reading?Msg::WaitingSource:
            phase==Phase::Publishing?Msg::Publishing:Msg::Progress;
        if (key!=status_key_ || !working_) {
            working_=true;
            set_status(key,false);
        }
        if (!waiting_ && (phase==Phase::Reading || phase==Phase::Recovering) && ui::appearance.notice!=Notice::Issues) {
            waiting_=true;
            toast_.show(tr(key),false);
        }
    }
    void confirmation(const Report& r) {
        if (quitting_ || current_!=r.commit.job_id || !r.sequence ||
            r.sequence!=GetClipboardSequenceNumber() || restricted()) {
            worker_->decide(r.commit.job_id,false);
            return;
        }
        confirm_seq_=r.sequence;
        KillTimer(hwnd_,stage_timer);
        toast_.hide();
        set_status(r.conversion.proof==SourceProof::UnicodeOnly ? Msg::UnicodePending : Msg::Confirming,false);
        Confirmation prompt{r.commit.job_id,r.risk,r.conversion.proof};
        if (!windows_.open(hwnd_,IDD_CONFIRM_TEXT,Confirmation::dispatch,&prompt)) {
            worker_->decide(r.commit.job_id,false);
            confirm_seq_=0;
        }
    }
    void update_guide() {
        if (const auto guide=windows_.find(IDD_GUIDE)) {
            EnableWindow(GetDlgItem(guide,IDC_GUIDE_ONCE),!config_invalid_ && !prefs_.automatic && !paused_ && !gate_.armed());
            EnableWindow(GetDlgItem(guide,IDC_GUIDE_AUTO),!config_invalid_ && !paused_ && !prefs_.automatic);
            EnableWindow(GetDlgItem(guide,IDC_GUIDE_MANUAL),!paused_);
            SetDlgItemTextW(guide,IDC_GUIDE_PRIVACY,tr(config_invalid_ ? Msg::ReviewScope :
                paused_ ? Msg::GuidePaused : Msg::GuidePrivacy));
        }
    }
    void quick_start() {
        if (quitting_) return;
        Guide state{!prefs_.automatic && !paused_ && !gate_.armed(),prefs_.automatic,paused_};
        windows_.open(hwnd_,IDD_GUIDE,Guide::dispatch,&state);
        update_guide();
    }
    void choose_guide(WPARAM chosen) {
        if (quitting_ || paused_) return;
        if (chosen==IDC_GUIDE_ONCE) arm(true);
        if (chosen==IDC_GUIDE_AUTO && !prefs_.automatic) toggle();
        if (chosen==IDC_GUIDE_MANUAL) {
            if (prefs_.automatic) toggle();
            else arm(false);
        }
        update_guide();
    }
    bool restricted() const {
        return ui::access==ui::Access::Blocked || windows_.modal() || !IsWindowEnabled(hwnd_);
    }
    void menu(POINT at) {
        if (quitting_ || !worker_ || menu_open_) return;
        expire_wait(Clock::now());
        expire_summary(GetClipboardSequenceNumber());
        if (at.x == -1 && at.y == -1) GetCursorPos(&at);
        wil::unique_hmenu popup(CreatePopupMenu());
        if (!popup) return;
        const auto m = popup.get();
        AppendMenuW(m, MF_GRAYED, 0, tray_status());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        const UINT flag = paused_ ? MF_GRAYED : MF_STRING;
        const auto active=hotkeys_->active_keys();
        const auto item=[&](UINT flags,Command cmd,Msg key,int shortcut) {
            std::wstring title=tr(key);
            if (auto chord=active[shortcut]) title+=L"\t"+shortcut_name(chord);
            AppendMenuW(m,flags,cmd,title.c_str());
        };
        const UINT filtered=config_invalid_ ? MF_GRAYED : flag;
        item(filtered | (prefs_.automatic?MF_CHECKED:0),Toggle,Msg::MenuAuto,3);
        item(flag,Convert,Msg::MenuConvert,0);
        // A copy or timeout can consume the pending operation inside TrackPopupMenuEx.
        // Never interpret a stale Cancel command as a fresh authorization.
        if (prefs_.automatic) item((listening_ ? flag : MF_GRAYED) | (skipping() ? MF_CHECKED : 0),
                                   skipping() ? CancelSkip : Skip,skipping() ? Msg::MenuCancelSkip : Msg::MenuSkip,skip_shortcut);
        else AppendMenuW(m, filtered | (gate_.armed() ? MF_CHECKED : 0), gate_.armed()?CancelArm:Arm,
                         gate_.armed() ? tr(Msg::MenuCancel) : tr(Msg::MenuArm));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, Details, tr(Msg::MenuDetails));
        const bool restore_available=can_restore();
        item(restore_available?MF_STRING:MF_GRAYED,Restore,
             restore_available && worker_->limited_restore()?Msg::RestoreBackup:Msg::MenuRestore,1);
        item(MF_STRING,Pause,paused_?Msg::MenuResume:Msg::MenuPause,2);
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (history_.active(Clock::now()) ? MF_CHECKED : 0),
                    Diagnostics,tr(Msg::MenuDiagnostics));
        AppendMenuW(m, config_.empty() ? MF_GRAYED : MF_STRING, Settings, tr(Msg::MenuSettings));
        AppendMenuW(m, MF_STRING, StartGuide, tr(Msg::MenuGuide));
        AppendMenuW(m, MF_STRING, About, tr(Msg::MenuAbout));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, Exit, tr(Msg::MenuExit));
        SetMenuDefaultItem(m, Convert, FALSE);
        if (restricted()) {
            for (auto id:{Settings,Details,Diagnostics,About,StartGuide,Exit,Toggle,Arm,CancelArm,Skip,CancelSkip,Restore,Convert})
                EnableMenuItem(m,id,MF_BYCOMMAND|MF_GRAYED);
        }
        auto target=windows_.front();
        if (!target) target=ui::WindowManager::popup(hwnd_);
        menu_open_=true;
        SetForegroundWindow(target);
        const int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                          at.x, at.y, target, nullptr);
        menu_open_=false;
        PostMessageW(target, WM_NULL, 0, 0);
        if (quitting_) return;
        command(cmd);
    }
    void command(int cmd) {
        if (quitting_ || !cmd || (restricted() && cmd!=Pause)) return;
        switch (cmd) {
        case StartGuide: quick_start(); break;
        case Settings: settings(); break;
        case Diagnostics:
            update_diagnostics();
            if (!windows_.open(hwnd_,IDD_CENTER,DiagnosticsDialog::dispatch,&center_) ||
                !SetTimer(hwnd_,diagnostic_timer,1000,nullptr))
                set_status(Msg::DiagnosticsFailed,true,true);
            break;
        case Details:
            expire_summary(GetClipboardSequenceNumber());
            windows_.open(hwnd_,IDD_DETAILS,DetailsDialog::dispatch,&details_);
            break;
        case Convert: if (!paused_) submit(Mode::Manual, GetClipboardSequenceNumber()); break;
        case Arm: case CancelArm: arm(cmd==Arm); break;
        case Skip: case CancelSkip: skip_next(cmd==Skip); break;
        case Toggle: if (!paused_) toggle(); break;
        case Restore: restore(); break;
        case Pause: pause(); break;
        case About: windows_.open(hwnd_,IDD_ABOUT,about_proc); break;
        case Exit:
            if (settings_ && settings_->dirty()) {
                ui::ShortcutScope blocked;
                const auto parent=windows_.find(IDD_SETTINGS);
                windows_.activate(parent);
                if (MessageBoxW(parent,tr(Msg::DiscardExit),tr(Msg::AppTitle),
                                MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES) return;
            }
            quit();
            break;
        }
        update_guide();
    }
    void results() {
        unsigned lost{};
        while (auto next=inbox_.pop(&lost)) {
            if (lost && history_.active(Clock::now())) history_.activity.lost+=lost;
            next->startup=startup_;
            const auto& report=*next;
            if (report.worker_stopped) {
                if (report.worker_failed) {
                    failed_ = true;
                    ui::ShortcutScope blocked;
                    MessageBoxW(hwnd_, tr(Msg::WorkerFailed), tr(Msg::AppTitle), MB_ICONERROR);
                }
                stop_listening();
                hotkeys_.reset();
                auto icon = data();
                Shell_NotifyIconW(NIM_DELETE, &icon);
                windows_.close_all();
                DestroyWindow(hwnd_);
                return;
            }
            if (report.awaiting_confirmation) { confirmation(report); continue; }
            if (!quitting_) {
                const bool captured=capture_.state()==diagnostics::CaptureSession::State::Running;
                if (history_.record(report,Clock::now()) || captured) update_diagnostics();
            }
            const bool warning = report.commit.state == CommitState::TextOnly ||
                                 report.commit.state == CommitState::Unconfirmed;
            if (!quitting_ && current_ == report.commit.job_id) {
                const bool slow = waiting_ || feedback_.slow(current_, Clock::now());
                const bool automatic = mode_ == Mode::Auto;
                const bool success = report.commit.state == CommitState::Published;
                const auto seq=GetClipboardSequenceNumber();
                const bool recorded=recent_.accept(report,current_,seq);
                current_ = 0;
                dismiss();
                sync_watcher();
                expire_summary(GetClipboardSequenceNumber());
                details_.refresh();
                if (!warning && (report.sequence!=seq || !seq || (recorded && !recent_.get()))) {
                    set_status(prefs_.automatic ? Msg::AutoReady : Msg::Stale,false);
                    continue;
                }
                if (automatic && !warning && !success && ((report.conversion_error &&
                    (report.conversion_error->code == ConvertCode::NoMath ||
                     report.conversion_error->code == ConvertCode::AlreadyStructured)) ||
                    report.commit.error == ClipboardError::NoMath ||
                    report.commit.error == ClipboardError::OwnWrite)) {
                    set_status(Msg::AutoReady, false);
                } else {
                    const bool formula_error = automatic && report.conversion_error.has_value() &&
                        report.conversion_error->code != ConvertCode::Cancelled;
                    result_status_=recorded;
                    status_key_=prefs_.automatic ? Msg::AutoReady : paused_ ? Msg::PauseStatus : Msg::ManualReady;
                    display(describe(report), !automatic || warning, warning || formula_error ||
                            report.commit.error==ClipboardError::WpsFailed || report.conversion.wps_literal);
                }
                if (automatic && !warning && recorded) show_result(report,slow);
            } else if (warning) {
                ui::ShortcutScope blocked;
                MessageBoxW(hwnd_, describe(report).c_str(), tr(Msg::AppTitle), MB_ICONWARNING);
            }
        }
    }
    void quit() noexcept {
        if (quitting_) return;
        quitting_ = true;
        if (const auto settings=windows_.find(IDD_SETTINGS)) DestroyWindow(settings);
        capture_.discard();
        hotkeys_.reset();
        invalidate();
        KillTimer(hwnd_, shell_timer);
        if (worker_) worker_->shutdown();
        else DestroyWindow(hwnd_);
    }
    LRESULT message(UINT msg, WPARAM w, LPARAM l) {
        if (msg == taskbar_created_ && msg != 0 && !quitting_) { add_icon(); return 0; }
        switch (msg) {
        case startup_message: startup_.ready_ms=elapsed_ms(launched_,Clock::now()); return 0;
        case Confirmation::decided:
            if (current_==w && confirm_seq_) {
                const bool accept=l && confirm_seq_==GetClipboardSequenceNumber() && !paused_;
                worker_->decide(w,accept);
                confirm_seq_=0;
                if (accept) {
                    set_status(Msg::Working,false);
                    SetTimer(hwnd_,stage_timer,500,nullptr);
                }
            }
            return 0;
        case Guide::chosen: choose_guide(w); return 0;
        case tray_message:
            if (LOWORD(l)==NIN_BALLOONUSERCLICK && guide_tip_) {
                guide_tip_=false;
                quick_start();
                return 0;
            }
            if (LOWORD(l)==NIN_BALLOONHIDE || LOWORD(l)==NIN_BALLOONTIMEOUT) guide_tip_=false;
            switch (ui::tray_action(LOWORD(l),modern_,windows_.front()!=nullptr)) {
            case ui::TrayAction::Activate: windows_.activate(windows_.front()); break;
            case ui::TrayAction::Menu:
                menu(modern_ ? POINT{GET_X_LPARAM(w),GET_Y_LPARAM(w)} : POINT{-1,-1});
                break;
            case ui::TrayAction::Ignore: break;
            }
            return 0;
        case WM_HOTKEY:
            if (!quitting_ && hotkeys_) {
                constexpr int commands[]{Convert, Restore, Pause, Toggle, Skip};
                static_assert(std::size(commands)==shortcut_count && commands[skip_shortcut]==Skip);
                const auto action = hotkeys_->action(static_cast<int>(w), l);
                if (ui::allowed(action,windows_.find(IDD_GUIDE)!=nullptr)) {
                    expire_wait(Clock::now());
                    command(action==skip_shortcut && skipping() ? CancelSkip : commands[action]);
                }
            }
            return 0;
        case parsed_message: math_found(w); return 0;
        case WM_CLIPBOARDUPDATE: clipboard_event(); update_guide(); return 0;
        case WM_TIMER:
            if (w==auto_retry_timer) {
                if (retry_delay_ms_ && !quitting_ && auto_unavailable() && !watch())
                    schedule_auto_retry();
            } else if (w == diagnostic_timer) {
                const auto now=Clock::now();
                update_diagnostics();
                if (!capture_.watching() && !listening_ && registered_) sync_watcher();
                if (!windows_.find(IDD_CENTER) && !history_.active(now) && history_.entries().empty() &&
                    !capture_.active()) KillTimer(hwnd_,diagnostic_timer);
            } else if (w==stage_timer) update_stage();
            else if (w == show_timer) show_progress();
            else if (w == hide_timer) { KillTimer(hwnd_, hide_timer); toast_.hide(); }
            else if (w==arm_timer) expire_wait(Clock::now());
            else if (w == shell_timer && !quitting_) add_icon();
            return 0;
        case results_message: results(); return 0;
        case WM_CLOSE: command(Exit); return 0;
        case WM_DESTROY: ui::shortcut_owner=nullptr; PostQuitMessage(0); return 0;
        default: return DefWindowProcW(hwnd_, msg, w, l);
        }
    }

    Clock::time_point launched_{};
    StartupTimes startup_{};
    HWND hwnd_{};
    UINT taskbar_created_{};
    std::uint64_t current_{};
    DWORD confirm_seq_{};
    bool waiting_{};
    OnceGate gate_;
    AutoGate auto_gate_;
    Feedback feedback_;
    Toast toast_;
    Mode mode_{Mode::Manual};
    std::shared_ptr<const SourcePolicy> sources_{std::make_shared<SourcePolicy>()};
    bool working_{}, error_{}, config_invalid_{}, mode_unsaved_{}, menu_open_{}, modern_{};
    ui::WindowManager windows_;
#ifdef TEXHOP_STORE
    BeginLogin startup_task_=store::startup();
#endif
    std::shared_ptr<SettingsDialog> settings_;
    Preferences prefs_;
    std::filesystem::path config_;
    std::unique_ptr<Hotkeys> hotkeys_;
    bool guide_tip_{},paused_{}, listening_{}, has_icon_{}, quitting_{}, failed_{};
    std::wstring status_,armed_status_;
    Msg status_key_{Msg::Initial};
    bool result_status_{}, registered_{};
    UINT retry_delay_ms_{};
    diagnostics::History history_;
    diagnostics::CaptureSession capture_;
    DiagnosticsDialog center_{history_,&capture_,[this]{return arm_capture();}};
    RecentConversion recent_;
    DetailsDialog details_{recent_,[this]{ return can_restore(); },[this]{ command(Restore); },[this]{ command(Convert); }};
    ResultInbox inbox_;
    wil::unique_handle fallback_;
    std::unique_ptr<Worker> worker_;
};
} // namespace
} // namespace texhop

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR args, _In_ int) try {
    using namespace texhop;
    const auto launched=Clock::now();
    const std::wstring_view options = args ? args : L"";
    if (options.starts_with(texhop::reader::option)) return texhop::reader::run();
#ifdef TEXHOP_STORE
    if (FAILED(RoInitialize(RO_INIT_SINGLETHREADED))) return 1;
    auto apartment=wil::scope_exit([] { RoUninitialize(); });
#endif
    const bool idle_test = options == L"--idle-test";
    const bool quiet = idle_test || options == L"--quiet";
    if (!idle_test) select_language(load_language(user_config()));
    wil::unique_handle single(CreateMutexW(nullptr, FALSE, L"Local\\TeXHop.Tray.v1"));
    if (!single) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (quiet) return 0;
        MessageBoxW(nullptr, tr(Msg::AlreadyRunning),
                    L"TeXHop", MB_OK | MB_ICONINFORMATION);
        return 0;
    }
    return std::make_unique<texhop::Tray>()->run(instance,quiet,idle_test,launched);
} catch (...) {
    using namespace texhop;
    MessageBoxW(nullptr, tr(Msg::StartupFailed), L"TeXHop", MB_OK | MB_ICONERROR);
    return 1;
}
