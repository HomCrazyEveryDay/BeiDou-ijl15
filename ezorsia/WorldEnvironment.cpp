#include "stdafx.h"
#include "WorldEnvironment.h"
#include "EnvironmentModel.h"
#include "MixedDyeResources.h"
#include "WeatherParticles.h"
#include "WeatherScene.h"
#include "WeatherGround.h"
#include "ClientLog.h"
#include "WardrobeClip.h"
#include <chrono>
#include <array>
#include <mutex>
#include <cmath>

namespace {
#ifdef WORLD_ENVIRONMENT_TEST
constexpr DWORD Native(DWORD address){return address+0x10000000;}
#else
constexpr DWORD Native(DWORD address){return address;}
#endif
using namespace MixedDyeResources;
using EnvironmentModel::Rule;
using EnvironmentModel::World;
using EnvironmentModel::Warning;
std::mutex mutex;
World world;
World preparedWorld;
DWORD preparedWorldTick=0;
bool preparedWorldReceived=false;
Warning warning;
DWORD worldTick=0,warningTick=0,lastFrame=0;
unsigned worldRevision=0;
bool worldReceived=false;
int mapId=0;
void* currentField=nullptr;
bool ready=false;
unsigned errors=0;
std::map<int,Rule> monsters;
thread_local Rule activeHit;
using ReadSecureInt=int(__cdecl*)(const void*,unsigned);
auto readId=reinterpret_cast<ReadSecureInt>(Native(0x004E8152));
auto readMesoGuard=reinterpret_cast<ReadSecureInt>(Native(0x00416563));
using Hit=void(__fastcall*)(void*,void*,int,int,int,int,void*,int,int,int,int,int);
auto hit=reinterpret_cast<Hit>(Native(0x009581A9));
using Physical=int(__fastcall*)(void*,void*,int*,void*,void*,void*,void*,unsigned,int*);
using Magical=int(__fastcall*)(void*,void*,int*,void*,void*,void*,unsigned,int*);
auto physical=reinterpret_cast<Physical>(Native(0x0079309F));
auto magical=reinterpret_cast<Magical>(Native(0x0079345E));
using Miss=int(__stdcall*)(int*,void*,void*,void*,unsigned);
auto physicalMiss=reinterpret_cast<Miss>(Native(0x0079286E));
auto magicalMiss=reinterpret_cast<Miss>(Native(0x007929CA));
using Restore=void(__fastcall*)(void*,void*);
auto tiles=reinterpret_cast<Restore>(Native(0x0063A100));
auto objects=reinterpret_cast<Restore>(Native(0x0063AA7E));
auto backs=reinterpret_cast<Restore>(Native(0x0063CBBA));
using Create=void**(__fastcall*)(void*,void*,void**,int,int,unsigned,unsigned,int,VARIANT*,VARIANT*);
auto createLayer=reinterpret_cast<Create>(Native(0x00426C7E));
struct Captured {Object layer;unsigned original=0xffffffff,last=0xffffffff;};
// Released at map exit/rebuild, never at DLL teardown after PCOM has unloaded.
auto& scenery=*new std::array<std::vector<Captured>,3>;
int capturing=-1;
float light=0;
bool lightInitialized=false,sceneryTinted=false;
unsigned seenWorldRevision=0;
struct RetryWindow {
    unsigned failures=0;
    DWORD next=0;
    bool Due(DWORD now) const {return failures<4&&(!failures||LONG(now-next)>=0);}
    void Fail(DWORD now){++failures;next=now+(failures>=4?30000:250u<<(failures-1));}
    void Refresh(DWORD now){if(failures>=4&&LONG(now-next)>=0)*this={};}
};
RetryWindow sceneryRetry,particleRetry,markerRetry;

void Report(const char* reason) {
    if(errors++<8)ClientLog::Append(ClientLog::Component::Lifecycle,"event=world_environment failure=%s",reason);
}
Rule ForMob(void* mob) {
    if(!mob)return {};
    auto bytes=static_cast<unsigned char*>(mob);
    int oid=readId(bytes+0x17c,*reinterpret_cast<unsigned*>(bytes+0x184));
    std::lock_guard<std::mutex> lock(mutex);
    auto it=monsters.find(oid);return it==monsters.end()?Rule{}:it->second;
}
void __fastcall OnHit(void* self,void* edx,int a,int b,int c,int d,void* mob,int f,int g,int h,int i,int j) {
    Rule previous=activeHit;activeHit=ForMob(mob);
    __try {hit(self,edx,a,b,c,d,mob,f,g,h,i,j);}
    __finally {activeHit=previous;}
}
int ScaleIncomingDamage(int damage,void* secondary,int* mesoGuardAbsorbed) {
    int scaled=EnvironmentModel::Scale(damage,activeHit.damage);
    if(damage<=0||activeHit.damage==100||!secondary||!mesoGuardAbsorbed)return scaled;
    auto stats=static_cast<unsigned char*>(secondary);
    // Both native damage functions test this secured SecondaryStat field before
    // writing Meso Guard absorption (4211005), not a critical-hit result.
    if(readMesoGuard(stats+0x474,*reinterpret_cast<unsigned*>(stats+0x47c))!=0) {
        // TakeDamageHandler currently halves the hit even when mesos run out,
        // then consumes the balance and cancels the buff. Match that existing
        // server rule and its integer HP loss; scaling the old absorption would
        // preserve the native balance cap and introduce odd-damage rounding drift.
        *mesoGuardAbsorbed=scaled-scaled/2;
    }
    return scaled;
}
int __fastcall PhysicalDamage(void* self,void* edx,int* stats,void* cd,void* basic,void* secondary,void* attack,unsigned rnd,int* mesoGuardAbsorbed) {
    return ScaleIncomingDamage(physical(self,edx,stats,cd,basic,secondary,attack,rnd,mesoGuardAbsorbed),secondary,mesoGuardAbsorbed);
}
int __fastcall MagicalDamage(void* self,void* edx,int* stats,void* cd,void* basic,void* secondary,unsigned rnd,int* mesoGuardAbsorbed) {
    return ScaleIncomingDamage(magical(self,edx,stats,cd,basic,secondary,rnd,mesoGuardAbsorbed),secondary,mesoGuardAbsorbed);
}
int Accuracy(Miss original,int* stats,void* cd,void* basic,void* secondary,unsigned rnd) {
    if(activeHit.accuracy==100)return original(stats,cd,basic,secondary,rnd);
    // Both native MISS functions read MobStat level and nACC/nACC_ at 64/68.
    // Use a private copy; never change cached mob templates or player evasion.
    int copy[27];std::memcpy(copy,stats,sizeof(copy));
    long long accuracy=static_cast<long long>(copy[25])+copy[26];
    copy[25]=EnvironmentModel::Scale(int((std::min)(999LL,(std::max)(0LL,accuracy))),activeHit.accuracy);
    copy[26]=0;
    return original(copy,cd,basic,secondary,rnd);
}
int __stdcall PhysicalMiss(int* s,void* c,void* b,void* t,unsigned r){return Accuracy(physicalMiss,s,c,b,t,r);}
int __stdcall MagicalMiss(int* s,void* c,void* b,void* t,unsigned r){return Accuracy(magicalMiss,s,c,b,t,r);}

void ApplyLighting(const World& state,DWORD stamp,DWORD now,bool animate) {
    float minute=std::fmod(state.minute+(state.frozen?0.f:float(now-stamp)/state.msPerMinute),1440.f);
    float target=state.enabled&&state.outdoor?EnvironmentModel::Night(minute):0;
    if(state.enabled&&state.outdoor&&(state.sky==3||state.sky==4||state.sky==5||state.sky==8))target=(std::max)(target,.25f);
    if(!lightInitialized){light=target;lightInitialized=true;}
    else if(animate)light+=((std::max)(-.04f,(std::min)(.04f,target-light)));
    if((light>0||sceneryTinted)&&sceneryRetry.Due(now))try {
        sceneryTinted=true;
        for(auto& layers:scenery)for(auto& entry:layers) {
            unsigned actual=unsigned(Int(entry.layer.p,0xdc));
            if(actual!=entry.last)entry.original=actual;
            unsigned color=EnvironmentModel::Tint(entry.original,state.tint,light*.75f);
            if(color!=actual)Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(entry.layer.p,0xe0)(entry.layer.p,color));
            entry.last=color;
        }
        sceneryTinted=light>0;sceneryRetry={};
    }catch(...){Report("scenery");sceneryRetry.Fail(now);}
}
void ApplyKnownLighting() {
    World state;DWORD stamp;
    {std::lock_guard<std::mutex> lock(mutex);if(!currentField||!worldReceived)return;state=world;stamp=worldTick;}
    ApplyLighting(state,stamp,GetTickCount(),false);
}
void RestoreScene(Restore original,void* self,void* edx,int kind) {
    // Retiring native layers may still be rendered during map fade-out. Release
    // our references without repainting them in daylight before native teardown.
    scenery[kind].clear();int previous=capturing;capturing=kind;
    __try {original(self,edx);} __finally {capturing=previous;}
    ApplyKnownLighting();
}
void __fastcall Tiles(void* s,void* e){RestoreScene(tiles,s,e,0);}
void __fastcall Objects(void* s,void* e){RestoreScene(objects,s,e,1);}
void __fastcall Backs(void* s,void* e){RestoreScene(backs,s,e,2);}
void** __fastcall Layer(void* s,void* e,void** out,int x,int y,unsigned w,unsigned h,int z,VARIANT* canvas,VARIANT* filter) {
    auto result=createLayer(s,e,out,x,y,w,h,z,canvas,filter);
    if(ready&&currentField&&capturing>=0&&result&&*result&&scenery[capturing].size()<4096)try {
        static_cast<IUnknown*>(*result)->AddRef();Captured value;value.layer.p=*result;
        value.original=value.last=unsigned(Int(*result,0xdc));scenery[capturing].push_back(std::move(value));
    }catch(...){Report("capture");}
    return result;
}

