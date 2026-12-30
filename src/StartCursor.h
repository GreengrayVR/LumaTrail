#pragma once
#include "Desktop.h"

namespace desktop {
// Start can cover even a topmost layered window. While the dot is over
// Start, let Windows composite one cursor image containing both dot and
// ribbon. Don't move the pointer, take focus or change the menu's windows.
class StartCursor {
    HWND lastWindow=nullptr, menuWindow=nullptr;
    bool overMenu=false;
    DWORD activeRole=0;
    HCURSOR saved=nullptr;

    // Search can own keyboard focus while Start owns the tiles. Also,
    // Start's window rectangle can span the entire monitor work area,
    // including the transparent part through which the desktop is visible.
    static HWND windowAt(POINT at) {
        HWND hit=WindowFromPoint(at);
        return hit ? GetAncestor(hit,GA_ROOT) : nullptr;
    }
    static bool isStart(HWND window) {
        wchar_t cls[64]{};
        if(!GetClassNameW(window,cls,64) || wcscmp(cls,L"Windows.UI.Core.CoreWindow"))return false;
        DWORD pid=0;
        GetWindowThreadProcessId(window,&pid);
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if(!process)return false;
        wchar_t path[MAX_PATH]{};
        DWORD count=MAX_PATH;
        bool ok=QueryFullProcessImageNameW(process,0,path,&count)!=FALSE;
        CloseHandle(process);
        auto name=ok ? wcsrchr(path,L'\\') : nullptr;
        return name && !_wcsicmp(name+1,L"StartMenuExperienceHost.exe");
    }
public:
    // Bound bitmap area, including on fast swipes with Extra long selected.
    static constexpr float maxLength=448.f;
    StartCursor()=default;
    StartCursor(const StartCursor&)=delete;
    StartCursor& operator=(const StartCursor&)=delete;
    ~StartCursor() { if(!restore())DestroyCursor(saved); }
    bool candidate(POINT at) {
        HWND hit=windowAt(at);
        if(hit!=lastWindow) {
            lastWindow=hit;
            overMenu=hit && isStart(hit);
            if(overMenu)menuWindow=hit;
        }
        return overMenu || saved;
    }
    bool overlaps(const std::vector<glow::Point>& path) const {
        if(overMenu)return true;
        // Only probe the older ribbon after leaving the tiles. Stop as
        // soon as a sample hits the menu. Skip tightly spaced neighbours.
        const glow::Point* previous=nullptr;
        for(auto it=path.rbegin();it!=path.rend();++it) {
            if(previous && glow::dist(*previous,*it)<12.f)continue;
            previous=&*it;
            POINT at{std::lround(it->x),std::lround(it->y)};
            if(windowAt(at)==menuWindow)return true;
        }
        return false;
    }
    bool restore() {
        if(!saved)return true;
        if(!SetSystemCursor(saved,activeRole))return false;
        saved=nullptr;
        activeRole=0;
        return true;
    }
    bool show(DWORD role,const CURSORINFO& cursor,float radius,int color,
              const glow::Ribbon& ribbon,const std::vector<glow::Point>& path) {
        if(activeRole!=role && !restore())return false;
        if(!saved) {
            saved=CopyCursor(cursor.hCursor);
            if(!saved)return false;
            activeRole=role;
        }
        auto pos=cursor.ptScreenPos;
        return setCursorImage(role,glow::makeCursor(radius,role==OCR_HAND,color,
                                                   pos.x,pos.y,&ribbon,path));
    }
};
}
