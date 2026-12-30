#pragma once
#include "StartCursor.h"
#include <memory>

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
struct Display {
    RECT bounds;
    double refresh;

    bool operator==(const Display& other) const {
        return EqualRect(&bounds,&other.bounds) && refresh==other.refresh;
    }
};

inline std::vector<Display> attachedDisplays() {
    std::vector<Display> displays;
    EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR monitor,HDC,LPRECT bounds,LPARAM data)->BOOL {
        auto& result=*reinterpret_cast<std::vector<Display>*>(data);
        MONITORINFOEXW info{};
        info.cbSize=sizeof(info);
        DEVMODEW mode{};
        mode.dmSize=sizeof(mode);
        double refresh=60;
        if(GetMonitorInfoW(monitor,&info) &&
           EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode) &&
           mode.dmDisplayFrequency>=30)refresh=mode.dmDisplayFrequency;
        result.push_back({*bounds,refresh});
        return TRUE;
    },reinterpret_cast<LPARAM>(&displays));
    return displays;
}

// Keep both the window and its pixels in a fixed coordinate system. Moving
// a layered window on every update can briefly pair one frame's pixels with
// the next frame's origin, displacing even the stationary part of the trail.
class TrailLayer {
    HWND hwnd=nullptr;
    RECT screen{};
    RECT previous{};
    glow::Dib bitmap;
    bool visible=false;
    bool initialized=false;
    double lastFront=0;

    bool upload(RECT dirty) {
        POINT origin{screen.left,screen.top};
        POINT source{};
        SIZE size{screen.right-screen.left,screen.bottom-screen.top};
        OffsetRect(&dirty,-screen.left,-screen.top);
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        UPDATELAYEREDWINDOWINFO update{};
        update.cbSize=sizeof(update);
        // Windows 10 can return success without copying any pixels if the
        // size is omitted on a partial update, even for a fixed-size window.
        update.psize=&size;
        update.hdcSrc=bitmap.dc;
        update.pptSrc=&source;
        update.pblend=&blend;
        update.dwFlags=ULW_ALPHA;
        if(initialized) {
            update.prcDirty=&dirty;
            if(UpdateLayeredWindowIndirect(hwnd,&update))return true;
        }
        // First frame, or a target recreated by Windows after display changes.
        initialized=UpdateLayeredWindow(hwnd,nullptr,&origin,&size,bitmap.dc,&source,
                                        0,&blend,ULW_ALPHA)!=FALSE;
        return initialized;
    }
public:
    ~TrailLayer() { if(hwnd)DestroyWindow(hwnd); }
    bool create(HINSTANCE instance,RECT bounds) {
        screen=bounds;
        const int width=screen.right-screen.left;
        const int height=screen.bottom-screen.top;
        if(!bitmap.reserve(width,height))return false;
        bitmap.area({screen.left,screen.top,width,height}).clear();
        constexpr DWORD exStyle=WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|
                                WS_EX_TOPMOST|WS_EX_NOACTIVATE;
        hwnd=CreateWindowExW(exStyle,layerClass,L"LumaTrail ribbon",WS_POPUP,
                             screen.left,screen.top,width,height,nullptr,nullptr,instance,nullptr);
        return hwnd && upload(screen);
    }
    void hide() {
        if(visible)ShowWindow(hwnd,SW_HIDE);
        visible=false;
    }
    bool present(const glow::Ribbon& ribbon,const std::vector<glow::Point>& curve,
                 const RECT& bounds,double now) {
        RECT current{};
        if(!IntersectRect(&current,&screen,&bounds)) {
            hide();
            return true;
        }
        auto surface=bitmap.area({screen.left,screen.top,screen.right-screen.left,screen.bottom-screen.top});
        // Erase the old footprint, including the tail that expired since the
        // previous frame. The rest of the surface stays transparent.
        if(!IsRectEmpty(&previous)) {
            auto* first=surface.row(previous.top)+(previous.left-screen.left);
            glow::Surface old{first,previous.right-previous.left,previous.bottom-previous.top,surface.pitch};
            old.clear();
        }
        ribbon.draw(surface,curve);
        RECT dirty{};
        UnionRect(&dirty,&current,&previous);
        previous=current;
        if(!upload(dirty))return false;
        if(!visible || now-lastFront>500.) {
            UINT flags=SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_NOOWNERZORDER;
            if(!visible)flags|=SWP_SHOWWINDOW;
            if(!SetWindowPos(hwnd,HWND_TOPMOST,0,0,0,0,flags))return false;
            visible=true;
            lastFront=now;
        }
        return true;
    }
};

