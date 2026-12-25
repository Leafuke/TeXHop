#pragma once

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <array>
#include <algorithm>
#include "ids.h"

namespace texhop::ui {
enum class TrayAction { Ignore, Activate, Menu };
inline TrayAction tray_action(UINT msg,bool modern,bool has_window) noexcept {
    if (msg==WM_CONTEXTMENU || (!modern && msg==WM_RBUTTONUP)) return TrayAction::Menu;
    if (msg==NIN_SELECT || msg==NIN_KEYSELECT || (!modern && msg==WM_LBUTTONUP))
        return has_window ? TrayAction::Activate : TrayAction::Menu;
    return TrayAction::Ignore;
}

// One instance per tool. Track activation rather than creation order, including
// a disabled owner with a modal file picker above it.
class WindowManager {
    struct Entry { int id{}; HWND window{}; };
    std::array<Entry,6> order_{};
    using Presenter=void(*)(HWND);
    Presenter present_{};

    static void show(HWND hwnd) noexcept {
        ShowWindow(hwnd,IsIconic(hwnd)?SW_RESTORE:SW_SHOW);
        if (!SetForegroundWindow(hwnd)) FlashWindow(hwnd,TRUE);
    }

    static LRESULT CALLBACK watch(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto& list=reinterpret_cast<WindowManager*>(data)->order_;
        const auto it=std::ranges::find(list,hwnd,&Entry::window);
        if (it!=list.end()) {
            if (msg==WM_ACTIVATE && LOWORD(w)!=WA_INACTIVE)
                std::rotate(list.begin(),it,it+1);
            if (msg==WM_NCDESTROY) {
                *it={};
                RemoveWindowSubclass(hwnd,watch,id);
            }
        }
        return DefSubclassProc(hwnd,msg,w,l);
    }
public:
    explicit WindowManager(Presenter present=show) : present_(present) {}
    HWND find(int id) const noexcept {
        for (auto e:order_) if (e.id==id) return e.window;
        return nullptr;
    }
    static HWND popup(HWND owner) noexcept {
        while (owner && !IsWindowEnabled(owner)) {
            const auto child=GetWindow(owner,GW_ENABLEDPOPUP);
            if (!child || child==owner) break;
            owner=child;
        }
        return owner;
    }
    HWND front() const noexcept {
        auto active=GetActiveWindow();
        if (active && IsWindowVisible(active) && IsWindowEnabled(active)) return active;
        for (auto e:order_) if (e.window && !IsWindowEnabled(e.window)) return popup(e.window);
        for (auto e:order_) if (e.window) return e.window;
        return nullptr;
    }
    bool modal() const noexcept {
        for (auto e:order_) if (e.window && !IsWindowEnabled(e.window)) return true;
        return false;
    }
    bool activate(HWND hwnd) const noexcept {
        if (!hwnd) return false;
        present_(popup(hwnd));
        return true;
    }
    bool open(HWND owner,int id,DLGPROC proc,void* data=nullptr) {
        if (activate(find(id))) return true;
        auto it=std::ranges::find(order_,HWND{},&Entry::window);
        if (it==order_.end()) return false;
        auto hwnd=CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(id),owner,proc,
                                     reinterpret_cast<LPARAM>(data));
        if (!hwnd || !IsWindow(hwnd)) return false;
        if (!SetWindowSubclass(hwnd,watch,1,reinterpret_cast<DWORD_PTR>(this))) {
            DestroyWindow(hwnd);
            return false;
        }
        *it={id,hwnd};
        return activate(hwnd);
    }
    bool translate(MSG& msg) const {
        if (!msg.hwnd || msg.message<WM_KEYFIRST || msg.message>WM_KEYLAST) return false;
        const auto root=GetAncestor(msg.hwnd,GA_ROOT);
        for (auto e:order_) if (e.window && e.window==root) return IsDialogMessageW(root,&msg)!=FALSE;
        return false;
    }
    template<class Fn> void visit(Fn fn) const {
        const auto current=order_;
        for (auto e:current) if (e.window && find(e.id)==e.window) fn(e.id,e.window);
    }
    void close_all() noexcept {
        for (auto e:order_) if (e.window) DestroyWindow(e.window);
    }
};
} // namespace texhop::ui
