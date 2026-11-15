#include "stdafx.h"
#include "HardChannelUI.h"
#include "HardChannelModel.h"
#include "HardChannelRibbon.h"
#include "MixedDyeResources.h"
#include "ClientLog.h"
#include <mutex>

namespace {
using namespace MixedDyeResources;
#ifdef HARD_CHANNEL_UI_TEST
constexpr DWORD Native(DWORD address){return address+0x10000000;}
#else
constexpr DWORD Native(DWORD address){return address;}
#endif
bool installed=false;
std::mutex channelMutex;
std::array<HardChannelModel::Channels,256> channels;
using Draw=void(__fastcall*)(void*,void*,const RECT*);
auto loginDraw=reinterpret_cast<Draw>(Native(0x00628c14));
auto changeDraw=reinterpret_cast<Draw>(Native(0x00995a35));
using GetCanvas=void*(__fastcall*)(void*,void*,void**);
auto getCanvas=reinterpret_cast<GetCanvas>(Native(0x00425c4c));
// Two small process-lifetime canvases. PCOM shuts down before CRT globals, so
// deliberately avoid calling a COM destructor during DLL process detach.
std::array<Object,2>& badges=*new std::array<Object,2>;
DWORD nextAttempt=0;
unsigned failures=0;
template<class T>T Field(void* p,int offset){return *reinterpret_cast<T*>(static_cast<unsigned char*>(p)+offset);}
void Report(const char* stage){if(failures++<4)ClientLog::Append(ClientLog::Component::Lifecycle,"event=hard_channel_ui failure=%s",stage);}
Object BadgeArt(Factory factory,const HardChannelRibbon::Art& art){
    const int width=art.width,height=art.height;
    auto canvas=New(factory,L"Canvas",CanvasIID());
    Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(canvas.p,0x2c)(canvas.p,width,height,Integer(0),Integer(2)));
    Check(Method<HRESULT(__stdcall*)(void*,LONG)>(canvas.p,0x54)(canvas.p,2));
    if(Int(canvas.p,0x38)<width||Int(canvas.p,0x3c)<height)throw E_INVALIDARG;
    Object raw;Check(Method<HRESULT(__stdcall*)(void*,int,int,void**)>(canvas.p,0x34)(canvas.p,0,0,&raw.p));
    if(!raw.p)throw E_POINTER;
    LONG pitch=0;Value address;
    Check(Method<HRESULT(__stdcall*)(void*,LONG*,VARIANT*)>(raw.p,0x1c)(raw.p,&pitch,&address.v));
    struct Unlock {void* p;RECT r;~Unlock(){Method<HRESULT(__stdcall*)(void*,RECT*)>(p,0x20)(p,&r);}} unlock{raw.p,{0,0,width,height}};
    if(address.v.vt!=(VT_BYREF|VT_UI4)||!address.v.byref||pitch<width*4||pitch>16384)throw E_INVALIDARG;
    for(int y=0;y<height;++y)std::memcpy(static_cast<char*>(address.v.byref)+y*pitch,art.pixels+y*width,width*4);
    return canvas;
}
void* EnsureArt(bool login){
    auto& badge=badges[login?0:1];
    if(badge.p)return badge.p;
    auto factory=*reinterpret_cast<Factory*>(Native(0x00bf0cc0));if(!factory)throw E_POINTER;
    auto newBadge=BadgeArt(factory,login?HardChannelRibbon::Login:HardChannelRibbon::Change);
    badge.p=newBadge.detach();return badge.p;
}
void Copy(void* target,void* art,int x,int y){
    if(!target||x<0||y<0||x+Int(art,0x40)>Int(target,0x40)||y+Int(art,0x48)>Int(target,0x48))throw E_INVALIDARG;
    Check(Method<HRESULT(__stdcall*)(void*,int,int,void*,VARIANT)>(target,0x80)(target,x,y,art,Integer(255)));
}
void Paint(void* window,bool login){
    if(!installed||!window)return;
    const DWORD now=GetTickCount();if(nextAttempt&&static_cast<LONG>(now-nextAttempt)<0)return;
    try {
        int world=-1,count=0;
        if(login){
            world=Field<int>(window,0xd8);
            void* info=Field<void*>(window,0xe0);
            void* entries=info?Field<void*>(info,0x1c):nullptr;
            if(entries)count=Field<int>(entries,-4);
        }else{
            void* context=*reinterpret_cast<void**>(Native(0x00be7918));
            if(context)world=Field<int>(context,0x2054);
            count=Field<int>(window,0x84);
        }
        if(world<0||world>=256||count<1||count>20)return;
        HardChannelModel::Channels profile;
        {std::lock_guard<std::mutex> lock(channelMutex);profile=channels[world];}
        if(profile.count!=unsigned(count)||!profile.hardSlots)return;
        void* badge=EnsureArt(login);
        Object main;getCanvas(window,nullptr,&main.p);if(!main.p)throw E_POINTER;
        // Change-channel cells live on a separate layer above the window.
        // Native Draw repaints every cell here, clearing any previous badge;
        // the digits layer above uses only the left side of each cell.
        Object cells;
        void* target=main.p;
        if(!login){
            void* layer=Field<void*>(window,0xa8);if(!layer)throw E_POINTER;
            Check(Method<HRESULT(__stdcall*)(void*,VARIANT,void**)>(layer,0x100)(layer,Integer(0),&cells.p));
            if(!cells.p)throw E_POINTER;target=cells.p;
        }
        for(unsigned slot=0;slot<profile.count;++slot)if(profile.hardSlots&(1u<<slot)){
            auto r=HardChannelModel::Badge(login,slot);Copy(target,badge,r.x,r.y);
        }
        nextAttempt=0;
    }catch(...){nextAttempt=now+5000;Report("draw");}
}
void __fastcall LoginDraw(void* window,void* edx,const RECT* rect){loginDraw(window,edx,rect);Paint(window,true);}
void __fastcall ChangeDraw(void* window,void* edx,const RECT* rect){changeDraw(window,edx,rect);Paint(window,false);}
}
void HardChannelUI::ObservePacket(const unsigned char* bytes,unsigned long length){
    if(!installed)return;
    HardChannelModel::List list;
    if(!HardChannelModel::Decode(bytes,length,list))return;
    std::lock_guard<std::mutex> lock(channelMutex);channels[list.world]=list.channels;
}
bool HardChannelUI::Initialize(){
    if(installed)return true;
    struct Signature{DWORD address;const char* bytes;unsigned length;};
    const Signature signatures[]={
        {0x00628c14,"\xb8\x80\xc3\xa9\x00",5},{0x00995a35,"\xb8\x38\x29\xae\x00",5},
        {0x00628ec2,"\x83\xc0\x1c\x8b\x00",5},{0x00629882,"\x89\x86\xd8\x00\x00\x00",6},
        {0x00995cae,"\x8b\xb8\x54\x20\x00\x00",6},{0x00995e96,"\x83\xbe\x84\x00\x00\x00\x00",7},
        {0x006299fc,"\x6b\xc9\x5e",3},{0x009964f4,"\x6b\xc9\x46",3},
        {0x00425d4e,"\xff\x90\x00\x01\x00\x00",6}};
    for(const auto& s:signatures)if(std::memcmp(reinterpret_cast<void*>(Native(s.address)),s.bytes,s.length)){Report("signature");return false;}
    if(!Memory::SetHook(true,reinterpret_cast<void**>(&loginDraw),LoginDraw)){Report("login_hook");return false;}
    if(!Memory::SetHook(true,reinterpret_cast<void**>(&changeDraw),ChangeDraw)){
        Memory::SetHook(false,reinterpret_cast<void**>(&loginDraw),LoginDraw);Report("change_hook");return false;
    }
    installed=true;ClientLog::Append(ClientLog::Component::Lifecycle,"event=hard_channel_ui initialized=1");return true;
}
