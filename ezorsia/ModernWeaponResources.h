#pragma once
#include "MixedDyeResources.h"
#include "CrashReporter.h"
#include <mutex>

// CItemInfo::GetCharacterImg (5C94A1) returns a resource property which the
// v83 action loader indexes by the equipped weapon's type. Modern universal
// cash weapons can store common actions under 30, with a separate gun (49)
// or katana (54) variant.
// Supply that schema in memory; retain the original IMG and each real type.
namespace ModernWeaponResources {
using namespace MixedDyeResources;
using Getter = HRESULT(__stdcall*)(void*, BSTR, VARIANT, VARIANT, VARIANT*);
inline bool Match(BSTR path, std::wstring& root, std::wstring& suffix, bool& cap) {
    if (!path || SysStringLen(path)<26 || SysStringLen(path)>256) return false;
    const wchar_t* p=path;
    if (*p==L'/') ++p;
    if (wcsncmp(p,L"Data/",5)==0) p+=5;
    constexpr wchar_t weaponPrefix[]=L"Character/Weapon/0170",capPrefix[]=L"Character/Cap/0100";
    cap=!wcsncmp(p,capPrefix,_countof(capPrefix)-1);
    const size_t n=cap?_countof(capPrefix)-1:_countof(weaponPrefix)-1;
    if(!cap && wcsncmp(p,weaponPrefix,n))return false;
    for(size_t i=n;i<n+4;++i)if(p[i]<L'0'||p[i]>L'9')return false;
    if(wcsncmp(p+n+4,L".img",4) || (p[n+8] && p[n+8]!=L'/'))return false;
    root.assign(p,n+8);suffix=p[n+8]?p+n+9:L"";return true;
}
inline bool Numeric(const std::wstring& s){return !s.empty() && s.find_first_not_of(L"0123456789")==std::wstring::npos;}
// 083 follows a UOL at a canvas, but a UOL replacing the whole numbered
// frame cannot be queried as a property (e.g. stabO1/0 -> ../walk1/0).
// Expand only those aliases. Keep each original layer, including back art.
inline Object AdaptCap(void* original,Factory factory) {
    auto cash=Resolve(original,L"info/cash"),slot=Resolve(original,L"info/islot");
    if(cash.v.vt!=VT_I4 || cash.v.lVal!=1 || slot.v.vt!=VT_BSTR || !slot.v.bstrVal ||
       (wcscmp(slot.v.bstrVal,L"Cp") && wcscmp(slot.v.bstrVal,L"HrCp")))return {};
    std::map<std::wstring,Object> actions;
    const auto keys=Names(original);
    for(const auto& key:keys) {
        if(key==L"info" || key==L"default" || key==L"backDefault")continue;
        Value value;Get(original,key,&value.v);auto action=Query(value.v,PropertyIID());
        if(!action.p)continue;
        std::map<std::wstring,Object> frames;
        const auto numbers=Names(action.p);
        for(const auto& number:numbers) {
            if(!Numeric(number))continue;
            Value raw;Get(action.p,number,&raw.v);
            if(!Query(raw.v,UolIID()).p)continue;
            try {
                auto linked=Resolve(original,key+L"/"+number);
                auto target=Query(linked.v,PropertyIID());
                if(target.p && !Query(linked.v,CanvasIID()).p)frames.emplace(number,std::move(target));
            }catch(HRESULT){ /* Leave broken links to the native resource reader. */ }
        }
        if(frames.empty())continue;
        auto copy=New(factory,L"Property",PropertyIID());
        for(const auto& number:numbers) {
            auto found=frames.find(number);
            if(found!=frames.end())PutObject(copy.p,number,found->second.p);
            else {Value frame;Get(action.p,number,&frame.v);Put(copy.p,number,frame.v);}
        }
        actions.emplace(key,std::move(copy));
    }
    if(actions.empty())return {};
    auto out=New(factory,L"Property",PropertyIID());
    for(const auto& key:keys) {
        auto found=actions.find(key);
        if(found!=actions.end())PutObject(out.p,key,found->second.p);
        else {Value originalValue;Get(original,key,&originalValue.v);Put(out.p,key,originalValue.v);}
    }
    return out;
}
inline Object Adapt(void* original,Factory factory) {
    const auto names=Names(original);
    std::set<std::wstring> types;
    for(const auto& key:names)if(Numeric(key))types.insert(key);
    // This exact modern schema and the complete swing/shoot repertoire distinguish
    // a universal weapon from an old sticker restricted to one weapon category.
    const bool hasGun=types==std::set<std::wstring>{L"30",L"49"};
    const bool hasKatana=types==std::set<std::wstring>{L"30",L"54"};
    if(!hasGun && !hasKatana)return Object();
    auto cash=Resolve(original,L"info/cash"),slot=Resolve(original,L"info/islot");
    if(cash.v.vt!=VT_I4 || cash.v.lVal!=1 || slot.v.vt!=VT_BSTR || wcscmp(slot.v.bstrVal,L"Wp"))return Object();
    for(const auto* action:{L"stand1",L"stand2",L"swingO1",L"swingT1",L"swingP1",L"stabO1",L"shoot1"}) {
        auto value=Resolve(original,std::wstring(L"30/")+action);
        if(!Query(value.v,PropertyIID()).p)return Object();
    }
    if(hasKatana) {
        // A separate katana action set provides no gun art. Verify the common
        // shooting poses before exposing the common node to guns as well.
        for(const auto* action:{L"30/shoot2",L"30/shootF"}) {
            auto pose=Resolve(original,action);
            if(!Query(pose.v,PropertyIID()).p)return Object();
        }
    }
    auto common=Resolve(original,L"30");
    if(!Query(common.v,PropertyIID()).p)return Object();
    auto out=New(factory,L"Property",PropertyIID());
    for(const auto& key:names){Value value;Get(original,key,&value.v);Put(out.p,key,value.v);}
    for(const auto* key:{L"31",L"32",L"33",L"37",L"38",L"40",L"41",L"42",L"43",L"44",L"45",L"46",L"47",L"48"})
        Put(out.p,key,common.v);
    if(hasKatana)Put(out.p,L"49",common.v);
    return out;
}
struct Cache {std::recursive_mutex mutex;void* manager=nullptr;std::map<std::wstring,Object> roots;};
inline Cache& Cached(){static auto* p=new Cache;return *p;}
inline HRESULT GetObject(Getter native,Factory factory,void* manager,BSTR path,VARIANT a,VARIANT b,VARIANT* result) {
    static thread_local bool building=false;
    if(building)return native(manager,path,a,b,result);
    std::wstring root,suffix;bool cap=false;
    if(!Match(path,root,suffix,cap))return native(manager,path,a,b,result);
    if(!result)return E_POINTER;
    try {
        auto& cache=Cached();std::lock_guard<std::recursive_mutex> lock(cache.mutex);
        if(cache.manager!=manager){cache.roots.clear();cache.manager=manager;}
        auto found=cache.roots.find(root);
        if(found==cache.roots.end()) {
            struct Guard {bool& flag;Guard(bool& v):flag(v){flag=true;}~Guard(){flag=false;}} guard(building);
            BSTR name=SysAllocString(root.c_str());if(!name)throw E_OUTOFMEMORY;
            Value value;HRESULT hr=native(manager,name,a,b,&value.v);SysFreeString(name);Check(hr);
            auto original=Query(value.v,PropertyIID());if(!original.p)throw E_NOINTERFACE;
            auto replacement=cap?AdaptCap(original.p,factory):Adapt(original.p,factory);
            if(cache.roots.size()>=256)cache.roots.clear();
            found=cache.roots.emplace(root,std::move(replacement)).first;
            if(found->second.p && !cap) {
                static LONG reports=0;
                if(InterlockedIncrement(&reports)<=32)CrashReporter::RecordEvent("equipment.weapon-schema","modern common actions adapted; source unchanged");
            }
        }
        if(!found->second.p)return native(manager,path,a,b,result);
        auto value=Resolve(found->second.p,suffix);
        // Deep canvas metadata lookups retain native behavior if the property
        // reader cannot traverse a canvas. The root/type lookups are the fix.
        VariantInit(result);Check(ResourceVariant::Copy(result,&value.v));return S_OK;
    } catch(...) {return native(manager,path,a,b,result);}
}
}
