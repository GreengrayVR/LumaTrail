#include "Overlay.h"

using namespace desktop;
namespace {
constexpr UINT notifyMsg=WM_APP+1, showMsg=WM_APP+2, pauseMsg=WM_APP+3, resumeMsg=WM_APP+4;
constexpr UINT_PTR fallbackTimer=1, retryTimer=2, refreshTimer=3;
enum Command : UINT { Pause=1,Startup=2,Exit=3,Size=10,Length=20,Color=30,PointerStyle=40 };

class App {
    HINSTANCE instance;
    HWND control=nullptr;
    UINT taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    Settings settings;
    Pointer pointer;
    Overlay overlay;
    NOTIFYICONDATAW tray{};
    bool trayReady=false, paused=true, inMenu=false, running=true, wake=false, raw=false;
    int retries=0;
    HANDLE timer=nullptr;
    void hint() {
        tray.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP|NIF_SHOWTIP;
        wcscpy_s(tray.szTip, paused ? L"LumaTrail (paused)  •  Click for controls" :
                                           L"LumaTrail  •  Click for controls");
        if(trayReady) Shell_NotifyIconW(NIM_MODIFY,&tray);
    }
    void addTray() {
        hint();
        if(!Shell_NotifyIconW(NIM_ADD,&tray)) {
            if(++retries>=30) {
                MessageBoxW(nullptr,L"The tray icon is unavailable. LumaTrail will close and restore your pointers.",
                            appName,MB_OK|MB_ICONWARNING);
                stop();
            } else SetTimer(control,retryTimer,1100,nullptr);
            return;
        }
        KillTimer(control,retryTimer); retries=0; trayReady=true;
        tray.uVersion=NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION,&tray);
    }
    void pause(bool value) {
        if(value==paused)return;
        paused=value;
        overlay.reset();
        if(paused) {
            KillTimer(control,fallbackTimer);
            if(raw) {
                RAWINPUTDEVICE device{1,2,RIDEV_REMOVE,nullptr};
                RegisterRawInputDevices(&device,1,sizeof(device));
                raw=false;
            }
            pointer.clear();
        } else {
            update();
            if(paused)return;
            // Mouse-only arrival notifications wake the loop. No input hooks,
            // raw deltas, button data or keyboard events are needed.
            RAWINPUTDEVICE device{1,2,RIDEV_INPUTSINK,control};
            raw=RegisterRawInputDevices(&device,1,sizeof(device))!=FALSE;
            // Also detect software-driven motion when no WM_INPUT arrives.
            SetTimer(control,fallbackTimer,raw?48:10,nullptr);
            wake=true;
        }
        hint();
    }
    void update() {
        if(paused)return;
        if(!overlay.configureDisplays(attachedDisplays())) {
            pause(true);
            MessageBoxW(control,L"Could not prepare the trail for this display layout. Resume to try again.",
                        appName,MB_OK|MB_ICONWARNING);
            return;
        }
        overlay.setup(settings);
        if(!pointer.apply(settings)) {
            settings.pointer=2;
            overlay.setup(settings);
            MessageBoxW(control,L"Windows could not apply the dot. The trail is still available with your usual pointer.",
                        appName,MB_OK|MB_ICONINFORMATION);
        }
        wake=true;
    }
    static void group(HMENU root,const wchar_t* title,UINT first,int selected,
                      std::initializer_list<const wchar_t*> labels) {
        HMENU sub=CreatePopupMenu();
        UINT id=first;
        for(auto label:labels)AppendMenuW(sub,MF_STRING,id++,label);
        CheckMenuRadioItem(sub,first,id-1,first+selected,MF_BYCOMMAND);
        AppendMenuW(root,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),title);
    }
    void menu(POINT at) {
        if(inMenu || !running)return;
        inMenu=true;overlay.reset();
        HMENU root=CreatePopupMenu();
        AppendMenuW(root,MF_STRING,Pause,paused?L"&Resume LumaTrail":L"&Pause LumaTrail");
        AppendMenuW(root,MF_SEPARATOR,0,nullptr);
        group(root,L"Dot &size",Size,settings.size,{L"Small",L"Medium",L"Large",L"Extra large"});
        group(root,L"Trail &length",Length,settings.length,{L"Short   (100 ms)",L"Medium   (180 ms)",
                                                          L"Long   (285 ms)",L"Extra long   (400 ms)"});
        group(root,L"&Color",Color,settings.color,{L"Violet",L"Aqua",L"Rose"});
        group(root,L"P&ointer",PointerStyle,settings.pointer,{L"Dot on arrows and links",L"Dot on text too",
                                                           L"Windows pointer with trail"});
        AppendMenuW(root,MF_SEPARATOR,0,nullptr);
        AppendMenuW(root,MF_STRING|(hasStartup()?MF_CHECKED:0),Startup,L"Start with &Windows");
        AppendMenuW(root,MF_STRING,Exit,L"E&xit LumaTrail");
        SetForegroundWindow(control);
        UINT cmd=TrackPopupMenuEx(root,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON|TPM_RIGHTALIGN|TPM_BOTTOMALIGN,
                                  at.x,at.y,control,nullptr);
        DestroyMenu(root);
        PostMessageW(control,WM_NULL,0,0);
        inMenu=false;wake=true;
        if(!running)return;
        if(cmd==Exit) { stop();return; }
        if(cmd==Pause)pause(!paused);
        if(cmd==Startup && !setStartup(!hasStartup()))
            MessageBoxW(control,L"Could not change the LumaTrail shortcut in your Startup folder.",
                        appName,MB_OK|MB_ICONWARNING);
        if(cmd>=Size && cmd<PointerStyle+3) {
            if(cmd>=PointerStyle)settings.pointer=int(cmd-PointerStyle);
            else if(cmd>=Color)settings.color=int(cmd-Color);
            else if(cmd>=Length)settings.length=int(cmd-Length);
            else settings.size=int(cmd-Size);
            settings.store();
            update();
        }
    }
    void stop() {
        if(!running)return;
        running=false;
        if(inMenu) EndMenu();
        pause(true);
        if(trayReady) Shell_NotifyIconW(NIM_DELETE,&tray);
        trayReady=false;
        PostQuitMessage(0);
    }
    LRESULT handle(UINT msg,WPARAM w,LPARAM l) {
        if(msg==taskbarCreated && running) {
            trayReady=false;
            addTray();
            return 0;
        }
        switch(msg) {
        case WM_INPUT:
            wake=true;
            break;
        case WM_TIMER:
            if(w==fallbackTimer)wake=true;
            if(w==retryTimer)addTray();
            if(w==refreshTimer) { KillTimer(control,refreshTimer);update(); }
            return 0;
        case WM_DISPLAYCHANGE:case WM_THEMECHANGED:
            SetTimer(control,refreshTimer,450,nullptr);
            return 0;
        case WM_SETTINGCHANGE:
            if(w==SPI_SETCURSORS)SetTimer(control,refreshTimer,450,nullptr);
            return 0;
        case WM_POWERBROADCAST:
            if(w==PBT_APMRESUMEAUTOMATIC)SetTimer(control,refreshTimer,650,nullptr);
            return TRUE;
        case notifyMsg: {
            UINT event=LOWORD(l);
            if(event==WM_CONTEXTMENU || event==NIN_SELECT || event==NIN_KEYSELECT) {
                POINT at{short(LOWORD(w)),short(HIWORD(w))};
                if(at.x==-1 && at.y==-1)GetCursorPos(&at);
                menu(at);
            }
            return 0;
        }
        case showMsg: {
            POINT at{}; GetCursorPos(&at);
            menu(at); return 0;
        }
        case pauseMsg: pause(true); return 0;
        case resumeMsg: pause(false); return 0;
        case WM_QUERYENDSESSION:return TRUE;
        case WM_ENDSESSION: if(w)stop();return 0;
        case WM_CLOSE:stop();return 0;
        }
        return DefWindowProcW(control,msg,w,l);
    }
    static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
        auto* app=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if(msg==WM_NCCREATE) {
            app=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            app->control=hwnd;
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app));
        }
        return app?app->handle(msg,w,l):DefWindowProcW(hwnd,msg,w,l);
    }
