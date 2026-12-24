#include "app/worker.hpp"
#include "app/feedback.hpp"
#include "app/settings.hpp"
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "ids.h"

#include <windowsx.h>
#include <shellapi.h>
#include <strsafe.h>
#include <deque>
#include <memory>
#include <string>

namespace texhop {
namespace {
constexpr UINT tray_message = WM_APP + 1;
constexpr UINT results_message = WM_APP + 2;
constexpr UINT parsed_message = WM_APP + 3;
constexpr UINT_PTR show_timer = 3;
constexpr UINT_PTR hide_timer = 4;
constexpr UINT_PTR arm_timer = 1;
constexpr UINT_PTR shell_timer = 2;
constexpr wchar_t window_class[] = L"TeXHop.Tray";
constexpr wchar_t title[] = L"TeXHop · 随式贴";
enum Command : UINT { Convert = 1, Arm, Pause, About, Exit, Toggle, Restore, Settings };

std::wstring describe(const Report& result) {
    if (result.conversion_error) {
        const auto& error = *result.conversion_error;
        std::wstring which;
        if (error.formula_number)
            which = L"第 " + std::to_wstring(*error.formula_number) + L" 个公式";
        switch (error.code) {
        case ConvertCode::AlreadyStructured: return L"已有数学结构 · 无需重复转换";
        case ConvertCode::SourceMismatch:
            if (error.conflict == Conflict::Sign) return L"已跳过 · " + which + L"正负号不一致";
            if (error.conflict == Conflict::Exponent) return L"已跳过 · " + which + L"上标不一致";
            if (error.conflict == Conflict::Subscript) return L"已跳过 · " + which + L"下标不一致";
            return L"已跳过 · " + which + L"选区与原文不一致";
        case ConvertCode::UnsupportedRich: return L"已跳过 · 无法完整保留选区内容";
        case ConvertCode::NoMath: return L"已跳过 · 未发现可转换的公式";
        case ConvertCode::AmbiguousTable: return L"已跳过 · 表格分栏有歧义，请检查竖线或多余的列";
        case ConvertCode::InvalidInput: return L"已跳过 · 文字包含无效字符";
        case ConvertCode::UnclosedDelimiter: return L"未转换 · " + which + L"缺少配对定界符";
        case ConvertCode::ForbiddenCommand: return L"未转换 · " + which + L"含外部资源或受限命令";
        case ConvertCode::InvalidStructure: return L"未转换 · 无法确认公式或正文完整";
        case ConvertCode::ParseFailed: return L"未转换 · " + which + L"语法不受支持，剪贴板未修改";
        case ConvertCode::LimitExceeded: return L"未转换 · 超出长度、数量或资源限制";
        case ConvertCode::Cancelled: return L"已取消转换";
        default: return L"转换引擎出错 · 剪贴板未修改";
        }
    }
    const auto& commit = result.commit;
    switch (commit.state) {
    case CommitState::Published: {
        const auto& counts = result.conversion;
        std::wstring text;
        if (result.formulas) text = L"已转换 " + std::to_wstring(result.formulas) + L" 个公式";
        else text = L"已合并重复显示";
        if (counts.preserved) text += L" · 保留 " + std::to_wstring(counts.preserved) + L" 个已有公式";
        if (counts.literal) text += L" · " + std::to_wstring(counts.literal) + L" 个保留源码";
        if (counts.path == InputPath::Reflow) text += L" · 已按纯文本重排，部分格式未保留";
        else if (counts.path == InputPath::Rich) text += L" · 智能保真";
        else if (!counts.preserved && !counts.literal) text += L" · 按 Ctrl+V 粘贴";
        return text;
    }
    case CommitState::Restored:
        if (commit.error == ClipboardError::None) return L"已恢复原始剪贴板";
        return L"写入失败 · 原格式已恢复";
    case CommitState::TextOnly: return L"仅恢复了文字 · 其他格式可能丢失";
    case CommitState::Unconfirmed: return L"无法确认剪贴板已恢复 · 请回到来源重新复制";
    default: break;
    }
    switch (commit.error) {
    case ClipboardError::Busy: return L"剪贴板正忙 · 请稍后再试";
    case ClipboardError::Stale: return L"已跳过 · 剪贴板内容已变化";
    case ClipboardError::Cancelled: return L"已取消转换";
    case ClipboardError::Expired: return L"单次模式已超时";
    case ClipboardError::OwnWrite: return L"已跳过 · 剪贴板由随式贴写入";
    case ClipboardError::AlreadyStructured: return L"已有数学结构 · 请直接粘贴";
    case ClipboardError::Protected: return L"已跳过 · 内容受保护";
    case ClipboardError::SourceDenied: return L"已跳过 · 来源未识别或被过滤";
    case ClipboardError::Unsupported: return L"已跳过 · 请使用「复制回答」或复制纯文本";
    case ClipboardError::NoMath: return L"已跳过 · 未发现公式定界符";
    case ClipboardError::TooLarge: return L"已跳过 · 内容过长，请分段复制";
    case ClipboardError::InvalidHtml:
    case ClipboardError::InvalidText: return L"已跳过 · 无法安全读取原格式";
    case ClipboardError::ReadFailed: return L"无法读取剪贴板 · 请重新复制";
    case ClipboardError::CloseFailed: return L"关闭剪贴板失败 · 请退出后重试";
    default: return L"未能写入 · 剪贴板未修改";
    }
}

INT_PTR CALLBACK about_proc(HWND dlg, UINT msg, WPARAM w, LPARAM) noexcept {
    if (msg == WM_INITDIALOG) {
        try {
            const auto source = to_utf16(resource(IDR_NOTICES));
            if (source) {
                std::wstring text;
                for (wchar_t c : *source) {
                    if (c == L'\r') continue;
                    if (c == L'\n') text += L'\r';
                    text += c;
                }
                SetDlgItemTextW(dlg, IDC_NOTICES, text.c_str());
            }
        } catch (...) { EndDialog(dlg, 0); }
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL))) {
        EndDialog(dlg, 0);
        return TRUE;
    }
    return FALSE;
}

