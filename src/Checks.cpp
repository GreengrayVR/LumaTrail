#include "WinGraphics.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <fstream>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")

using namespace glow;

static void check(bool ok,const char* name) {
    if (!ok) {
        std::fprintf(stderr,"FAILED %s (Win32 %lu)\n",name,GetLastError());
        std::exit(1);
    }
}
struct Image {
    std::vector<Pixel> data;
    Surface s;
    Image(int w,int h): data(w*h),s{data.data(),w,h,w} {}
    void save(const wchar_t* name) {
        CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
        Gdiplus::Bitmap bmp(s.width,s.height,s.pitch*4,PixelFormat32bppPARGB,
            reinterpret_cast<BYTE*>(s.data));
        check(bmp.Save(name,&png)==Gdiplus::Ok,"PNG encoding");
    }
};
static Point bend(Point a,Point b,Point c,Point d,float t) {
    auto one=lerp(a,b,t),two=lerp(b,c,t),three=lerp(c,d,t);
    return lerp(lerp(one,two,t),lerp(two,three,t),t);
}
static void cursorArc(History& history, int i, int n, float lifetime) {
    float u=1.f-float(i)/n;
    Point v=bend({151,128},{315,-6},{477,95},{216,307},u);
    history.sample(int(std::round(v.x)),int(std::round(v.y)),i*double(lifetime)/n,lifetime);
}
static void renderExample(const wchar_t* file,float radius,int color,Pixel bg) {
    Image out(500,365);
    History hist;
    Ribbon renderer; renderer.prepare(radius,color);
    std::vector<Point> p;
    for (int i=0;i<=58;i++) cursorArc(hist,i,58,180);
    hist.path(p,180,180,900);
    renderer.draw(out.s,p);
    dot(out.s,151,128,radius,false,palettes[color]);
    for(auto& px:out.data) px=over(px,bg);
    out.save(file);
}
// Irregular integer samples for a tight hook. Render the trail without the
// white system pointer, just as many screen captures record it on Windows.
static void hook(History& history) {
    constexpr int samples[][2]={
        {51,43},{59,42},{67,41},{74,40},{79,40},{84,39},{93,39},{97,39},
        {101,39},{108,39},{112,39},{119,39},{124,38},{129,38},{136,38},
        {141,38},{149,38},{155,39},{161,39},{166,39},{169,40},{176,41},
        {180,43},{186,43},{193,45},{198,47},{204,49},{207,52},{210,57},
        {213,60},{214,63},{214,67},{217,71},{217,75},{217,82},{217,89},
        {217,96},{217,104},{217,110},{217,119},{217,125},{216,131},
        {216,138},{215,143},{212,149},{212,155},{211,160},{208,166},
        {207,171},{204,177},{202,183},{201,186},{197,191},{194,196},
        {190,201},{186,207},{182,212},{176,215},{173,219},{168,222},
        {163,225},{158,227},{151,230},{145,232},{139,234},{135,235},
        {129,236},{122,238},{115,239}};
    for(size_t i=0;i<std::size(samples);i++)
        history.sample(samples[i][0],samples[i][1],180.*i/(std::size(samples)-1),180);
}
static void renderHook(const wchar_t* file,Pixel bg) {
    Image out(292,268);
    History hist; hook(hist);
    Ribbon renderer;renderer.prepare(6.5f*1.25f,0);
    std::vector<Point> p;
    hist.path(p,180,180,940);
    renderer.draw(out.s,p);
    for(auto& px:out.data)px=over(px,bg);
    out.save(file);
}
static void edgeTests(){
    Ribbon renderer; renderer.prepare(6.5f*1.25f,0);
    History diagonal;
    std::vector<Point> path;
    Image frame(200,310);
    auto ideal=[](int y){return 91.f+(y-35)*.09375f;};
    for(int i=0;i<=120;++i) {
        int y=35+i*2;
        int jitter=i%10<5?1:-1;
        diagonal.sample(int(std::round(ideal(y)))+jitter,y,i*3.,360);
    }
    diagonal.path(path,360,360,940);
    renderer.draw(frame.s,path);
    double sum=0;
    for(int y=88;y<232;++y) {
        double weighted=0,alpha=0;
        for(int x=0;x<frame.s.width;++x) {
            unsigned int a=frame.s.row(y)[x]>>24;
            weighted+=a*x;alpha+=a;
        }
        check(alpha>0,"continuous diagonal");
        double error=weighted/alpha-ideal(y);
        sum+=error*error;
    }
    std::printf("Noisy diagonal centerline RMS error = %.4f pixels\n",std::sqrt(sum/144));
    check(sum/144<.04,"smooth small-dot diagonal");
    // Check very short strokes, stationary fades and sharp turnarounds.
    for(int length:{100,180,285,400}) {
        History h;
        for(int i=0;i<480;i++) {
            int x=26+std::abs((i%104)-52),y=35+(i/8);
            h.sample(x,y,2.*i,float(length));
            h.path(path,2.*i,float(length),240);
            if(!i)continue;
            check(!path.empty() && path[0].x==x && path[0].y==y,"exact live endpoint");
            float last=0;
            for(auto p:path) {
                check(p.t>=last && p.t<=1 && std::isfinite(p.x) && std::isfinite(p.y),"finite monotone taper");
                last=p.t;
            }
        }
    }
    // The narrow test surface crops the curve on all sides. Verify that
    // vector writes never run past either end of a row.
    constexpr int stride=64,n=17,h=23;
    for(int width=1;width<52;++width) {
        std::vector<Pixel> data(stride*(h+2),0x01010101);
        Surface crop{data.data()+stride+4,width,h,stride,50,n};
        crop.clear();
        renderer.draw(crop,{{47,-8,0},{60,32,.2f},{95,28,.4f},{107,50,.9f}});
        for(int i=0;i<int(data.size());i++) {
            int x=i%stride-4,y=i/stride-1;
            if(x<0 || x>=width || y<0 || y>=h)check(data[i]==0x01010101,"frame buffer boundary");
        }
    }
}
static void makeIcon() {
    constexpr int n=384;
    Image high(n,n);
    std::vector<Point> p;
    for(int i=0;i<=120;i++) {
        float t=i/120.f;
        Point v=bend({.299f,.46f},{.784f,-.062f},{1.07f,.562f},{.388f,.891f},t);
        p.push_back({v.x*n,v.y*n,t});
    }
    Ribbon renderer; renderer.prepare(.153f*n,0);
    renderer.draw(high.s,p);
    dot(high.s,int(.299f*n),int(.46f*n),.167f*n,false,violet);
    for(int y=0;y<n;y++) for(int x=0;x<n;x++) {
        float a=std::max(std::abs((x+.5f)/n-.5f)-.248f,0.f);
        float b=std::max(std::abs((y+.5f)/n-.5f)-.248f,0.f);
        float r=std::sqrt(a*a+b*b);
        float v=smooth(.228f,.247f,r);
        Pixel bg=rgba(mix(mix({45,27,85},{13,12,31},float(y)/n),{100,86,147},v*.49f),1);
        high.data[y*n+x]= r<.248f ? over(high.data[y*n+x],bg) : 0;
    }
    high.save(L"icon-large.png");
    const int dims[]={16,20,24,32,40,48,64,96,128};
    constexpr int count=int(std::size(dims));
    std::ofstream f("LumaTrail.ico",std::ios::binary);
    auto put=[&](int i,int nBytes){for(int k=0;k<nBytes;++k)f.put(char((i>>(8*k))&255));};
    put(0,2);put(1,2);put(count,2);
    int offset=6+16*count;
    for (int d:dims) {
        int size=40+4*d*d+((d+31)/32)*4*d;
        put(d,1);put(d,1);put(0,2);put(1,2);put(32,2);put(size,4);put(offset,4);
        offset+=size;
    }
    for(int d:dims) {
        put(40,4);put(d,4);put(2*d,4);put(1,2);put(32,2);
        for(int j=0;j<6;j++)put(0,4);
        Image tile(d,d);
        constexpr int level=12;
        for(int y=d-1;y>=0;y--) for(int x=0;x<d;++x) {
            int r=0,g=0,b=0,a=0;
            for(int sy=0;sy<level;++sy) for(int sx=0;sx<level;++sx) {
                int i=int((x+(sx+.5f)/level)*n/d),j=int((y+(sy+.5f)/level)*n/d);
                auto px=high.data[j*n+i];
                r+=(px>>16)&255;g+=(px>>8)&255;b+=px&255;a+=px>>24;
            }
            RGB rgb=a ? RGB{255.f*r/a,255.f*g/a,255.f*b/a} : RGB{};
            float alpha=a/(255.f*level*level);
            tile.data[y*d+x]=rgba(rgb,alpha);
            put(int(rgb.b+.5f),1);put(int(rgb.g+.5f),1);put(int(rgb.r+.5f),1);put(int(alpha*255+.5f),1);
        }
        if(d==16)tile.save(L"tray.png");
        for(int j=0;j<((d+31)/32)*4*d;++j)put(0,1);
    }
    check(f.good() && int(f.tellp())==offset,"icon layout");
}
// Read the native image back through Windows, without replacing a real
// system cursor. Exercise all four directions and a negative monitor origin.
static void startCursorTests() {
    Ribbon ribbon;
    Dib readback;
    for(int theme=0;theme<3;++theme) {
        float r=sizes[theme==2?3:theme];
        ribbon.prepare(r,theme);
        for(int dx:{-1,1})for(int dy:{-1,1}) {
            const int x=-120,y=450;
            bool link=dy<0;
            std::vector<Point> path;
            for(int i=0;i<=40;++i) {
                float t=i/40.f;
                path.push_back({x+dx*310*t,y+dy*176*t*t,t});
            }
            auto cur=makeCursor(r,link,theme,x,y,&ribbon,path);
            ICONINFO ii{};
            check(cur && GetIconInfo(cur,&ii),"native Start cursor");
            BITMAP bmp{};
            check(GetObjectW(ii.hbmColor,sizeof(bmp),&bmp)!=0,"native Start bitmap");
            DeleteObject(ii.hbmColor); DeleteObject(ii.hbmMask);
            int w=bmp.bmWidth,h=bmp.bmHeight,cx=ii.xHotspot,cy=ii.yHotspot;
            check(w>310 && h>176 && w%16==0 && cx>=0 && cy>=0 && cx<w && cy<h,
                  "Start cursor includes the path");
            check(readback.reserve(w,h),"cursor readback allocation");
            auto s=readback.area({0,0,w,h});s.clear();
            check(DrawIconEx(readback.dc,0,0,cur,w,h,0,nullptr,DI_NORMAL)!=FALSE,"cursor compositing");
            GdiFlush();
            check((s.row(cy)[cx]&0xffffff)==(rgba(palettes[theme].tint,1)&0xffffff),
                  "white dot centered on native Start hotspot");
            int tx=cx+dx*155,ty=cy+dy*44;
            check(tx>=0 && tx<w && ty>=0 && ty<h && (s.row(ty)[tx]>>24)>210,
                  "ribbon follows pointer-relative coordinates");
            check(s.row(0)[0]==0 && s.row(h-1)[w-1]==0,"transparent cursor background");
            DestroyCursor(cur);
        }
    }
    std::puts("Start cursor checks passed for 12 curved paths.");
}
static void tests() {
    History h;
    h.sample(20,30,0,180); h.sample(22,32,4,180);
    check(h.active(),"movement");
    h.sample(22,32,186,180);
    check(!h.active(),"idle expiration");
    h.sample(500,33,189,180);
    check(!h.active(),"jump rejection");
    h.sample(470,33,192,180);
    h.sample(450,33,195,180);
    std::vector<Point> p;
    h.path(p,195,180,40);
    check(p.size()>=2 && p.front().x==450 && p.front().y==33 && p.back().x==490,"exact tip and length clipping");
    Point tip{};
    check(h.connector(tip,195,7,10) && tip.x<450 && tip.x>=447 && tip.y==33,"fast swipe stays under cursor rim");
    check(!h.connector(tip,206,7,10),"no lead when stopped");
    h.sample(462,33,198,180);
    check(!h.connector(tip,198,7,10),"no lead on reversal");
    for (auto r:sizes) {
        auto c=makeCursor(r,false,0); int x=0,y=0;
        int side=int(cursorDimension(c,&x,&y));
        check(c && side==cursorSide(r) && x==side/2 && y==x,"cursor hotspot");
        DestroyCursor(c);
    }
    Ribbon renderer; renderer.prepare(9.5f,0);
    Dib img;
    // Coordinates from a 1000 Hz source, crossing x=0 on the virtual desktop.
    History loop;
    std::vector<double> costs;
    for(int i=0;i<3400;i++) {
        loop.sample(int(325*std::cos(i*.012)),int(230*std::sin(i*.012)),i,180);
        if(i<200 || i%5)continue;
        double t=milliseconds();
        loop.path(p,i,180,930);
        Rect box=renderer.bounds(p);
        check(img.reserve(box.w,box.h),"DIB allocation");
        auto canvas=img.area(box);
        canvas.clear();renderer.draw(canvas,p);
        costs.push_back(milliseconds()-t);
        int x=int(p.front().x),y=int(p.front().y);
        check((canvas.row(y)[x-box.left]>>24)>235,"trail coverage");
    }
    std::sort(costs.begin(),costs.end());
    std::printf("Renderer checks passed. %zu moving frames, 1080p path, median %.3f ms, p95 %.3f ms (CPU drawing only).\n",
        costs.size(),costs[costs.size()/2],costs[costs.size()*95/100]);
}
int wmain() {
    Gdiplus::GdiplusStartupInput startup;
    ULONG_PTR token;
    check(Gdiplus::GdiplusStartup(&token,&startup,nullptr)==Gdiplus::Ok,"GDI+");
    tests(); edgeTests(); startCursorTests(); makeIcon();
    renderHook(L"Hook.png",0xfffdfefe);
    renderHook(L"Hook-dark.png",0xff101012);
    renderExample(L"Preview.png",6.5f*1.25f,0,0xff101012);
    renderExample(L"large.png",20.5f,0,0xff101010);
    renderExample(L"light.png",9.5f,0,0xfff7f6fb);
    Gdiplus::GdiplusShutdown(token);
    return 0;
}
