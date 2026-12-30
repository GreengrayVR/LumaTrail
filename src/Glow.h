#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <vector>
#include <emmintrin.h>

namespace glow {
using Pixel = std::uint32_t;  // BGRA, premultiplied

inline float unit(float v) { return std::clamp(v, 0.f, 1.f); }
inline float smooth(float a, float b, float v) {
    float t = unit((v-a)/(b-a));
    return t*t*(3-2*t);
}
struct RGB { float r,g,b; };
inline RGB mix(RGB a, RGB b, float f) {
    return {a.r+(b.r-a.r)*f, a.g+(b.g-a.g)*f, a.b+(b.b-a.b)*f};
}
inline Pixel rgba(RGB c, float a) {
    a = unit(a);
    return (Pixel(255*a+.5f)<<24) | (Pixel(c.r*a+.5f)<<16) |
           (Pixel(c.g*a+.5f)<<8) | Pixel(c.b*a+.5f);
}
inline Pixel over(Pixel src, Pixel dst) {
    unsigned a = 255 - (src>>24);
    auto mul = [a](Pixel s) { return (((s & 255) * a + 127) / 255); };
    return src + (mul(dst>>24)<<24) + (mul(dst>>16)<<16) + (mul(dst>>8)<<8) + mul(dst);
}

// The Windows cursor and the fading ribbon use the same edge and halo colors.
struct Palette { RGB start, mid, end, edge, halo, tint; };
inline constexpr Palette violet = {
    {194,49,255},{153,29,254},{43,43,251},{45,47,255},{156,50,255},{255,248,255}
};
inline constexpr Palette aqua = {
    {55,252,247},{12,192,255},{25,69,244},{16,85,255},{14,174,255},{241,255,255}
};
inline constexpr Palette rose = {
    {255,130,116},{255,43,147},{154,34,254},{191,27,235},{248,49,141},{255,249,245}
};
inline constexpr Palette palettes[] = {violet, aqua, rose};

inline Pixel dotPixel(float dx, float dy, float r, bool link, const Palette& p) {
    const float d = std::sqrt(dx*dx + dy*dy);
    const float u = d/r;
    const float aa = 0.65f + .026f*r;
    const float edge = std::max(1.35f, .135f*r);
    float halo = std::max(0.f, u-1.f);
    Pixel out = rgba(p.halo, .78f*std::exp(-3.45f*halo*halo) * (1-smooth(1.7f,2.19f,u)));
    const RGB rim = mix(p.halo, {38,16,107}, .30f);
    out = over(rgba(rim, .87f*(1-smooth(r+edge-aa,r+edge+aa,d))),out);
    if (link) {
        out = over(rgba(p.tint,1-smooth(r-aa,r+aa,d)),out);
        out = over(rgba(p.mid,1-smooth(.82f*r-aa,.82f*r+aa,d)),out);
        r *= .61f;
    }
    RGB core = mix(p.tint, mix(p.tint,p.start,.20f), smooth(.65f,1.f,d/r));
    return over(rgba(core, 1-smooth(r-aa,r+aa,d)),out);
}

struct Surface {
    Pixel* data;
    int width, height, pitch;
    int left=0, top=0;
    Pixel* row(int y) const { return data + (y-top)*pitch; }
    void clear() const {
        if (width==pitch) std::fill_n(data, width*height, 0u);
        else for (int i=0;i<height;i++) std::fill_n(data+i*pitch,width,0u);
    }
};
inline void dot(Surface s, int x, int y, float r, bool link, const Palette& p) {
    const int m = int(std::ceil(2.2f*r))+1;
    for(int j=std::max(y-m,s.top);j<=std::min(y+m,s.top+s.height-1);j++)
        for(int i=std::max(x-m,s.left);i<=std::min(x+m,s.left+s.width-1);i++) {
            Pixel& d = s.row(j)[i-s.left];
            d = over(dotPixel(float(i-x),float(j-y),r,link,p),d);
        }
}

struct Sample { int x,y; double ms; };
struct Point { float x,y,t; };  // t increases from 0 at the head to 1 at the tail.
inline Point lerp(Point a, Point b, float f) {
    return {a.x+(b.x-a.x)*f, a.y+(b.y-a.y)*f, a.t+(b.t-a.t)*f};
}
inline float dist(Point a, Point b) {
    float dx=b.x-a.x,dy=b.y-a.y;
    return std::sqrt(dx*dx+dy*dy);
}
struct Rect { int left,top,w,h; };

class History {
    std::deque<Sample> points;
    struct Knot { Point point; float length; };
    std::vector<Knot> knots;
    std::vector<Point> uniform, filtered;
    static Point reflect(Point end,Point p) {
        return {2*end.x-p.x,2*end.y-p.y,2*end.t-p.t};
    }
    // Filter symmetrically in distance, so a burst of input packets does
    // not suddenly change the amount of smoothing. Mirror the samples at
    // both ends to preserve the live tip and tail exactly.
    void smoothPath(int count,float length) {
        uniform.resize(count+1);filtered.resize(count+1);
        const float step=length/count;
        uniform[0]=knots.front().point;
        uniform[count]=knots.back().point;
        int segment=1;
        for(int i=1;i<count;i++) {
            float s=i*step;
            while(segment+1<int(knots.size()) && knots[segment].length<s)++segment;
            const auto& a=knots[segment-1];const auto& b=knots[segment];
            float u=unit((s-a.length)/std::max(.0001f,b.length-a.length));
            Point q=lerp(a.point,b.point,u);
            // The time envelope still controls expiry. Distance evens out the
            // width through speed changes and irregular sample intervals.
            float ramp=uniform[0].t+(uniform[count].t-uniform[0].t)*i/count;
            q.t+=(ramp-q.t)*.68f;
            uniform[i]=q;
        }
        const float width=std::min(36.f,length*.46f)/step;
        float weights[32]{};
        int taps=std::min(31,int(width));
        float norm=1;
        for(int j=1;j<=taps;j++) {
            float r=j/width;
            float k=1-r*r;
            weights[j]=k*k*k;
            norm+=2*weights[j];
        }
        filtered[0]=uniform[0];filtered[count]=uniform[count];
        for(int i=1;i<count;i++) {
            Point c=uniform[i],delta{};
            for(int j=1;j<=taps;j++) {
                Point a=i<j?reflect(uniform[0],uniform[j-i]):uniform[i-j];
                Point b=i+j>count?reflect(uniform[count],uniform[2*count-i-j]):uniform[i+j];
                delta.x+=(a.x+b.x-2*c.x)*weights[j];
                delta.y+=(a.y+b.y-2*c.y)*weights[j];
                delta.t+=(a.t+b.t-2*c.t)*weights[j];
            }
            filtered[i]={c.x+delta.x/norm,c.y+delta.y/norm,
                         std::clamp(c.t+delta.t/norm,filtered[i-1].t,uniform[count].t)};
        }
    }
    // Keep short segments on bends. Merge nearly straight runs only when
    // the chord stays within a small fraction of a pixel of the curve.
    bool straight(int i,int k) const {
        Point a=filtered[i],b=filtered[k];
        float dx=b.x-a.x,dy=b.y-a.y,len2=dx*dx+dy*dy;
        for(int j=i+1;j<k;j++) {
            const Point& m=filtered[j];
            float x=m.x-a.x,y=m.y-a.y;
            float cross=dx*y-dy*x,dot=dx*x+dy*y;
            if(dot<0 || dot>len2 || cross*cross>.0012f*len2 || len2<.0001f ||
               std::abs((m.t-a.t)*len2-(b.t-a.t)*dot)>.002f*len2)return false;
        }
        return true;
    }
public:
    void reset() { points.clear(); }
    bool active() const { return points.size()>1; }
    void sample(int x, int y, double now, float ms) {
        if (points.empty()) { points.push_back({x,y,now}); return; }
        auto& last = points.back();
        if (x!=last.x || y!=last.y) {
            const int dx=x-last.x, dy=y-last.y;
            // A warp, monitor switch or long scheduling pause should not draw
            // an old chord across the desktop.
            if (std::abs(dx)>440 || std::abs(dy)>440 || now-last.ms>120) {
                points.clear();
            } else if (points.size()>=2 && now-points[points.size()-2].ms<2.0) {
                points.pop_back(); // Bound sampling work on high-polling-rate mice.
            } else if (points.size()==1) {
                last.ms = std::max(last.ms,now-7.);
            }
            points.push_back({x,y,now});
        } else if (points.size()==1) last.ms=now;
        while (points.size()>1 && points[1].ms<=now-ms) points.pop_front();
        if (points.size()==1) points.front().ms=now;
    }

