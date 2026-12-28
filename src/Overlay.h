#pragma once
#include "Desktop.h"

namespace desktop {
inline LRESULT CALLBACK layerProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    switch(msg) {
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_CLOSE: return 0;
    default:return DefWindowProcW(hwnd,msg,w,l);
    }
}
class Overlay {
    HWND hwnd=nullptr;
    glow::Dib bitmap;
    glow::History history;
    glow::Ribbon ribbon;
    std::vector<glow::Point> path;
    float lifetime=180.f, maxLength=960.f, frameMs=7.f, radius=0;
    HCURSOR arrow=nullptr, link=nullptr, text=nullptr;
    double next=0, period=5, lastTick=0, lastFront=0;
    bool visible=false;
    void hide() {
        if(visible) ShowWindow(hwnd,SW_HIDE);
        visible=false;
    }
public:
    bool create(HINSTANCE instance) {
        WNDCLASSEXW cls{};
        cls.cbSize=sizeof(cls); cls.lpfnWndProc=layerProc;
        cls.hInstance=instance; cls.lpszClassName=layerClass;
        if(!RegisterClassExW(&cls))return false;
        hwnd=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE,
               layerClass,L"LumaTrail ribbon",WS_POPUP,0,0,1,1,nullptr,nullptr,instance,nullptr);
        path.reserve(240);
        return hwnd && bitmap.reserve(256,256);
    }
    ~Overlay() { if(hwnd) DestroyWindow(hwnd); }
    void setup(const Settings& s) {
        reset();
        lifetime=glow::duration[s.length];
        maxLength=std::clamp(float(GetSystemMetrics(SM_CXSCREEN))*(.33f+.16f*s.length),520.f,1800.f);
        radius=s.radius();
        ribbon.prepare(radius,s.color);
        arrow=s.pointer==2?nullptr:LoadCursorW(nullptr,IDC_ARROW);
        link=s.pointer==2?nullptr:LoadCursorW(nullptr,IDC_HAND);
        text=s.pointer==1?LoadCursorW(nullptr,IDC_IBEAM):nullptr;
        DEVMODEW dm{}; dm.dmSize=sizeof(dm);
        double hz=60;
        if(EnumDisplaySettingsW(nullptr,ENUM_CURRENT_SETTINGS,&dm) && dm.dmDisplayFrequency>=30)
            hz=dm.dmDisplayFrequency;
        frameMs=float(1000./hz);
        // Sample more often than the monitor scans out to keep the most
        // recent tip available to DWM. No busy loop or system timer changes.
        period=1000./std::clamp(hz*1.5,120.,300.);
    }
    void reset() {
        hide(); history.reset(); path.clear();
        next=lastTick=0;
    }
    double due()const { return next; }
    bool present(const std::vector<glow::Point>& curve,double now) {
        auto rect=ribbon.bounds(curve);
        if(!rect.w || !rect.h) { hide();return true; }
        // Round in small steps to limit reallocations of the layered bitmap.
        rect.w=(rect.w+31)&~31; rect.h=(rect.h+31)&~31;
        if(!bitmap.reserve(rect.w,rect.h))return false;
        auto target=bitmap.area(rect);
        target.clear();
        ribbon.draw(target,curve);
        POINT dest{rect.left,rect.top},src{};
        SIZE size{rect.w,rect.h};
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        if(!UpdateLayeredWindow(hwnd,nullptr,&dest,&size,bitmap.dc,&src,0,&blend,ULW_ALPHA))
            return false;
        if(!visible || now-lastFront>500.) {
            if(!SetWindowPos(hwnd,HWND_TOPMOST,0,0,0,0,
                   SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW|SWP_NOOWNERZORDER)) return false;
            visible=true;lastFront=now;
        }
        return true;
    }
    void tick(double now, bool wake) {
        bool draw=next && now>=next;
        if(!wake && !draw)return;
        if(!draw && now-lastTick<.85)return;
        lastTick=now;
        CURSORINFO cursor{};cursor.cbSize=sizeof(cursor);
        if(!GetCursorInfo(&cursor) || cursor.flags!=CURSOR_SHOWING || !cursor.hCursor) {
            reset();
            lastTick=now;
            return;
        }
        history.sample(cursor.ptScreenPos.x,cursor.ptScreenPos.y,now,lifetime);
        if(!history.active()) { hide();next=0;return; }
        if(next && !draw)return;
        history.path(path,now,lifetime,maxLength);
        glow::Point tip{};
        if((cursor.hCursor==arrow || cursor.hCursor==link || cursor.hCursor==text)
           && history.connector(tip,now,frameMs,radius)) path.insert(path.begin(),tip);
        if(!present(path,now)) { reset();return; }
        next=now+period;
    }
};
}
