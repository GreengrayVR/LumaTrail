#pragma once
#include "WinGraphics.h"
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <cwchar>

#pragma comment(lib,"user32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"uuid.lib")

namespace desktop {
inline constexpr wchar_t appName[]=L"LumaTrail";
inline constexpr wchar_t trayClass[]=L"LumaTrail.Control.1";
inline constexpr wchar_t layerClass[]=L"LumaTrail.Ribbon.1";
inline constexpr wchar_t mutexName[]=L"Local\\LumaTrail.Desktop.1";
inline constexpr wchar_t key[]=L"Software\\LumaTrail";

inline std::wstring executable() {
    wchar_t path[MAX_PATH]{};
    DWORD n=GetModuleFileNameW(nullptr,path,MAX_PATH);
    return (n && n<MAX_PATH) ? path : L"";
}
inline int pref(const wchar_t* name,int def,int count) {
    DWORD v=0, size=sizeof(v);
    return RegGetValueW(HKEY_CURRENT_USER,key,name,RRF_RT_REG_DWORD,nullptr,&v,&size)==ERROR_SUCCESS
        && v<DWORD(count) ? int(v) : def;
}
inline void save(const wchar_t* name,int value) {
    DWORD v=DWORD(value);
    RegSetKeyValueW(HKEY_CURRENT_USER,key,name,REG_DWORD,&v,sizeof(v));
}
struct Settings {
    int size=pref(L"Size",1,4), length=pref(L"Length",1,4);
    int color=pref(L"Color",0,3), pointer=pref(L"Pointer",0,3);
    void store() const {
        save(L"Size",size); save(L"Length",length);
        save(L"Color",color); save(L"Pointer",pointer);
    }
    float radius() const {
        float scale=std::clamp(GetDpiForSystem()/96.f,1.f,2.5f);
        return std::min(28.f,glow::sizes[size]*scale);
    }
};

// Use a normal per-user shortcut so startup is visible in the Startup folder.
inline std::wstring startupPath() {
    PWSTR folder=nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Startup,0,nullptr,&folder))) return {};
    std::wstring result(folder);
    CoTaskMemFree(folder);
    return result+L"\\LumaTrail.lnk";
}
inline bool hasStartup() {
    auto path=startupPath();
    return !path.empty() && GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES;
}
inline bool setStartup(bool enabled) {
    auto path=startupPath(), exe=executable();
    if(path.empty() || exe.empty()) return false;
    if(!enabled && !hasStartup())return true;
    IShellLinkW* link=nullptr;
    if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))))return false;
    IPersistFile* file=nullptr;
    HRESULT hr=link->QueryInterface(IID_PPV_ARGS(&file));
    if(SUCCEEDED(hr) && hasStartup()) {
        wchar_t target[MAX_PATH]{};
        hr=file->Load(path.c_str(),STGM_READ);
        if(SUCCEEDED(hr)) hr=link->GetPath(target,MAX_PATH,nullptr,SLGP_RAWPATH);
        if(SUCCEEDED(hr) && _wcsicmp(target,exe.c_str())!=0) hr=E_ACCESSDENIED;
    }
    if(SUCCEEDED(hr) && enabled) {
        hr=link->SetPath(exe.c_str());
        if(SUCCEEDED(hr))hr=link->SetArguments(L"--startup");
        if(SUCCEEDED(hr))hr=link->SetDescription(L"Start LumaTrail at sign-in");
        if(SUCCEEDED(hr))hr=link->SetWorkingDirectory(exe.substr(0,exe.find_last_of(L"\\/")).c_str());
        if(SUCCEEDED(hr))hr=link->SetIconLocation(exe.c_str(),0);
        if(SUCCEEDED(hr))hr=file->Save(path.c_str(),TRUE);
    }
    if(file)file->Release();
    link->Release();
    if(FAILED(hr))return false;
    if(!enabled && !DeleteFileW(path.c_str()))return false;
    SHChangeNotify(enabled?SHCNE_CREATE:SHCNE_DELETE,SHCNF_PATHW,path.c_str(),nullptr);
    return hasStartup()==enabled;
}

inline bool restoreScheme() {
    return SystemParametersInfoW(SPI_SETCURSORS,0,nullptr,0)!=FALSE;
}
inline std::wstring eventName(DWORD pid) {
    return L"Local\\LumaTrail.Applied."+std::to_wstring(pid);
}
// A second copy sleeps on the desktop process handle. It never restarts
// the app. It reloads the saved theme only if exit skipped normal cleanup.
inline int recoverOnCrash(DWORD pid) {
    HANDLE active=OpenEventW(SYNCHRONIZE,FALSE,eventName(pid).c_str());
    if(!active) return 1;
    HANDLE parent=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    wchar_t filename[MAX_PATH]{};
    DWORD len=MAX_PATH;
    if(parent && QueryFullProcessImageNameW(parent,0,filename,&len) &&
       !_wcsicmp(executable().c_str(),filename) && WaitForSingleObject(parent,INFINITE)==WAIT_OBJECT_0 &&
       WaitForSingleObject(active,0)==WAIT_OBJECT_0) {
        HANDLE lock=CreateMutexW(nullptr,TRUE,mutexName);
        if(lock && GetLastError()!=ERROR_ALREADY_EXISTS) {
            restoreScheme();
            ReleaseMutex(lock);
        }
        if(lock) CloseHandle(lock);
    }
    if(parent)CloseHandle(parent);
    CloseHandle(active);
    return 0;
}
inline bool setCursorImage(DWORD role,HCURSOR image) {
    if(!image)return false;
    if(SetSystemCursor(image,role))return true; // consumes this private cursor
    DestroyCursor(image);
    return false;
}
class Pointer {
    HANDLE flag=nullptr;
    bool installed=false;
    int mode=0;
    bool replace(DWORD role,float radius,int color,bool ring=false) {
        return setCursorImage(role,glow::makeCursor(radius,ring,color));
    }
public:
    void armGuard() {
        auto pid=GetCurrentProcessId();
        flag=CreateEventW(nullptr,TRUE,FALSE,eventName(pid).c_str());
        if(!flag)return;
        auto exe=executable();
        std::wstring cmd=L"\""+exe+L"\" --guard "+std::to_wstring(pid);
        STARTUPINFOW si{}; si.cb=sizeof(si);
        PROCESS_INFORMATION pi{};
        if(CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    ~Pointer() {
        clear();
        if(flag) CloseHandle(flag);
    }
    bool clear() {
        if(!installed)return true;
        if(!restoreScheme())return false;
        installed=false;
        if(flag)ResetEvent(flag);
        return true;
    }
    bool apply(const Settings& settings) {
        if(settings.pointer==2)return clear();
        if(installed && settings.pointer!=mode && !clear()) return false;
        if(flag) SetEvent(flag);
        installed=true; mode=settings.pointer;
        float r=settings.radius();
        if(replace(OCR_NORMAL,r,settings.color) && replace(OCR_HAND,r,settings.color,true) &&
            (!mode || replace(OCR_IBEAM,r,settings.color)))return true;
        clear();
        return false;
    }
};
}
