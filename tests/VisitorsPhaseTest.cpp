// Native Gr2D integration test. Own hidden render target only; never starts or captures the game.
#define NOMINMAX
#include <windows.h>
#include <cstring>
#include "../ezorsia/Memory.h"
namespace CrashReporter {void RecordEvent(const char*,const char*,...) {}}
bool Memory::SetHook(bool,void**,void*){return false;}
#include "../ezorsia/VisitorsPhase.cpp"
namespace ClientLog {void Append(Component,const char*,...) {}}
using namespace MixedDyeResources;
#include <oleauto.h>
#include <cstdio>
#include <cstdlib>
#include <vector>
template<class T>T method(void* p,int n){return reinterpret_cast<T>((*reinterpret_cast<void***>(p))[n/4]);}
void check(bool yes,const char* name){if(!yes){printf("FAIL: %s\n",name);exit(1);}}
void hr(HRESULT result,const char* name){check(SUCCEEDED(result),name);}
VARIANT number(int n){VARIANT v{};v.vt=VT_I4;v.lVal=n;return v;}
VARIANT unknown(void* p){VARIANT v{};v.vt=VT_UNKNOWN;v.punkVal=static_cast<IUnknown*>(p);return v;}
void release(void* p){if(p)static_cast<IUnknown*>(p)->Release();}
HRESULT __stdcall NoPresent(void*,const RECT*,const RECT*,HWND,const RGNDATA*){return S_OK;}
void replace(void** slot,void* value){DWORD old=0;check(VirtualProtect(slot,4,PAGE_READWRITE,&old)!=0,"protect");*slot=value;VirtualProtect(slot,4,old,&old);}