// Pure graphics state and all COM calls stay on the game thread. No full-screen
// bitmap is rebuilt per frame; bounded small sprites are moved in native Gr2D.
struct Sprite {Object layer;unsigned color=0;int art=-1,width=0,height=0;uint32_t generation=0;};
auto& particles=*new std::vector<Sprite>;
auto& weatherEffects=*new std::vector<Sprite>;
auto& markers=*new std::vector<Sprite>;
auto& weatherArt=*new std::vector<Object>;
// PCOM may unload before DLL static destructors. Keep the same process-lifetime
// ownership strategy as the renderer, but bound retained art to seven banks.
struct WeatherCanvasBanks {
    std::array<std::vector<Object>,9> banks;
    std::array<size_t,9> pixelBytes{},canvasCounts{};
    Object graphics;
    int active=-1;
};
auto& weatherCanvasBanks=*new WeatherCanvasBanks;
constexpr size_t MaxWeatherCanvasCount=1536;
constexpr size_t MaxWeatherPixelBytes=8*1024*1024;
auto& weatherSimulation=*new WeatherParticles::System;
DWORD particleTick=0;
WeatherParticles::Rect particleMapBounds;
auto& particleGround=*new std::vector<WeatherParticles::GroundSegment>;
bool particleGroundLoaded=false;
struct WeatherDiagnostics {int sky=-1,visibility=-1;unsigned reports=0;DWORD next=0,entered=0;bool waiting=false;} weatherDiagnostics;
float previousCameraX=0,previousCameraY=0;
int particleSky=-1,markerSequence=-1;
int requestedSky=-1,requestedMarker=-1,cancelledMarker=-1;
bool markerAcknowledged=false;
struct OutPacket {int loopback;unsigned char* data;unsigned size;unsigned offset;int encrypted;};
using SendPacket=void(__thiscall*)(void*,OutPacket*);
auto sendPacket=reinterpret_cast<SendPacket>(Native(0x0049637B));
bool Send(const unsigned char* bytes,unsigned size) {
    try {
    void* socket=*reinterpret_cast<void**>(Native(0x00BE7914));if(!socket)return false;
    OutPacket p{0,const_cast<unsigned char*>(bytes),size,0,0};sendPacket(socket,&p);return true;
    }catch(...){Report("send");return false;}
}
bool Acknowledge(const Warning& alert,bool visible) {
    unsigned char bytes[12]={0x08,0x10,1};
    std::memcpy(bytes+3,&alert.map,4);std::memcpy(bytes+7,&alert.sequence,4);bytes[11]=visible?1:0;
    return Send(bytes,sizeof(bytes));
}
Factory FactoryFn(){return reinterpret_cast<Factory>(GetProcAddress(GetModuleHandleW(L"PCOM.dll"),"PcCreateObject"));}
VARIANT Missing(){VARIANT v{};v.vt=VT_ERROR;v.scode=DISP_E_PARAMNOTFOUND;return v;}
VARIANT UnknownValue(void* p){VARIANT v{};v.vt=VT_UNKNOWN;v.punkVal=static_cast<IUnknown*>(p);return v;}
Object Canvas(int width,int height) {
    auto out=New(FactoryFn(),L"Canvas",CanvasIID());
    Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(out.p,0x2c)(out.p,width,height,Integer(0),Integer(2)));
    return out;
}
void Rectangle(void* canvas,int x,int y,int w,int h,unsigned color) {
    Check(Method<HRESULT(__stdcall*)(void*,int,int,int,int,unsigned)>(canvas,0x8c)(canvas,x,y,w,h,color));
}
Object RenderLayer(void* canvas,int x,int y,int z,bool screenSpace=false) {
    auto graphics=*reinterpret_cast<void**>(Native(0x00BF14EC));if(!graphics)throw E_POINTER;
    Object out;
    Check(Method<HRESULT(__stdcall*)(void*,int,int,unsigned,unsigned,int,VARIANT,VARIANT,void**)>(graphics,0x64)
        (graphics,x,y,Int(canvas,0x40),Int(canvas,0x48),z,UnknownValue(canvas),Missing(),&out.p));
    Check(Method<HRESULT(__stdcall*)(void*,int)>(out.p,0x11c)(out.p,1));
    Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(out.p,0xe0)(out.p,0xffffffff));
    if(screenSpace) {
        // Native MakeBack 63D389 calls 4374CB: IWzGr2D::center is slot 5C.
        Object center;Check(Method<HRESULT(__stdcall*)(void*,void**)>(graphics,0x5c)(graphics,&center.p));
        Check(Method<HRESULT(__stdcall*)(void*,VARIANT)>(out.p,0x64)(out.p,UnknownValue(center.p)));
    }
    return out;
}
void Move(void* layer,int x,int y) {
    Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(layer,0x90)(layer,x,y,Missing(),Missing()));
}
Object WeatherCanvas(const WeatherParticles::Art& art) {
    auto out=Canvas(art.width,art.height);
    Check(Method<HRESULT(__stdcall*)(void*,LONG)>(out.p,0x54)(out.p,2));
    int tileW=Int(out.p,0x38),tileH=Int(out.p,0x3c);
    if(tileW<art.width||tileH<art.height)throw E_INVALIDARG;
    Object raw;Check(Method<HRESULT(__stdcall*)(void*,int,int,void**)>(out.p,0x34)(out.p,0,0,&raw.p));
    LONG pitch=0;Value address;
    Check(Method<HRESULT(__stdcall*)(void*,LONG*,VARIANT*)>(raw.p,0x1c)(raw.p,&pitch,&address.v));
    struct Unlock {void* p;RECT r;~Unlock(){Method<HRESULT(__stdcall*)(void*,RECT*)>(p,0x20)(p,&r);}} unlock{raw.p,{0,0,art.width,art.height}};
    if(address.v.vt!=(VT_BYREF|VT_UI4)||!address.v.byref||pitch<art.width*4||pitch>16384)throw E_INVALIDARG;
    for(int y=0;y<art.height;++y)std::memcpy(static_cast<char*>(address.v.byref)+y*pitch,art.pixels.data()+y*art.width,art.width*4);
    return out;
}
void ReturnWeatherArt() {
    auto& cache=weatherCanvasBanks;
    if(cache.active>=0)weatherArt.swap(cache.banks[cache.active]);
    weatherArt.clear();cache.active=-1;
}
void DiscardWeatherArt() {
    weatherArt.clear();
    auto& cache=weatherCanvasBanks;
    for(auto& bank:cache.banks)bank.clear();
    cache.pixelBytes.fill(0);cache.canvasCounts.fill(0);cache.active=-1;
    DreamCanvas::Release(cache.graphics.detach());
}
void UseWeatherArt(int sky,void* graphics) {
    if(!graphics)throw E_POINTER;
    if(sky<1||sky>8||sky==3)throw E_INVALIDARG;
    auto& cache=weatherCanvasBanks;
    if(cache.graphics.p!=graphics) {
        // Holding one owner reference prevents a destroyed graphics object
        // being recreated at the same address and mistaken for a cache hit.
        particles.clear();weatherEffects.clear();DiscardWeatherArt();
        static_cast<IUnknown*>(graphics)->AddRef();cache.graphics.p=graphics;
    }
    ReturnWeatherArt();
    if(!cache.banks[sky].empty()) {
        weatherArt.swap(cache.banks[sky]);cache.active=sky;return;
    }
    size_t bytes=0,count=weatherSimulation.arts.size();
    for(const auto& art:weatherSimulation.arts) {
        if(art.width<=0||art.height<=0||art.width>128||art.height>64
            ||art.pixels.size()!=size_t(art.width)*art.height)throw E_INVALIDARG;
        bytes+=art.pixels.size()*sizeof(uint32_t);
    }
    size_t retainedBytes=0,retainedCount=0;
    for(size_t i=0;i<cache.banks.size();++i){retainedBytes+=cache.pixelBytes[i];retainedCount+=cache.canvasCounts[i];}
    if(!count||count+retainedCount>MaxWeatherCanvasCount||bytes+retainedBytes>MaxWeatherPixelBytes)throw E_OUTOFMEMORY;
    std::vector<Object> created;created.reserve(count);
    for(const auto& art:weatherSimulation.arts)created.push_back(WeatherCanvas(art));
    // A failed partial upload dies with 'created'; only a complete immutable
    // bank is published. Actual seven profiles total 1,242 small canvases.
    weatherArt.swap(created);cache.active=sky;cache.pixelBytes[sky]=bytes;cache.canvasCounts[sky]=count;
}
void PlaceWeatherLayer(void* layer,int x,int y) {
    // RelMove queues relative animation deltas; even an immediate RelMove
    // leaves the old timed movement running. Shape2D put_x/put_y clear that
    // animation list (6C64), as verified through the real Gr2D layer proxies.
    Check(Method<HRESULT(__stdcall*)(void*,int)>(layer,0x24)(layer,x));
    Check(Method<HRESULT(__stdcall*)(void*,int)>(layer,0x2c)(layer,y));
}
void SetParticleArt(Sprite& sprite,int art,int width=0,int height=0) {
    if(sprite.art==art)return;
    if(art<0||size_t(art)>=weatherArt.size())throw E_INVALIDARG;
    if(width<=0||height<=0){width=Int(weatherArt[art].p,0x40);height=Int(weatherArt[art].p,0x48);}
    const bool resized=width!=sprite.width||height!=sprite.height;
    const int x=resized?Int(sprite.layer.p,0x20):0,y=resized?Int(sprite.layer.p,0x28):0;
    // Native buff refresh (7B467C..7B4748) removes the sole canvas with -2,
    // then inserts its replacement. Keep the layer and its movement vector.
    Object removed;
    Check(Method<HRESULT(__stdcall*)(void*,VARIANT,void**)>(sprite.layer.p,0x108)
        (sprite.layer.p,Integer(-2),&removed.p));
    Value result;
    Check(Method<HRESULT(__stdcall*)(void*,void*,VARIANT,VARIANT,VARIANT,VARIANT,VARIANT,VARIANT*)>(sprite.layer.p,0x104)
        (sprite.layer.p,weatherArt[art].p,Missing(),Missing(),Missing(),Missing(),Missing(),&result.v));
    // InsertCanvas preserves the old center when dimensions change. Our model
    // uses top-left positions, so restore that point before the next RelMove.
    if(resized)PlaceWeatherLayer(sprite.layer.p,x,y);
    sprite.art=art;sprite.width=width;sprite.height=height;
}
unsigned RenderWeatherSprites(std::vector<Sprite>& sprites,const std::vector<WeatherParticles::Particle>& model,
    const WeatherScene::View& view,int deadline,bool effects) {
    constexpr float horizon=.05f;
    sprites.resize(model.size());unsigned visible=0;
    for(size_t i=0;i<model.size();++i) {
        auto& sprite=sprites[i];const auto& p=model[i];
        if(p.art<0||size_t(p.art)>=weatherArt.size())throw E_INVALIDARG;
        if(effects&&p.opacity<=0) {
            if(sprite.layer.p&&(sprite.color>>24)){Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(sprite.layer.p,0xe0)(sprite.layer.p,0));sprite.color=0;}
            continue;
        }
        float alpha=WeatherParticles::Visibility(p,view.bounds,view.exclusions,horizon);
        // Empty effect slots allocate no native layer. Existing hidden slots
        // are reusable; their generation prevents interpolating an old event.
        if(!sprite.layer.p) {
            if(effects&&alpha<=0)continue;
            sprite.layer.p=RenderLayer(weatherArt[p.art].p,int(p.x),int(p.y),-0x3fe00000).detach();
            sprite.art=p.art;sprite.width=p.width;sprite.height=p.height;
            Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(sprite.layer.p,0xe0)(sprite.layer.p,0));
        }
        const int actualX=Int(sprite.layer.p,0x20),actualY=Int(sprite.layer.p,0x28);
        if(alpha>0) {
            // Even a newly revealed/recycled slot may still draw its previous
            // native matrix this tick. Validate it before changing position or
            // canvas; never reveal an old path through a newly opened window.
            auto displayed=p;displayed.x=float(actualX);displayed.y=float(actualY);
            displayed.width=(std::max)(sprite.width,p.width);displayed.height=(std::max)(sprite.height,p.height);
            displayed.vx=(p.x+p.vx*horizon-displayed.x)/horizon;
            displayed.vy=(p.y+p.vy*horizon-displayed.y)/horizon;
            alpha=(std::min)(alpha,WeatherParticles::Visibility(displayed,view.bounds,view.exclusions,horizon));
        }
        const bool restart=p.respawned||sprite.generation!=p.generation||!(sprite.color>>24);
        if(alpha>0)SetParticleArt(sprite,p.art,p.width,p.height);
        // End the previous interpolation before scheduling another. Otherwise
        // its remaining delta is added to the new motion and breaks clipping.
        PlaceWeatherLayer(sprite.layer.p,restart?int(std::floor(p.x)):actualX,restart?int(std::floor(p.y)):actualY);
        sprite.generation=p.generation;
        alpha*=1-light*.32f;
        unsigned color=(unsigned(WeatherParticles::Clamp(alpha,0,1)*255)<<24)|0xffffff;
        if(color>>24)++visible;
        if(color!=sprite.color){Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(sprite.layer.p,0xe0)(sprite.layer.p,color));sprite.color=color;}
        // Keep hidden native vectors in sync too. Otherwise their first visible
        // frame can use a stale off-map transform while RelMove catches up.
        Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(sprite.layer.p,0x90)
            (sprite.layer.p,int(std::floor(p.x+p.vx*horizon)),int(std::floor(p.y+p.vy*horizon)),Integer(deadline),Missing()));
    }
    return visible;
}
void ReportWeatherScene(int sky,const WeatherScene::View& view,unsigned visible,DWORD now) {
    const int visibility=!view.bounds.Valid()?0:visible?2:1;
    auto& d=weatherDiagnostics;
    if(d.reports>=8||(d.sky==sky&&d.visibility==visibility)||(d.reports&&LONG(now-d.next)<0))return;
    ++d.reports;d.sky=sky;d.visibility=visibility;d.next=now+2000;
    ClientLog::Append(ClientLog::Component::Lifecycle,
        "event=weather_scene map=%d sky=%d camera=%.0f,%.0f mapBounds=%.0f,%.0f,%.0f,%.0f view=%.0f,%.0f,%.0f,%.0f exclusions=%u particles=%u effects=%u visible=%u",
        mapId,sky,view.cameraX,view.cameraY,particleMapBounds.left,particleMapBounds.top,particleMapBounds.right,particleMapBounds.bottom,
        view.bounds.left,view.bounds.top,view.bounds.right,view.bounds.bottom,unsigned(view.exclusions.size()),unsigned(particles.size()),unsigned(weatherEffects.size()),visible);
    for(size_t i=0;i<(std::min)(view.exclusions.size(),size_t(16));++i) {
        auto r=view.exclusions[i];
        ClientLog::Append(ClientLog::Component::Lifecycle,"event=weather_exclusion class=%08lX rect=%.0f,%.0f,%.0f,%.0f",
            view.exclusionClasses[i],r.left,r.top,r.right,r.bottom);
    }
}
void ParticleFailure(DWORD now,const char* stage,HRESULT result) {
    if(errors++<8)ClientLog::Append(ClientLog::Component::Lifecycle,
        "event=world_environment failure=particles map=%d stage=%s hr=%08lX",mapId,stage,result);
    particles.clear();weatherEffects.clear();ReturnWeatherArt();particleSky=-1;particleTick=0;particleRetry.Fail(now);
}
void RenderParticles(const World& state,DWORD now) {
    int sky=state.enabled&&state.outdoor?state.sky:0;
    if(sky!=requestedSky){requestedSky=sky;particleRetry={};}
    if(!particleRetry.Due(now))return;
    const char* stage="map_bounds";
    try {
    auto graphics=*reinterpret_cast<void**>(Native(0x00bf14ec));
    if(weatherCanvasBanks.graphics.p&&weatherCanvasBanks.graphics.p!=graphics) {
        particles.clear();weatherEffects.clear();DiscardWeatherArt();particleSky=-1;particleTick=0;
    }
    if(!sky||sky==3) {particles.clear();weatherEffects.clear();ReturnWeatherArt();weatherSimulation.Reset(0,{},1);particleSky=sky;particleTick=0;particleRetry={};return;}
    if(!particleMapBounds.Valid())particleMapBounds=WeatherScene::MapBounds(currentField,Native);
    stage="view";
    auto view=WeatherScene::Capture(particleMapBounds,graphics,Client::m_nGameWidth,Client::m_nGameHeight,Native);
    if(!view.bounds.Valid()){particles.clear();weatherEffects.clear();particleTick=0;ReportWeatherScene(sky,view,0,now);return;}
    if(!particleGroundLoaded) {
        particleGroundLoaded=true;
        try {particleGround=WeatherGround::Load(currentField);}
        catch(...) {particleGround.clear();Report("weather_ground");}
    }
    bool rebuild=sky!=particleSky||!particleTick;
    stage="art";
    if(rebuild) {
        particles.clear();weatherEffects.clear();ReturnWeatherArt();
        weatherSimulation.SetGround(WeatherGround::Select(particleGround,view.bounds));
        weatherSimulation.Reset(sky,view.bounds,unsigned(mapId)^now^0x9e3779b9u);
        UseWeatherArt(sky,graphics);
        previousCameraX=view.cameraX;previousCameraY=view.cameraY;
    } else {
        weatherSimulation.SetGround(WeatherGround::Select(particleGround,view.bounds));
        weatherSimulation.Step(float(now-particleTick)/1000,view.bounds,view.cameraX-previousCameraX,view.cameraY-previousCameraY);
    }
    previousCameraX=view.cameraX;previousCameraY=view.cameraY;particleTick=now;particleSky=sky;
    stage="layers";
    // Real v83 Gr2D test verifies RelMove(x,y,deadline,Missing) interpolates.
    // Clip the entire swept rectangle, including the next 50 ms of movement.
    int deadline=Int(graphics,0x14)+50;
    stage="motion";
    unsigned visible=RenderWeatherSprites(particles,weatherSimulation.particles,view,deadline,false);
    visible+=RenderWeatherSprites(weatherEffects,weatherSimulation.effects,view,deadline,true);
    ReportWeatherScene(sky,view,visible,now);
    particleRetry={};
    }catch(HRESULT result){ParticleFailure(now,stage,result);}
    catch(...){ParticleFailure(now,stage,E_FAIL);}
}
void RenderWarning(const Warning& alert,DWORD now,DWORD alertAt) {
    if(alert.sequence!=requestedMarker){requestedMarker=alert.sequence;markerRetry={};markerAcknowledged=false;markers.clear();}
    if(!alert.count){markers.clear();markerAcknowledged=false;return;}
    if(alert.sequence==cancelledMarker)return;
    // A successful receipt starts the server's full warning interval. Keep the
    // marker until its matching clear, including packet latency before settlement.
    if(now-alertAt>=10000){Acknowledge(alert,false);cancelledMarker=alert.sequence;markers.clear();return;}
    if(!markerAcknowledged&&now-alertAt>=unsigned(alert.delay)){markers.clear();return;}
    if(!markerRetry.Due(now))return;
    try {
    if(alert.sequence!=markerSequence) {
        std::vector<Sprite> created;
            auto canvas=Canvas(alert.radius*2+1,131);
            // Filled ellipse plus a bright border: same horizontal/vertical hitbox as server.
            for(int y=-65;y<=65;++y) {
                int half=int(alert.radius*std::sqrt((std::max)(0.,1.-double(y*y)/(65*65))));
                Rectangle(canvas.p,alert.radius-half,y+65,half*2+1,1,0x50ff5038);
                Rectangle(canvas.p,alert.radius-half,y+65,(std::min)(3,half*2+1),1,0xe0ffb050);
                Rectangle(canvas.p,alert.radius+half-(std::min)(2,half*2),y+65,(std::min)(3,half*2+1),1,0xe0ffb050);
            }
            for(int i=0;i<alert.count;++i){Sprite p;p.layer.p=RenderLayer(canvas.p,alert.zones[i].x-alert.radius,alert.zones[i].y-65,-0x3fd00000).detach();created.push_back(std::move(p));}
        markers.swap(created);markerSequence=alert.sequence;
    }
    for(auto& marker:markers)if((unsigned(Int(marker.layer.p,0xdc))>>24)==0)throw E_FAIL;
    if(!markerAcknowledged) {
        if(!Acknowledge(alert,true))throw E_FAIL;
        markerAcknowledged=true;
    }
    markerRetry={};
    }catch(...) {
        Report("warning");markers.clear();markerSequence=-1;markerRetry.Fail(now);
        if(markerAcknowledged){Acknowledge(alert,false);cancelledMarker=alert.sequence;}
    }
}
void Clear() {
    for(auto& layers:scenery)layers.clear();
    particles.clear();weatherEffects.clear();markers.clear();particleSky=requestedSky=-1;markerSequence=requestedMarker=cancelledMarker=-1;
    ReturnWeatherArt();weatherSimulation.SetGround({});weatherSimulation.Reset(0,{},1);particleTick=0;
    particleMapBounds={};particleGround.clear();particleGroundLoaded=false;weatherDiagnostics={};
    markerAcknowledged=false;light=0;lightInitialized=sceneryTinted=false;
    sceneryRetry={};particleRetry={};markerRetry={};seenWorldRevision=0;
    std::lock_guard<std::mutex> lock(mutex);world={};worldReceived=false;warning={};monsters.clear();worldTick=warningTick=0;mapId=0;currentField=nullptr;
}
void OnEnter(void* field,int map) {
    World prepared;DWORD stamp=0;bool hasPrepared=false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        hasPrepared=preparedWorldReceived&&preparedWorld.map==map&&GetTickCount()-preparedWorldTick<5000;
        if(hasPrepared){prepared=preparedWorld;stamp=preparedWorldTick;}
        preparedWorldReceived=false;
    }
    Clear();std::lock_guard<std::mutex> lock(mutex);currentField=field;mapId=map;weatherDiagnostics.entered=GetTickCount();
    if(hasPrepared){world=prepared;worldTick=stamp;worldReceived=true;++worldRevision;}
    ClientLog::Append(ClientLog::Component::Lifecycle,"event=world_environment enter=%d prepared=%d",map,hasPrepared?1:0);
}
void OnLeave(void* field) {
    if(field!=currentField)return;
    Clear();std::lock_guard<std::mutex> lock(mutex);currentField=nullptr;mapId=0;
}
struct WeatherFrameSample {
    bool enabled=false;
    int sky=-1;
    DWORD started=0;
    unsigned firstFrame=0, updates=0, reports=0;
    double totalWeatherMs=0, maxWeatherMs=0;
};
WeatherFrameSample frameSample;

