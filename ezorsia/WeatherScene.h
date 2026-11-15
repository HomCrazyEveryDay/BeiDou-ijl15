#pragma once
#include "WeatherParticles.h"

// GMS083: CMapLoadable::CalcViewRange (641EF1) shrinks the map's VR by
// half the viewport and stores CAMERA-CENTER limits at +F0. They may collapse
// to a point and are NOT a drawable rectangle. Read the original VR properties
// from +2C, with the same foothold-space fallbacks as that native function.
// CWndMan's ZList<CWnd*> tail is BF1658 (9E435B..9E4385). A node's
// value is +10 and previous node +08. CWnd width/height are +24/+28.
// CWnd::GetAbsLeft/Top (9E03C5/9E0447) subtract the manager's vector +DC
// from layer +18; native hit testing uses exactly these coordinates.
// Used on the game thread only. No raw game pointer is retained between ticks.
namespace WeatherScene {
using WeatherParticles::Rect;
struct View {Rect bounds;std::vector<Rect> exclusions;std::vector<DWORD> exclusionClasses;float cameraX=0,cameraY=0;};
inline bool Copy(const void* source,void* target,size_t size) {
    if(!source)return false;
    __try {std::memcpy(target,source,size);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
template<class T> T Read(const void* base,ptrdiff_t offset=0) {
    T value{};if(!base||!Copy(static_cast<const unsigned char*>(base)+offset,&value,sizeof(value)))throw E_POINTER;return value;
}
template<class Address> Rect MapBounds(void* field,Address native) {
    using namespace MixedDyeResources;
    auto info=Read<void*>(field,0x2c);if(!info)throw E_POINTER;
    auto space=Read<void*>(reinterpret_cast<void*>(native(0x00bebfa0)));
    RECT footholds=Read<RECT>(space,0x24);
    auto value=[&](const wchar_t* key,int fallback) {
        Value v;Get(info,key,&v.v);
        if(v.v.vt==VT_EMPTY||v.v.vt==VT_NULL)return fallback;
        if(v.v.vt!=VT_I4)throw E_INVALIDARG;
        return int(v.v.lVal);
    };
    // Validate before adding native padding to avoid corrupt-data overflow.
    for(auto n:{footholds.left,footholds.top,footholds.right,footholds.bottom})
        if(n< -1000000||n>1000000)throw E_INVALIDARG;
    Rect out{float(value(L"VRLeft",footholds.left-20)),float(value(L"VRTop",footholds.top-60)),
        float(value(L"VRRight",footholds.right+20)),float(value(L"VRBottom",footholds.bottom+100))};
    if(!out.Valid()||out.left< -1000000||out.right>1000000||out.top< -1000000||out.bottom>1000000)throw E_INVALIDARG;
    return out;
}
template<class Address> View Capture(Rect mapBounds,void* graphics,int width,int height,Address native) {
    using namespace MixedDyeResources;
    View out;
    if(!mapBounds.Valid()||!graphics||width<640||width>8192||height<480||height>8192)throw E_INVALIDARG;
    Object center;Check(Method<HRESULT(__stdcall*)(void*,void**)>(graphics,0x5c)(graphics,&center.p));
    out.cameraX=float(Int(center.p,0x20));out.cameraY=float(Int(center.p,0x28));
    float originX=out.cameraX-width*.5f,originY=out.cameraY-height*.5f;
    // The shipped StatusBar base/backgrnd is 71 pixels tall. The native hit
    // test starts at local y=507 (8DE82B), with our window at height-578.
    // The window itself is almost full-screen and MUST NOT be excluded whole.
    out.bounds=WeatherParticles::Intersect(mapBounds,
        {originX,originY,originX+width,originY+height-71});
    auto manager=Read<void*>(reinterpret_cast<void*>(native(0x00bec20c)));
    if(!manager)throw E_POINTER;
    auto uiOrigin=Read<void*>(manager,0xdc);if(!uiOrigin)throw E_POINTER;
    int uiX=Int(uiOrigin,0x20),uiY=Int(uiOrigin,0x28);
    auto node=Read<unsigned char*>(reinterpret_cast<void*>(native(0x00bf1658)));
    DWORD windowClass=0;
    auto exclude=[&](float left,float top,float right,float bottom) {
        auto clipped=WeatherParticles::Intersect(out.bounds,{originX+left,originY+top,originX+right,originY+bottom});
        if(clipped.Valid()){out.exclusions.push_back(clipped);out.exclusionClasses.push_back(windowClass);}
    };
    int visited=0;
    while(node) {
        if(++visited>256)throw E_INVALIDARG;
        auto window=Read<unsigned char*>(node);
        auto previous=Read<unsigned char*>(node,-8);
        node=previous?previous+0x10:nullptr;
        // CWndMan registers itself in the same list with viewport dimensions.
        // Its empty root layer provides coordinates/input routing, not a panel.
        // Excluding it clips every particle, even with no dialogs open.
        if(!window||window==manager)continue;
        windowClass=Read<DWORD>(window);
        auto layer=Read<void*>(window,0x18);if(!layer)continue;
        auto ui=window+4;
        auto table=Read<void**>(ui);if(!table)throw E_POINTER;
        auto shown=Read<int(__thiscall*)(void*)>(table,0x28);
        if(!shown(ui)||!Int(layer,0x118)||(unsigned(Int(layer,0xdc))>>24)==0)continue;
        int x=Int(layer,0x20)-uiX,y=Int(layer,0x28)-uiY;
        int w=Read<int>(window,0x24),h=Read<int>(window,0x28);
        if(w<=0||h<=0||w>16384||h>16384||std::abs(x)>100000||std::abs(y)>100000)throw E_INVALIDARG;
        // 8CFD08 installs this CUIStatusBar vtable. BEBF9C is CConfig,
        // not the status window; comparing against it hides the whole scene.
        if(windowClass==native(0x00b3ba80)) {
            // 8DE842: chat top = 507 - m_nChatHeight. 8DE85A: minimized
            // chat (D00==1) does not cover the scene. 8DE89F: open quickslots.
            int chatHeight=Read<int>(window,0xcfc);
            if(chatHeight<0||chatHeight>8192)throw E_INVALIDARG;
            if(Read<int>(window,0xd00)!=1&&chatHeight)exclude(float(x),float(y+507-chatHeight),float(x+580),float(y+507));
            if(Read<int>(window,0xd10))exclude(float(x+647),float(y+427),float(width),float(y+507));
        } else exclude(float(x),float(y),float(x+w),float(y+h));
    }
    return out;
}
}