int main(){
    setvbuf(stdout,nullptr,_IONBF,0);
    // Exercise the production callback registration, not only its private bodies.
    // Bind only the native EXE address dependencies to harness-owned fixtures.
    // Registration and every public bridge still execute production code.
    const unsigned char identity[]={0x39,0x90,0xa8,0x11,0,0};
    nativeIdentity=identity;
    void* socket=nullptr;nativeSocket=&socket;
    check(VisitorsPhase::Initialize(true,true),"install production callbacks");
    check(VisitorsPhase::Hooks().enter!=&VisitorsPhase::Enter,"enter callback must not point to its own bridge");
    check(VisitorsPhase::Hooks().loaded!=&VisitorsPhase::Loaded,"loaded callback must not point to its own bridge");
    check(VisitorsPhase::Hooks().leave!=&VisitorsPhase::Leave,"leave callback must not point to its own bridge");
    int ordinaryField=0;
    VisitorsPhase::Enter(&ordinaryField,270000000);
    check(currentMap==270000000&&currentField==&ordinaryField,"ordinary login field enters through installed bridge");
    VisitorsPhase::Loaded(); // no socket: must return normally
    VisitorsPhase::Leave(&ordinaryField);
    check(currentMap==0&&currentField==nullptr,"ordinary field leaves through installed bridge");
    hr(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");
    auto pc=LoadLibraryW(L"PCOM.dll");check(pc!=nullptr,"PCOM");
    hr(reinterpret_cast<HRESULT(__cdecl*)()>(GetProcAddress(pc,"PcInitModule"))(),"PCOM init");
    using Factory=HRESULT(__cdecl*)(const wchar_t*,const GUID*,void**,void*);
    auto create=reinterpret_cast<Factory>(GetProcAddress(pc,"PcCreateObject"));
    GUID grIID={0xe576ea33,0xd465,0x4f08,{0xaa,0xb1,0xe7,0x8d,0xf7,0x3e,0xe6,0xd9}};
    GUID canvasIID={0x7600dc6c,0x9328,0x4bff,{0x96,0x24,0x5b,0x0f,0x5c,0x01,0x17,0x9e}};
    void* gr=nullptr;hr(create(L"Gr2D_DX8",&grIID,&gr,nullptr),"create graphics");
    HWND window=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"Dimension phase opacity test",WS_POPUP,-32000,-32000,800,600,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(window!=nullptr,"hidden window");
    VARIANT hwnd=number(int(window));hwnd.vt|=VT_BYREF;
    hr(method<HRESULT(__stdcall*)(void*,unsigned,unsigned,VARIANT,VARIANT,VARIANT)>(gr,0xc)(gr,800,600,hwnd,number(0),number(0)),"graphics init");
    hr(method<HRESULT(__stdcall*)(void*,unsigned)>(gr,0x50)(gr,0xff000000),"background");
    for(int offset:{0x54,0x58}){
        void* tone=nullptr;hr(method<HRESULT(__stdcall*)(void*,void**)>(gr,offset)(gr,&tone),"tone");
        VARIANT missing{};missing.vt=VT_ERROR;missing.scode=DISP_E_PARAMNOTFOUND;
        hr(method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(tone,0x90)(tone,255,255,missing,missing),"tone value");release(tone);
    }
    void* device=*reinterpret_cast<void**>(static_cast<char*>(gr)+0x90);
    auto deviceTable=*reinterpret_cast<void***>(device);void* originalPresent=deviceTable[15];replace(&deviceTable[15],reinterpret_cast<void*>(&NoPresent));
    auto canvas=[&](int size,unsigned color){
        void* c=nullptr;hr(create(L"Canvas",&canvasIID,&c,nullptr),"canvas");
        hr(method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(c,0x2c)(c,size,size,number(0),number(2)),"canvas alloc");
        hr(method<HRESULT(__stdcall*)(void*,int,int,int,int,unsigned)>(c,0x8c)(c,0,0,size,size,color),"canvas fill");return c;
    };
    auto layer=[&](void* source,int x,int y,int size,void* parent,int z=1){
        void* value=nullptr;VARIANT missing{};missing.vt=VT_ERROR;missing.scode=DISP_E_PARAMNOTFOUND;
        hr(method<HRESULT(__stdcall*)(void*,int,int,unsigned,unsigned,int,VARIANT,VARIANT,void**)>(gr,0x64)(gr,x,y,size,size,z,unknown(source),missing,&value),"layer");
        if(parent)for(int offset:{0x64,0xfc})hr(method<HRESULT(__stdcall*)(void*,VARIANT)>(value,offset)(value,unknown(parent)),"layer parent");
        hr(method<HRESULT(__stdcall*)(void*,unsigned)>(value,0xe0)(value,0xffffffff),"layer alpha");
        hr(method<HRESULT(__stdcall*)(void*,int)>(value,0x11c)(value,1),"layer visibility");return value;
    };



    auto cyan=canvas(20,0xff00ffff);
    auto root=layer(cyan,0,0,20,nullptr);
    auto dark=layer(cyan,1000,0,20,nullptr);
    auto hidden=layer(cyan,1000,0,20,nullptr);
    auto color=[&](void* p){return static_cast<unsigned>(Int(p,0xdc));};
    auto setColor=[&](void* p,unsigned value){hr(method<HRESULT(__stdcall*)(void*,unsigned)>(p,0xe0)(p,value),"set color");};
    setColor(dark,0x30abcdef);setColor(hidden,0x00ffffff);
    alignas(4) unsigned char user[0x1200]{};
    Field<unsigned>(user,0x11a8)=9;
    Field<void*>(user,0x1148)=root;Field<void*>(user,0x114c)=dark;Field<void*>(user,0x1150)=hidden;
    // Same v1 full snapshot as VisitorDimensionTest: local 7/side 0, peer 9/side 1.
    std::vector<unsigned char> packet(6+36,0);
    packet[4]=0x12;packet[5]=0x10;auto* p=packet.data()+6;
    auto put=[&](unsigned at,unsigned n){std::memcpy(p+at,&n,4);};
    p[0]=1;put(1,502030001);put(5,42);put(9,3);put(13,7);p[18]=80;p[25]=2;
    put(26,7);put(31,9);p[35]=1;
    VisitorsPhaseModel::Snapshot decoded;
    check(VisitorsPhaseModel::Decode(p,36,decoded),"decode complete Java snapshot");
    check(!VisitorsPhaseModel::Decode(p,35,decoded),"reject truncation");
    p[35]=2;check(!VisitorsPhaseModel::Decode(p,36,decoded),"reject invalid side");p[35]=1;
    put(31,7);check(!VisitorsPhaseModel::Decode(p,36,decoded),"reject duplicate actor");put(31,9);
    p[0]=2;check(!VisitorsPhaseModel::Decode(p,36,decoded),"reject future protocol");p[0]=1;
    int oldField=0,newField=0;
    VisitorsPhase::Enter(&oldField,502030001);
    check(VisitorsPhase::HandlePacket(packet.data(),packet.size()),"custom snapshot consumed");
    Before(user);
    check(Color(user+0x88,0xffffffff)==0x50ffffff,"modern effect uses owner's phase");
    check(Color(reinterpret_cast<void*>(1),0xffffffff)==0xffffffff,"preview pointer is never dereferenced");
    After(user);
    check(color(root)==0x50ffffff,"body layer dimmed to original phaseAlpha 80");
    check(color(dark)==0x30abcdef,"darker native alpha and RGB preserved");
    check(color(hidden)==0x00ffffff,"GM hidden stays hidden");
    auto sample=[&](){
        for(int i=0;i<3;i++){
            int next=0;hr(method<HRESULT(__stdcall*)(void*,int*)>(gr,0x14)(gr,&next),"next time");
            hr(method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,next),"update time");
            hr(method<HRESULT(__stdcall*)(void*)>(gr,0x1c)(gr),"render");
        }
        // Copy only our back render target. Never calls GetFrontBuffer or captures desktop.
        void *target=nullptr,*copy=nullptr;hr(method<HRESULT(__stdcall*)(void*,void**)>(device,0x80)(device,&target),"render target");
        struct Desc{unsigned format,type,usage,pool,size,multisample,w,h;}desc{};
        hr(method<HRESULT(__stdcall*)(void*,Desc*)>(target,0x20)(target,&desc),"surface desc");check(desc.format==21||desc.format==22,"32-bit surface");
        hr(method<HRESULT(__stdcall*)(void*,unsigned,unsigned,unsigned,void**)>(device,0x6c)(device,desc.w,desc.h,desc.format,&copy),"readback surface");
        RECT area{0,0,LONG(desc.w),LONG(desc.h)};POINT dest{};
        hr(method<HRESULT(__stdcall*)(void*,void*,const RECT*,unsigned,void*,const POINT*)>(device,0x70)(device,target,&area,1,copy,&dest),"copy target");
        struct Locked{int pitch;void* bits;}locked{};
        hr(method<HRESULT(__stdcall*)(void*,Locked*,const RECT*,unsigned)>(copy,0x24)(copy,&locked,nullptr,0x10),"lock readback");
        std::vector<unsigned> pixels(desc.w*desc.h);
        for(unsigned y=0;y<desc.h;y++)std::memcpy(pixels.data()+y*desc.w,static_cast<char*>(locked.bits)+y*locked.pitch,desc.w*4);
        hr(method<HRESULT(__stdcall*)(void*)>(copy,0x28)(copy),"unlock readback");release(copy);release(target);return pixels;
    };

    auto pixels=sample();
    unsigned visible=pixels[305*800+405]&0xffffff;
    check(visible==0x005050,"actual Gr2D rendered alpha 80");
    for(int i=0;i<10;++i){Before(user);check(color(root)==0xffffffff,"native update sees original opacity");After(user);}
    check(color(root)==0x50ffffff,"repeated frames do not compound alpha");
    // Native code can change opacity between updates (hide/unhide/dark sight).
    setColor(root,0x20ffffff);Before(user);After(user);
    check(color(root)==0x20ffffff,"late native alpha update survives restoration");
    setColor(root,0xffffffff);Before(user);After(user);
    p[35]=0;put(9,4);VisitorsPhase::HandlePacket(packet.data(),packet.size());
    Before(user);After(user);check(color(root)==0xffffffff,"same-side snapshot restores opacity");
    p[35]=1;put(9,3);VisitorsPhase::HandlePacket(packet.data(),packet.size());
    Before(user);After(user);check(color(root)==0xffffffff,"stale revision ignored");
    put(5,99);put(9,9);VisitorsPhase::HandlePacket(packet.data(),packet.size());
    Before(user);After(user);check(color(root)==0xffffffff,"other instance snapshot rejected in current field");
    VisitorsPhase::Enter(&newField,502030001);VisitorsPhase::HandlePacket(packet.data(),packet.size());
    Before(user);After(user);check(color(root)==0x50ffffff,"re-entry accepts new generation");
    VisitorsPhase::Leave(&oldField);
    check(currentMap==502030001&&currentField==&newField&&!current.players.empty(),"late old-field leave preserves the new room snapshot");
    Before(user);After(user);check(color(root)==0x50ffffff,"late old-field leave preserves rendered phase");
    Forget(user+0x88);check(color(root)==0xffffffff&&saved.empty(),"avatar destruction restores and releases layers");
    Before(user);After(user);VisitorsPhase::Leave(&newField);check(color(root)==0xffffffff&&saved.empty(),"map exit restores layers");
    VisitorsPhase::HandlePacket(packet.data(),packet.size());
    check(current.players.empty(),"late snapshot cannot pollute ordinary maps");
    check(!VisitorsPhase::Initialize(false,true),"failed host hook is rejected");
    release(root);release(dark);release(hidden);release(cyan);
    replace(&deviceTable[15],originalPresent);
    hr(method<HRESULT(__stdcall*)(void*)>(gr,0x10)(gr),"graphics uninitialize");release(gr);DestroyWindow(window);
    reinterpret_cast<void(__cdecl*)()>(GetProcAddress(pc,"PcTermModule"))();CoUninitialize();
    puts("PASS production callback installation, ordinary login field, phase protocol, stale snapshots, real rendered opacity, native hide, preview safety and lifetime; no game process");return 0;
}
