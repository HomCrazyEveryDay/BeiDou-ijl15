#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <stdexcept>
#include <vector>

// Bounded, native-independent simulation and sprite art. Coordinates are map
// coordinates; UI exclusion hides drawing without stopping particle motion.
namespace WeatherParticles {
constexpr float Pi=3.14159265359f;
inline float Clamp(float n,float lo,float hi){return (std::max)(lo,(std::min)(hi,n));}
struct Rect {
    float left=0,top=0,right=0,bottom=0;
    float Width()const{return right-left;} float Height()const{return bottom-top;}
    bool Valid()const{return Width()>0&&Height()>0;}
    bool Contains(Rect r)const{return r.left>=left&&r.top>=top&&r.right<=right&&r.bottom<=bottom;}
    bool Overlaps(Rect r)const{return left<r.right&&right>r.left&&top<r.bottom&&bottom>r.top;}
};
inline Rect Intersect(Rect a,Rect b){return {(std::max)(a.left,b.left),(std::max)(a.top,b.top),(std::min)(a.right,b.right),(std::min)(a.bottom,b.bottom)};}
inline bool Rain(int sky){return sky==1||sky==4;}
inline bool Snow(int sky){return sky==2||sky==5;}
inline int Count(int sky,Rect r) {
    if(!r.Valid()||sky<1||sky>8||sky==3)return 0;
    const int reference=sky==1?180:sky==2?112:sky==4?224:sky==5?242:sky==6?34:sky==7?46:156;
    const int maximum=Rain(sky)?360:sky==5?400:Snow(sky)?240:sky==8?280:90;
    return int(Clamp(r.Width()*r.Height()*reference/(800.f*450),12.f,float(maximum)));
}
struct Rng {
    uint32_t state=1;
    explicit Rng(uint32_t seed=1):state(seed?seed:1){}
    uint32_t Next(){state^=state<<13;state^=state>>17;state^=state<<5;return state;}
    float Unit(){return (Next()>>8)*(1.f/16777216.f);}
    float Between(float a,float b){return a+(b-a)*Unit();}
};
struct Art {int width=0,height=0;std::vector<uint32_t> pixels;};
inline int Frames(int sky){return sky==6||sky==7?32:Rain(sky)?9:Snow(sky)?8:1;}
inline float DistanceToLine(float x,float y,float ax,float ay,float bx,float by) {
    const float dx=bx-ax,dy=by-ay,t=Clamp(((x-ax)*dx+(y-ay)*dy)/(dx*dx+dy*dy+.0001f),0,1);
    const float ex=x-ax-dx*t,ey=y-ay-dy*t;return std::sqrt(ex*ex+ey*ey);
}
inline uint32_t Pixel(float a,uint32_t rgb){return (uint32_t(Clamp(a,0,1)*255+.5f)<<24)|rgb;}

// A variant's frames have identical padded dimensions. Rotations/flips are
// baked once; native Gr2D only selects an existing small Canvas at runtime.
inline Art MakeArt(int sky,int variant,int frame=0) {
    const int depth=variant/4,shape=variant%4;
    Art art;
    if(Rain(sky)){art.width=18;art.height=13+depth*6+shape*2;}
    else if(Snow(sky)){art.width=art.height=7+depth*3;}
    else if(sky==8){art.width=5+depth*2;art.height=5;}
    else art.width=art.height=(sky==6?18:12)+depth*6;
    art.pixels.resize(art.width*art.height);
    static const char* maple[]={".....a.....","..a.aba.a..","..abbcbba..","aabbbcbbaa.",".abbbcbba..","..abbcba...","...bbcb....","....cc.....",".....c.....",".....c....."};
    static const char* longLeaf[]={".....a...","...aabb..","..aabbb..",".aabbcb..","aabbbcb..","aabbcb...",".abbc....","..bc.....","...c....."};
    static const char* petal[]={"...ab...","..abbba.",".abbbba.","abbcba..","abbba...",".ba....."};
    static const char* twinPetal[]={"..ab.ba..",".abbbba..","abbbbba..","abbcba...",".abba....","..a......"};
    static const uint32_t front[4][3]={{0xac5c32,0xda8b3a,0xf7bd5c},{0x9d5830,0xc98032,0xe7ac50},{0x964a32,0xc36b35,0xeba24c},{0x626e36,0x98a84a,0xc0c966}};
    static const uint32_t back[4][3]={{0xae783b,0xe2ae57,0xf4cd87},{0xa67838,0xd6a64c,0xf0c875},{0xad6b38,0xdf9c50,0xf0c27e},{0x7f8642,0xbac270,0xd4d891}};
    const float phase=frame*2*Pi/Frames(sky),rotation=phase+shape*.7f,flip=std::cos(phase*2+shape*.9f);
    const float face=(flip<0?-1.f:1.f)*(.18f+.82f*std::fabs(flip));
    const float cosine=std::cos(rotation),sine=std::sin(rotation);
    float snowCos[3]{},snowSin[3]{};
    if(Snow(sky))for(int axis=0;axis<3;++axis){const float angle=axis*Pi/3+phase/6;snowCos[axis]=std::cos(angle);snowSin[axis]=std::sin(angle);}
    std::vector<float> rainFade;
    if(Rain(sky)){rainFade.resize(art.height*4);for(int y=0;y<art.height;++y)for(int sy=0;sy<4;++sy){const float t=(y+(sy+.5f)/4-1)/(art.height-2);rainFade[y*4+sy]=std::pow(Clamp(t,0,1),.55f)*Clamp((1-t)*10,0,1);}}
    for(int y=0;y<art.height;++y)for(int x=0;x<art.width;++x) {
        float alpha=0,red=0,green=0,blue=0;
        for(int sy=0;sy<4;++sy)for(int sx=0;sx<4;++sx) {
            float px=x+(sx+.5f)/4,py=y+(sy+.5f)/4,a=0;uint32_t rgb=0;
            const float cx=px-art.width*.5f,cy=py-art.height*.5f;
            if(Rain(sky)) {
                const float slope=(frame-1)*.05f,distance=std::fabs(cx-slope*(py-art.height*.5f));
                a=Clamp((depth==2?1.2f:.82f)-distance,0,1)*rainFade[y*4+sy];rgb=0xc9dce9;
            } else if(Snow(sky)) {
                const float radius=.85f+depth*.72f+(shape%2)*.2f,distance=std::sqrt(cx*cx+cy*cy);
                a=Clamp((radius+.8f-distance)/1.3f,0,1);rgb=depth?0xf4fbff:0xcbdfe9;
                if(depth==2&&shape==0) {
                    a*=.35f;
                    for(int axis=0;axis<3;++axis){const float across=std::fabs(cx*snowSin[axis]-cy*snowCos[axis]);a=(std::max)(a,Clamp(.75f-across,0,1)*Clamp(4.5f-distance,0,1));}
                }
            } else if(sky==8) {
                a=Clamp(1.2f-std::hypot(cx/(.75f+depth*.4f),cy/.72f),0,1)*.85f;rgb=shape%2?0xd6b77a:0xb68e50;
            } else {
                const bool leaf=sky==6,alternate=shape%2!=0;
                const char* const* rows=leaf?(alternate?longLeaf:maple):(alternate?twinPetal:petal);
                const int w=leaf?(alternate?9:11):(alternate?9:8),h=leaf?(alternate?9:10):6;
                const float size=leaf?10.f+depth*4:6.f+depth*2.2f,scale=size/w;
                const float u=(cx*cosine+cy*sine)/(scale*face)+w*.5f;
                const float v=(-cx*sine+cy*cosine)/scale+h*.5f;
                if(u>=0&&v>=0&&u<w&&v<h){char c=rows[int(v)][int(u)];if(c>='a'&&c<='c'){a=1;rgb=leaf?(flip<0?back[shape][c-'a']:front[shape][c-'a']):(c=='a'?0xd58cab:c=='b'?0xf3b7ce:0xffe6ed);}}
            }
            alpha+=a;red+=((rgb>>16)&255)*a;green+=((rgb>>8)&255)*a;blue+=(rgb&255)*a;
        }
        if(alpha>0)art.pixels[y*art.width+x]=Pixel(alpha/16,(uint32_t(red/alpha)<<16)|(uint32_t(green/alpha)<<8)|uint32_t(blue/alpha));
    }return art;
}
inline Art MakeSplash(int depth,int frame) {
    Art art;art.width=24;art.height=12;art.pixels.resize(art.width*art.height);
    const float t=(frame+.5f)/8,spread=(3+depth)*(1+1.4f*t),lift=std::sin(t*Pi)*(2+depth);
    for(int y=0;y<art.height;++y)for(int x=0;x<art.width;++x){const float px=x+.5f,py=y+.5f;
        float a=Clamp(.9f-DistanceToLine(px,py,12-spread,8-lift,12-spread*.4f,8),0,1);
        a=(std::max)(a,Clamp(.9f-DistanceToLine(px,py,12+spread*.4f,8,12+spread,8-lift*.8f),0,1));
        const float ellipse=std::fabs(std::hypot((px-12)/(spread*1.2f),(py-8)/1.2f)-1);
        a=(std::max)(a,Clamp(.5f-ellipse,0,1)*.35f);art.pixels[y*art.width+x]=Pixel(a*(1-t),0xd8e8ec);
    }return art;
}
// Five segments all start at (28,2), end at (28+dx,46). Adjacent pieces
// join exactly after translation by (dx,44), including every branch junction.
inline int BoltDx(int shape){return (shape-2)*8;}
inline Art MakeBolt(int shape) {
    Art art;art.width=56;art.height=48;art.pixels.resize(art.width*art.height);const float dx=float(BoltDx(shape));
    const float xs[]={28,28+dx*.3f+5,28+dx*.65f-3,28+dx},ys[]={2,16,29,46};
    for(int y=0;y<art.height;++y)for(int x=0;x<art.width;++x){float dist=99;
        for(int n=0;n<3;++n)dist=(std::min)(dist,DistanceToLine(x+.5f,y+.5f,xs[n],ys[n],xs[n+1],ys[n+1]));
        art.pixels[y*art.width+x]=Pixel((std::max)(Clamp(1.1f-dist,0,1),Clamp(1-dist/3,0,1)*.18f),0xe5edff);
    }return art;
}
inline Art MakeDust() {
    Art a;a.width=96;a.height=32;a.pixels.resize(a.width*a.height);
    for(int y=0;y<a.height;++y)for(int x=0;x<a.width;++x){const float r=(x-48.f)*(x-48.f)/(48*48)+(y-16.f)*(y-16.f)/(16*16);a.pixels[y*a.width+x]=Pixel(std::pow(Clamp(1-r,0,1),2.f)*.15f,0xccaa70);}return a;
}
struct GroundSegment {float x1=0,y1=0,x2=0,y2=0;};
// A balanced 2D hierarchy bounds both long surfaces and densely stacked floors.
// Unlike an X-only bucket, a short fall visits only nearby vertical candidates.
class GroundIndex {
    struct Node {Rect box;int left=-1,right=-1;size_t begin=0,end=0;};
    std::vector<GroundSegment> segments;
    std::vector<float> slopes;
    std::vector<size_t> order;
    std::vector<Node> nodes;
    int Build(size_t begin,size_t end) {
        Rect box{1000001,1000001,-1000001,-1000001},centers=box;
        for(size_t n=begin;n<end;++n){const auto& g=segments[order[n]];box.left=(std::min)(box.left,g.x1);box.right=(std::max)(box.right,g.x2);box.top=(std::min)({box.top,g.y1,g.y2});box.bottom=(std::max)({box.bottom,g.y1,g.y2});const float x=(g.x1+g.x2)*.5f,y=(g.y1+g.y2)*.5f;centers.left=(std::min)(centers.left,x);centers.right=(std::max)(centers.right,x);centers.top=(std::min)(centers.top,y);centers.bottom=(std::max)(centers.bottom,y);}
        const int index=int(nodes.size());nodes.push_back({box,-1,-1,begin,end});
        if(end-begin>8){
            const bool splitX=centers.Width()>centers.Height();const size_t middle=(begin+end)/2;
            std::nth_element(order.begin()+begin,order.begin()+middle,order.begin()+end,[&](size_t a,size_t b){const auto& x=segments[a];const auto& y=segments[b];const float u=splitX?x.x1+x.x2:x.y1+x.y2,v=splitX?y.x1+y.x2:y.y1+y.y2;return u==v?a<b:u<v;});
            const int left=Build(begin,middle),right=Build(middle,end);nodes[index].left=left;nodes[index].right=right;
        }return index;
    }
public:
    static constexpr size_t Limit=8192;
    bool Empty()const{return segments.empty();}
    bool Set(const std::vector<GroundSegment>& input) {
        if(input.size()>Limit)throw std::length_error("weather terrain limit");
        bool same=input.size()==segments.size();if(same)for(size_t n=0;n<input.size();++n){const auto& a=input[n];const auto& b=segments[n];if(a.x1!=b.x1||a.y1!=b.y1||a.x2!=b.x2||a.y2!=b.y2){same=false;break;}}
        if(same)return false;
        // Build off to the side: a failed allocation cannot publish half a tree.
        GroundIndex next;next.segments.reserve(input.size());
        for(auto g:input){if(!std::isfinite(g.x1)||!std::isfinite(g.x2)||!std::isfinite(g.y1)||!std::isfinite(g.y2)||g.x2<=g.x1||std::fabs(g.x1)>1000000||std::fabs(g.x2)>1000000||std::fabs(g.y1)>1000000||std::fabs(g.y2)>1000000)continue;next.segments.push_back(g);next.slopes.push_back((g.y2-g.y1)/(g.x2-g.x1));}
        next.order.resize(next.segments.size());std::iota(next.order.begin(),next.order.end(),size_t(0));next.nodes.reserve(next.segments.size()*2);
        if(!next.segments.empty())next.Build(0,next.segments.size());
        segments.swap(next.segments);slopes.swap(next.slopes);order.swap(next.order);nodes.swap(next.nodes);return true;
    }
    float Below(float x,float y,float limit)const {
        if(nodes.empty())return limit;int stack[64],pending=0;stack[pending++]=0;
        while(pending){const auto& node=nodes[stack[--pending]];const auto& b=node.box;if(x<b.left||x>b.right||b.bottom<y||b.top>=limit)continue;
            if(node.left>=0){int firstNode=node.left,secondNode=node.right;if(nodes[firstNode].box.top>nodes[secondNode].box.top)std::swap(firstNode,secondNode);stack[pending++]=secondNode;stack[pending++]=firstNode;continue;}
            for(size_t n=node.begin;n<node.end;++n){size_t i=order[n];const auto& g=segments[i];if(x<g.x1||x>g.x2)continue;const float gy=g.y1+(x-g.x1)*slopes[i];if(gy>=y&&gy<limit)limit=gy;}
        }return limit;
    }
    bool Crossed(float x0,float y0,float x1,float y1,float& hitX,float& hitY)const {
        if(nodes.empty())return false;float first=2;int stack[64],pending=0;stack[pending++]=0;
        const Rect swept{(std::min)(x0,x1),(std::min)(y0,y1),(std::max)(x0,x1),(std::max)(y0,y1)};
        while(pending){const auto& node=nodes[stack[--pending]];const auto& b=node.box;if(swept.right<b.left||swept.left>b.right||swept.bottom<b.top||swept.top>b.bottom)continue;
            if(node.left>=0){stack[pending++]=node.left;stack[pending++]=node.right;continue;}
            for(size_t n=node.begin;n<node.end;++n){size_t i=order[n];const auto& g=segments[i];const float a=y0-g.y1-(x0-g.x1)*slopes[i],b1=y1-g.y1-(x1-g.x1)*slopes[i];
                if(a>0||b1<0||b1-a<.0001f)continue;const float t=-a/(b1-a),x=x0+(x1-x0)*t;if(x<g.x1||x>g.x2||t>=first)continue;first=t;hitX=x;hitY=y0+(y1-y0)*t;
            }
        }return first<=1;
    }
};
struct Particle {
    float x=0,y=0,vx=0,vy=0,speed=0,phase=0,frequency=0,sway=0,opacity=0,parallax=1;
    int art=0,width=0,height=0;
    bool respawned=true;
    uint32_t generation=0;
    int depth=0,shape=0,kind=0;
    float baseOpacity=0,life=0,duration=0,settled=0,groundY=0;
    bool anchored=false;
    Rect Bounds(float ahead=0)const {float a=x+vx*ahead,b=y+vy*ahead;return {a,b,a+width,b+height};}
};
struct Point {float x=0,y=0;};
inline Point ContactPoint(const Particle& p,int sky) {
    if(!Rain(sky))return {p.x+p.width*.5f,p.y+p.height*.5f};
    // This is the visible leading end of the baked rain line, not its Canvas center.
    const float slope=(p.art%Frames(sky)-1)*.05f;
    return {p.x+p.width*.5f+slope*(p.height*.5f-2),p.y+p.height-2};
}
inline Rect Swept(const Particle& p,float ahead) {
    auto a=p.Bounds(),b=p.Bounds(ahead);return {(std::min)(a.left,b.left)-2,(std::min)(a.top,b.top)-2,(std::max)(a.right,b.right)+2,(std::max)(a.bottom,b.bottom)+2};
}
inline float Visibility(const Particle& p,Rect view,const std::vector<Rect>& exclusions,float ahead) {
    auto r=Swept(p,ahead);if(!view.Contains(r))return 0;for(auto block:exclusions)if(block.Overlaps(r))return 0;
    float edge=(std::min)({r.left-view.left,view.right-r.right,r.top-view.top,view.bottom-r.bottom});return p.opacity*Clamp(edge/10,0,1);
}
class System {
    Rng rng;int sky=0,splashBase=0,boltBase=0,dustArt=0;float age=0,nextBolt=0,nextDust=0;uint32_t serial=0;bool groundChanged=false;
    GroundIndex ground;
    struct ArtBank {std::vector<Art> arts;int splash=0,bolt=0,dust=0;bool complete=false;};
    std::array<ArtBank,9> artBanks; // only the seven precipitation slots can fill
    float GroundBelow(float x,float y,float limit)const{return ground.Below(x,y,limit);}
    bool HitGround(float x0,float y0,float x1,float y1,float& hitX,float& hitY)const{return ground.Crossed(x0,y0,x1,y1,hitX,hitY);}
    void ArtFor(Particle& p) {
        int frame=0;
        if(Rain(sky))frame=int(Clamp(std::round((p.vx/(std::max)(p.vy,1.f)+.05f)/.05f),0,8));
        else if(sky!=8){float cycle=std::fmod(p.phase,2*Pi);if(cycle<0)cycle+=2*Pi;frame=int(cycle*Frames(sky)/(2*Pi))%Frames(sky);}
        p.art=(p.depth*4+p.shape)*Frames(sky)+frame;p.width=arts[p.art].width;p.height=arts[p.art].height;
    }
    float Wind()const {
        const float breath=std::sin(age*.63f)+.45f*std::sin(age*1.51f+.8f),surge=std::pow((std::max)(0.f,std::sin(age*.64f-1.1f)),3.f);
        if(sky==5)return 123+84*surge;if(sky==8)return 90+80*surge;
        if(Rain(sky))return(sky==4?100.f:55.f)+38*breath;return 16+14*breath;
    }
    void Velocity(Particle& p,float wind) {
        const float d=(p.depth+.5f)/3;
        if(Rain(sky)){p.vy=p.speed;p.vx=wind*(.55f+d);}
        else if(Snow(sky)){p.vx=wind*(.45f+d)+std::sin(p.phase)*(sky==5?22.f:12.f);p.vy=p.speed+std::cos(p.phase*.7f)*(sky==5?12.f:3.f);}
        else if(sky==8){p.vx=p.speed+wind;p.vy=std::sin(p.phase)*10-(std::max)(0.f,wind-130)*.035f;}
        else {p.vx=wind*(.45f+d)+std::sin(p.phase)*(sky==7?18.f:22.f);p.vy=p.speed*(.82f+.31f*std::sin(p.phase*.8f))+std::cos(p.phase*.6f)*5;}
    }
    void Spawn(Particle& p,Rect r,bool fill) {
        const float choice=rng.Unit();p=Particle{};p.depth=choice<.5f?0:choice<.85f?1:2;p.shape=int(rng.Next()%4);
        p.phase=rng.Between(0,2*Pi);p.frequency=rng.Between(.55f,1.45f);p.parallax=.4f+.3f*p.depth;
        if((sky==6||sky==7)&&rng.Unit()<.5f)p.frequency=-p.frequency;
        p.baseOpacity=(.38f+(p.depth+.5f)*.2f)*rng.Between(.85f,1);p.opacity=p.baseOpacity;
        const float d=(p.depth+.5f)/3;
        p.speed=Rain(sky)?(400+d*640)*rng.Between(.78f,1.22f):Snow(sky)?(12+d*40)*rng.Between(.7f,1.45f):sky==8?52+d*130+rng.Between(0,80):(13+d*30)*rng.Between(.6f,1.4f);
        Velocity(p,Wind());ArtFor(p);
        if(fill){p.x=rng.Between(r.left,r.right-p.width);p.y=rng.Between(r.top,r.bottom-p.height);}
        else {
            const float horizontal=std::fabs(p.vx)*r.Height(),vertical=std::fabs(p.vy)*r.Width();
            const bool side=rng.Unit()*(horizontal+vertical)<horizontal;
            p.x=side?(p.vx>=0?r.left-p.width:r.right):rng.Between(r.left,r.right-p.width);
            p.y=side?rng.Between(r.top,r.bottom-p.height):(p.vy>=0?r.top-p.height:r.bottom);
        }
        if(sky!=8){
            // Initial fill and side entry must start above a real first surface,
            // never inside the soil below it. No foothold means no artificial cap.
            const float x=Clamp(ContactPoint(p,sky).x,r.left,r.right),floor=GroundBelow(x,r.top-32,r.bottom+1);
            if(floor<r.bottom+1){const float lastY=floor-(Rain(sky)?p.height-2:p.height*.5f)-1;
                if(p.y>lastY)p.y=lastY>r.top?rng.Between(r.top,lastY):lastY;
            }
        }
        if(sky==8){
            // No artificial viewport floor: absent footholds allow only faint
            // suspended grit. A real surface supports the denser low sand flow.
            const float x=Clamp(p.x+p.width*.5f,r.left,r.right),bottom=GroundBelow(x,r.top-32,r.bottom+96);
            if(bottom<r.bottom+96){p.y=bottom-rng.Between(6,90);p.groundY=bottom;p.anchored=true;}
            p.opacity=p.baseOpacity*(p.anchored?1.f:.28f);
        }
        p.generation=++serial;p.respawned=true;
    }
    Particle* Effect(int art,float x,float y,float seconds,float alpha,int kind) {
        for(auto& e:effects)if(e.life<=0){e=Particle{};e.art=art;e.width=arts[art].width;e.height=arts[art].height;e.x=x;e.y=y;e.life=e.duration=seconds;e.baseOpacity=e.opacity=alpha;e.kind=kind;e.generation=++serial;return &e;}return nullptr;
    }
    void Splash(const Particle& p,float x,float y) {
        if(rng.Unit()>.4f)return;auto e=Effect(splashBase+p.depth*8,x-12,y-8,.32f,.65f,1);if(e)e->depth=p.depth;
    }
    bool Land(Particle& p,Point from,Rect view) {
        if(sky==8)return false;const auto to=ContactPoint(p,sky);float x=0,y=0;
        if(!HitGround(from.x,from.y,to.x,to.y,x,y))return false;
        if(Rain(sky)){Splash(p,x,y);Spawn(p,view,false);}else{p.x=x-p.width*.5f;p.y=y-p.height*.5f;p.settled=.001f;p.vx=p.vy=0;}
        return true;
    }
    void Lightning(Rect view) {
        float x=rng.Between(view.left+view.Width()*.2f,view.right-view.Width()*.2f),y=view.top+14;
        const int count=int(Clamp((view.Height()*.44f)/44,3,7));
        for(int n=0;n<count;++n){int shape=int(rng.Next()%5);Effect(boltBase+shape,x-28,y-2,.16f,.8f,2);
            if(n==2){float bx=x,by=y;for(int j=0;j<2;++j){Effect(boltBase,bx-28,by-2,.13f,.38f,2);bx+=BoltDx(0);by+=44;}}
            x+=BoltDx(shape);y+=44;
        }
    }
    void Dust(Rect view) {
        float x=rng.Between(view.left,view.right),y=GroundBelow(x,view.top,view.bottom+1);if(y>view.bottom)return;
        auto e=Effect(dustArt,x-48,y-rng.Between(18,45),rng.Between(1.2f,2.5f),.8f,3);if(e){e->vx=Wind()*.55f;e->vy=-rng.Between(1,5);}
    }
    void StepEffects(float dt) {
        for(auto& e:effects){if(e.life<=0)continue;e.life-=dt;if(e.life<=0){e.opacity=0;e.vx=e.vy=0;continue;}
            const float progress=1-e.life/e.duration;e.x+=e.vx*dt;e.y+=e.vy*dt;
            if(e.kind==1)e.art=splashBase+e.depth*8+(std::min)(7,int(progress*8));
            else if(e.kind==2)e.opacity=e.baseOpacity*std::pow(1-progress,.7f);
            else if(e.kind==3)e.opacity=e.baseOpacity*std::sin(progress*Pi);
        }
    }
public:
    static constexpr size_t EffectLimit=72;
    static constexpr size_t GroundLimit=GroundIndex::Limit;
    std::vector<Particle> particles,effects;
    std::vector<Art> arts;
    void SetGround(const std::vector<GroundSegment>& segments) {
        const bool wasEmpty=ground.Empty();ground.Set(segments);groundChanged=groundChanged||(wasEmpty&&!ground.Empty());
    }
    void Reset(int type,Rect view,uint32_t seed) {
        const bool enabled=Count(type,view)>0;
        if(enabled&&!artBanks[type].complete){
            ArtBank built;
            for(int variant=0;variant<12;++variant)for(int frame=0;frame<Frames(type);++frame)built.arts.push_back(MakeArt(type,variant,frame));
            built.splash=int(built.arts.size());if(Rain(type))for(int d=0;d<3;++d)for(int f=0;f<8;++f)built.arts.push_back(MakeSplash(d,f));
            built.bolt=int(built.arts.size());if(type==4)for(int s=0;s<5;++s)built.arts.push_back(MakeBolt(s));
            built.dust=int(built.arts.size());if(type==8)built.arts.push_back(MakeDust());
            built.complete=true;artBanks[type]=std::move(built);
        }
        if(type!=sky||!enabled||arts.empty()){
            if(!arts.empty()&&sky>0&&sky<9)arts.swap(artBanks[sky].arts);
            if(enabled)arts.swap(artBanks[type].arts);
        }
        sky=type;age=0;nextBolt=2.8f;nextDust=.15f;rng=Rng(seed);particles.clear();effects.clear();
        if(!enabled)return;
        splashBase=artBanks[type].splash;boltBase=artBanks[type].bolt;dustArt=artBanks[type].dust;
        effects.resize(EffectLimit);Resize(view);groundChanged=false;
    }
    void Resize(Rect view) {
        const auto count=size_t(Count(sky,view)),old=particles.size();particles.resize(count);for(auto i=old;i<count;++i)Spawn(particles[i],view,true);
    }
    void Step(float elapsed,Rect view,float cameraDx=0,float cameraDy=0) {
        if(!view.Valid()||arts.empty()||!std::isfinite(elapsed)||!std::isfinite(cameraDx)||!std::isfinite(cameraDy))return;Resize(view);
        const bool refill=elapsed>.25f||std::fabs(cameraDx)>view.Width()*.7f||std::fabs(cameraDy)>view.Height()*.7f;
        for(auto& e:effects)e.respawned=false;
        for(auto& p:particles){p.respawned=false;
            if(refill||(sky==8&&groundChanged)){Spawn(p,view,true);continue;}
            if(!p.settled){const auto before=ContactPoint(p,sky);p.x+=cameraDx*(1-p.parallax);p.y+=cameraDy*(1-p.parallax);if(cameraDx||cameraDy)Land(p,before,view);}
        }
        groundChanged=false;
        if(refill){for(auto& e:effects){e.life=e.opacity=0;}nextBolt=age+2.8f;}
        float remaining=Clamp(elapsed,0,.1f);
        while(remaining>0){float dt=(std::min)(remaining,1.f/120);remaining-=dt;age+=dt;StepEffects(dt);const float wind=Wind();
            for(auto& p:particles){
                if(p.settled>0){p.settled+=dt;p.opacity=p.baseOpacity*Clamp(1-p.settled/(Snow(sky)?.45f:1.2f),0,1);p.vx=p.vy=0;if(p.opacity<=0)Spawn(p,view,false);continue;}
                const auto before=ContactPoint(p,sky);p.phase+=dt*p.frequency;Velocity(p,wind);p.x+=p.vx*dt;p.y+=p.vy*dt;ArtFor(p);
                if(Land(p,before,view))continue;
                if(sky==8){
                    const float ground=GroundBelow(p.x+p.width*.5f,view.top-32,view.bottom+96);
                    if(ground<view.bottom+96){
                        // Follow slopes, but let dust float when crossing a ledge.
                        if(p.anchored&&std::fabs(ground-p.groundY)<24)p.y+=ground-p.groundY;
                        p.groundY=ground;p.anchored=true;p.y=Clamp(p.y,ground-110,ground-p.height-2);
                    }else p.anchored=false;
                    const float target=p.baseOpacity*(p.anchored?1.f:.28f);p.opacity+=(target-p.opacity)*Clamp(dt*5,0,1);
                }
                if(p.y>view.bottom+1||p.x>view.right+p.width+1||p.x+p.width<view.left-1||p.y+p.height<view.top-1)Spawn(p,view,false);
            }
            if(sky==4&&age>=nextBolt){Lightning(view);nextBolt=age+rng.Between(7,12);}
            if(sky==8&&age>=nextDust){Dust(view);nextDust=age+rng.Between(.2f,.45f);}
        }
    }
};
}