void OnLoaded() {
    if(!ready)return;
    frameSample={};
    if((mapId==551030100 || mapId==551030200)
        && GetFileAttributesW(L"logs\\weather-movement.enabled")!=INVALID_FILE_ATTRIBUTES) {
        auto graphics=*reinterpret_cast<void**>(Native(0x00bf14ec));
        frameSample.enabled=WardrobeClip::InstallFrameCounter(graphics);
        ClientLog::Append(ClientLog::Component::Lifecycle,
            "event=weather_frame_capture map=%d enabled=%d",mapId,int(frameSample.enabled));
    }
    ApplyKnownLighting(); // Before the first frame/fade-in, not the next Update.
    unsigned char bytes[]={0x07,0x10,2,0x45,0x57};bool sent=Send(bytes,sizeof(bytes));
    ClientLog::Append(ClientLog::Component::Lifecycle,"event=world_environment ready_sent=%d map=%d",sent?1:0,mapId);
}
void OnUpdate() {
    DWORD now=GetTickCount();if(now-lastFrame<30)return;lastFrame=now;
    World state;Warning alert;DWORD stamp,alertStamp;unsigned revision;bool hasWorld;
    {std::lock_guard<std::mutex> lock(mutex);if(!currentField)return;state=world;alert=warning;stamp=worldTick;alertStamp=warningTick;revision=worldRevision;hasWorld=worldReceived;}
    if(revision!=seenWorldRevision){seenWorldRevision=revision;particleRetry.Refresh(now);sceneryRetry.Refresh(now);}
    if(!hasWorld) { // Wait for the first authoritative snapshot, including map ID 0.
        if(!weatherDiagnostics.waiting&&now-weatherDiagnostics.entered>=5000) {
            weatherDiagnostics.waiting=true;
            ClientLog::Append(ClientLog::Component::Lifecycle,"event=world_environment waiting_for_snapshot=1 map=%d",mapId);
        }
        return;
    }
    using Clock=std::chrono::steady_clock;
    Clock::time_point before;
    if(frameSample.enabled) {
        before=Clock::now();
        if(frameSample.sky!=state.sky) {
            frameSample.sky=state.sky;
            frameSample.started=now;
            frameSample.firstFrame=WardrobeClip::CompletedFrames();
            frameSample.updates=0;
            frameSample.totalWeatherMs=frameSample.maxWeatherMs=0;
        }
    }
    ApplyLighting(state,stamp,now,true);
    RenderParticles(state,now);
    RenderWarning(alert,now,alertStamp);
    if(frameSample.enabled) {
        double cost=std::chrono::duration<double,std::milli>(Clock::now()-before).count();
        frameSample.totalWeatherMs+=cost;
        frameSample.maxWeatherMs=(std::max)(frameSample.maxWeatherMs,cost);
        ++frameSample.updates;
        DWORD elapsed=now-frameSample.started;
        if(elapsed>=1000) {
            unsigned frames=WardrobeClip::CompletedFrames();
            ClientLog::Append(ClientLog::Component::Lifecycle,
                "event=weather_frames map=%d sky=%d elapsedMs=%lu frames=%u fps=%.1f weatherUpdates=%u weatherAvgMs=%.2f weatherMaxMs=%.2f particles=%u",
                mapId,state.sky,elapsed,frames-frameSample.firstFrame,(frames-frameSample.firstFrame)*1000.0/elapsed,
                frameSample.updates,frameSample.totalWeatherMs/frameSample.updates,frameSample.maxWeatherMs,unsigned(particles.size()));
            frameSample.started=now;
            frameSample.firstFrame=frames;
            frameSample.updates=0;
            frameSample.totalWeatherMs=frameSample.maxWeatherMs=0;
            if(++frameSample.reports>=600)frameSample.enabled=false;
        }
    }
}
}

