#include "app/theme.hpp"
#include "ids.h"
#include <dwmapi.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <wil/resource.h>
#include <memory>

namespace texhop::ui {
Colors palette(Theme theme) noexcept {
    HIGHCONTRASTW hc{sizeof(hc)};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0) && (hc.dwFlags&HCF_HIGHCONTRASTON)) {
        return {GetSysColor(COLOR_BTNFACE),GetSysColor(COLOR_WINDOW),GetSysColor(COLOR_WINDOWTEXT),
            GetSysColor(COLOR_BTNTEXT),GetSysColor(COLOR_WINDOWFRAME),GetSysColor(COLOR_HIGHLIGHT),
            GetSysColor(COLOR_HIGHLIGHT),GetSysColor(COLOR_HIGHLIGHTTEXT),GetSysColor(COLOR_WINDOWTEXT),
            GetSysColor(COLOR_WINDOWTEXT),false,true};
    }
    DWORD light=1, size=sizeof(light);
    if (theme==Theme::System && RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",L"AppsUseLightTheme",
        RRF_RT_REG_DWORD,nullptr,&light,&size)!=ERROR_SUCCESS) light=1;
    if (use_dark(theme,light==0,false))
        return {RGB(36,36,36),RGB(29,29,29),RGB(245,245,245),RGB(199,199,199),RGB(90,90,90),
            RGB(118,185,237),RGB(52,63,77),RGB(0,0,0),RGB(102,224,187),RGB(255,193,118),true,false};
    return {GetSysColor(COLOR_BTNFACE),GetSysColor(COLOR_WINDOW),GetSysColor(COLOR_WINDOWTEXT),
        RGB(83,83,83),GetSysColor(COLOR_3DSHADOW),RGB(0,92,173),GetSysColor(COLOR_HIGHLIGHT),
        GetSysColor(COLOR_HIGHLIGHTTEXT),RGB(13,114,89),RGB(156,75,8),false,false};
}

namespace {
struct Style {
    int resource{};
    Colors colors{};
    wil::unique_hbrush base,paper;
    wil::unique_hfont title;
};

bool sheet(int id) noexcept { return id>=IDD_GENERAL && id<=IDD_HOTKEYS; }
bool on_paper(int resource,int id) noexcept {
    if (resource==IDD_CONFIRM_TEXT) return id!=IDOK && id!=IDCANCEL;
    if (resource==IDD_CENTER) return id==IDC_RECORD_TECH_TEXT;
    return sheet(resource) || id==IDC_NOTICES || id==IDC_DETAIL_TECH_TEXT ||
        id==IDC_EXPORT_PREVIEW || id==IDC_EXPORT_SUMMARY || id==IDC_RAW_FILE;
}

// The system can paint a dark check/radio glyph but leave its caption black.
// Use the themed glyph and the dialog palette for these labels only.
LRESULT CALLBACK label_proc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) noexcept {
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(h,label_proc,id);
    if (msg!=WM_PAINT && msg!=WM_PRINTCLIENT) return DefSubclassProc(h,msg,w,l);
    const auto& style=*reinterpret_cast<Style*>(data);
    const auto theme=GetWindowTheme(h);
    if (!theme || !style.colors.dark) return DefSubclassProc(h,msg,w,l);
    PAINTSTRUCT ps{};
    const auto dc=msg==WM_PAINT?BeginPaint(h,&ps):reinterpret_cast<HDC>(w);
    if (dc) {
        const auto old=SaveDC(dc);
        const bool paper=sheet(style.resource);
        const auto& c=style.colors;
        const auto type=GetWindowLongPtrW(h,GWL_STYLE)&BS_TYPEMASK;
        const auto flags=SendMessageW(h,WM_QUERYUISTATE,0,0);
        const auto enabled=IsWindowEnabled(h);
        const int gap=MulDiv(4,GetDpiForWindow(h),96);
        RECT r{};
        GetClientRect(h,&r);
        wchar_t label[256]{};
        GetWindowTextW(h,label,static_cast<int>(std::size(label)));
        SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(h,WM_GETFONT,0,0)));
        SetTextColor(dc,enabled?c.ink:c.secondary);
        SetBkColor(dc,paper?c.surface:c.background);
        const UINT align=DT_SINGLELINE|((flags&UISF_HIDEACCEL)?DT_HIDEPREFIX:0);
        if (type==BS_GROUPBOX) {
            RECT caption=r;
            caption.left=gap*2;
            DrawTextW(dc,label,-1,&caption,align|DT_CALCRECT);
            r.top=caption.bottom/2;
            SetDCBrushColor(dc,c.border);
            FrameRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            RECT mask=caption;
            InflateRect(&mask,gap,0);
            FillRect(dc,&mask,style.paper.get());
            DrawTextW(dc,label,-1,&caption,align);
        } else {
            FillRect(dc,&r,paper?style.paper.get():style.base.get());
            const auto state=SendMessageW(h,BM_GETSTATE,0,0);
            const auto part=type==BS_AUTORADIOBUTTON?BP_RADIOBUTTON:BP_CHECKBOX;
            // Both parts use the same unchecked and checked state indices.
            const int glyph=(!enabled?CBS_UNCHECKEDDISABLED:state&BST_PUSHED?CBS_UNCHECKEDPRESSED:
                state&BST_HOT?CBS_UNCHECKEDHOT:CBS_UNCHECKEDNORMAL)+(state&BST_CHECKED?4:0);
            SIZE size{gap*3,gap*3};
            GetThemePartSize(theme,dc,part,glyph,nullptr,TS_TRUE,&size);
            const auto top=(r.bottom-size.cy)/2;
            RECT box{0,top,size.cx,top+size.cy};
            DrawThemeBackground(theme,dc,part,glyph,&box,nullptr);
            r.left=size.cx+gap;
            DrawTextW(dc,label,-1,&r,align|DT_VCENTER);
            if (GetFocus()==h && !(flags&UISF_HIDEFOCUS)) DrawFocusRect(dc,&r);
        }
        RestoreDC(dc,old);
    }
    if (msg==WM_PAINT) EndPaint(h,&ps);
    return 0;
}