public:
    explicit App(HINSTANCE h):instance(h) {}
    ~App() {
        if(control) { stop();DestroyWindow(control); }
        if(timer) CloseHandle(timer);
        if(tray.hIcon)DestroyIcon(tray.hIcon);
    }
    bool init() {
        WNDCLASSEXW wc{};
        wc.cbSize=sizeof(wc); wc.hInstance=instance; wc.lpszClassName=trayClass;
        wc.lpfnWndProc=proc;
        if(!RegisterClassExW(&wc))return false;
        if(!CreateWindowExW(WS_EX_TOOLWINDOW,trayClass,appName,WS_POPUP,0,0,0,0,
                            nullptr,nullptr,instance,this))return false;
        if(!overlay.create(instance))return false;
        timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                     SYNCHRONIZE|TIMER_MODIFY_STATE);
        if(!timer)timer=CreateWaitableTimerW(nullptr,FALSE,nullptr);
        if(!timer)return false;
        tray.cbSize=sizeof(tray);tray.hWnd=control;tray.uID=1;tray.uCallbackMessage=notifyMsg;
        int side=GetSystemMetrics(SM_CXSMICON);
        tray.hIcon=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,side,side,0));
        if(!tray.hIcon)return false;
        addTray();
        pointer.armGuard();
        pause(false);
        return true;
    }
    int loop() {
        double armed=0;
        while(running) {
            MSG msg{};
            // Bound the batch on high-rate mice so drawing is never starved.
            for(int n=0;n<96 && PeekMessageW(&msg,nullptr,0,0,PM_REMOVE);n++) {
                if(msg.message==WM_QUIT)return 0;
                TranslateMessage(&msg);DispatchMessageW(&msg);
                if(!running)return 0;
            }
            if(!paused)overlay.tick(glow::milliseconds(),wake);
            wake=false;
            const double due=overlay.due();
            DWORD wait=INFINITE;
            if(due!=armed) {
                if(due) {
                    double remaining=due-glow::milliseconds();
                    if(remaining<=0.)continue;
                    LARGE_INTEGER interval{};
                    interval.QuadPart=-std::max<LONGLONG>(1,LONGLONG(remaining*10000.));
                    if(!SetWaitableTimer(timer,&interval,0,nullptr,nullptr,FALSE)) wait=1;
                } else CancelWaitableTimer(timer);
                armed=wait==INFINITE?due:0;
            }
            DWORD result=MsgWaitForMultipleObjectsEx(due?1:0,&timer,wait,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if(due && result==WAIT_OBJECT_0)armed=0;
            if(result==WAIT_FAILED)return 2;
        }
        return 0;
    }
};

