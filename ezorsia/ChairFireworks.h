#pragma once
#include "ModernChairResources.h"
#include "ChairMountPose.h"

namespace ChairFireworks {
using namespace MixedDyeResources;
using ModernChairResources::RowSpacing;

struct Seat {
    unsigned id=0;
    int x=0,y=0;
    DWORD seen=0;
    bool visible=false;
    int tier=0,dx=0,dy=0;
};

// Work only on last-known coordinates, never on pointers into another CUser.
// The leftmost seat owns the single shared animation, even if users arrived
// out of order. Slight slopes are OK; do not bridge different platforms.
inline void Group(std::vector<Seat*>& seats,const RowSpacing& spacing) {
    std::sort(seats.begin(),seats.end(),[](const Seat* a,const Seat* b) {
        if(a->x!=b->x)return a->x<b->x;
        if(a->y!=b->y)return a->y<b->y;
        return a->id<b->id;
    });
    struct Row {Seat* left; Seat* right; int count;};
    std::vector<Row> rows;
    for(auto seat:seats) {
        Row* match=nullptr;
        for(auto& row:rows) {
            if(seat->x-row.right->x>spacing.gap || abs(seat->y-row.left->y)>12)continue;
            if(!match || abs(seat->y-row.right->y)<abs(seat->y-match->right->y))match=&row;
        }
        if(!match)rows.push_back({seat,seat,1});
        else {match->right=seat;++match->count;}
    }
    for(auto& row:rows) {
        int width=row.right->x-row.left->x;
        // Use the source span thresholds as lower bounds, capped by the
        // number of participants and the last available ItemEff/1 sequence.
        int tier=1;
        for(int span:spacing.spans)if(width>=span)++tier;
        tier=(std::min)(tier,(std::min)(row.count,4));
        if(tier<2)continue; // 1/1 is the transparent placeholder.
        row.left->tier=tier;
        row.left->dx=width/2;
        // 083 pair effects use the midpoint minus 20 (94062F..940645).
        // Each CMS festival group frame extends 20 px below its origin.
        row.left->dy=(row.right->y-row.left->y)/2-20;
    }
}

struct Show {
    Object effect,spark,center,group;
    Seat seat;
    void* origin=nullptr;
    void* overlay=nullptr;
    unsigned color=0;
    int playing=0;

    void Clear() {
        DreamCanvas::Release(spark.detach());
        DreamCanvas::Release(group.detach());
        DreamCanvas::Release(center.detach());
        playing=0;
        seat.visible=false;
        seat.tier=0;
    }

    void Update(void* user,void* graphics,void* manager,DWORD now) {
        auto bytes=static_cast<BYTE*>(user);
        auto avatar=bytes+0x88;
        // CUser::GetPosVector (4AD42B) is also the native pair spark
        // anchor at 9408E3. It doesn't bob with the rider's head.
        auto foot=*reinterpret_cast<void**>(bytes+0x11a4);
        auto owner=*reinterpret_cast<void**>(avatar+0x10c8);
        if(!graphics || !manager || !foot || !owner || !Int(owner,0x118)) {Clear();return;}
        auto tint=VisitorsPhase::LimitColor(avatar,static_cast<unsigned>(Int(owner,0xdc)));
        if(!(tint>>24)) {Clear();return;}
        if(origin!=foot || overlay!=owner || color!=tint) {
            Clear();origin=foot;overlay=owner;color=tint;
        }
        if(!effect.p) {
            auto value=ModernCapeEffects::Resource(L"Effect/ItemEff.img/3013002",manager);
            auto root=Query(value.v,PropertyIID());
            if(!root.p)throw E_INVALIDARG;
            effect.p=root.detach();
        }
        seat.id=*reinterpret_cast<unsigned*>(bytes+0x11a8);
        seat.x=Int(foot,0x20);seat.y=Int(foot,0x28);
        seat.seen=now;seat.visible=true;
        const int flip=ModernCapeEffects::ImageFlip(avatar);
        if(!spark.p) {
            auto value=ModernCapeEffects::BuildLayer(effect.p,L"0",graphics,foot,owner,flip,color);
            Check(Method<HRESULT(__stdcall*)(void*,int)>(value.p,0xb4)(value.p,3));
            spark.p=value.detach();
        }
        Check(Method<HRESULT(__stdcall*)(void*,int)>(spark.p,0xd8)(spark.p,flip));
        Check(Method<HRESULT(__stdcall*)(void*,int)>(spark.p,0x11c)(spark.p,1));
    }

    void DrawGroup(void* graphics) {
        if(seat.tier>=2) {
            // Animate sets the layer's local position to -canvas.origin on
            // every frame. Move a separate parent vector, never the layer.
            if(!center.p) {
                auto factory=reinterpret_cast<Factory>(GetProcAddress(GetModuleHandleW(L"PCOM.dll"),"PcCreateObject"));
                if(!factory)throw E_POINTER;
                auto anchor=New(factory,L"Shape2D#Vector2D",VectorIID());
                Check(Method<HRESULT(__stdcall*)(void*,VARIANT)>(anchor.p,0x64)(anchor.p,ModernCapeEffects::Borrow(origin)));
                center.p=anchor.detach();
            }
            ChairMountPose::Move(center.p,seat.dx,seat.dy);
        }
        if(playing!=seat.tier) {
            DreamCanvas::Release(group.detach());
            playing=0;
            if(seat.tier>=2) {
                auto value=ModernCapeEffects::BuildLayer(effect.p,L"1/"+std::to_wstring(seat.tier),
                    graphics,center.p,overlay,0,color);
                group.p=value.detach();playing=seat.tier;
                Check(Method<HRESULT(__stdcall*)(void*,int)>(group.p,0x11c)(group.p,1));
            } else DreamCanvas::Release(center.detach());
        }
    }
};
}
