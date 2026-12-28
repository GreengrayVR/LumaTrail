#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define OEMRESOURCE
#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include "Glow.h"

namespace glow {
inline double milliseconds() {
    static const double k=[] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1000./f.QuadPart; }();
    LARGE_INTEGER n; QueryPerformanceCounter(&n); return n.QuadPart*k;
}
inline BITMAPINFO info(int w,int h) {
    BITMAPINFO bi{};
    auto& v=bi.bmiHeader;
    v.biSize=sizeof(v); v.biWidth=w; v.biHeight=-h; v.biPlanes=1;
    v.biBitCount=32; v.biCompression=BI_RGB;
    return bi;
}
class Dib {
    HBITMAP bitmap=nullptr;
    HGDIOBJ initial=nullptr;
    int width=0,height=0;
    Pixel* pixels=nullptr;
public:
    HDC dc=CreateCompatibleDC(nullptr);
    Dib()=default;
    Dib(const Dib&)=delete;
    Dib& operator=(const Dib&)=delete;
    ~Dib() {
        if(initial) SelectObject(dc,initial);
        if(bitmap) DeleteObject(bitmap);
        if(dc) DeleteDC(dc);
    }
    bool reserve(int w,int h) {
        if(w<=width && h<=height) return true;
        if(!dc || w<1 || h<1 || w>4096 || h>4096) return false;
        w=std::max(width,(w+63)&~63);
        h=std::max(height,(h+63)&~63);
        auto b=info(w,h);
        void* p=nullptr;
        HBITMAP tmp=CreateDIBSection(dc,&b,DIB_RGB_COLORS,&p,nullptr,0);
        if (!tmp) return false;
        HGDIOBJ old=SelectObject(dc,tmp);
        if(!old || old==HGDI_ERROR) { DeleteObject(tmp); return false; }
        if(!initial) initial=old;
        if(bitmap) DeleteObject(bitmap);
        pixels=static_cast<Pixel*>(p);
        bitmap=tmp; width=w; height=h;
        return true;
    }
    Surface area(Rect r) { return {pixels,r.w,r.h,width,r.left,r.top}; }
};
inline constexpr float sizes[]={6.5f,9.5f,14.f,20.5f};
inline constexpr float duration[]={100.f,180.f,285.f,400.f};
inline int cursorSide(float radius) {
    return radius<=7.f ? 32 : (radius<=14.25f ? 64 : (radius<=21.5f ? 96 : 128));
}
inline HCURSOR makeCursor(float radius,bool link,int palette) {
    int n=cursorSide(radius);
    auto b=info(n,n);
    void* buf=nullptr;
    HBITMAP color=CreateDIBSection(nullptr,&b,DIB_RGB_COLORS,&buf,nullptr,0);
    if (!color) return nullptr;
    Surface s{static_cast<Pixel*>(buf),n,n,n};
    s.clear();
    dot(s,n/2,n/2,radius,link,palettes[palette]);
    std::vector<BYTE> mask(n*n/8,0);
    for (int i=0;i<n*n;++i)
        if (!(s.data[i]>>24)) mask[i>>3]|=BYTE(0x80>>(i&7));
    HBITMAP mono=CreateBitmap(n,n,1,1,mask.data());
    ICONINFO ii{};
    ii.xHotspot=ii.yHotspot=n/2; ii.hbmColor=color; ii.hbmMask=mono;
    HCURSOR cursor=mono ? static_cast<HCURSOR>(CreateIconIndirect(&ii)) : nullptr;
    if (mono) DeleteObject(mono);
    DeleteObject(color);
    return cursor;
}
inline DWORD cursorDimension(HCURSOR h, int* hotX=nullptr, int* hotY=nullptr) {
    ICONINFO icon{};
    if(!GetIconInfo(h,&icon)) return 0;
    if(hotX) *hotX=icon.xHotspot;
    if(hotY) *hotY=icon.yHotspot;
    BITMAP bmp{};
    GetObjectW(icon.hbmColor?icon.hbmColor:icon.hbmMask,sizeof(bmp),&bmp);
    if(icon.hbmColor) DeleteObject(icon.hbmColor);
    DeleteObject(icon.hbmMask);
    return bmp.bmWidth;
}
}
