#pragma once
#include "ModernCapeEffects.h"
#include "WeaponParticleField.h"
#include <memory>

namespace ModernWeaponParticles {
using namespace MixedDyeResources;
using ModernCapeEffects::Number;
using ModernCapeEffects::Resource;
using ModernCapeEffects::Borrow;

inline float Scalar(void* property,const std::wstring& key,float fallback=0) {
    Value v;Get(property,key,&v.v);
    if(Empty(v.v))return fallback;
    float n;
    if(v.v.vt==VT_R4)n=v.v.fltVal;
    else if(v.v.vt==VT_I4)n=float(v.v.lVal);
    else throw E_INVALIDARG;
    if(!std::isfinite(n) || std::abs(n)>10000)throw E_INVALIDARG;
    return n;
}
inline WeaponParticleField::Range Range(void* property,const std::wstring& key) {
    return {Scalar(property,key),Scalar(property,key+L"Var")};
}
inline void ReadSource(void* manager,const std::wstring& name,WeaponParticleField::Field& field) {
    if(name.empty() || name.size()>128 || name.find_first_of(L"/\\")!=std::wstring::npos)throw E_INVALIDARG;
    auto source=Resource(L"Effect/particle.img/"+name,manager);
    auto root=Query(source.v,PropertyIID());if(!root.p)throw E_INVALIDARG;
    auto gravity=Resolve(root.p,L"GRAVITY"),art=Resolve(root.p,L"texture");
    auto g=Query(gravity.v,PropertyIID()),texture=Query(art.v,CanvasIID());
    // Only implement the actual continuous, additive gravity schema. Don't
    // render an unsupported radial emitter or blend mode as a different effect.
    if(!g.p || !texture.p || Scalar(root.p,L"duration")!=-1 ||
       Number(root.p,L"blendFuncSrc",0)!=5 || Number(root.p,L"blendFuncDst",0)!=2 ||
       Number(root.p,L"opacityModifyRGB",0) || Number(root.p,L"positionType",0) ||
       Number(g.p,L"rotationIsDir",0))throw E_INVALIDARG;
    auto& p=field.p;
    p.count=Number(root.p,L"totalParticle",0);
    p.life=Range(root.p,L"life");p.deltaTime=Scalar(root.p,L"DeltaTime",1);
    p.angle=Range(root.p,L"angle");p.speed=Range(g.p,L"speed");
    p.x={Scalar(root.p,L"posX"),Scalar(root.p,L"posVarX")};
    p.y={Scalar(root.p,L"posY"),Scalar(root.p,L"posVarY")};
    p.gravityX=Scalar(g.p,L"x");p.gravityY=Scalar(g.p,L"y");
    p.radial=Range(g.p,L"radialAccel");p.tangent=Range(g.p,L"tangentialAccel");
    p.startSize=Range(root.p,L"startSize");p.endSize=Range(root.p,L"endSize");
    p.startSpin=Range(root.p,L"startSpin");p.endSpin=Range(root.p,L"endSpin");
    p.startColor=Number(root.p,L"startColor",-1);p.startVar=Number(root.p,L"startColorVar",0);
    p.endColor=Number(root.p,L"endColor",-1);p.endVar=Number(root.p,L"endColorVar",0);
    p.point0=Scalar(root.p,L"MiddlePoint0")*.01f;p.point1=Scalar(root.p,L"MiddlePoint1")*.01f;
    p.alpha0=Scalar(root.p,L"MiddlePointAlpha0");p.alpha1=Scalar(root.p,L"MiddlePointAlpha1");
    const float size=(std::max)(p.startSize.value+std::abs(p.startSize.variation),p.endSize.value+std::abs(p.endSize.variation));
    if(p.count<1 || p.count>1024 || p.life.value<.02f || p.life.value+std::abs(p.life.variation)>60 ||
       p.deltaTime<=0 || p.deltaTime>4 || size<=0 || size>256 || size*size*p.count>1000000 ||
       p.alpha0<0 || p.alpha0>255 || p.alpha1<0 || p.alpha1>255)throw E_INVALIDARG;
    auto& t=field.texture;
    t.width=Int(texture.p,0x40);t.height=Int(texture.p,0x48);
    if(t.width<=0 || t.height<=0 || t.width>1024 || t.height>1024)throw E_INVALIDARG;
    t.pixels.reserve(t.width*t.height);
    for(int y=0;y<t.height;++y)for(int x=0;x<t.width;++x)
        t.pixels.push_back(t.Premultiply(Pixel(texture.p,x,y,t.width,t.height)));
}

// Lock only our writable ARGB canvas. Gr2D invalidates the changed tile on
// unlock, so existing avatar layers see new pixels without re-inserting art.
inline void Upload(void* canvas,const WeaponParticleField::Field& f) {
    const int tw=Int(canvas,0x38),th=Int(canvas,0x3c);
    if(tw<1 || th<1 || tw>4096 || th>4096)throw E_INVALIDARG;
    for(int y=0;y<f.height;y+=th)for(int x=0;x<f.width;x+=tw) {
        Object tile;
        Check(Method<HRESULT(__stdcall*)(void*,int,int,void**)>(canvas,0x34)(canvas,x,y,&tile.p));
        if(!tile.p)throw E_POINTER;
        LONG pitch=0;Value address;
        Check(Method<HRESULT(__stdcall*)(void*,LONG*,VARIANT*)>(tile.p,0x1c)(tile.p,&pitch,&address.v));
        RECT r={0,0,(std::min)(tw,f.width-x),(std::min)(th,f.height-y)};
        const bool valid=address.v.vt==(VT_BYREF|VT_UI4) && address.v.byref && pitch>=r.right*4 && pitch<=16384;
        if(valid)for(int row=0;row<r.bottom;++row)
            std::memcpy(static_cast<BYTE*>(address.v.byref)+row*pitch,f.pixels.data()+(row+y)*f.width+x,r.right*4);
        Check(Method<HRESULT(__stdcall*)(void*,RECT*)>(tile.p,0x20)(tile.p,&r));
        if(!valid)throw E_INVALIDARG;
    }
}
struct Stream {
    WeaponParticleField::Field field;
    Object canvas;
    DWORD last=0;
    void Load(void* manager,const std::wstring& name,DWORD now) {
        ReadSource(manager,name,field);
        field.Initialize(unsigned(std::hash<std::wstring>{}(name)));
        auto factory=reinterpret_cast<Factory>(GetProcAddress(GetModuleHandleW(L"PCOM.dll"),"PcCreateObject"));
        if(!factory)throw E_POINTER;
        canvas.p=New(factory,L"Canvas",CanvasIID()).detach();
        Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(canvas.p,0x2c)
            (canvas.p,field.width,field.height,Integer(0),Integer(2)));
        using PutInt=HRESULT(__stdcall*)(void*,int);
        Check(Method<PutInt>(canvas.p,0x54)(canvas.p,2));
        Check(Method<PutInt>(canvas.p,0x70)(canvas.p,field.cx));
        Check(Method<PutInt>(canvas.p,0x78)(canvas.p,field.cy));
        last=now-30;
    }
    void Animate(DWORD now) {
        const DWORD elapsed=now-last;
        if(elapsed<30)return;
        field.Advance((std::min)(elapsed,100ul)*.001f);
        field.Paint();Upload(canvas.p,field);last=now;
    }
};
struct Attachment {
    std::wstring name;
    int x,y,z;
};
inline POINT Point(void* parent,const wchar_t* path) {
    auto value=Resolve(parent,path);auto v=Query(value.v,VectorIID());
    if(!v.p)throw E_INVALIDARG;
    POINT pt{Int(v.p,0x20),Int(v.p,0x28)};
    if(pt.x < -2048 || pt.x>2048 || pt.y < -2048 || pt.y>2048)throw E_INVALIDARG;
    return pt;
}
inline std::vector<Attachment> ReadAttachments(void* root,int type,const std::wstring& action) {
    std::vector<Attachment> result;
    // Read through the existing common-weapon adapter. Keep explicit gun
    // poses and absent actions intact, including an intentionally empty jump.
    const auto branch=std::to_wstring(type);
    auto source=Resolve(root,branch);if(!Query(source.v,PropertyIID()).p)return result;
    const auto path=branch+L"/"+action;
    auto pose=Resolve(root,path);if(!Query(pose.v,PropertyIID()).p)return result;
    auto node=Resolve(root,path+L"/particle");auto entries=Query(node.v,PropertyIID());
    if(!entries.p)return result;
    for(const auto& key:Names(entries.p)) {
        if(key.empty() || key.find_first_not_of(L"0123456789")!=std::wstring::npos)continue;
        auto v=Resolve(root,path+L"/particle/"+key);auto entry=Query(v.v,PropertyIID());
        if(!entry.p)continue;
        auto name=Resolve(entry.p,L"particleName");
        if(name.v.vt!=VT_BSTR || !name.v.bstrVal)continue;
        auto offset=Point(entry.p,L"origin"),anchor=Point(entry.p,L"map/navel");
        const int z=Number(entry.p,L"z",0);
        if(z < -100 || z>100 || result.size()>=8)throw E_INVALIDARG;
        result.push_back({name.v.bstrVal,offset.x-anchor.x,offset.y-anchor.y,z});
    }
    return result;
}
inline std::vector<POINT> BodyOffsets(void* manager,const std::wstring& action) {
    auto image=Resource(L"Character/00002000.img",manager);
    auto root=Query(image.v,PropertyIID());if(!root.p)throw E_INVALIDARG;
    std::vector<POINT> result;
    for(int i=0;i<64;++i) {
        auto path=action+L"/"+std::to_wstring(i);
        auto frame=Resolve(root.p,path);if(Empty(frame.v))break;
        auto value=Resolve(root.p,path+L"/body");auto body=Query(value.v,CanvasIID());
        if(!body.p)throw E_INVALIDARG;
        auto meta=CanvasProperty(body.p);
        result.push_back(Point(meta.p,L"map/navel"));
    }
    return result;
}
struct Sprite {
    Attachment pose;
    std::shared_ptr<Stream> stream;
    Object layer;
    void Show(void* graphics,void* body,void* owner,POINT navel,int flip,unsigned color,DWORD now) {
        stream->Animate(now);
        VARIANT missing{};missing.vt=VT_ERROR;missing.scode=DISP_E_PARAMNOTFOUND;
        if(!layer.p) {
            Check(Method<HRESULT(__stdcall*)(void*,int,int,unsigned,unsigned,int,VARIANT,VARIANT,void**)>(graphics,0x64)
                (graphics,0,0,0,0,pose.z,Borrow(stream->canvas.p),missing,&layer.p));
            if(!layer.p)throw E_POINTER;
            Check(Method<HRESULT(__stdcall*)(void*,VARIANT)>(layer.p,0x64)(layer.p,Borrow(body)));
            Check(Method<HRESULT(__stdcall*)(void*,VARIANT)>(layer.p,0xfc)(layer.p,Borrow(owner)));
            Check(Method<HRESULT(__stdcall*)(void*,int)>(layer.p,0xf4)(layer.p,1)); // SRCALPHA + ONE
        }
        Check(Method<HRESULT(__stdcall*)(void*,int)>(layer.p,0xd8)(layer.p,flip));
        Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(layer.p,0xe0)(layer.p,color));
        Check(Method<HRESULT(__stdcall*)(void*,int)>(layer.p,0x11c)(layer.p,1));
        const int x=navel.x+pose.x,y=navel.y+pose.y;
        Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(layer.p,0x90)
            (layer.p,(flip?-x:x)-stream->field.cx,y-stream->field.cy,missing,missing));
    }
};
struct State {
    int sticker=0,type=0;
    void* body=nullptr;
    void* owner=nullptr;
    std::wstring action;
    std::vector<POINT> offsets;
    std::vector<Sprite> sprites;
    DWORD retry=0;
};
struct Cache {
    void* manager=nullptr;
    void* graphics=nullptr;
    std::map<void*,State> avatars;
    std::map<std::wstring,std::shared_ptr<Stream>> streams;
    std::shared_ptr<Stream> GetStream(const std::wstring& name,DWORD now) {
        auto it=streams.find(name);if(it!=streams.end())return it->second;
        if(streams.size()>=12) {
            auto idle=std::find_if(streams.begin(),streams.end(),[](const auto& kv){return kv.second.use_count()==1;});
            if(idle==streams.end())throw E_OUTOFMEMORY;
            streams.erase(idle);
        }
        auto stream=std::make_shared<Stream>();stream->Load(manager,name,now);
        streams.emplace(name,stream);return stream;
    }
};
inline Cache& Cached(){static auto* cache=new Cache;return *cache;}
inline void Select(Cache& cache,State& state,const std::wstring& action,DWORD now) {
    state.action=action;state.sprites.clear();state.offsets.clear();
    wchar_t path[64];swprintf_s(path,L"Character/Weapon/%08d.img",state.sticker);
    auto value=Resource(path,cache.manager);auto root=Query(value.v,PropertyIID());if(!root.p)return;
    auto attachments=ReadAttachments(root.p,state.type,action);
    if(attachments.empty())return;
    state.offsets=BodyOffsets(cache.manager,action);
    if(state.offsets.empty())return;
    for(auto& entry:attachments) {
        try {
            auto stream=cache.GetStream(entry.name,now);
            state.sprites.push_back({std::move(entry),std::move(stream),{}});
        } catch(HRESULT) {
            // A future weapon may reference more than one particle schema.
            // Keep supported siblings visible when one definition is absent.
            static LONG reports=0;
            if(InterlockedIncrement(&reports)<=16)
                CrashReporter::RecordEvent("equipment.weapon-particle","item=%d type=%d definition_skipped",state.sticker,state.type);
        }
    }
}
inline void TickAt(void* avatar,void* manager,void* graphics,const std::wstring& action,int flip,DWORD now) {
    auto& cache=Cached();
    if(cache.manager!=manager || cache.graphics!=graphics) {
        cache.avatars.clear();cache.streams.clear();cache.manager=manager;cache.graphics=graphics;
    }
    if(!avatar || !manager || !graphics)return;
    auto bytes=static_cast<BYTE*>(avatar);
    auto read=[&](int offset){int v;std::memcpy(&v,bytes+offset,4);return v;};
    // CAvatar starts with a vtable. AvatarLook +15 is the weapon sticker,
    // +45 the underlying weapon. The latter selects the WZ type branch.
    const int sticker=read(0x19),type=read(0x49)/10000%100;
    auto body=*reinterpret_cast<void**>(bytes+0x10b8),owner=*reinterpret_cast<void**>(bytes+0x10c8);
    if(sticker/10000!=170 || type<=0 || !body || !owner || read(0x4a0) || read(0x4b4) ||
       (ModernCapeEffects::HiddenByChair() && ModernCapeEffects::HiddenByChair()(avatar,sticker))) {
        cache.avatars.erase(avatar);return;
    }
    if(cache.avatars.size()>=512 && !cache.avatars.count(avatar))return;
    auto& state=cache.avatars[avatar];
    if(state.sticker!=sticker || state.type!=type || state.owner!=owner || state.body!=body) {
        state.sticker=sticker;state.type=type;state.owner=owner;state.body=body;
        state.action.clear();state.sprites.clear();state.retry=0;
    }
    try {
        if(state.action==action && state.retry && LONG(now-state.retry)<0)return;
        if(state.action!=action || state.retry) {
            state.retry=0;
            Select(cache,state,action,now);
        }
        if(state.sprites.empty())return;
        const auto color=VisitorsPhase::LimitColor(avatar,unsigned(Int(owner,0xdc)));
        if(!(color>>24) || !Int(owner,0x118)) {
            for(auto& s:state.sprites)DreamCanvas::Release(s.layer.detach());
            return;
        }
        // CAvatar::Update (452795,452805) advances the regular pose bank
        // at +4F0. Use its body frame instead of a second animation clock.
        const unsigned index=unsigned(read(0x4f0));
        auto navel=state.offsets[index<state.offsets.size()?index:0];
        for(auto& s:state.sprites)s.Show(graphics,body,owner,navel,flip,color,now);
    } catch(...) {
        state.sprites.clear();state.retry=now+2000;
        static LONG reports=0;
        if(InterlockedIncrement(&reports)<=16)
            CrashReporter::RecordEvent("equipment.weapon-particle","item=%d type=%d load_or_draw_failed",sticker,type);
    }
}
inline void Tick(void* avatar,void* manager,void* graphics,const std::wstring& action,int flip) {
    TickAt(avatar,manager,graphics,action,flip,GetTickCount());
}
inline void Install(bool enabled) {
    ModernCapeEffects::UpdateWeaponParticles()=enabled?Tick:nullptr;
    ModernCapeEffects::OnWeaponDestroyed()=enabled?+[](void* avatar){Cached().avatars.erase(avatar);}:nullptr;
}
}
