#include "stdafx.h"
#include "VisitorsPhase.h"
#include "VisitorsPhaseModel.h"
#include "MixedDyeResources.h"
#include "ClientLog.h"
#include <array>
#include <mutex>
#include <atomic>

namespace {
using namespace MixedDyeResources;
using VisitorsPhaseModel::Snapshot;
constexpr unsigned offsets[]={0x1148,0x114c,0x1150};
struct SavedLayer {Object layer;unsigned before=0,written=0;};
struct SavedUser {std::array<SavedLayer,3> layers;};
// Native PCOM modules may unload before DLL globals are destroyed. Release
// retained layers on avatar/map leave, never from a late CRT destructor.
auto& saved=*new std::map<void*,SavedUser>;
Snapshot current;
std::mutex stateMutex;
std::atomic<int> currentMap{0};
void* currentField=nullptr;
bool ready=false;
thread_local void* updatingUser=nullptr;
unsigned reports=0;
struct OutPacket {int loopback;unsigned char* data;unsigned size;unsigned offset;int encrypted;};
static_assert(sizeof(OutPacket)==20,"083 COutPacket ABI");
const unsigned char* nativeIdentity=reinterpret_cast<const unsigned char*>(0x009716F8);
void** nativeSocket=reinterpret_cast<void**>(0x00BE7914);
auto nativeSend=reinterpret_cast<void(__thiscall*)(void*,OutPacket*)>(0x0049637B);
template<class T>T& Field(void* p,unsigned offset){return *reinterpret_cast<T*>(static_cast<unsigned char*>(p)+offset);}
void Report(const char* reason) {
    if(reports++<8)ClientLog::Append(ClientLog::Component::Lifecycle,"event=visitor_phase reason=%s",reason);
}
void Restore(SavedUser& user) {
    for(auto& value:user.layers) {
        if(!value.layer.p)continue;
        try {
            // Preserve native changes that occurred after our last limit.
            if(static_cast<unsigned>(Int(value.layer.p,0xdc))==value.written)
                Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(value.layer.p,0xe0)(value.layer.p,value.before));
        }catch(...){Report("restore_failed");}
        DreamCanvas::Release(value.layer.p);value.layer.p=nullptr;
    }
}
void Clear() {
    for(auto& entry:saved)Restore(entry.second);
    saved.clear();
    std::lock_guard<std::mutex> guard(stateMutex);current={};
}
unsigned Alpha(void* user) {
    if(!user || currentMap!=static_cast<int>(VisitorsPhaseModel::Map))return 255;
    // 083 CUserPool::GetUser (9716ED..971706) compares CUser+11A8 to
    // the packet character ID, including the local user. No 092 offsets used.
    const unsigned id=Field<unsigned>(user,0x11a8);
    std::lock_guard<std::mutex> guard(stateMutex);
    const auto found=current.players.find(id);
    return found!=current.players.end() && id!=current.localId && found->second!=current.phase?current.alpha:255;
}
void Before(void* user) {
    updatingUser=user;
    auto it=saved.find(user);if(it!=saved.end()) {Restore(it->second);saved.erase(it);}
}
void After(void* user) {
    updatingUser=nullptr;
    const unsigned limit=Alpha(user);if(limit==255)return;
    if(saved.size()>=64)return;
    auto& state=saved[user];
    try {
        for(unsigned i=0;i<3;++i) {
            void* layer=Field<void*>(user,offsets[i]);if(!layer)continue;
            unsigned original=static_cast<unsigned>(Int(layer,0xdc));
            unsigned color=VisitorsPhaseModel::Limit(original,limit);if(color==original)continue;
            auto& value=state.layers[i];static_cast<IUnknown*>(layer)->AddRef();value.layer.p=layer;
            value.before=original;value.written=color;
            Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(layer,0xe0)(layer,color));
        }
    }catch(...){Report("alpha_failed");}
}
unsigned Color(void* avatar,unsigned color) {
    // Only live CUser avatars enter the saved/update bridge; preview avatars
    // must never be treated as CUser pointers.
    if(!avatar || !updatingUser || avatar!=static_cast<unsigned char*>(updatingUser)+0x88)return color;
    auto* user=static_cast<unsigned char*>(avatar)-0x88;
    if(currentMap!=static_cast<int>(VisitorsPhaseModel::Map))return color;
    return VisitorsPhaseModel::Limit(color,Alpha(user));
}
void Forget(void* avatar) {auto it=saved.find(static_cast<unsigned char*>(avatar)-0x88);if(it!=saved.end()){Restore(it->second);saved.erase(it);}}
void OnFieldEnter(void* field,int map) {currentMap=0;Clear();currentField=field;currentMap=map;}
void OnFieldLeave(void* field) {
    // An old CField can finish leaving after its replacement has loaded.
    if(field!=currentField)return;
    currentMap=0;currentField=nullptr;Clear();
}
void OnFieldLoaded() {
    if(!ready)return;
    void* socket=*nativeSocket;if(!socket)return;
    unsigned char bytes[]={0x06,0x10,1,0x56,0x50};
    OutPacket packet{0,bytes,sizeof(bytes),0,0};
    nativeSend(socket,&packet);
}
}
bool VisitorsPhase::HandlePacket(const unsigned char* data,unsigned long size) {
    if(!data || size<6)return false;
    const unsigned opcode=data[4]|(data[5]<<8);
    if(opcode!=0x1012)return false;
    if(!ready || currentMap!=static_cast<int>(VisitorsPhaseModel::Map))return true;
    Snapshot next;
    if(!VisitorsPhaseModel::Decode(data+6,size-6,next)){Report("invalid_snapshot");return true;}
    std::lock_guard<std::mutex> guard(stateMutex);
    if(currentMap!=static_cast<int>(VisitorsPhaseModel::Map))return true;
    if(current.generation && (current.generation!=next.generation || next.sequence<=current.sequence))return true;
    current=std::move(next);return true;
}
bool VisitorsPhase::Initialize(bool userHookReady,bool fieldHookReady) {
    // Check the independently confirmed identity/layout evidence as well as
    // the existing signature-checked hooks that host our callbacks.
    const unsigned char idCheck[]={0x39,0x90,0xa8,0x11,0,0};
    if(!userHookReady || !fieldHookReady || std::memcmp(nativeIdentity,idCheck,sizeof(idCheck)))return false;
    // Distinct handler names are required here: unqualified Enter/Loaded/Leave
    // in this namespace resolve to the public forwarding bridges themselves.
    Hooks()={Alpha,Before,After,Forget,Color,OnFieldEnter,OnFieldLoaded,OnFieldLeave};ready=true;
    ClientLog::Append(ClientLog::Component::Lifecycle,"event=visitor_phase initialized=1 version=1");
    return true;
}