bool WorldEnvironment::HandlePacket(const unsigned char* data,unsigned long length) {
    if(!data||length<6)return false;
    unsigned op=EnvironmentModel::U16(data+4);
    if(op==0xed&&length>=10) {
        std::lock_guard<std::mutex> lock(mutex);monsters.erase(EnvironmentModel::I32(data+6));return false;
    }
    if(op<0x1013||op>0x1016)return false;
    if(!ready)return true;
    const auto* p=data+6;unsigned n=length-6;
    std::lock_guard<std::mutex> lock(mutex);
    if(op==0x1013){World next;if(EnvironmentModel::Decode(p,n,next)){
        preparedWorld=next;preparedWorldTick=GetTickCount();preparedWorldReceived=true;
        // A destination snapshot prepares only that map. Never change the
        // departing map's lighting or carry monster/ambush state across maps.
        if(currentField&&next.map==mapId) {
            if(!worldReceived||world.sky!=next.sky||world.outdoor!=next.outdoor||world.enabled!=next.enabled)
                ClientLog::Append(ClientLog::Component::Lifecycle,"event=world_environment snapshot=1 map=%d sky=%d outdoor=%d enabled=%d",mapId,next.sky,next.outdoor?1:0,next.enabled?1:0);
            world=next;worldReceived=true;worldTick=preparedWorldTick;++worldRevision;
        }
    }return true;}
    if(!currentField)return true;
    if(op==0x1014){int map,oid;Rule rule;if(EnvironmentModel::Decode(p,n,map,oid,rule)&&map==mapId){if(monsters.size()<4096||monsters.count(oid))monsters[oid]=rule;}}
    else if(op==0x1015){Warning next;if(EnvironmentModel::Decode(p,n,next)&&next.map==mapId&&next.sequence>warning.sequence){warning=next;warningTick=GetTickCount();}}
    else if(n==9&&p[0]==1&&EnvironmentModel::I32(p+1)==mapId&&EnvironmentModel::I32(p+5)==warning.sequence) {
        warning.count=0; // Keep the sequence so delayed prepare packets cannot revive it.
    }
    return true;
}
bool WorldEnvironment::Initialize(bool fieldReady,bool userReady) {
    if(ready)return true;
    if(!fieldReady||!userReady)return false;
    struct CheckBytes{DWORD address;const char* bytes;unsigned n;};
    const CheckBytes checks[]={
        {0x00416563,"\x55\x8b\xec\x8b\x45\x08",6},
        {0x009581a9,"\xb8\xe0\xe9\xad\x00",5},{0x0079309f,"\x55\x8b\xec\x83\xec\x20",6},
        {0x0079345e,"\x55\x8b\xec\x83\xec\x1c",6},{0x0079286e,"\x55\x8b\xec\x51\x51",5},
        {0x007929ca,"\x55\x8b\xec\x83\xec\x10",6},{0x0063a100,"\xb8\x83\xd3\xa9\x00",5},
        {0x0063aa7e,"\xb8\xac\xd4\xa9\x00",5},{0x0063cbba,"\xb8\x5c\xd9\xa9\x00",5},
        {0x00426c7e,"\x55\x8b\xec\x51\x53\x56",6},
        {0x009e435b,"\xa1\x58\x16\xbf\x00",5},
        {0x0043784a,"\x81\xc6\xf0\x00\x00\x00",6},
        {0x0048bba9,"\x8b\x81\xdc\x00\x00\x00",6},
        {0x00641f02,"\x8b\x46\x2c",3},{0x00641f13,"\x8b\x3d\xa0\xbf\xbe\x00\x8b\x47\x24",9},
        {0x00641f84,"\x8b\x47\x28\x83\xe8\x3c",6},{0x00641fe9,"\x8b\x47\x2c\x83\xc0\x14",6},
        {0x0064204b,"\x8b\x47\x30\x83\xc0\x64",6},
        {0x008cfd08,"\xc7\x06\x80\xba\xb3\x00",6},
        {0x008de844,"\x2b\x8e\xfc\x0c\x00\x00",6}};
    for(const auto& c:checks)if(std::memcmp(reinterpret_cast<void*>(Native(c.address)),c.bytes,c.n)){Report("signature");return false;}
    struct Hook{void** target;void* replacement;};
    const Hook hooks[]={
        {reinterpret_cast<void**>(&hit),OnHit},{reinterpret_cast<void**>(&physical),PhysicalDamage},
        {reinterpret_cast<void**>(&magical),MagicalDamage},{reinterpret_cast<void**>(&physicalMiss),PhysicalMiss},
        {reinterpret_cast<void**>(&magicalMiss),MagicalMiss},{reinterpret_cast<void**>(&tiles),Tiles},
        {reinterpret_cast<void**>(&objects),Objects},{reinterpret_cast<void**>(&backs),Backs},
        {reinterpret_cast<void**>(&createLayer),Layer}};
    for(unsigned i=0;i<_countof(hooks);++i) {
        if(Memory::SetHook(true,hooks[i].target,hooks[i].replacement))continue;
        while(i>0){--i;Memory::SetHook(false,hooks[i].target,hooks[i].replacement);}
        Report("hooks");return false;
    }
    Hooks()={OnEnter,OnLoaded,OnLeave,OnUpdate};ready=true;
    ClientLog::Append(ClientLog::Component::Lifecycle,"event=world_environment initialized=1 version=2");return true;
}
