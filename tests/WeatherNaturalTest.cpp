// Deterministic simulation checks. No game process, native renderer or network.
#define NOMINMAX
#include "../ezorsia/WeatherParticles.h"
#include <cstdio>
#include <cstdlib>
#include <set>
#include <limits>
#include <new>
// Fault injection is disabled except for the explicit cache-transaction check.
int allocationsUntilFailure=-1;
void* operator new(std::size_t size){if(allocationsUntilFailure==0)throw std::bad_alloc();if(allocationsUntilFailure>0)--allocationsUntilFailure;void* p=std::malloc(size?size:1);if(!p)throw std::bad_alloc();return p;}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete(void* p,std::size_t)noexcept{std::free(p);}
using namespace WeatherParticles;
constexpr Rect View{0,0,800,450};
int checks=0;
void Require(bool ok,const char* text) {++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",text);std::exit(1);}}
bool Near(float a,float b,float tolerance=.03f){return std::fabs(a-b)<=tolerance;}
size_t Active(const System& s,int kind=0) {size_t n=0;for(const auto& e:s.effects)if(e.life>0&&(!kind||e.kind==kind))++n;return n;}
void Aim(System& s,int sky,float x,float y,float speed) {
    // y is the physical contact point: the rain's leading end, or the
    // snow/leaf center. Keep every depth above the test surface at t=0.
    for(auto& p:s.particles){
        p.speed=speed;p.settled=0;p.phase=0;p.frequency=.7f;p.opacity=p.baseOpacity;
        if(Rain(sky)){p.vy=speed;const int frame=int(Clamp(std::round((p.vx/(std::max)(speed,1.f)+.05f)/.05f),0,8));p.art=(p.depth*4+p.shape)*Frames(sky)+frame;}
        p.x=p.y=0;const auto offset=ContactPoint(p,sky);p.x=x-offset.x;p.y=y-offset.y;
    }
}
void Run(System& s,float seconds,Rect view=View) {for(int i=0;i<int(std::ceil(seconds*120));++i)s.Step(1.f/120,view);}
void CheckRainContact() {
    System s;s.SetGround({{0,200,800,200},{0,80,800,80}});s.Reset(1,View,17);
    Aim(s,1,120,50,30000);s.Step(1.f/120,View);
    Require(Active(s,1)>0,"rain crossing two surfaces produces real contact splashes");
    for(const auto& e:s.effects)if(e.life>0){Require(e.kind==1&&Near(e.y+8,80),"rain hits the nearest upper surface even when lower surface is indexed first");Require(e.x+12>=120&&e.x+12<122,"splash follows the swept hit position");}
    s.SetGround({{0,100,800,300}});s.Reset(1,View,71);Aim(s,1,160,130,3000);s.Step(1.f/120,View);
    Require(Active(s,1)>0,"rain slope collision generates contact effects");
    for(const auto& e:s.effects)if(e.life>0)Require(Near(e.y+8,100+(e.x+12)*.25f),"splash lies on actual slope instead of viewport bottom");
    const auto before=s.particles.front().generation;
    s.SetGround({});s.Reset(1,View,71);Require(Active(s)==0,"map reset clears every old effect");
    Aim(s,1,160,130,3000);Run(s,2);
    Require(Active(s,1)==0,"cleared map ground cannot leave stale rain splash positions");
    Require(s.particles.front().generation!=before,"new map particles do not reuse old render identities");
    System empty;empty.Reset(1,View,99);Run(empty,8);Require(Active(empty)==0,"rain without ground has no artificial screen-floor water");
    for(int sky:{2,5,6,7}) {
        s.SetGround({{0,200,800,200},{0,80,800,80}});s.Reset(sky,View,23);Aim(s,sky,200,50,30000);s.Step(1.f/120,View);
        for(const auto& p:s.particles){Require(p.settled>0,"snow, blizzard, leaves and petals stop at first crossed platform");Require(Near(p.y+p.height*.5f,80),"settled particle stays on real upper platform");}
        Require(Active(s,1)==0,"snow and leaves do not generate rain splashes");
    }
}
void CheckEffectsAndClipping() {
    System s;s.SetGround({{0,240,800,240}});s.Reset(1,View,27);Aim(s,1,250,235,1200);
    for(const auto& p:s.particles)Require(Near(p.y+p.height-2,235),"every rain depth starts with its tip above the surface");
    s.Step(1.f/120,View);
    Require(Active(s,1)>0,"fixture has actual splash slots");
    for(const auto& e:s.effects)if(e.life>0){
        Require(Visibility(e,View,{},.05f)>0,"real splash is visible inside map");
        Require(Visibility(e,View,{{e.x,e.y,e.x+e.width,e.y+e.height}},.05f)==0,"dialog exclusion applies to splash effects");
        Rect hud=View;hud.bottom=e.y+e.height-1;Require(Visibility(e,hud,{},.05f)==0,"effect cannot cross status-bar or map boundary");
    }
    uint32_t old=0;for(const auto& e:s.effects)if(e.life>0)old=(std::max)(old,e.generation);
    s.Step(1,View);for(const auto& e:s.effects)if(e.life>0)Require(e.generation>old,"long frame never retains an old effect trajectory");
    Aim(s,1,250,235,1200);s.Step(1.f/120,View);Require(Active(s,1)>0,"new contacts recover after a long frame");
    old=0;for(const auto& e:s.effects)if(e.life>0)old=(std::max)(old,e.generation);
    s.Step(1.f/120,View,1000,0);for(const auto& e:s.effects)if(e.life>0)Require(e.generation>old,"large camera jump does not sweep old water effects across map");
    s.SetGround({});s.Reset(4,View,35);Run(s,2.85f);Require(Active(s,2)>0,"thunder fixture has short-lived lightning");
    for(const auto& e:s.effects)if(e.life>0)Require(Visibility(e,View,{{e.x,e.y,e.x+e.width,e.y+e.height}},.05f)==0,"dialog clipping also covers lightning parts");
    s.Reset(8,View,36);s.SetGround({{0,300,800,300}});Run(s,.5f);Require(Active(s,3)>0,"sand fixture has ground-supported dust");
    for(const auto& e:s.effects)if(e.life>0)Require(Visibility(e,View,{{e.x,e.y,e.x+e.width,e.y+e.height}},.05f)==0,"dialog clipping also covers translucent dust");
}
int BoltShape(const System& s,int art) {for(int i=0;i<5;++i)if(s.arts[art].pixels==MakeBolt(i).pixels)return i;return -1;}
void CheckLightning() {
    System s;s.Reset(4,View,874);std::vector<float> onsets;bool wasLit=false;uint32_t priorMax=0;bool checkedGraph=false;
    for(int frame=0;frame<180*120;++frame){
        s.Step(1.f/120,View);const bool lit=Active(s,2)>0;
        Require(s.effects.size()==System::EffectLimit,"lightning effects remain in the fixed pool for three minutes");
        if(lit&&!wasLit){
            const float now=(frame+1)/120.f;onsets.push_back(now);std::vector<Particle> pieces;
            for(const auto& e:s.effects)if(e.life>0){Require(e.kind==2&&e.generation>priorMax,"each lightning event gets new identities and no unrelated effects");pieces.push_back(e);}
            for(const auto& e:pieces)priorMax=(std::max)(priorMax,e.generation);
            Require(pieces.size()>=5&&pieces.size()<=9,"bolt and branches fit a bounded connected piece budget");
            if(!checkedGraph){
                for(size_t i=1;i<pieces.size();++i){bool connected=false;for(size_t j=0;j<i;++j){int shape=BoltShape(s,pieces[j].art);Require(shape>=0,"rendered bolt art is a known joining segment");if(Near(pieces[i].x+28,pieces[j].x+28+BoltDx(shape))&&Near(pieces[i].y+2,pieces[j].y+46))connected=true;}Require(connected,"every bolt branch starts at a preceding endpoint without cracks");}
                checkedGraph=true;
            }
        }
        wasLit=lit;
    }
    Require(onsets.size()>=15&&onsets.size()<=27,"thunder remains occasional over three minutes");
    Require(onsets.front()>=2.79f&&onsets.front()<=2.83f,"first thunder arrives after the initial settling interval");
    for(size_t i=1;i<onsets.size();++i)Require(onsets[i]-onsets[i-1]>=6.99f&&onsets[i]-onsets[i-1]<=12.03f,"subsequent lightning interval remains seven to twelve seconds");
}
uint64_t ArtHash(const Art& a){uint64_t h=1469598103934665603ull;for(auto p:a.pixels){h^=p;h*=1099511628211ull;}return h;}
bool ContainsOpaqueColor(const Art& a,uint32_t rgb){for(auto p:a.pixels)if((p>>24)>240&&(p&0xffffff)==rgb)return true;return false;}
void CheckArtAndBounds() {
    std::set<uint64_t> frames;for(int f=0;f<32;++f)frames.insert(ArtHash(MakeArt(6,8,f)));
    Require(frames.size()==32,"leaf turn has 32 distinct frames rather than fixed orientations");
    Require(ContainsOpaqueColor(MakeArt(6,8,0),0xda8b3a)&&ContainsOpaqueColor(MakeArt(6,8,8),0xe2ae57),"leaf front and back have distinct actual colors");
    const Rect large{-4096,-4096,4096,4096};
    for(int sky=0;sky<=8;++sky){
        System s;s.SetGround({{-4096,300,4096,300}});s.Reset(sky,large,sky+1);
        size_t artBytes=0;for(const auto& a:s.arts){Require(a.width>0&&a.height>0&&a.pixels.size()==size_t(a.width*a.height),"every sprite owns a complete bounded canvas");artBytes+=a.pixels.size()*4;}
        Require(artBytes<=4*1024*1024,"weather art fits four MiB even at the largest supported viewport");
        Require(s.particles.size()<=400&&s.effects.size()<=72,"weather layer pools stay bounded at 8K resolution");
        auto artCount=s.arts.size();
        for(int n=0;n<240;++n){s.Step(1.f/60,n%2?View:large);Require(s.arts.size()==artCount,"viewport changes reuse weather art without per-frame allocation");for(const auto& p:s.particles)Require(std::isfinite(p.x)&&std::isfinite(p.y)&&p.art>=0&&size_t(p.art)<s.arts.size(),"moving particles retain finite coordinates and valid frame indexes");}
        if(sky==0||sky==3)Require(s.particles.empty()&&s.arts.empty()&&s.effects.empty(),"clear and cloudy weather leave no precipitation resources");
    }
}
void CheckSandTerrain() {
    System s;s.SetGround({{0,180,360,180},{400,360,800,360}});s.Reset(8,View,52);
    int upper=0,lower=0;
    for(const auto& p:s.particles)if(p.anchored){const float center=p.x+p.width*.5f;
        if(center<=360){Require(Near(p.groundY,180),"left sand layer follows high platform");++upper;}
        else if(center>=400){Require(Near(p.groundY,360),"right sand layer follows low platform");++lower;}
        Require(p.y>=p.groundY-110&&p.y<p.groundY,"sand starts above its supporting platform");
    }
    Require(upper>10&&lower>10,"both terrain heights produce their own sand layer");
    auto& moving=s.particles.front();moving.x=310-moving.width*.5f;moving.y=135;moving.groundY=180;moving.anchored=true;moving.speed=200;moving.phase=0;
    Run(s,.8f);const auto& moved=s.particles.front();
    Require(moved.x+moved.width*.5f>400&&moved.x<750,"controlled sand particle crossed the platform gap");
    Require(moved.anchored&&Near(moved.groundY,360),"moving sand retargets the actual new platform rather than its old birth height");
    Require(moved.y<360,"sand never passes below its current supporting surface");
    s.SetGround({});Run(s,1);for(const auto& p:s.particles)Require(!p.anchored&&p.opacity<p.baseOpacity*.30f,"missing ground fades into suspended sand instead of a fake bottom band");
}
void CheckInitialGroundFill() {
    const Rect shifted{-400,-300,400,150};
    for(int sky:{1,2,4,5,6,7}) {
        System s;s.SetGround({{0,180,800,180}});s.Reset(sky,View,sky*31);
        for(const auto& p:s.particles)Require(p.y+(Rain(sky)?p.height-2:p.height*.5f)<180,"initial weather fill never starts under a flat ground surface");
        s.SetGround({{-400,-100,400,100}});s.Reset(sky,shifted,sky*53);
        for(const auto& p:s.particles){const auto tip=ContactPoint(p,sky);Require(tip.y< -100+(tip.x+400)*.25f,"initial fill respects the sloped surface in negative map coordinates");}
        s.Step(1,shifted,1000,0);
        for(const auto& p:s.particles){const auto tip=ContactPoint(p,sky);if(tip.x>=shifted.left&&tip.x<=shifted.right)Require(tip.y<=-100+(tip.x+400)*.25f+.03f,"camera refill and incoming particles remain above or settled on actual ground");}
    }
}
void CheckSignedPhaseAndArtCache() {
    for(int sky:{6,7}){System s;s.Reset(sky,View,631789);for(int n=0;n<10;++n){s.Step(.03f,View);for(const auto& p:s.particles)Require(p.art>=0&&size_t(p.art)<s.arts.size()&&p.art/Frames(sky)==p.depth*4+p.shape,"legal seed crossing negative zero cannot select the next variant or read past the art bank");}}
    System s;std::array<const uint32_t*,9> storage{};std::array<uint64_t,9> hashes{};size_t bytes=0;
    for(int sky:{1,2,4,5,6,7,8}){s.Reset(sky,View,91);storage[sky]=s.arts.front().pixels.data();hashes[sky]=ArtHash(s.arts.back());for(auto& a:s.arts)bytes+=a.pixels.size()*4;}
    Require(bytes<4*1024*1024,"all seven cached weather banks together stay below four MiB of pixels");
    for(int repeat=0;repeat<3;++repeat)for(int sky:{1,2,4,5,6,7,8}){
        s.Reset(0,{},0);Require(s.arts.empty()&&s.particles.empty()&&s.effects.empty(),"clear weather stops active resources");
        s.Reset(-17,View,0);s.Reset(sky,{},0);s.Reset(sky,View,repeat+3);
        Require(s.arts.front().pixels.data()==storage[sky]&&ArtHash(s.arts.back())==hashes[sky],"map/clear/invalid resets reuse the original complete bank without rebaking");
        Run(s,.1f);for(const auto& p:s.particles)Require(size_t(p.art)<s.arts.size(),"reused cache preserves particle/effect art indexes");
    }
    System failure;failure.Reset(6,View,77);const auto* original=failure.arts.front().pixels.data();const size_t originalCount=failure.particles.size();bool failed=false;
    allocationsUntilFailure=10;try{failure.Reset(7,View,78);}catch(const std::bad_alloc&){failed=true;}allocationsUntilFailure=-1;
    Require(failed&&failure.arts.front().pixels.data()==original&&failure.particles.size()==originalCount,"partially failed new bank leaves previous active art and particles intact");
    failure.Step(.03f,View);failure.Reset(7,View,78);failure.Reset(6,View,79);
    Require(failure.arts.front().pixels.data()==original,"retry completes the new bank while retaining the original cached bank");
}
double Cross(double ax,double ay,double bx,double by){return ax*by-ay*bx;}
bool BruteCross(const std::vector<GroundSegment>& list,Point a,Point b,Point& hit) {
    double first=2;for(auto g:list){const double sx=g.x2-g.x1,sy=g.y2-g.y1,rx=b.x-a.x,ry=b.y-a.y,qx=g.x1-a.x,qy=g.y1-a.y;
        if(Cross(sx,sy,a.x-g.x1,a.y-g.y1)>0||Cross(sx,sy,b.x-g.x1,b.y-g.y1)<0)continue;
        const double denominator=Cross(rx,ry,sx,sy);if(std::fabs(denominator)<1e-8)continue;
        const double t=Cross(qx,qy,sx,sy)/denominator,u=Cross(qx,qy,rx,ry)/denominator;
        if(t<0||t>1||u<0||u>1||t>=first)continue;first=t;hit={float(a.x+rx*t),float(a.y+ry*t)};
    }return first<=1;
}
float BruteBelow(const std::vector<GroundSegment>& list,float x,float y,float limit) {
    for(auto g:list)if(x>=g.x1&&x<=g.x2){double gy=g.y1+double(x-g.x1)/(g.x2-g.x1)*(g.y2-g.y1);if(gy>=y&&gy<limit)limit=float(gy);}return limit;
}
void CheckGroundIndexAgainstGeometry() {
    std::vector<GroundSegment> terrain{{-500,50,500,50},{-100,150,400,-100},{-400,50,800,50},{-300,-100,700,300}};Rng r(7193);
    for(int i=0;i<550;++i){float x=r.Between(-600,900),y=r.Between(-300,600);terrain.push_back({x,y,x+r.Between(5,250),y+r.Between(-100,100)});}
    GroundIndex index;Require(index.Set(terrain),"new terrain builds the 2D index");Require(!index.Set(terrain),"unchanged terrain reuses its index");
    for(int i=0;i<1800;++i){Point a{r.Between(-600,1200),r.Between(-350,700)},b{a.x+r.Between(-200,200),a.y+r.Between(-200,200)};if(i%5==0)b.y=a.y;if(i%7==0)b.x=a.x;
        Point expected,actual;bool brute=BruteCross(terrain,a,b,expected),tree=index.Crossed(a.x,a.y,b.x,b.y,actual.x,actual.y);
        Require(brute==tree,"2D query agrees with independent segment intersection for random, horizontal and upward motion");if(brute)Require(Near(actual.x,expected.x,.012f)&&Near(actual.y,expected.y,.012f),"2D query returns the same nearest crossing as exhaustive geometry");
        Require(Near(index.Below(a.x,a.y,800),BruteBelow(terrain,a.x,a.y,800),.012f),"2D downward ray agrees with exhaustive ground heights");
    }
    Point out;Require(!index.Crossed(-490,50,490,50,out.x,out.y)||Near(out.y,50),"collinear travel cannot invent a lower collision point");
    std::vector<GroundSegment> dense;for(size_t n=0;n<System::GroundLimit;++n)dense.push_back({-1000,float(n),1000,float(n)});index.Set(dense);
    Require(Near(index.Below(0,7023.4f,9000),7024),"full-budget high stack preserves late ground entries");
    Require(index.Crossed(-900,7023.4f,900,7029,out.x,out.y)&&Near(out.y,7024),"full-budget crossing keeps nearest result across a long trajectory");
    dense.push_back({0,9000,1,9000});bool rejected=false;try{index.Set(dense);}catch(const std::length_error&){rejected=true;}
    Require(rejected&&Near(index.Below(0,7023.4f,9000),7024),"over-budget input fails explicitly without replacing the previous complete index");
}
void CheckCameraContactAndRainTip() {
    for(int sky:{1,2,4,5,6,7})for(int mode=0;mode<4;++mode){
        System s;const bool slope=mode>=2;s.SetGround(slope?std::vector<GroundSegment>{{0,300,800,-500}}:std::vector<GroundSegment>{{0,200,800,200}});s.Reset(sky,View,53);
        Aim(s,sky,100,slope?150:190,0);for(auto& p:s.particles)p.parallax=0;
        const float dx=mode==2?100:mode==3?80:0,dy=mode==0?30:mode==1?-30:mode==3?-10:0;
        s.Step(.03f,View,dx,dy);
        if(mode==1){Require(Active(s,1)==0,"upward camera movement away from a flat floor produces no splash");for(auto& p:s.particles)Require(!p.settled,"upward camera movement away from a floor does not falsely settle particles");continue;}
        if(Rain(sky)){Require(Active(s,1)>0,"camera parallax crossing creates actual rain contact");for(auto& e:s.effects)if(e.life>0)Require(Near(e.y+8,slope?300-(e.x+12):200),"camera-driven splash lies on the crossed surface");}
        else for(auto& p:s.particles){auto tip=ContactPoint(p,sky);Require(p.settled>0&&Near(tip.y,slope?300-tip.x:200),"downward, horizontal and upward diagonal camera sweeps stop at the real floor");}
    }
    System rain;rain.Reset(4,View,19);auto p=rain.particles.front();p.x=p.y=0;p.art=(p.depth*4+p.shape)*9+8;
    const auto tip=ContactPoint(p,4);Require(tip.x>p.width*.5f+1,"slanted rain's physical contact is ahead of its Canvas center");
    const auto& art=rain.arts[p.art];const int row=p.height-2;double weight=0,center=0;for(int x=0;x<art.width;++x){double alpha=art.pixels[row*art.width+x]>>24;weight+=alpha;center+=(x+.5)*alpha;}
    Require(weight>0&&std::fabs(center/weight-tip.x)<.6,"rain contact X matches the actual baked leading pixels");
}
int main(){CheckRainContact();CheckEffectsAndClipping();CheckLightning();CheckArtAndBounds();CheckSandTerrain();CheckInitialGroundFill();CheckSignedPhaseAndArtCache();CheckGroundIndexAgainstGeometry();CheckCameraContactAndRainTip();std::printf("PASS natural weather: %d checks; contact/geometry oracle, camera sweeps, signed-phase regression, seven-bank cache, effects and terrain\n",checks);}