class Overlay {
    HINSTANCE instance=nullptr;
    std::vector<Display> displays;
    std::vector<std::unique_ptr<TrailLayer>> layers;
    glow::History history;
    glow::Ribbon ribbon;
    StartCursor menu;
    std::vector<glow::Point> path;
    float lifetime=180.f, maxLength=960.f, radius=0;
    int color=0;
    HCURSOR arrow=nullptr, link=nullptr, text=nullptr;
    double next=0, lastTick=0;

    void hideLayers() {
        for(auto& layer:layers)layer->hide();
    }
public:
    bool create(HINSTANCE module,const std::vector<Display>& layout=attachedDisplays()) {
        instance=module;
        WNDCLASSEXW cls{};
        cls.cbSize=sizeof(cls); cls.lpfnWndProc=layerProc;
        cls.hInstance=instance; cls.lpszClassName=layerClass;
        if(!RegisterClassExW(&cls))return false;
        path.reserve(240);
        return configureDisplays(layout);
    }
    bool configureDisplays(const std::vector<Display>& layout) {
        if(layout.empty())return false;
        if(displays==layout)return true;
        // Use one coordinate system per monitor. Tile only oversized displays
        // and leave the previous set intact if an allocation fails.
        constexpr LONG side=4096;
        std::vector<std::unique_ptr<TrailLayer>> replacement;
        for(const auto& display:layout) {
            const RECT& bounds=display.bounds;
            if(IsRectEmpty(&bounds))return false;
            for(LONG y=bounds.top;y<bounds.bottom;y+=side) {
                for(LONG x=bounds.left;x<bounds.right;x+=side) {
                    RECT tile{x,y,std::min(x+side,bounds.right),std::min(y+side,bounds.bottom)};
                    auto layer=std::make_unique<TrailLayer>();
                    if(!layer->create(instance,tile))return false;
                    replacement.push_back(std::move(layer));
                }
            }
        }
        layers.swap(replacement);
        displays=layout;
        reset();
        return true;
    }
    void setup(const Settings& s) {
        reset();
        lifetime=glow::duration[s.length];
        maxLength=std::clamp(float(GetSystemMetrics(SM_CXSCREEN))*(.33f+.16f*s.length),520.f,1800.f);
        radius=s.radius();
        color=s.color;
        ribbon.prepare(radius,color);
        arrow=s.pointer==2?nullptr:LoadCursorW(nullptr,IDC_ARROW);
        link=s.pointer==2?nullptr:LoadCursorW(nullptr,IDC_HAND);
        text=s.pointer==1?LoadCursorW(nullptr,IDC_IBEAM):nullptr;
    }
    void reset() {
        menu.restore(); hideLayers(); history.reset(); path.clear();
        next=lastTick=0;
    }
    double due()const { return next; }
    bool present(const std::vector<glow::Point>& curve,double now) {
        const auto r=ribbon.bounds(curve);
        RECT bounds{r.left,r.top,r.left+r.w,r.top+r.h};
        for(auto& layer:layers) {
            if(!layer->present(ribbon,curve,bounds,now))return false;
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
        if(!history.active()) { menu.restore();hideLayers();next=0;return; }
        if(next && !draw)return;
        // Schedule an integer number of updates per display refresh, using
        // the rate of the monitor that currently contains the pointer.
        double hz=displays.front().refresh;
        for(const auto& display:displays) {
            if(PtInRect(&display.bounds,cursor.ptScreenPos)) {
                hz=display.refresh;
                break;
            }
        }
        const double frameMs=1000./hz;
        // Only replace roles already managed by LumaTrail. Keep resize,
        // busy, app-specific and unmodified Windows pointers untouched.
        DWORD role=cursor.hCursor==arrow ? OCR_NORMAL : cursor.hCursor==link ? OCR_HAND :
                   cursor.hCursor==text ? OCR_IBEAM : 0;
        bool native=false;
        if(role && menu.candidate(cursor.ptScreenPos)) {
            history.path(path,now,lifetime,std::min(maxLength,StartCursor::maxLength));
            if(menu.overlaps(path))
                native=menu.show(role,cursor,radius,color,ribbon,path);
        }
        if(native) {
            hideLayers();
        } else {
            menu.restore();
            history.path(path,now,lifetime,maxLength);
            glow::Point tip{};
            if(role && history.connector(tip,now,float(frameMs),radius))path.insert(path.begin(),tip);
            if(!present(path,now)) { reset();return; }
        }
        const double period=!native && hz<=180. ? frameMs*.5 : frameMs;
        // Keep a steady deadline even when a wakeup arrives slightly late.
        // Skip missed frames instead of submitting a burst after a stall.
        next=next>0 ? next+period : now+period;
        if(next<=now)next=now+period;
    }
};
}
