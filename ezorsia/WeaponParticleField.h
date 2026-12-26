#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

// The continuous GRAVITY emitters in Effect/particle.img use seconds,
// degrees and ARGB colors. Composite a whole emitter into one additive
// surface so a 500-dot effect doesn't create 500 Gr2D layers per avatar.
namespace WeaponParticleField {
using Pixel = std::uint32_t;
constexpr float Radians = 0.01745329252f;
inline float Clamp(float x, float hi) { return (std::max)(0.f,(std::min)(hi,x)); }
inline float Mix(float a,float b,float t) { return a+(b-a)*t; }
struct Range { float value=0, variation=0; };
struct Color { float r,g,b,a; };
struct Parameters {
    int count=0;
    Range angle,life,speed,x,y,radial,tangent,startSize,endSize,startSpin,endSpin;
    float gravityX=0,gravityY=0,deltaTime=1;
    Pixel startColor=0,endColor=0,startVar=0,endVar=0;
    float point0=0,point1=0,alpha0=0,alpha1=0;
};
struct Dot {
    float x,y,vx,vy,radial,tangent,age,life,size0,size1,spin0,spin1;
    Color start,end;
};
struct Texture {
    int width=0,height=0;
    std::vector<Pixel> pixels;
    // Store premultiplied source RGB for filtering across transparent borders.
    static Pixel Premultiply(Pixel p) {
        const auto a=p>>24;
        return ((((p>>16)&255)*a+127)/255<<16) |
               ((((p>>8)&255)*a+127)/255<<8) | ((p&255)*a+127)/255;
    }
    static Pixel Interpolate(Pixel a,Pixel b,unsigned t) {
        const unsigned rb=0xff00ff,g=0xff00;
        return ((((a&rb)*(256-t)+(b&rb)*t)>>8)&rb) | ((((a&g)*(256-t)+(b&g)*t)>>8)&g);
    }
    // Fixed-point increments along a scan line keep the inner loop integer.
    Pixel Sample(unsigned x,unsigned y) const {
        const int ix=x>>16,iy=y>>16;
        if(ix>=width || iy>=height)return 0;
        const auto* row=pixels.data()+iy*width;
        const auto* next=iy+1<height?row+width:row;
        const int right=ix+1<width?ix+1:ix;
        const auto fx=(x>>8)&255;
        return Interpolate(Interpolate(row[ix],row[right],fx),Interpolate(next[ix],next[right],fx),(y>>8)&255);
    }
};
struct Field {
    Parameters p;
    Texture texture;
    int width=0,height=0,cx=0,cy=0;
    std::vector<Pixel> pixels;
    std::vector<Dot> dots;
    std::minstd_rand rng;
    float credit=0;