class Tray final {
public:
    int run(HINSTANCE instance, bool quiet, bool idle_test) {
        INITCOMMONCONTROLSEX controls{sizeof(INITCOMMONCONTROLSEX), ICC_HOTKEY_CLASS};
        if (!InitCommonControlsEx(&controls)) return 1;
        WNDCLASSW wc{};
        wc.lpfnWndProc = dispatch;
        wc.hInstance = instance;
        wc.lpszClassName = window_class;
        if (!RegisterClassW(&wc)) return 1;
        taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");
        // A hidden top-level window receives TaskbarCreated after Explorer restarts.
        if (!CreateWindowExW(WS_EX_TOOLWINDOW, window_class, title, WS_POPUP, 0, 0, 0, 0,
                             nullptr, nullptr, instance, this)) return 1;
        worker_ = std::make_unique<Worker>([this](const Report& report) noexcept {
            try {
                std::scoped_lock guard(mutex_);
                inbox_.push_back(report);
            } catch (...) {
                PostMessageW(hwnd_, WM_CLOSE, 0, 0);
                return;
            }
            PostMessageW(hwnd_, results_message, 0, 0);
        }, nullptr, nullptr, [this](std::uint64_t id) {
            PostMessageW(hwnd_, parsed_message, static_cast<WPARAM>(id), 0);
        });
        hotkeys_ = std::make_unique<Hotkeys>(hwnd_);
        if (!idle_test) {
            config_ = user_config();
            if (auto saved = load_config(config_)) prefs_ = *saved;
            else config_invalid_ = true;
        }
        sources_ = std::make_shared<SourcePolicy>(prefs_.policy());
        automatic_ = prefs_.automatic;
        status_ = L"手动模式 · 复制后点击图标转换";
        add_icon();
        const bool ready = !automatic_ || start_auto();
        if (config_invalid_) {
            set_status(L"设置无法读取 · 已回到手动模式，请在设置中检查应用范围", true, true);
        } else if (!hotkeys_->apply(prefs_.keys)) {
            set_status(L"快捷键冲突 · 本次未绑定，请从托盘打开设置", true, true);
        } else if (has_icon_ && !quiet && ready) {
            notify(automatic_ ? L"自动转换已就绪，直接复制含公式的文字即可。" :
                   L"当前为手动模式。点击托盘图标可开启自动转换。", false);
        }

        MSG msg{};
        BOOL ok{};
        while ((ok = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return ok < 0 || failed_ ? 1 : 0;
    }

private:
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
    void update_icon(NOTIFYICONDATAW& icon) const noexcept {
        icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
        icon.uCallbackMessage = tray_message;
        const int id = paused_ ? IDI_PAUSED : gate_.armed() ? IDI_ARMED : working_ ? IDI_WORKING :
            error_ ? IDI_TEXHOP_WARNING : automatic_ ? IDI_AUTO : IDI_HOP;
        icon.hIcon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id),
            IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        StringCchPrintfW(icon.szTip, std::size(icon.szTip), L"TeXHop · %s · %s",
            paused_ ? L"暂停" : automatic_ ? L"自动" : L"手动", status_.c_str());
    }
    void add_icon() noexcept {
        auto icon = data();
        update_icon(icon);
        has_icon_ = Shell_NotifyIconW(NIM_ADD, &icon) != FALSE;
        if (has_icon_) {
            KillTimer(hwnd_, shell_timer);
            icon.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &icon);
        } else {
            SetTimer(hwnd_, shell_timer, 2000, nullptr);
        }
    }
    void notify(const wchar_t* info, bool warning) const noexcept {
        auto icon = data();
        icon.uFlags = NIF_INFO;
        icon.dwInfoFlags = (warning ? NIIF_WARNING : NIIF_INFO) | NIIF_NOSOUND;
        StringCchCopyW(icon.szInfoTitle, std::size(icon.szInfoTitle), title);
        StringCchCopyW(icon.szInfo, std::size(icon.szInfo), info);
        Shell_NotifyIconW(NIM_MODIFY, &icon);
    }
    void set_status(std::wstring status, bool announce = true, bool warning = false) {
        error_ = warning;
        status_ = std::move(status);
        auto icon = data();
        update_icon(icon);
        if (has_icon_) Shell_NotifyIconW(NIM_MODIFY, &icon);
        if (announce) notify(status_.c_str(), warning);
    }
    void stop_listening() noexcept {
        if (listening_) RemoveClipboardFormatListener(hwnd_);
        listening_ = false;
        gate_.reset();
        KillTimer(hwnd_, arm_timer);
    }
    void dismiss() noexcept {
        KillTimer(hwnd_, show_timer);
        KillTimer(hwnd_, hide_timer);
        feedback_.reset();
        working_ = false;
        toast_.hide();
    }
    void invalidate() noexcept {
        stop_listening();
        dismiss();
        current_ = 0;
        if (worker_) worker_->cancel();
    }
    bool start_auto() {
        listening_ = AddClipboardFormatListener(hwnd_) != FALSE;
        if (!listening_ || !auto_gate_.start(GetClipboardSequenceNumber())) {
            stop_listening();
            automatic_ = false;
            set_status(L"无法监听剪贴板 · 请使用手动转换", true, true);
            return false;
        }
        worker_->prewarm();
        set_status(L"自动转换已就绪", false);
        return true;
    }
    void toggle() {
        if (config_invalid_) {
            set_status(L"请先打开设置，检查应用范围并保存", true, true);
            return;
        }
        invalidate();
        automatic_ = !automatic_;
        if (automatic_) start_auto();
        else set_status(L"已切换到手动模式", false);
        prefs_.automatic = automatic_;
        if (!save_config(config_, prefs_))
            set_status(L"仅本次生效 · 无法保存模式，请检查设置目录", true, true);
    }
    std::wstring apply_preferences(const Preferences& next, std::optional<bool> login) {
        auto policy = std::make_shared<SourcePolicy>(next.policy());
        if (!hotkeys_->apply(next.keys))
            return L"快捷键已被占用，原绑定未更改。请调整组合键后重试。";
        if (!save_config(config_, next)) {
            const bool rolled_back = hotkeys_->apply(prefs_.keys);
            return rolled_back ? L"无法保存设置。请检查当前用户的本地应用数据目录。" :
                L"无法保存设置，旧快捷键已被占用。请重新设置快捷键。";
        }
        const bool changed = automatic_ != next.automatic || *sources_ != *policy;
        config_invalid_ = false;
        prefs_ = next;
        if (changed) {
            // Don't let an already queued copy survive a scope change.
            invalidate();
            sources_ = std::move(policy);
            automatic_ = prefs_.automatic;
            if (paused_) set_status(L"已暂停 · 新设置将在恢复后生效", false);
            else if (automatic_) {
                if (!start_auto()) {
                    prefs_.automatic = false;
                    save_config(config_, prefs_);
                    return L"无法启用剪贴板监听，已切换到手动模式。请稍后再试。";
                }
            } else set_status(L"手动模式已就绪", false);
        }
        if (login && !change_login(*login))
            return L"其他设置已保存。无法修改登录启动项，请检查程序路径和系统权限。";
        return {};
    }
    void settings() {
        if (config_.empty() || settings_open_) return;
        settings_open_ = true;
        SettingsDialog dialog(prefs_, login_state(), [this](const Preferences& value, std::optional<bool> login) {
            return apply_preferences(value, login);
        });
        const bool opened = dialog.show(hwnd_);
        settings_open_ = false;
        if (!opened) set_status(L"无法显示设置窗口", true, true);
    }
    void pause() {
        invalidate();
        paused_ = !paused_;
        if (paused_) set_status(L"已暂停 · 重启后恢复原模式", false);
        else if (automatic_) start_auto();
        else set_status(L"已恢复 · 手动模式", false);
    }
    bool can_restore() const noexcept {
        const auto seq = worker_->recovery_sequence();
        const auto owner = worker_->window();
        return seq && owner && seq == GetClipboardSequenceNumber() && GetClipboardOwner() == owner;
    }
    void restore() {
        if (!can_restore()) { set_status(L"原文已失效 · 剪贴板未修改", false); return; }
        submit(Mode::Restore, worker_->recovery_sequence());
    }
    void show_progress() {
        if (!feedback_.slow(current_, Clock::now())) return;
        KillTimer(hwnd_, show_timer);
        toast_.show(L"正在转换公式…", false);
    }
    void math_found(std::uint64_t id) {
        if (quitting_ || !id || id != current_) return;
        feedback_.parsed(id);
        working_ = true;
        set_status(L"正在转换公式…", false);
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(feedback_.deadline() - Clock::now());
        if (left.count() <= 0) show_progress();
        else SetTimer(hwnd_, show_timer, static_cast<UINT>(left.count()), nullptr);
    }
    void arm() {
        const bool was_armed = gate_.armed();
        invalidate();
        if (was_armed) { set_status(L"单次模式已取消"); return; }
        listening_ = AddClipboardFormatListener(hwnd_) != FALSE;
        if (!listening_ || !gate_.arm(GetClipboardSequenceNumber(), Clock::now()) ||
            !SetTimer(hwnd_, arm_timer, 30000, nullptr)) {
            stop_listening();
            set_status(L"无法监听剪贴板 · 请使用手动转换");
            return;
        }
        set_status(L"单次模式就绪 · 请在 30 秒内复制");
    }
    void submit(Mode mode, DWORD seq, std::optional<Clock::time_point> until = {}) {
        if (!automatic_ && listening_) stop_listening();
        dismiss();
        if (automatic_ && mode == Mode::Manual && seq) auto_gate_.start(seq);
        current_ = worker_->submit(mode, seq, until, sources_);
        mode_ = mode;
        if (!current_) { worker_->cancel(); set_status(L"无法确认剪贴板版本 · 已跳过", false); return; }
        if (mode == Mode::Auto) {
            feedback_.begin(current_, Clock::now());
            set_status(L"自动转换已就绪", false);
        } else {
            working_ = true;
            set_status(mode == Mode::Restore ? L"恢复中…" : L"转换中…", false);
        }
    }
    void clipboard_event() {
        if (paused_ || !listening_ || quitting_) return;
        const auto owner = GetClipboardOwner();
        const DWORD seq = GetClipboardSequenceNumber();
        const bool own = owner && worker_->window() == owner && GetClipboardOwner() == owner;
        if (automatic_) {
            if (!seq) {
                current_ = 0;
                worker_->cancel();
                dismiss();
                set_status(L"无法确认剪贴板版本 · 已跳过", false);
            } else if (auto_gate_.take(seq, own)) submit(Mode::Auto, seq);
            return;
        }
        const auto deadline = gate_.deadline();
        switch (gate_.observe(seq, own, Clock::now())) {
        case OnceGate::Decision::Ignore: return;
        case OnceGate::Decision::Take: submit(Mode::Once, seq, deadline); return;
        case OnceGate::Decision::Expired: stop_listening(); set_status(L"单次模式已超时"); return;
        case OnceGate::Decision::Unavailable:
            stop_listening(); set_status(L"无法确认剪贴板版本 · 已跳过"); return;
        }
    }
    void menu(POINT at) {
        if (quitting_ || !worker_ || settings_open_) return;
        if (at.x == -1 && at.y == -1) GetCursorPos(&at);
        wil::unique_hmenu popup(CreatePopupMenu());
        if (!popup) return;
        const auto m = popup.get();
        AppendMenuW(m, MF_GRAYED, 0, status_.c_str());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        const UINT flag = paused_ ? MF_GRAYED : MF_STRING;
        AppendMenuW(m, flag | (automatic_ ? MF_CHECKED : 0), Toggle, L"自动转换(&T)");
        AppendMenuW(m, flag, Convert, L"转换当前剪贴板(&C)");
        AppendMenuW(m, flag | (automatic_ ? MF_GRAYED : 0) | (gate_.armed() ? MF_CHECKED : 0), Arm,
                    gate_.armed() ? L"取消下一次转换(&N)" : L"转换下一次复制(&N)");
        AppendMenuW(m, can_restore() ? MF_STRING : MF_GRAYED, Restore, L"恢复原始剪贴板(&R)");
        AppendMenuW(m, MF_STRING, Pause, paused_ ? L"恢复转换(&P)" : L"暂停转换(&P)");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, config_.empty() ? MF_GRAYED : MF_STRING, Settings, L"设置…(&S)");
        AppendMenuW(m, MF_STRING, About, L"关于与第三方许可(&A)");
        AppendMenuW(m, MF_STRING, Exit, L"退出(&X)");
        SetMenuDefaultItem(m, Convert, FALSE);
        SetForegroundWindow(hwnd_);
        const int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                          at.x, at.y, hwnd_, nullptr);
        PostMessageW(hwnd_, WM_NULL, 0, 0);
        if (quitting_) return;
        command(cmd);
    }
    void command(int cmd) {
        switch (cmd) {
        case Settings: settings(); break;
        case Convert: if (!paused_) submit(Mode::Manual, GetClipboardSequenceNumber()); break;
        case Arm: if (!paused_ && !automatic_) arm(); break;
        case Toggle: if (!paused_) toggle(); break;
        case Restore: restore(); break;
        case Pause: pause(); break;
        case About:
            DialogBoxW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_ABOUT), hwnd_, about_proc);
            break;
        case Exit: quit(); break;
        }
    }
    void results() {
        std::deque<Report> pending;
        { std::scoped_lock lock(mutex_); pending.swap(inbox_); }
        for (const auto& report : pending) {
            if (report.worker_stopped) {
                if (report.worker_failed) {
                    failed_ = true;
                    MessageBoxW(hwnd_, L"无法初始化或继续运行剪贴板线程。", title, MB_ICONERROR);
                }
                stop_listening();
                hotkeys_.reset();
                auto icon = data();
                Shell_NotifyIconW(NIM_DELETE, &icon);
                DestroyWindow(hwnd_);
                return;
            }
            const bool warning = report.commit.state == CommitState::TextOnly ||
                                 report.commit.state == CommitState::Unconfirmed;
            if (!quitting_ && current_ == report.commit.job_id) {
                const bool slow = feedback_.slow(current_, Clock::now());
                const bool automatic = mode_ == Mode::Auto;
                const bool success = report.commit.state == CommitState::Published;
                current_ = 0;
                dismiss();
                if (automatic && !warning && !success && ((report.conversion_error &&
                    (report.conversion_error->code == ConvertCode::NoMath ||
                     report.conversion_error->code == ConvertCode::AlreadyStructured)) ||
                    report.commit.error == ClipboardError::NoMath ||
                    report.commit.error == ClipboardError::Unsupported ||
                    report.commit.error == ClipboardError::SourceDenied ||
                    report.commit.error == ClipboardError::Protected)) {
                    set_status(L"自动转换已就绪", false);
                } else {
                    const bool formula_error = automatic && report.conversion_error.has_value() &&
                        report.conversion_error->code != ConvertCode::Cancelled;
                    set_status(describe(report), !automatic || warning, warning || formula_error);
                }
                const bool reflow = report.conversion.path == InputPath::Reflow;
                const bool partial = report.conversion.literal != 0;
                if (automatic && report.conversion_error &&
                    report.conversion_error->code == ConvertCode::ParseFailed) {
                    toast_.show(L"未转换 · 剪贴板未修改", false);
                    if (!SetTimer(hwnd_, hide_timer, 2600, nullptr)) toast_.hide();
                }
                if (automatic && (slow || partial || reflow) && success &&
                    report.commit.written_seq == GetClipboardSequenceNumber()) {
                    auto prompt = report.formulas ? L"已转换 " + std::to_wstring(report.formulas) + L" 式" :
                        L"已保留 " + std::to_wstring(report.conversion.preserved) + L" 式";
                    if (partial) prompt += L" · " + std::to_wstring(report.conversion.literal) + L" 式保留源码";
                    if (reflow) prompt += L" · 排版已简化";
                    toast_.show(std::move(prompt), true);
                    if (!SetTimer(hwnd_, hide_timer, (partial || reflow) ? 2600 : 1400, nullptr)) toast_.hide();
                }
            } else if (warning) {
                MessageBoxW(hwnd_, describe(report).c_str(), title, MB_ICONWARNING);
            }
        }
    }
    void quit() noexcept {
        if (quitting_) return;
        quitting_ = true;
        hotkeys_.reset();
        invalidate();
        KillTimer(hwnd_, shell_timer);
        if (worker_) worker_->shutdown();
        else DestroyWindow(hwnd_);
    }
    LRESULT message(UINT msg, WPARAM w, LPARAM l) {
        if (msg == taskbar_created_ && msg != 0 && !quitting_) { add_icon(); return 0; }
        switch (msg) {
        case tray_message:
            if (LOWORD(l) == WM_CONTEXTMENU || LOWORD(l) == NIN_SELECT || LOWORD(l) == NIN_KEYSELECT) {
                menu(POINT{GET_X_LPARAM(w), GET_Y_LPARAM(w)});
            }
            return 0;
        case WM_HOTKEY:
            if (!quitting_ && !settings_open_ && hotkeys_) {
                constexpr int commands[]{Convert, Restore, Pause, Toggle};
                const auto action = hotkeys_->action(static_cast<int>(w), l);
                if (action >= 0) command(commands[action]);
            }
            return 0;
        case parsed_message: math_found(w); return 0;
        case WM_CLIPBOARDUPDATE: clipboard_event(); return 0;
        case WM_TIMER:
            if (w == show_timer) show_progress();
            else if (w == hide_timer) { KillTimer(hwnd_, hide_timer); toast_.hide(); }
            else if (w == arm_timer && gate_.armed() && Clock::now() >= gate_.deadline()) {
                stop_listening(); set_status(L"单次模式已超时");
            } else if (w == shell_timer && !quitting_) add_icon();
            return 0;
        case results_message: results(); return 0;
        case WM_CLOSE: quit(); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default: return DefWindowProcW(hwnd_, msg, w, l);
        }
    }

    HWND hwnd_{};
    UINT taskbar_created_{};
    std::uint64_t current_{};
    OnceGate gate_;
    AutoGate auto_gate_;
    Feedback feedback_;
    Toast toast_;
    Mode mode_{Mode::Manual};
    std::shared_ptr<const SourcePolicy> sources_{std::make_shared<SourcePolicy>()};
    bool automatic_{}, working_{}, error_{}, config_invalid_{}, settings_open_{};
    Preferences prefs_;
    std::filesystem::path config_;
    std::unique_ptr<Hotkeys> hotkeys_;
    bool paused_{}, listening_{}, has_icon_{}, quitting_{}, failed_{};
    std::wstring status_;
    std::mutex mutex_;
    std::deque<Report> inbox_;
    std::unique_ptr<Worker> worker_;
};
} // namespace
} // namespace texhop

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int) try {
    const std::wstring_view options = args ? args : L"";
    const bool idle_test = options == L"--idle-test";
    const bool quiet = idle_test || options == L"--quiet";
    wil::unique_handle single(CreateMutexW(nullptr, FALSE, L"Local\\TeXHop.Tray.v1"));
    if (!single) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (quiet) return 0;
        MessageBoxW(nullptr, L"随式贴已在运行，请点击任务栏通知区域的 π 图标。",
                    L"TeXHop", MB_OK | MB_ICONINFORMATION);
        return 0;
    }
    return texhop::Tray{}.run(instance, quiet, idle_test);
} catch (...) {
    MessageBoxW(nullptr, L"随式贴启动失败。", L"TeXHop", MB_OK | MB_ICONERROR);
    return 1;
}
