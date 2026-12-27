#include "app/theme.hpp"
#include "ids.h"
#include <dwmapi.h>
#include <uxtheme.h>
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
        return {RGB(28,29,35),RGB(40,42,50),RGB(242,242,249),RGB(189,191,207),RGB(69,72,85),
            RGB(191,174,255),RGB(63,54,92),RGB(33,25,60),RGB(102,224,187),RGB(255,193,118),true,false};
    return {RGB(245,246,250),RGB(255,255,255),RGB(33,34,43),RGB(87,93,112),RGB(218,222,233),
        RGB(93,62,171),RGB(237,231,255),RGB(255,255,255),RGB(13,114,89),RGB(156,75,8),false,false};
}

namespace {
struct Style {
    int resource{};
    Colors colors{};
    wil::unique_hbrush base, paper, sample;
    Colors preview{};
    wil::unique_hfont title, bold;
};
int px(HWND h,int n) noexcept { return MulDiv(n,GetDpiForWindow(h),96); }
void box(HDC dc,RECT r,COLORREF fill,COLORREF border,int radius) noexcept {
    SetDCPenColor(dc,border);
    SetDCBrushColor(dc,fill);
    SelectObject(dc,GetStockObject(DC_PEN));
    SelectObject(dc,GetStockObject(DC_BRUSH));
    RoundRect(dc,r.left,r.top,r.right,r.bottom,radius,radius);
}
bool navigation(int id) { return id>=IDC_GENERAL && id<=IDC_STYLE; }
bool option(int id) { return id>=IDC_THEME_SYSTEM && id<=IDC_THEME_DARK; }
bool on_paper(const Style& style,int id) noexcept {
    if (style.resource==IDD_GUIDE) return id>=IDC_GUIDE_COPY && id<=IDC_GUIDE_RESTORE;
    if (style.resource!=IDD_SETTINGS) return true;
    return id>=IDC_WPP && id!=406 && id!=IDC_PREVIEW_TITLE && id!=IDC_THEME_TITLE;
}

void miniature(HDC dc,RECT r,int id) noexcept {
    const auto scaled=[&](int n){return MulDiv(n,r.bottom-r.top,28);};
    // Three native radio buttons show a small light, split or dark window.
    const int mid=(r.right+r.left)/2;
    for (int half=0;half<2;++half) {
        const int saved=SaveDC(dc);
        IntersectClipRect(dc,half?mid:r.left,r.top,half?r.right:mid,r.bottom);
        const bool night=id==IDC_THEME_DARK || (id==IDC_THEME_SYSTEM && half);
        const auto surface=night?RGB(43,44,56):RGB(250,250,254);
        const auto line=night?RGB(94,93,115):RGB(212,209,226);
        const auto accent=night?RGB(194,179,255):RGB(108,78,185);
        box(dc,r,surface,RGB(147,145,161),scaled(5));
        for (int i=0;i<3;++i) {
            const auto color=i ? line : accent;
            const int y=r.top+scaled(6+i*7);
            box(dc,{r.left+scaled(6),y,i?r.right-scaled(6):mid,y+scaled(3)},color,color,scaled(1));
        }
        RestoreDC(dc,saved);
    }
}
void draw_control(HWND h,HDC dc,const Style& style,bool combo) noexcept {
    const auto& c=style.colors;
    const int id=GetDlgCtrlID(h);
    const bool enabled=IsWindowEnabled(h)!=FALSE;
    const auto flags=GetWindowLongPtrW(h,GWL_STYLE);
    const bool editable=combo && (flags&3)==CBS_DROPDOWN;
    const bool check=!combo && (flags&BS_TYPEMASK)==BS_AUTOCHECKBOX;
    const bool nav=navigation(id), tile=option(id);
    const bool selected=!combo && SendMessageW(h,BM_GETCHECK,0,0)==BST_CHECKED;
    const bool strong=enabled && (style.resource==IDD_CONFIRM_TEXT ? id==IDCANCEL :
                                  id==IDOK || id==IDC_GUIDE_ONCE);
    const bool down=!combo && (SendMessageW(h,BM_GETSTATE,0,0)&BST_PUSHED);
    const bool focus=GetFocus()==h;
    RECT r{};
    GetClientRect(h,&r);
    POINT point{};
    GetCursorPos(&point);
    ScreenToClient(h,&point);
    const bool hover=enabled && PtInRect(&r,point);
    const auto outer=on_paper(style,id)?c.surface:c.background;
    const int gap=px(h,8);
    const auto saved=SaveDC(dc);
    if (editable) {
        COMBOBOXINFO info{sizeof(info)};
        if (GetComboBoxInfo(h,&info))
            ExcludeClipRect(dc,info.rcItem.left,info.rcItem.top,info.rcItem.right,info.rcItem.bottom);
    }
    SetBkMode(dc,TRANSPARENT);
    SetDCBrushColor(dc,outer);
    FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    const auto fill=strong?c.accent:(selected || down || hover)?c.selected:nav?outer:c.surface;
    if (!check) {
        const auto edge=focus || (tile && selected) || strong?c.accent:nav?fill:c.border;
        box(dc,r,fill,edge,px(h,10));
    }
    wchar_t text[512]{};
    GetWindowTextW(h,text,static_cast<int>(std::size(text)));
    auto font=reinterpret_cast<HFONT>(SendMessageW(h,WM_GETFONT,0,0));
    if ((nav && selected) || strong) font=style.bold.get();
    SelectObject(dc,font);
    SetTextColor(dc,!enabled?c.secondary:strong?c.on_accent:selected && !check?c.accent:c.ink);
    RECT label=r;
    UINT align=DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS;
    if (SendMessageW(h,WM_QUERYUISTATE,0,0)&UISF_HIDEACCEL) align|=DT_HIDEPREFIX;
    const int mid=r.bottom/2;
    if (nav) {
        if (selected) box(dc,{1,mid-gap,px(h,4),mid+gap},c.accent,c.accent,px(h,3));
        label.left+=gap+gap/2;
        align&=~DT_CENTER;
    } else if (tile) {
        const int center=r.right/2;
        const int top=px(h,12);
        miniature(dc,{center-px(h,26),top,center+px(h,26),top+px(h,28)},id);
        label.top=px(h,42);
        if (selected) {
            RECT mark{gap/2,gap/2,gap*3,gap*3};
            DrawTextW(dc,L"✓",1,&mark,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        }
    } else if (check) {
        const int a=px(h,8);
        RECT tick{1,mid-a,1+2*a,mid+a};
        box(dc,tick,selected?c.accent:outer,selected || hover?c.accent:c.secondary,px(h,5));
        if (selected) {
            SetTextColor(dc,c.on_accent);
            DrawTextW(dc,L"✓",1,&tick,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            SetTextColor(dc,enabled?c.ink:c.secondary);
        }
        label.left+=3*a;
        align&=~DT_CENTER;
    } else if (combo) {
        label.left+=gap;
        label.right-=gap*3;
        align=(align&~DT_CENTER)|DT_NOPREFIX;
        const int x=r.right-gap*2;
        SetDCPenColor(dc,c.secondary);
        MoveToEx(dc,x-gap/2,mid-gap/4,nullptr);
        LineTo(dc,x,mid+gap/4);
        LineTo(dc,x+gap/2+1,mid-gap/4-1);
    }
    if (!editable) DrawTextW(dc,text,-1,&label,align);
    if (focus && !(SendMessageW(h,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)) {
        InflateRect(&r,-3,-3);
        DrawFocusRect(dc,&r);
    }
    RestoreDC(dc,saved);
}

LRESULT CALLBACK control_proc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) noexcept {
    auto& style=*reinterpret_cast<Style*>(data);
    const bool combo=id==2;
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(h,control_proc,id);
    if (!style.colors.contrast) {
        if (msg==WM_PAINT || msg==WM_PRINTCLIENT) {
            PAINTSTRUCT ps{};
            auto dc=msg==WM_PAINT?BeginPaint(h,&ps):reinterpret_cast<HDC>(w);
            if (dc) draw_control(h,dc,style,combo);
            if (msg==WM_PAINT) EndPaint(h,&ps);
            return 0;
        }
        if (msg==WM_MOUSEMOVE) {
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,h,0};
            TrackMouseEvent(&track);
        }
        if (msg==WM_CTLCOLOREDIT || msg==WM_CTLCOLORLISTBOX) {
            auto dc=reinterpret_cast<HDC>(w);
            SetTextColor(dc,style.colors.ink);
            SetBkColor(dc,style.colors.surface);
            return reinterpret_cast<LRESULT>(style.paper.get());
        }
    }
    const auto result=DefSubclassProc(h,msg,w,l);
    switch (msg) {
    case WM_MOUSEMOVE: case WM_MOUSELEAVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP:
    case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE: case WM_SETTEXT:
    case BM_SETCHECK: case BM_SETSTATE: case CB_SETCURSEL: case WM_UPDATEUISTATE:
        InvalidateRect(h,nullptr,FALSE);
    }
    return result;
}

void update_sample(HWND h,Style& style) noexcept {
    const auto choice=IsDlgButtonChecked(h,IDC_THEME_DARK)==BST_CHECKED ? Theme::Dark :
        IsDlgButtonChecked(h,IDC_THEME_LIGHT)==BST_CHECKED ? Theme::Light : Theme::System;
    style.preview=palette(choice);
    style.sample.reset(CreateSolidBrush(style.preview.surface));
}
void update(HWND h,Style& style) noexcept {
    if (style.resource==IDD_SETTINGS) update_sample(h,style);
    style.colors=palette(appearance.theme);
    const auto& c=style.colors;
    style.base.reset(CreateSolidBrush(c.background));
    style.paper.reset(CreateSolidBrush(c.surface));
    const BOOL dark=c.dark;
    DwmSetWindowAttribute(h,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    // Scrollbars and list popups are native. Keep text/background colors
    // independent of whether the OS can supply a matching scrollbar theme.
    for (int id:{IDC_RECORD_LIST,IDC_RECORD_INFO,IDC_NOTICES,IDC_DETAIL_TECH_TEXT,
                 IDC_EXPORT_PREVIEW,IDC_EXPORT_SUMMARY,IDC_RAW_FILE,IDC_NAMES,IDC_PROCESS,IDC_NOTICE,IDC_LANGUAGE,IDC_SCOPE,
                 IDC_EXPORT_TARGET,IDC_EXPORT_SYMPTOM}) {
        if (const auto item=GetDlgItem(h,id)) {
            const auto name=dark?L"DarkMode_Explorer":nullptr;
            SetWindowTheme(item,name,nullptr);
            COMBOBOXINFO info{sizeof(info)};
            if (GetComboBoxInfo(item,&info) && info.hwndList) SetWindowTheme(info.hwndList,name,nullptr);
        }
    }
    LOGFONTW lf{};
    auto base=reinterpret_cast<HFONT>(SendMessageW(h,WM_GETFONT,0,0));
    if (base && GetObjectW(base,sizeof(lf),&lf)) {
        lf.lfWeight=FW_SEMIBOLD;
        wil::unique_hfont bold(CreateFontIndirectW(&lf));
        lf.lfHeight= -px(h,18);
        wil::unique_hfont title(CreateFontIndirectW(&lf));
        for (int id:{IDC_PAGE_TITLE,IDC_BRAND,IDC_GUIDE_TITLE,IDC_DETAIL_TITLE,IDC_RECORD_STATUS,IDC_THEME_TITLE,IDC_PREVIEW_TITLE})
            if (auto item=GetDlgItem(h,id))
                SendMessageW(item,WM_SETFONT,reinterpret_cast<WPARAM>(
                    id==IDC_PAGE_TITLE || id==IDC_GUIDE_TITLE || id==IDC_BRAND ? title.get():bold.get()),FALSE);
        style.title=std::move(title);
        style.bold=std::move(bold);
    }
    RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
}

void settings_background(HWND h,HDC dc,const Style& style) noexcept {
    const auto& c=style.colors;
    const auto panel=[&](RECT r) {
        MapDialogRect(h,&r);
        box(dc,r,c.surface,c.border,px(h,14));
    };
    if (IsDlgButtonChecked(h,IDC_GENERAL)) {
        panel({112,39,402,183});
        for (int y:{81,123}) {
            RECT divider{123,y,391,y+1};
            MapDialogRect(h,&divider);
            divider.bottom=divider.top+1;
            box(dc,divider,c.border,c.border,0);
        }
        panel({112,189,402,219});
    } else if (IsDlgButtonChecked(h,IDC_STYLE)) {
        panel({112,122,402,171});
        RECT sample{112,197,402,231};
        MapDialogRect(h,&sample);
        box(dc,sample,style.preview.surface,style.preview.border,px(h,14));
    } else panel({112,39,402,230});
    RECT line{0,241,416,242};
    MapDialogRect(h,&line);
    line.bottom=line.top+1;
    box(dc,line,c.border,c.border,0);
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
        if (IsWindow(h)) update(h,style);
        return result;
    }
    case WM_ERASEBKGND:
        if (!c.contrast) {
            const auto dc=reinterpret_cast<HDC>(w);
            const int saved=SaveDC(dc);
            RECT r{};
            GetClientRect(h,&r);
            const bool settings=style.resource==IDD_SETTINGS;
            const bool guide=style.resource==IDD_GUIDE;
            FillRect(dc,&r,settings || guide?style.base.get():style.paper.get());
            if (guide) {
                RECT body{10,41,383,158};
                MapDialogRect(h,&body);
                box(dc,body,c.surface,c.border,px(h,14));
                for (int y:{85,120}) {
                    RECT line{19,y,373,y+1};
                    MapDialogRect(h,&line);
                    line.bottom=line.top+1;
                    box(dc,line,c.border,c.border,0);
                }
            }
            if (settings) settings_background(h,dc,style);
            RestoreDC(dc,saved);
            return TRUE;
        }
        break;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORBTN:
        if (!c.contrast) {
            const auto item=reinterpret_cast<HWND>(l);
            const int key=GetDlgCtrlID(item);
            const bool muted=(key>=330 && key<=334) || (key>=505 && key<=509) || key==401 || key==403 || key==IDC_WPS_HINT || key==406 || key==412 || key==418 ||
                key==420 || key==434 || key==IDC_NOTICE_HINT || key==IDC_VERSION ||
                key==IDC_RECORD_HELP || key==IDC_GUIDE_PRIVACY || !IsWindowEnabled(item);
            const bool surface=on_paper(style,key);
            const auto dc=reinterpret_cast<HDC>(w);
            if (key==IDC_NOTICE_SAMPLE) {
                SetBkColor(dc,style.preview.surface);
                const auto index=SendDlgItemMessageW(h,IDC_NOTICE,CB_GETCURSEL,0,0);
                SetTextColor(dc,index==2?style.preview.caution:style.preview.good);
                return reinterpret_cast<LRESULT>(style.sample.get());
            }
            SetBkColor(dc,surface?c.surface:c.background);
            SetTextColor(dc,muted?c.secondary:key==IDC_DETAIL_HINT?c.accent:c.ink);
            return reinterpret_cast<LRESULT>(surface?style.paper.get():style.base.get());
        }
        break;
    }
    return DefSubclassProc(h,msg,w,l);
}
}
void refresh(HWND dialog) noexcept {
    DWORD_PTR data{};
    if (GetWindowSubclass(dialog,dialog_proc,1,&data))
        update(dialog,*reinterpret_cast<Style*>(data));
}
void preview_theme(HWND dialog) noexcept {
    DWORD_PTR data{};
    if (GetWindowSubclass(dialog,dialog_proc,1,&data)) {
        update_sample(dialog,*reinterpret_cast<Style*>(data));
        RedrawWindow(dialog,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
    }
}
void attach(HWND h,int resource) {
    auto style=std::make_unique<Style>();
    style->resource=resource;
    auto data=reinterpret_cast<DWORD_PTR>(style.get());
    if (!SetWindowSubclass(h,dialog_proc,1,data)) return;
    auto* attached=style.release();
    for (auto child=GetWindow(h,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)) {
        wchar_t name[48]{};
        GetClassNameW(child,name,48);
        if (lstrcmpiW(name,L"Button")==0) SetWindowSubclass(child,control_proc,1,data);
        if (lstrcmpiW(name,L"ComboBox")==0) SetWindowSubclass(child,control_proc,2,data);
    }
    update(h,*attached);
}
}