int run(HINSTANCE h, const std::wstring& arg) {
    if(arg.rfind(L"--guard ",0)==0)return recoverOnCrash(wcstoul(arg.c_str()+8,nullptr,10));
    if(arg==L"--startup-on" || arg==L"--startup-off")return setStartup(arg==L"--startup-on") ? 0 : 1;
    bool command=arg==L"--exit" || arg==L"--pause" || arg==L"--resume";
    HANDLE mutex=CreateMutexW(nullptr,TRUE,mutexName);
    if(!mutex)return 2;
    if(GetLastError()==ERROR_ALREADY_EXISTS) {
        HWND window=FindWindowW(trayClass,appName);
        if(window && arg!=L"--startup") {
            DWORD pid=0; GetWindowThreadProcessId(window,&pid);
            if(pid)AllowSetForegroundWindow(pid);
            UINT msg=arg==L"--exit"?WM_CLOSE:arg==L"--pause"?pauseMsg:arg==L"--resume"?resumeMsg:showMsg;
            PostMessageW(window,msg,0,0);
        }
        CloseHandle(mutex);
        return window?0:1;
    }
    // Lifetime is tied to this process so the recovery helper cannot race a
    // second instance. The OS releases the mutex after the cursor cleanup.
    if(command)return 0;
    if(arg==L"--restore")return restoreScheme()?0:1;
    App app(h);
    if(!app.init()) {
        MessageBoxW(nullptr,L"LumaTrail could not create the trail or its tray controls.",appName,MB_OK|MB_ICONERROR);
        return 1;
    }
    return app.loop();
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR command,int) {
    auto com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
    int result=run(instance,command);
    if(SUCCEEDED(com))CoUninitialize();
    return result;
}