    float Random(float center,float variation) {
        return variation ? center+variation*(float(rng())*(2.f/2147483647.f)-1.f) : center;
    }
    float Random(Range r) {return Random(r.value,r.variation);}
    Color Tint(Pixel color,Pixel variation) {
        auto channel=[&](int n){return Clamp(Random(float((color>>n)&255),float((variation>>n)&255)),255);};
        return {channel(16),channel(8),channel(0),channel(24)};
    }
    Dot Spawn() {
        float angle=Random(p.angle)*Radians,speed=Random(p.speed);
        // Positive launch angles point up. WZ gravity and anchors are
        // already expressed in screen coordinates.
        return {Random(p.x),Random(p.y),std::cos(angle)*speed,-std::sin(angle)*speed,
            Random(p.radial),Random(p.tangent),0,(std::max)(.01f,Random(p.life)),
            Clamp(Random(p.startSize),256),Clamp(Random(p.endSize),256),
            Random(p.startSpin)*Radians,Random(p.endSpin)*Radians,
            Tint(p.startColor,p.startVar),Tint(p.endColor,p.endVar)};
    }
    void Move(Dot& d,float seconds) const {
        float ax=p.gravityX,ay=p.gravityY;
        const float len2=d.x*d.x+d.y*d.y;
        if(len2>.00001f && (d.radial || d.tangent)) {
            const float k=1.f/std::sqrt(len2);
            ax+=(d.x*d.radial-d.y*d.tangent)*k;
            ay+=(d.y*d.radial+d.x*d.tangent)*k;
        }
        d.x+=(d.vx+.5f*ax*seconds)*seconds;
        d.y+=(d.vy+.5f*ay*seconds)*seconds;
        d.vx+=ax*seconds;d.vy+=ay*seconds;d.age+=seconds;
    }
    void Initialize(unsigned seed) {
        rng.seed(seed);
        const float life=p.life.value+std::abs(p.life.variation);
        auto magnitude=[](Range r){return std::abs(r.value)+std::abs(r.variation);};
        const float margin=2+.71f*(std::max)(magnitude(p.startSize),magnitude(p.endSize))
            +life*magnitude(p.speed)+.5f*life*life*(magnitude(p.radial)+magnitude(p.tangent));
        auto extent=[&](float position,float gravity) {
            return int(std::ceil(Clamp(margin+position+.5f*life*life*(std::max)(gravity,0.f),512.f)));
        };
        cx=extent(magnitude(p.x),-p.gravityX);cy=extent(magnitude(p.y),-p.gravityY);
        width=cx+extent(magnitude(p.x),p.gravityX);
        height=cy+extent(magnitude(p.y),p.gravityY);
        pixels.resize(width*height);
        dots.reserve(p.count);
        // Start a persistent aura in steady state. Seeding past emissions avoids
        // a 20-second wait every time a long-lived dust cloud reappears.
        const float interval=p.life.value/p.count;
        for(int i=0;i<4*p.count && i*interval<life && int(dots.size())<p.count;++i) {
            auto d=Spawn();
            float age=i*interval;
            if(age>=d.life)continue;
            while(age>.1f){Move(d,.1f);age-=.1f;}
            Move(d,age);dots.push_back(d);
        }
    }
    void Advance(float dt) {
        dt*=p.deltaTime;
        for(auto& d:dots)Move(d,dt);
        dots.erase(std::remove_if(dots.begin(),dots.end(),[](const Dot& d){return d.age>=d.life;}),dots.end());
        credit+=dt*p.count/p.life.value;
        const int n=(std::min)(int(credit),p.count-int(dots.size()));
        credit-=std::floor(credit);
        for(int i=0;i<n;++i) {
            auto d=Spawn();Move(d,(i+.5f)*dt/n);
            if(d.age<d.life)dots.push_back(d);
        }
    }
    float Alpha(const Dot& d,float t) const {
        if(p.point0>0 && p.point0<=p.point1 && p.point1<1) {
            if(t<p.point0)return Mix(d.start.a,p.alpha0,t/p.point0);
            if(t<p.point1)return Mix(p.alpha0,p.alpha1,(t-p.point0)/(p.point1-p.point0));
            return Mix(p.alpha1,d.end.a,(t-p.point1)/(1-p.point1));
        }
        return Mix(d.start.a,d.end.a,t);
    }
    void Draw(const Dot& d) {
        const float t=d.age/d.life,size=Mix(d.size0,d.size1,t),opacity=Alpha(d,t);
        if(size<.5f || opacity<=0)return;
        const float spin=Mix(d.spin0,d.spin1,t),c=std::cos(spin),s=std::sin(spin);
        const float mx=cx+d.x,my=cy+d.y,radius=.5f*size*(std::abs(c)+std::abs(s));
        const int left=(std::max)(0,int(mx-radius)),right=(std::min)(width,int(mx+radius+1));
        const int top=(std::max)(0,int(my-radius)),bottom=(std::min)(height,int(my+radius+1));
        if(left>=right || top>=bottom)return;
        const float sx=texture.width*65536.f/size,sy=texture.height*65536.f/size;
        const int du=int(c*sx),dv=int(-s*sy);
        const float gain=opacity*(256.f/(255.f*255.f));
        const unsigned r=unsigned(Mix(d.start.r,d.end.r,t)*gain+.5f);
        const unsigned g=unsigned(Mix(d.start.g,d.end.g,t)*gain+.5f);
        const unsigned b=unsigned(Mix(d.start.b,d.end.b,t)*gain+.5f);
        for(int y=top;y<bottom;++y) {
            const float dx=left+.5f-mx,dy=y+.5f-my;
            int u=int((dx*c+dy*s+size*.5f)*sx),v=int((dy*c-dx*s+size*.5f)*sy);
            for(int x=left;x<right;++x,u+=du,v+=dv) {
                const Pixel texel=texture.Sample(u,v);
                if(!texel)continue;
                Pixel& dst=pixels[y*width+x];
                auto add=[&](int shift,unsigned tint) {
                    return (std::min)(255u,((dst>>shift)&255)+((((texel>>shift)&255)*tint+128)>>8))<<shift;
                };
                dst=0xff000000u | add(16,r) | add(8,g) | add(0,b);
            }
        }
    }
    void Paint() {
        std::fill(pixels.begin(),pixels.end(),0);
        for(const auto& d:dots)Draw(d);
    }
};
}
