#pragma once
#include "ModernCapeEffects.h"
#include <algorithm>

// CUser::SetActivePortableChair (93C7C3) only loads effect/effect2.
// Mounted chairs keep their seat animation under Character/TamingMob instead.
namespace ChairMountPose {
using namespace MixedDyeResources;

struct Frame {
    Object canvas;
    POINT origin, bodyOffset;
    DWORD endTime;
};

inline POINT Navel(void* canvas) {
    auto metadata = CanvasProperty(canvas);
    auto value = Resolve(metadata.p,L"map/navel");
    auto vector = Query(value.v,VectorIID());
    if (!vector.p) throw E_INVALIDARG;
    return {Int(vector.p,0x20),Int(vector.p,0x28)};
}

inline std::vector<Frame> Read(int mount, void* manager) {
    wchar_t path[80];
    swprintf_s(path, L"Character/TamingMob/%08d.img/sit", mount);
    auto value = ModernCapeEffects::Resource(path, manager);
    auto sit = Query(value.v, PropertyIID());
    if (!sit.p) throw E_INVALIDARG;
    // All installed v83 skin bodies share this sitting skeleton.
    auto bodyArt = ModernCapeEffects::Resource(L"Character/00002000.img/sit/0/body",manager);
    auto bodyCanvas = Query(bodyArt.v,CanvasIID());
    if (!bodyCanvas.p) throw E_INVALIDARG;
    const auto body = Navel(bodyCanvas.p);
    std::vector<Frame> frames;
    DWORD elapsed = 0;
    for (size_t i = 0; i < 256; ++i) {
        const auto key = std::to_wstring(i);
        auto child = Resolve(sit.p, key);
        if (Empty(child.v)) break;
        auto frame = Query(child.v, PropertyIID());
        if (!frame.p) throw E_INVALIDARG;
        // This layout represents rear-only mount chairs. Don't render a
        // partial mount if a different model also requires front/body layers.
        for (const auto& name : Names(frame.p))
            if (name != L"tamingMobRear" && name != L"delay") throw E_INVALIDARG;
        auto art = Resolve(frame.p, L"tamingMobRear");
        auto canvas = Query(art.v, CanvasIID());
        if (!canvas.p) throw E_INVALIDARG;
        const int duration = ModernCapeEffects::Number(frame.p, L"delay", 0);
        if (duration <= 0 || duration > 60000) throw E_INVALIDARG;
        auto seat = Navel(canvas.p);
        POINT offset{seat.x - body.x, seat.y - body.y};
        POINT origin{Int(canvas.p, 0x6c), Int(canvas.p, 0x74)};
        if (abs(offset.x) > 2048 || abs(offset.y) > 2048) throw E_INVALIDARG;
        elapsed += duration;
        frames.push_back({std::move(canvas), origin, offset, elapsed});
    }
    if (frames.empty() || frames.size() == 256) throw E_INVALIDARG;
    return frames;
}

inline void Move(void* vector, int x, int y) {
    VARIANT missing{};
    missing.vt = VT_ERROR;
    missing.scode = DISP_E_PARAMNOTFOUND;
    Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(vector,0x90)(
        vector,x,y,missing,missing));
}

struct Pose {
    std::vector<Frame> frames;
    Object layer, savedBody;
    POINT savedOffset{};
    size_t current = SIZE_MAX;
    DWORD started = 0;

    void RestoreBody() {
        if (!savedBody.p) return;
        Object body(savedBody.detach());
        Move(body.p, savedOffset.x, savedOffset.y);
    }

    void Draw(void* avatar, void* graphics, DWORD now) {
        auto bytes = static_cast<BYTE*>(avatar);
        auto body = *reinterpret_cast<void**>(bytes + 0x10b8);
        auto overlay = *reinterpret_cast<void**>(bytes + 0x10c8);
        Value origin;
        if (body && overlay && graphics)
            Check(Method<HRESULT(__stdcall*)(void*,VARIANT*)>(body,0x60)(body,&origin.v));
        auto foot = Query(origin.v, VectorIID());
        if (!foot.p) {
            DreamCanvas::Release(layer.detach());
            return;
        }
        const int flip = ModernCapeEffects::ImageFlip(avatar);
        VARIANT missing{};
        missing.vt = VT_ERROR;
        missing.scode = DISP_E_PARAMNOTFOUND;
        if (!layer.p) {
            Check(Method<HRESULT(__stdcall*)(void*,int,int,unsigned,unsigned,int,VARIANT,VARIANT,void**)>(graphics,0x64)(
                graphics,0,0,0,0,-1,Integer(0),missing,&layer.p));
            if (!layer.p) throw E_POINTER;
            current = SIZE_MAX;
            started = now;
        }
        const DWORD time = (now - started) % frames.back().endTime;
        const auto frame = std::upper_bound(frames.begin(), frames.end(), time,
            [](DWORD t, const Frame& f) { return t < f.endTime; });
        const size_t index = size_t(frame - frames.begin());
        if (current != index) {
            if (current != SIZE_MAX) {
                Object old;
                Check(Method<HRESULT(__stdcall*)(void*,VARIANT,void**)>(layer.p,0x108)(layer.p,Integer(-2),&old.p));
            }
            Value added;
            Check(Method<HRESULT(__stdcall*)(void*,void*,VARIANT,VARIANT,VARIANT,VARIANT,VARIANT,VARIANT*)>(layer.p,0x104)(
                layer.p,frame->canvas.p,missing,missing,missing,missing,missing,&added.v));
            current = index;
        }
        Check(Method<HRESULT(__stdcall*)(void*,VARIANT)>(layer.p,0x64)(layer.p,origin.v));
        Check(Method<HRESULT(__stdcall*)(void*,VARIANT)>(layer.p,0xfc)(layer.p,ModernCapeEffects::Borrow(overlay)));
        Check(Method<HRESULT(__stdcall*)(void*,int)>(layer.p,0xd8)(layer.p,flip));
        Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(layer.p,0xe0)(layer.p,VisitorsPhase::LimitColor(avatar,Int(overlay,0xdc))));
        Check(Method<HRESULT(__stdcall*)(void*,int)>(layer.p,0x11c)(layer.p,Int(overlay,0x118)));
        // Gr2D mirrors around the canvas hotspot itself.
        Move(layer.p,-frame->origin.x,-frame->origin.y);
        // Mounted v83 bodies align by mount.navel - body.navel (45297B).
        // Keep the native vector intact across updates, standing, and look changes.
        savedOffset = {Int(body,0x20) - Int(foot.p,0x20), Int(body,0x28) - Int(foot.p,0x28)};
        static_cast<IUnknown*>(body)->AddRef();
        savedBody.p = body;
        Move(body, savedOffset.x + (flip ? -frame->bodyOffset.x : frame->bodyOffset.x),
            savedOffset.y + frame->bodyOffset.y);
    }
};
}
