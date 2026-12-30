#include "Overlay.h"
#include <cstdio>
#include <vector>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")
using namespace desktop;
using namespace glow;

namespace {
void check(bool v,const char* message) {
    if(!v) { std::fprintf(stderr,"FAILED %s, Win32 error %lu\n",message,GetLastError());std::exit(1); }
}
void report() {
    CURSORINFO ci{};ci.cbSize=sizeof(ci);
    GetCursorInfo(&ci);
    HWND tray=FindWindowW(trayClass,appName),layer=FindWindowW(layerClass,nullptr);
    NOTIFYICONIDENTIFIER id{};
    id.cbSize=sizeof(id);id.hWnd=tray;id.uID=1;
    RECT at{};
    HRESULT result=tray ? Shell_NotifyIconGetRect(&id,&at) : E_FAIL;
    LONG_PTR styles=layer ? GetWindowLongPtrW(layer,GWL_EXSTYLE) : 0;
    DWORD pid=0;
    if(tray)GetWindowThreadProcessId(tray,&pid);
    std::printf("App PID=%lu, shell icon=%08lx, layer=%08lx, visible=%d, cursorFlags=%lu, startup=%d, DPI=%u\n",
         pid,result,(DWORD)styles,layer?IsWindowVisible(layer):0,ci.flags,hasStartup(),GetDpiForSystem());
    for(DWORD role:{OCR_NORMAL,OCR_HAND,OCR_IBEAM,OCR_SIZEWE}) {
        HCURSOR cur=LoadCursorW(nullptr,MAKEINTRESOURCEW(role));
        int x=0,y=0;
        DWORD side=cursorDimension(cur,&x,&y);
        Dib temp;
        check(side>0 && temp.reserve(side,side),"cursor readback");
        auto pixels=temp.area({0,0,int(side),int(side)});
        for(int j=0;j<int(side);j++)std::fill_n(pixels.row(j),side,0xff101012);
        check(DrawIconEx(temp.dc,0,0,cur,side,side,0,nullptr,DI_NORMAL)!=FALSE,"system cursor draw");
        GdiFlush();
        unsigned long long hash=14695981039346656037ull;
        for(int j=0;j<int(side);j++)for(int i=0;i<int(side);i++)
            hash=(hash^pixels.row(j)[i])*1099511628211ull;
        std::printf("  %lu%s  %lu px, hotspot (%d,%d), center %08x, pixels %016llx\n",role,
              ci.hCursor==cur?"*":" ",side,x,y,pixels.row(side/2)[side/2],hash);
        if(role==OCR_NORMAL && x==int(side)/2) {
            Gdiplus::GdiplusStartupInput startup;
            ULONG_PTR token;
            Gdiplus::GdiplusStartup(&token,&startup,nullptr);
            {
                CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
                Gdiplus::Bitmap bmp(side,side,pixels.pitch*4,PixelFormat32bppRGB,
                            reinterpret_cast<BYTE*>(pixels.data));
                bmp.Save(L"Windows-dot.png",&png);
            }
            Gdiplus::GdiplusShutdown(token);
        }
    }
}
// Deliver a known path to the production renderer, entirely outside the
// virtual desktop. No physical cursor movement or synthetic input is used.
void benchmark() {
    Overlay layer;
    LONG left=GetSystemMetrics(SM_XVIRTUALSCREEN)-2048;
    RECT canvas{left,0,left+1920,1080};
    check(layer.create(GetModuleHandleW(nullptr),{{canvas,165.}}),"layer creation");
    Settings config;config.color=0;config.size=0;config.length=3;
    layer.setup(config);
    HWND window=nullptr;
    EnumThreadWindows(GetCurrentThreadId(),[](HWND candidate,LPARAM context)->BOOL{
        wchar_t name[64]{};
        GetClassNameW(candidate,name,64);
        if(wcscmp(name,layerClass))return TRUE;
        *reinterpret_cast<HWND*>(context)=candidate;
        return FALSE;
    },reinterpret_cast<LPARAM>(&window));
    check(window!=nullptr,"test layer window");
    std::vector<double> cost;
    std::vector<Point> path;
    History history;
    auto front=GetForegroundWindow();
    for(int i=0;i<1900;++i) {
        history.sample(left+920+int(250*std::cos(.021*i)+175*std::sin(.005*i)),
                       520+int(138*std::sin(.021*i)),i,400);
        if(i<400 || i%6)continue;
        double begin=milliseconds();
        history.path(path,i,400,1555);
        check(layer.present(path,begin),"layer upload");
        cost.push_back(milliseconds()-begin);
        RECT actual{};
        check(GetWindowRect(window,&actual) && EqualRect(&actual,&canvas),
              "moving trail must have a fixed window origin and size");
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
    }
    layer.reset();
    check(!IsWindowVisible(window),"layer hides at rest");
    check(layer.present(path,milliseconds()) && IsWindowVisible(window),"layer resumes");
    layer.reset();
    std::sort(cost.begin(),cost.end());
    std::printf("%zu offscreen layered window draws and submissions, median %.3f ms, p95 %.3f ms. Same foreground window=%d\n",
        cost.size(),cost[cost.size()/2],cost[cost.size()*95/100],front==GetForegroundWindow());
}
// Sample only the live cursor bitmap over Start. No screen captures,
// injected input or changes to the cursor scheme are needed.
void checkStart() {
    Settings settings;
    check(settings.pointer!=2 && FindWindowW(trayClass,appName),"running LumaTrail in dot mode required");
    const int half=cursorSide(settings.radius())/2;
    StartCursor menu;
    Dib bitmap;
    int samples=0,frames=0;
    std::puts("Open Start and move the dot across the tiles within 30 seconds.");
    std::fflush(stdout);
    const double until=milliseconds()+30000;
    while(milliseconds()<until && frames<20) {
        Sleep(10);
        CURSORINFO ci{};ci.cbSize=sizeof(ci);
        if(!GetCursorInfo(&ci) || ci.flags!=CURSOR_SHOWING || !menu.candidate(ci.ptScreenPos))continue;
        ++samples;
        ICONINFO icon{};
        if(!GetIconInfo(ci.hCursor,&icon))continue;
        BITMAP b{};
        if(icon.hbmColor) {
            GetObjectW(icon.hbmColor,sizeof(b),&b);
            DeleteObject(icon.hbmColor);
        }
        DeleteObject(icon.hbmMask);
        int x=icon.xHotspot,y=icon.yHotspot,w=b.bmWidth,h=b.bmHeight;
        if((w<=2*half && h<=2*half) || x<0 || x>=w || y<0 || y>=h || !bitmap.reserve(w,h))continue;
        auto pixels=bitmap.area({0,0,w,h});
        pixels.clear();
        if(!DrawIconEx(bitmap.dc,0,0,ci.hCursor,w,h,0,nullptr,DI_NORMAL))continue;
        GdiFlush();
        // A new frame may have arrived between GetIconInfo and DrawIconEx.
        Pixel center=pixels.row(y)[x];
        if((center&0xf0f0f0)!=0xf0f0f0)continue;
        int count=0;
        for(int j=0;j<h;++j)for(int i=0;i<w;++i) {
            if((std::abs(i-x)>half || std::abs(j-y)>half) && (pixels.row(j)[i]>>24)>120)++count;
        }
        if(count<8)continue;
        if(!frames)std::printf("Start cursor %dx%d, dot at (%d,%d), %d trail pixels outside dot.\n",w,h,x,y,count);
        ++frames;
    }
    std::printf("Start menu samples %d, verified dot and trail frames %d.\n",samples,frames);
    check(frames>=3,"move the LumaTrail dot across the Windows 10 Start menu");
}
void checkMenu() {
    HWND control=FindWindowW(trayClass,appName);
    check(control!=nullptr,"open LumaTrail instance required");
    DWORD tid=GetWindowThreadProcessId(control,nullptr);
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    check(PostMessageW(control,WM_APP+1,MAKELONG(area.right-12,area.bottom-12),
                       MAKELONG(WM_CONTEXTMENU,1))!=0,"tray message");
    HWND popup=nullptr;
    for(int i=0;i<60 && !popup;i++) {
        Sleep(10);
        EnumThreadWindows(tid,[](HWND hwnd, LPARAM out)->BOOL{
            wchar_t name[48]{};
            GetClassNameW(hwnd,name,48);
            if(!wcscmp(name,L"#32768") && IsWindowVisible(hwnd)) {
                *reinterpret_cast<HWND*>(out)=hwnd;return FALSE;
            }
            return TRUE;
        },reinterpret_cast<LPARAM>(&popup));
    }
    if(!popup)PostMessageW(control,WM_CANCELMODE,0,0);
    check(popup!=nullptr,"tray popup");
    DWORD_PTR handle=0;
    SendMessageTimeoutW(popup,0x01e1,0,0,SMTO_ABORTIFHUNG,300,&handle); // MN_GETHMENU
    HMENU menu=reinterpret_cast<HMENU>(handle);
    int n=GetMenuItemCount(menu);
    std::printf("Tray menu has %d items.\n",n);
    for(int i=0;i<n;i++) {
        char name[100]{};
        if(GetMenuStringA(menu,i,name,sizeof(name),MF_BYPOSITION))
            std::printf("  %s%s\n",name,GetMenuState(menu,i,MF_BYPOSITION)&MF_CHECKED?" [checked]":"");
    }
    // Activate only LumaTrail's own Exit mnemonic, without system input.
    if(n==9 && GetMenuItemID(menu,n-1)==3) {
        PostMessageW(control,WM_CHAR,'x',1);
        for(int i=0;i<50 && IsWindow(control);i++) Sleep(10);
    }
    if(IsWindow(control))PostMessageW(control,WM_CANCELMODE,0,0);
    check(!IsWindow(control),"Exit via menu");
    std::puts("Tray Exit passed.");
}
}
int wmain(int argc,wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(argc>1 && std::wstring(argv[1])==L"--draw")benchmark();
    else if(argc>1 && std::wstring(argv[1])==L"--start")checkStart();
    else if(argc>1 && std::wstring(argv[1])==L"--exit-via-menu")checkMenu();
    else report();
    return 0;
}