    // A hardware cursor can already be on the next scanout when DWM shows
    // the previous frame. On a fast, steady swipe only, extend a short part
    // of the colored ribbon beneath it. Never extrapolate the white dot.
    bool connector(Point& tip,double now,float frameMs,float radius) const {
        if(points.size()<3)return false;
        const auto& cur=points.back();
        const auto& last=points[points.size()-2];
        const float age=float(now-cur.ms);
        if(age>8.f || cur.ms-last.ms>12.)return false;
        int k=int(points.size())-3;
        while(k>0 && cur.ms-points[k].ms<7.)--k;
        const auto& past=points[k];
        float dt=float(cur.ms-past.ms);
        if(dt<2.f || dt>24.f)return false;
        float dx=float(cur.x-past.x),dy=float(cur.y-past.y);
        float span=std::sqrt(dx*dx+dy*dy);
        if(span<5.f)return false;
        float vx=float(cur.x-last.x),vy=float(cur.y-last.y);
        if(dx*vx+dy*vy < .65f*span*std::sqrt(vx*vx+vy*vy))return false;
        // Keep the extension inside the dot and its rim, including on
        // frames where Windows already displays both surfaces together.
        const float lead=std::min(.30f*radius,.5f*frameMs*span/dt-.38f*radius)*(1-smooth(3,8,age));
        if(lead<=0.f)return false;
        tip={cur.x+dx*lead/span,cur.y+dy*lead/span,0};
        return true;
    }
    void path(std::vector<Point>& out, double now, float ms, float maxLength) {
        out.clear();
        if (!active() || maxLength<=0) return;
        const float start = float((now-points.back().ms)/ms);
        if (start>=1) return;
        Point head{float(points.back().x),float(points.back().y),std::max(0.f,start)};
        knots.clear();
        knots.push_back({head,0});
        float length=0;
        Point prev=head;
        for (int k=int(points.size())-2;k>=0;k--) {
            Point q{float(points[k].x),float(points[k].y),float((now-points[k].ms)/ms)};
            float span=dist(prev,q);
            if(span<.0001f)continue;
            float f=std::min(1.f,(maxLength-length)/span);
            if(q.t>1)f=std::min(f,(1-prev.t)/std::max(1.e-6f,q.t-prev.t));
            if(f<=0)break;
            length+=span*f;
            q=lerp(prev,q,f);
            knots.push_back({q,length});
            prev=q;
            if(f<1 || length>=maxLength || q.t>=1)break;
        }
        if(length<.001f) { out.push_back(head);return; }
        const int count=std::max(1,int(std::ceil(length*.5f)));
        smoothPath(count,length);
        out.push_back(head);
        for(int i=0;i<count;) {
            int k=i+1;
            while(k<std::min(i+7,count) && straight(i,k+1))++k;
            Point q=filtered[k];
            q.t=unit(std::max(q.t,length/maxLength*(float(k)/count)));
            out.push_back(q);i=k;
        }
    }
};

// Evaluate the distance to each continuous segment at the actual pixel
// centers. This avoids a chain of quantized circles, even on slow diagonals.
// The prefiltered profile contains premultiplied color and coverage.
class Ribbon {
    static constexpr int ages=512, bins=1024;
    std::vector<Pixel> table;
    float radius=0,limit=0,scale=0;
    int color=-1;
    float stroke(float t) const { return radius*(1.f-t)*(.86f+.33f*t); }
    Pixel shade(float t,float d) const {
        const auto& p=palettes[color];
        float w=stroke(t);
        float soft=1.24f+.071f*radius;
        float edge=std::min(w*.54f,.52f+.126f*radius*(1-.48f*t));
        float visible=(1-smooth(.73f,1.f,t))*(.985f-.053f*t);
        // Accumulate coverage from both sides for a smooth subpixel tail.
        auto coverage=[&](float extent,float aa) {
            return smooth(-aa,aa,d+extent)-smooth(-aa,aa,d-extent);
        };
        float h=std::max(0.f,d-w)/(.8f+radius*.50f);
        float glow=.245f*std::exp(-1.95f*h*h)*unit(w);
        float core=coverage(w,soft);
        float inner=coverage(w-edge,soft*1.1f);
        RGB body=mix(mix(p.start,p.mid,smooth(0,.49f,t)),p.end,smooth(.57f,.98f,t));
        RGB edgeColor=mix(p.edge,p.end,t);
        RGB c=mix(mix(p.halo,edgeColor,.48f),edgeColor,core);
        return rgba(mix(c,body,inner),visible*(core+(1-core)*glow));
    }
    void segment(const Surface& s,Point a,Point b) const {
        float dx=b.x-a.x,dy=b.y-a.y;
        float inv=1.f/std::max(.000001f,dx*dx+dy*dy);
        float reach=stroke(std::min(a.t,b.t))+radius*.86f+1.75f;
        int x0=std::max(s.left,int(std::ceil(std::min(a.x,b.x)-reach)));
        int x1=std::min(s.left+s.width-1,int(std::floor(std::max(a.x,b.x)+reach)));
        int y0=std::max(s.top,int(std::ceil(std::min(a.y,b.y)-reach)));
        int y1=std::min(s.top+s.height-1,int(std::floor(std::max(a.y,b.y)+reach)));
        if(x1<x0 || y1<y0)return;
        int count=x1-x0+1;
        // On Windows x64 SSE2 is always available. Work in groups of four.
        const __m128 vx=_mm_set1_ps(dx),vy=_mm_set1_ps(dy),zero=_mm_setzero_ps();
        const __m128 projX=_mm_set1_ps(dx*inv),one=_mm_set1_ps(1);
        const __m128 base=_mm_set1_ps(unit(a.t)*(ages-1));
        const __m128 slope=_mm_set1_ps((unit(b.t)-unit(a.t))*(ages-1));
        const __m128 scaleD=_mm_set1_ps(scale),maxD=_mm_set1_ps(float(bins-1));
        const __m128 xFirst=_mm_add_ps(_mm_set1_ps(x0-a.x),_mm_setr_ps(0,1,2,3));
        for(int y=y0;y<=y1;++y) {
            Pixel* dst=s.row(y)+(x0-s.left);
            __m128 rx=xFirst,ry=_mm_set1_ps(y-a.y);
            __m128 projY=_mm_set1_ps((y-a.y)*dy*inv);
            for(int i=0;i<count;i+=4,rx=_mm_add_ps(rx,_mm_set1_ps(4))) {
                __m128 u=_mm_min_ps(one,_mm_max_ps(zero,_mm_add_ps(_mm_mul_ps(rx,projX),projY)));
                __m128 ex=_mm_sub_ps(rx,_mm_mul_ps(u,vx));
                __m128 ey=_mm_sub_ps(ry,_mm_mul_ps(u,vy));
                __m128 dd=_mm_add_ps(_mm_mul_ps(ex,ex),_mm_mul_ps(ey,ey));
                if(!_mm_movemask_ps(_mm_cmplt_ps(dd,_mm_set1_ps(reach*reach))))continue;
                __m128i age=_mm_cvtps_epi32(_mm_add_ps(base,_mm_mul_ps(u,slope)));
                __m128i col=_mm_cvtps_epi32(_mm_min_ps(maxD,_mm_mul_ps(_mm_sqrt_ps(dd),scaleD)));
                __m128i index=_mm_add_epi32(_mm_slli_epi32(age,10),col);
                alignas(16) int idx[4];
                _mm_store_si128(reinterpret_cast<__m128i*>(idx),index);
                if(i+4<=count) {
                    auto src=_mm_setr_epi32(table[idx[0]],table[idx[1]],table[idx[2]],table[idx[3]]);
                    auto dest=_mm_loadu_si128(reinterpret_cast<const __m128i*>(dst+i));
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst+i),_mm_max_epu8(src,dest));
                } else for(int k=0;i+k<count;++k) {
                    dst[i+k]=_mm_cvtsi128_si32(_mm_max_epu8(_mm_cvtsi32_si128(dst[i+k]),
                                                           _mm_cvtsi32_si128(table[idx[k]])));
                }
            }
        }
    }
public:
    void prepare(float r,int palette) {
        if(color==palette && radius==r)return;
        color=palette;radius=r;
        limit=std::ceil(1.72f*r+2.5f);
        scale=(bins-1)/limit;
        table.resize(ages*bins);
        for(int y=0;y<ages;y++)
            for(int i=0;i<bins;i++)
                table[y*bins+i]=shade(float(y)/(ages-1),i/scale);
    }
    Rect bounds(const std::vector<Point>& path) const {
        if (path.empty()) return {};
        float l=path[0].x,r=l,t=path[0].y,b=t;
        for(auto a:path) {
            l=std::min(l,a.x);r=std::max(r,a.x);
            t=std::min(t,a.y);b=std::max(b,a.y);
        }
        int pad=int(limit)+2;
        return {int(std::floor(l))-pad,int(std::floor(t))-pad,
            int(std::ceil(r-l))+2*pad+1,int(std::ceil(b-t))+2*pad+1};
    }
    void draw(Surface s,const std::vector<Point>& path) const {
        if(path.size()==1)segment(s,path[0],path[0]);
        for(size_t i=1;i<path.size();i++) {
            Point a=path[i-1], b=path[i];
            segment(s,a,b);
        }
    }
};
}