// The tab header has no color API. Hit testing, focus and keys remain native.
LRESULT CALLBACK tab_proc(HWND tabs,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) noexcept {
    const auto& style=*reinterpret_cast<Style*>(data);
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(tabs,tab_proc,id);
    if (style.colors.dark && (msg==WM_PAINT || msg==WM_PRINTCLIENT)) {
        PAINTSTRUCT ps{};
        auto dc=msg==WM_PAINT?BeginPaint(tabs,&ps):reinterpret_cast<HDC>(w);
        if (dc) {
            const auto saved=SaveDC(dc);
            RECT area{};
            GetClientRect(tabs,&area);
            FillRect(dc,&area,style.base.get());
            TabCtrl_AdjustRect(tabs,FALSE,&area);
            InflateRect(&area,1,1);
            FillRect(dc,&area,style.paper.get());
            SetDCBrushColor(dc,style.colors.border);
            FrameRect(dc,&area,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(tabs,WM_GETFONT,0,0)));
            SetBkMode(dc,TRANSPARENT);
            const auto selected=TabCtrl_GetCurSel(tabs);
            const auto count=TabCtrl_GetItemCount(tabs);
            for (int i=0;i<count;++i) {
                RECT r{};
                wchar_t text[64]{};
                TCITEMW item{};
                item.mask=TCIF_TEXT;
                item.pszText=text;
                item.cchTextMax=static_cast<int>(std::size(text));
                if (!TabCtrl_GetItemRect(tabs,i,&r) || !TabCtrl_GetItem(tabs,i,&item)) continue;
                if (i==selected) {
                    r.bottom=area.top+1;
                    FillRect(dc,&r,style.paper.get());
                    FrameRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
                }
                SetTextColor(dc,i==selected?style.colors.ink:style.colors.secondary);
                DrawTextW(dc,text,-1,&r,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
                if (i==selected && GetFocus()==tabs && !(SendMessageW(tabs,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)) {
                    InflateRect(&r,-3,-3);
                    DrawFocusRect(dc,&r);
                }
            }
            RestoreDC(dc,saved);
        }
        if (msg==WM_PAINT) EndPaint(tabs,&ps);
        return 0;
    }
    return DefSubclassProc(tabs,msg,w,l);
}

// Header notifications go to the list, not to the containing dialog.
LRESULT CALLBACK list_proc(HWND list,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) noexcept {
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(list,list_proc,id);
    if (msg==WM_NOTIFY && reinterpret_cast<NMHDR*>(l)->code==NM_CUSTOMDRAW) {
        const auto& draw=*reinterpret_cast<NMCUSTOMDRAW*>(l);
        if (draw.hdr.hwndFrom==ListView_GetHeader(list)) {
            if (draw.dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (draw.dwDrawStage==CDDS_ITEMPREPAINT) {
                const auto& style=*reinterpret_cast<Style*>(data);
                wchar_t text[64]{};
                HDITEMW item{};
                item.mask=HDI_TEXT|HDI_FORMAT;
                item.pszText=text;
                item.cchTextMax=static_cast<int>(std::size(text));
                Header_GetItem(draw.hdr.hwndFrom,static_cast<int>(draw.dwItemSpec),&item);
                const auto dc=draw.hdc;
                const auto saved=SaveDC(dc);
                auto r=draw.rc;
                FillRect(dc,&r,style.base.get());
                RECT line{r.right-1,r.top,r.right,r.bottom};
                SetDCBrushColor(dc,style.colors.border);
                FillRect(dc,&line,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
                InflateRect(&r,-MulDiv(5,GetDpiForWindow(list),96),0);
                SetTextColor(dc,style.colors.ink);
                SetBkMode(dc,TRANSPARENT);
                DrawTextW(dc,text,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|((item.fmt&HDF_RIGHT)?DT_RIGHT:DT_LEFT));
                RestoreDC(dc,saved);
                return CDRF_SKIPDEFAULT;
            }
        }
    }
    return DefSubclassProc(list,msg,w,l);
}

void update(HWND h,Style& style,bool font_changed=false) noexcept {
    const auto before=style.colors;
    const auto& c=style.colors=palette(appearance.theme);
    const bool initial=!style.base;
    if (initial || before.background!=c.background) style.base.reset(CreateSolidBrush(c.background));
    if (initial || before.surface!=c.surface) style.paper.reset(CreateSolidBrush(c.surface));
    if (!sheet(style.resource) && (initial || before.dark!=c.dark)) {
        const BOOL dark=c.dark;
        DwmSetWindowAttribute(h,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    }
    if (const auto list=GetDlgItem(h,IDC_RECORD_LIST)) {
        ListView_SetBkColor(list,c.surface);
        ListView_SetTextBkColor(list,c.surface);
        ListView_SetTextColor(list,c.ink);
    }
    if (before.dark!=c.dark) {
        for (auto child=GetWindow(h,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)) {
            wchar_t name[32]{};
            GetClassNameW(child,name,32);
            const auto cls=std::wstring_view(name);
            if (cls==L"Static" || cls==WC_TABCONTROLW || cls==L"#32770") continue;
            const auto type=GetWindowLongPtrW(child,GWL_STYLE)&BS_TYPEMASK;
            const bool labelled=cls==L"Button" &&
                (type==BS_GROUPBOX || type==BS_AUTOCHECKBOX || type==BS_AUTORADIOBUTTON);
            const auto mode=!c.dark?nullptr:cls==L"ComboBox"?L"DarkMode_CFD":L"DarkMode_Explorer";
            SetWindowTheme(child,mode,nullptr);
            if (labelled) {
                if (c.dark) SetWindowSubclass(child,label_proc,1,reinterpret_cast<DWORD_PTR>(&style));
                else RemoveWindowSubclass(child,label_proc,1);
            }
            if (cls==WC_LISTVIEWW) {
                if (c.dark) SetWindowSubclass(child,list_proc,1,reinterpret_cast<DWORD_PTR>(&style));
                else RemoveWindowSubclass(child,list_proc,1);
            }
            if (cls==L"ComboBox") {
                COMBOBOXINFO info{sizeof(info)};
                if (GetComboBoxInfo(child,&info) && info.hwndList) SetWindowTheme(info.hwndList,mode,nullptr);
            }
        }
    }
    if (initial || font_changed) {
        const auto title=GetDlgItem(h,style.resource==IDD_CENTER?IDC_RECORD_STATUS:
            style.resource==IDD_DETAILS?IDC_DETAIL_TITLE:style.resource==IDD_GUIDE?IDC_GUIDE_TITLE:IDC_CONFIRM_TITLE);
        LOGFONTW lf{};
        const auto font=reinterpret_cast<HFONT>(SendMessageW(h,WM_GETFONT,0,0));
        if (title && font && GetObjectW(font,sizeof(lf),&lf)) {
            if (style.resource==IDD_CONFIRM_TEXT || style.resource==IDD_GUIDE)
                lf.lfHeight=-MulDiv(16,GetDpiForWindow(h),96);
            else lf.lfWeight=FW_SEMIBOLD;
            wil::unique_hfont replacement(CreateFontIndirectW(&lf));
            if (replacement) {
                SendMessageW(title,WM_SETFONT,reinterpret_cast<WPARAM>(replacement.get()),FALSE);
                style.title=std::move(replacement);
            }
        }
    }
    if (!initial) RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
}

LRESULT CALLBACK dialog_proc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) noexcept {
    auto& style=*reinterpret_cast<Style*>(data);
    const auto& c=style.colors;
    switch (msg) {
    case WM_NCDESTROY: {
        RemoveWindowSubclass(h,dialog_proc,id);
        const auto result=DefSubclassProc(h,msg,w,l);
        delete &style;
        return result;
    }
    case WM_THEMECHANGED: case WM_SYSCOLORCHANGE: case WM_SETTINGCHANGE: case WM_DPICHANGED: {
        const auto result=DefSubclassProc(h,msg,w,l);
        if (IsWindow(h)) update(h,style,msg==WM_DPICHANGED);
        return result;
    }
    case WM_ERASEBKGND:
        if (!c.contrast) {
            RECT r{};
            GetClientRect(h,&r);
            const auto dc=reinterpret_cast<HDC>(w);
            FillRect(dc,&r,sheet(style.resource)?style.paper.get():style.base.get());
            if (style.resource==IDD_CONFIRM_TEXT) {
                RECT body{0,0,307,70};
                MapDialogRect(h,&body);
                FillRect(dc,&body,style.paper.get());
            }
            return TRUE;
        }
        break;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORBTN:
        if (!c.contrast) {
            const auto item=reinterpret_cast<HWND>(l);
            const int key=GetDlgCtrlID(item);
            const bool muted=(key>=330 && key<=334) || key==IDC_LOGIN_INFO || key==IDC_WPS_HINT ||
                key==412 || key==IDC_SCOPE_HINT || key==434 || key==IDC_NOTICE_HINT || key==IDC_TRACE_STATUS ||
                key==IDC_RECORD_HELP || key==IDC_GUIDE_PRIVACY || key==IDC_CONFIRM_LIMIT || !IsWindowEnabled(item);
            const bool paper=on_paper(style.resource,key);
            const auto dc=reinterpret_cast<HDC>(w);
            SetBkColor(dc,paper?c.surface:c.background);
            SetTextColor(dc,muted?c.secondary:key==IDC_CONFIRM_TITLE?c.accent:c.ink);
            return reinterpret_cast<LRESULT>(paper?style.paper.get():style.base.get());
        }
        break;
    }
    return DefSubclassProc(h,msg,w,l);
}
}
Colors colors(HWND dialog) noexcept {
    DWORD_PTR data{};
    if (GetWindowSubclass(dialog,dialog_proc,1,&data)) return reinterpret_cast<Style*>(data)->colors;
    return palette(appearance.theme);
}
void refresh(HWND dialog) noexcept {
    DWORD_PTR data{};
    if (GetWindowSubclass(dialog,dialog_proc,1,&data)) update(dialog,*reinterpret_cast<Style*>(data));
}
void attach(HWND h,int resource) {
    auto style=std::make_unique<Style>();
    style->resource=resource;
    auto data=reinterpret_cast<DWORD_PTR>(style.get());
    if (!SetWindowSubclass(h,dialog_proc,1,data)) return;
    auto* attached=style.release();
    if (resource==IDD_SETTINGS) SetWindowSubclass(GetDlgItem(h,IDC_SETTINGS_TABS),tab_proc,1,data);
    if (!sheet(resource))
        SendMessageW(h,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDI_HOP))));
    update(h,*attached);
}
}
