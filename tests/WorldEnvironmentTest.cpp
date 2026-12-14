// Exercises the production hooks/protocol and the shipped Gr2D renderer in an
// isolated hidden surface. Does not start, log into, or capture the game client.
#define NOMINMAX
#define WORLD_ENVIRONMENT_TEST
#include <windows.h>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include "../ezorsia/Memory.h"
int hookCalls=0,failHook=0,detached=0;
bool Memory::SetHook(bool attach,void**,void*) {if(!attach){++detached;return true;}return ++hookCalls!=failHook;}
#include "../ezorsia/WorldEnvironment.cpp"
namespace ClientLog {void Append(Component,const char*,...) {}}
int Client::m_nGameWidth=800;
int Client::m_nGameHeight=600;
void check(bool yes,const char* name){if(!yes){printf("FAIL: %s\n",name);exit(1);}}
void hr(HRESULT result,const char* name){check(SUCCEEDED(result),name);}
#include "WeatherParticlesChecks.h"
int __fastcall VisibleWindow(void*,void*){return 1;}
HRESULT __stdcall NoPresent(void*,const RECT*,const RECT*,HWND,const RGNDATA*){return S_OK;}
void replace(void** slot,void* value){DWORD old;check(VirtualProtect(slot,4,PAGE_READWRITE,&old)!=0,"protect");*slot=value;VirtualProtect(slot,4,old,&old);}
void Put(std::vector<unsigned char>& p,unsigned at,int value){std::memcpy(p.data()+at,&value,4);}
std::vector<unsigned char> WorldPacket(int map,int sky=0,bool outdoor=true) {
    std::vector<unsigned char> p(28);p[4]=0x13;p[5]=0x10;p[6]=1;
    Put(p,7,map);p[11]=4;Put(p,14,10000);p[18]=sky;p[19]=26;Put(p,20,0x4a5a8c);
    p[24]=outdoor;p[25]=p[26]=p[27]=1;return p;
}
std::vector<unsigned char> WarningPacket(int sequence,int count=1) {
    std::vector<unsigned char> p(20+count*8);p[4]=0x15;p[5]=0x10;p[6]=1;
    Put(p,7,100000000);Put(p,11,sequence);p[15]=0xac;p[16]=0x0d;p[17]=110;p[19]=count;return p;
}
std::vector<unsigned char> ClearPacket(int sequence,int map=100000000) {
    std::vector<unsigned char> p(15);p[4]=0x16;p[5]=0x10;p[6]=1;Put(p,7,map);Put(p,11,sequence);return p;
}
std::vector<std::vector<unsigned char>> sentPackets;
void __fastcall FakeSend(void*,void*,OutPacket* p){sentPackets.emplace_back(p->data,p->data+p->size);}
void Frame(){
    auto gr=*reinterpret_cast<void**>(Native(0x00BF14EC));
    int fieldTime=Int(gr,0x14);
    Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,fieldTime));
    lastFrame=0;
    WorldEnvironment::Update(fieldTime);
}
using GetRenderTime=HRESULT(__stdcall*)(void*,LONG*);
GetRenderTime originalRenderTime=nullptr;
unsigned renderTimeReads=0;
HRESULT __stdcall CountRenderTime(void* self,LONG* out) {
    ++renderTimeReads;
    return originalRenderTime(self,out);
}
void* rebuiltScene=nullptr;
void __fastcall FakeSceneRestore(void*,void*) {
    check(capturing==0,"scene rebuild capture scope");
    static_cast<IUnknown*>(rebuiltScene)->AddRef();Captured entry;entry.layer.p=rebuiltScene;
    entry.original=entry.last=unsigned(Int(rebuiltScene,0xdc));scenery[0].push_back(std::move(entry));
}
using GraphicsCreate=HRESULT(__stdcall*)(void*,int,int,unsigned,unsigned,int,VARIANT,VARIANT,void**);
GraphicsCreate originalGraphicsCreate=nullptr;
int createCalls=0,failCreateAt=0,failCreateCount=0;
HRESULT __stdcall FaultCreate(void* self,int x,int y,unsigned w,unsigned h,int z,VARIANT canvas,VARIANT filter,void** out) {
    ++createCalls;if(createCalls==failCreateAt||failCreateCount>0){if(failCreateCount>0)--failCreateCount;*out=nullptr;return E_FAIL;}
    return originalGraphicsCreate(self,x,y,w,h,z,canvas,filter,out);
}
using CanvasCreate=HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT);
CanvasCreate originalCanvasCreate=nullptr;
int canvasCalls=0,failCanvasCount=0,failCanvasAt=0;
HRESULT __stdcall FaultCanvas(void* self,int w,int h,VARIANT format,VARIANT mag) {
    ++canvasCalls;if(canvasCalls==failCanvasAt||failCanvasCount>0){if(failCanvasCount>0)--failCanvasCount;return E_FAIL;}return originalCanvasCreate(self,w,h,format,mag);
}
using GetColor=HRESULT(__stdcall*)(void*,LONG*);
GetColor originalGetColor=nullptr;
int colorReads=0;
void* failedColorLayer=nullptr;
HRESULT __stdcall FaultColor(void* self,LONG* out) {
    ++colorReads;if(self==failedColorLayer)return E_FAIL;return originalGetColor(self,out);
}
int receivedAccuracy=0,physicalResult=100,magicalResult=80;
int physicalAbsorption=0,magicalAbsorption=0,guardReads=0;
bool guardActive=false;
int __stdcall FakeMiss(int* stats,void*,void*,void*,unsigned random){receivedAccuracy=stats[25]+stats[26];return random<static_cast<unsigned>(receivedAccuracy)?0:1;}
int __fastcall FakePhysical(void*,void*,int*,void*,void*,void*,void*,unsigned,int* absorbed){if(absorbed)*absorbed=physicalAbsorption;return physicalResult;}
int __fastcall FakeMagical(void*,void*,int*,void*,void*,void*,unsigned,int* absorbed){if(absorbed)*absorbed=magicalAbsorption;return magicalResult;}
int FakeId(const void* p,unsigned){return *static_cast<const int*>(p);}
int FakeMesoGuard(const void* p,unsigned checksum){++guardReads;check(checksum==0x12345678,"Meso Guard secured field checksum offset");return *static_cast<const int*>(p);}
int observedPhysical=0,observedMagic=0,observedMiss=0,observedPhysicalAbsorption=0,observedMagicalAbsorption=0;
void __fastcall FakeHit(void*,void*,int,int,int,int,void*,int,int,int,int,int) {
    int stats[27]{};stats[25]=60;stats[26]=20;
    unsigned char secondary[0x480]{};*reinterpret_cast<int*>(secondary+0x474)=guardActive?1:0;
    *reinterpret_cast<unsigned*>(secondary+0x47c)=0x12345678;
    observedPhysical=PhysicalDamage(nullptr,nullptr,stats,nullptr,nullptr,secondary,nullptr,0,&observedPhysicalAbsorption);
    observedMagic=MagicalDamage(nullptr,nullptr,stats,nullptr,nullptr,secondary,0,&observedMagicalAbsorption);
    observedMiss=PhysicalMiss(stats,nullptr,nullptr,nullptr,100);
    check(stats[25]==60&&stats[26]==20,"cached monster accuracy never mutated");
}
void MapExe(const char* path) {
    std::ifstream input(path,std::ios::binary);std::vector<char> bytes((std::istreambuf_iterator<char>(input)),{});
    check(bytes.size()>0x1000,"original client readable");
    auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(bytes.data());auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(bytes.data()+dos->e_lfanew);
    auto base=VirtualAlloc(reinterpret_cast<void*>(Native(nt->OptionalHeader.ImageBase)),nt->OptionalHeader.SizeOfImage,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    check(base==reinterpret_cast<void*>(Native(0x400000)),"isolated original image addresses");
    std::memcpy(base,bytes.data(),nt->OptionalHeader.SizeOfHeaders);
    auto sections=IMAGE_FIRST_SECTION(nt);
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i)
        std::memcpy(static_cast<char*>(base)+sections[i].VirtualAddress,bytes.data()+sections[i].PointerToRawData,sections[i].SizeOfRawData);
    // Never execute this mapped image; production native calls are fixture-bound below.
}
int main(int argc,char** argv) {
    setvbuf(stdout,nullptr,_IONBF,0);check(argc==2,"client path");CheckWeatherParticles();MapExe(argv[1]);
    failHook=4;check(!WorldEnvironment::Initialize(true,true)&&detached==3,"failed install rolls back earlier hooks");
    failHook=0;hookCalls=0;check(WorldEnvironment::Initialize(true,true)&&hookCalls==9,"all signatures match original client");
    sendPacket=reinterpret_cast<SendPacket>(FakeSend);*reinterpret_cast<void**>(Native(0x00BE7914))=&sentPackets;
    OnLoaded();check(sentPackets.size()==1&&sentPackets.back()==std::vector<unsigned char>({7,16,2,0x45,0x57}),"ready advertises receipt protocol v2");sentPackets.clear();
    struct TestField {unsigned char bytes[0x110]{};}fieldA,fieldB;
    *reinterpret_cast<RECT*>(fieldA.bytes+0xf0)=*reinterpret_cast<RECT*>(fieldB.bytes+0xf0)={-400,-300,400,300};
    WorldEnvironment::Enter(&fieldA,100000000);
    auto packet=WorldPacket(100000000);check(WorldEnvironment::HandlePacket(packet.data(),packet.size()),"world snapshot consumed");
    check(world.enabled&&world.hard&&world.minute==0,"Java world packet fields");
    auto corrupt=packet;corrupt[18]=9;WorldEnvironment::HandlePacket(corrupt.data(),corrupt.size());check(world.sky==0,"reject invalid profile");
    corrupt=packet;Put(corrupt,7,999);WorldEnvironment::HandlePacket(corrupt.data(),corrupt.size());check(world.map==100000000,"reject previous map");
    std::vector<unsigned char> mobPacket(19);mobPacket[4]=0x14;mobPacket[5]=0x10;mobPacket[6]=1;Put(mobPacket,7,100000000);Put(mobPacket,11,77);mobPacket[15]=110;mobPacket[17]=150;
    WorldEnvironment::HandlePacket(mobPacket.data(),mobPacket.size());check(monsters.at(77).damage==110,"per-object encounter rules");
    physical=FakePhysical;magical=FakeMagical;physicalMiss=magicalMiss=FakeMiss;readId=FakeId;readMesoGuard=FakeMesoGuard;hit=FakeHit;
    unsigned char mob[0x188]{};*reinterpret_cast<int*>(mob+0x17c)=77;
    OnHit(nullptr,nullptr,0,0,0,0,mob,0,0,0,0,0);
    check(observedPhysical==110&&observedMagic==88&&observedMiss==0&&receivedAccuracy==120,"night damage and hard accuracy use target snapshot");
    check(activeHit.damage==100,"hit scope restored");
    physicalResult=0;magicalResult=-1;OnHit(nullptr,nullptr,0,0,0,0,mob,0,0,0,0,0);
    check(observedPhysical==0&&observedMagic==-1,"native MISS and guard sentinels preserved");
    *reinterpret_cast<int*>(mob+0x17c)=88;physicalResult=100;magicalResult=80;OnHit(nullptr,nullptr,0,0,0,0,mob,0,0,0,0,0);
    check(observedPhysical==100&&observedMagic==80&&observedMiss==1,"ordinary target uses native values");
    guardActive=true;*reinterpret_cast<int*>(mob+0x17c)=77;
    for(int damage:{1,101,110,1000})for(int nativeAbsorbed:{0,std::min(3,damage/2),damage/2}) {
        physicalResult=magicalResult=damage;physicalAbsorption=magicalAbsorption=nativeAbsorbed;
        OnHit(nullptr,nullptr,0,0,0,0,mob,0,0,0,0,0);
        int raw=(damage*110+50)/100;
        check(observedPhysical==raw&&observedMagic==raw,"shielded hit retains scaled raw damage for server");
        check(observedPhysical-observedPhysicalAbsorption==raw/2
            &&observedMagic-observedMagicalAbsorption==raw/2,"Meso Guard HP matches server for odd/even damage and full/low/zero mesos");
    }
    // An old positive output is not evidence that the buff remains active.
    guardActive=false;physicalResult=magicalResult=100;physicalAbsorption=magicalAbsorption=7;
    OnHit(nullptr,nullptr,0,0,0,0,mob,0,0,0,0,0);
    check(observedPhysicalAbsorption==7&&observedMagicalAbsorption==7,"inactive shield output is not overwritten");
    guardActive=true;physicalResult=0;magicalResult=-1;guardReads=0;
    OnHit(nullptr,nullptr,0,0,0,0,mob,0,0,0,0,0);
    check(observedPhysical==0&&observedMagic==-1&&observedPhysicalAbsorption==7&&observedMagicalAbsorption==7&&guardReads==0,"MISS/sentinel never reads shield state or changes absorption");
    physicalResult=magicalResult=101;*reinterpret_cast<int*>(mob+0x17c)=88;guardReads=0;
    OnHit(nullptr,nullptr,0,0,0,0,mob,0,0,0,0,0);
    check(observedPhysical==101&&observedMagic==101&&observedPhysicalAbsorption==7&&observedMagicalAbsorption==7&&guardReads==0,"ordinary encounter keeps native Meso Guard behavior");
    activeHit.damage=110;guardReads=0;int absorption=0;
    check(PhysicalDamage(nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,0,&absorption)==111
        &&MagicalDamage(nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,0,nullptr)==111&&guardReads==0,"null secondary/output safely retains scaling");
    activeHit={};guardActive=false;physicalAbsorption=magicalAbsorption=0;
    std::vector<unsigned char> death(10);death[4]=0xed;Put(death,6,77);check(!WorldEnvironment::HandlePacket(death.data(),death.size())&&monsters.empty(),"death releases object rules");
    hr(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");
    auto pc=LoadLibraryW(L"PCOM.dll");check(pc!=nullptr,"PCOM");
    hr(reinterpret_cast<HRESULT(__cdecl*)()>(GetProcAddress(pc,"PcInitModule"))(),"PCOM init");
    auto create=reinterpret_cast<Factory>(GetProcAddress(pc,"PcCreateObject"));
    auto mapInfo=New(create,L"Property",PropertyIID());
    *reinterpret_cast<void**>(fieldA.bytes+0x2c)=mapInfo.p;
    unsigned char physicalSpace[0x34]{};
    *reinterpret_cast<RECT*>(physicalSpace+0x24)={-380,-240,380,200};
    *reinterpret_cast<void**>(Native(0x00bebfa0))=physicalSpace;
    auto setMapBounds=[&](int left,int top,int right,int bottom) {
        Put(mapInfo.p,L"VRLeft",Integer(left));Put(mapInfo.p,L"VRTop",Integer(top));
        Put(mapInfo.p,L"VRRight",Integer(right));Put(mapInfo.p,L"VRBottom",Integer(bottom));
        particleMapBounds={};
    };
    GUID grIID={0xe576ea33,0xd465,0x4f08,{0xaa,0xb1,0xe7,0x8d,0xf7,0x3e,0xe6,0xd9}};
    void* gr=nullptr;hr(create(L"Gr2D_DX8",&grIID,&gr,nullptr),"graphics");
    *reinterpret_cast<void**>(Native(0x00BF14EC))=gr;
    HWND window=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"Environment test",WS_POPUP,-32000,-32000,800,600,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(window!=nullptr,"hidden test surface");VARIANT hwnd=Integer(int(window));hwnd.vt|=VT_BYREF;
    hr(Method<HRESULT(__stdcall*)(void*,unsigned,unsigned,VARIANT,VARIANT,VARIANT)>(gr,0xc)(gr,800,600,hwnd,Integer(0),Integer(0)),"graphics init");
    for(int offset:{0x54,0x58}){Object tone;Check(Method<HRESULT(__stdcall*)(void*,void**)>(gr,offset)(gr,&tone.p));Move(tone.p,255,255);}
    unsigned char windowManager[0xe0]{};
    auto uiOrigin=New(create,L"Shape2D#Vector2D",VectorIID());Move(uiOrigin.p,-400,-300);
    *reinterpret_cast<void**>(windowManager+0xdc)=uiOrigin.p;
    *reinterpret_cast<void**>(Native(0x00bec20c))=windowManager;
    *reinterpret_cast<void**>(Native(0x00bf1658))=nullptr;
    *reinterpret_cast<void**>(Native(0x00bebf9c))=nullptr;
    auto device=*reinterpret_cast<void**>(static_cast<char*>(gr)+0x90);auto table=*reinterpret_cast<void***>(device);void* present=table[15];replace(&table[15],reinterpret_cast<void*>(&NoPresent));
    // Gr2D composites over the map; it does not clear a bare target each frame.
    // An opaque back prevents old particles/hidden windows polluting pixel tests.
    auto backgroundCanvas=Canvas(800,600);Rectangle(backgroundCanvas.p,0,0,800,600,0xff000000);
    auto background=RenderLayer(backgroundCanvas.p,-400,-300,-0x7ffff000);
    auto canvas=Canvas(30,30);Rectangle(canvas.p,0,0,30,30,0xffffffff);
    {
        auto probe=RenderLayer(canvas.p,0,0,-0x3fe00000);
        int start=Int(gr,0x14);
        Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,start));
        Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(probe.p,0x90)(probe.p,120,60,Integer(start+120),Missing()));
        Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,start+60));
        int mid=Int(probe.p,0x20);
        check(mid>=55&&mid<=65,"real Gr2D RelMove deadline interpolates halfway");
        Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,start+120));
        check(Int(probe.p,0x20)==120&&Int(probe.p,0x28)==60,"real Gr2D interpolation reaches target");
        Sleep(130); // Do not wind the global graphics clock backwards afterwards.
        Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,Int(gr,0x14)));
    }
    auto scene=RenderLayer(canvas.p,0,0,-0x3ff00000);Captured captured;static_cast<IUnknown*>(scene.p)->AddRef();captured.layer.p=scene.p;scenery[0].push_back(std::move(captured));
    auto ui=RenderLayer(canvas.p,100,0,0); // UI is deliberately outside the capture scope.
    Frame();check(light==1.f&&unsigned(Int(scene.p,0xdc))==EnvironmentModel::Tint(0xffffffff,0x4a5a8c,.75f),"first nighttime frame uses authoritative tint without bright fade-in");
    unsigned color=unsigned(Int(scene.p,0xdc));check(color!=0xffffffff&&(color>>24)==255,"night tints scenery and preserves alpha");
    check(unsigned(Int(ui.p,0xdc))==0xffffffff,"interface stays readable");
    auto sample=[&](){
        for(int i=0;i<3;++i){int next;Check(Method<HRESULT(__stdcall*)(void*,int*)>(gr,0x14)(gr,&next));Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,next));Check(Method<HRESULT(__stdcall*)(void*)>(gr,0x1c)(gr));}
        Object target,copy;Check(Method<HRESULT(__stdcall*)(void*,void**)>(device,0x80)(device,&target.p));
        struct Desc{unsigned format,type,usage,pool,size,multisample,w,h;}desc{};Check(Method<HRESULT(__stdcall*)(void*,Desc*)>(target.p,0x20)(target.p,&desc));
        Check(Method<HRESULT(__stdcall*)(void*,unsigned,unsigned,unsigned,void**)>(device,0x6c)(device,desc.w,desc.h,desc.format,&copy.p));
        RECT rect{0,0,LONG(desc.w),LONG(desc.h)};POINT dest{};Check(Method<HRESULT(__stdcall*)(void*,void*,const RECT*,unsigned,void*,const POINT*)>(device,0x70)(device,target.p,&rect,1,copy.p,&dest));
        struct Locked{int pitch;void* bits;}locked{};Check(Method<HRESULT(__stdcall*)(void*,Locked*,const RECT*,unsigned)>(copy.p,0x24)(copy.p,&locked,nullptr,0x10));
        std::vector<unsigned> pixels(desc.w*desc.h);for(unsigned y=0;y<desc.h;++y)std::memcpy(pixels.data()+y*desc.w,static_cast<char*>(locked.bits)+y*locked.pitch,desc.w*4);
        Check(Method<HRESULT(__stdcall*)(void*)>(copy.p,0x28)(copy.p));return pixels;
    };
    {
        // Native InsertCanvas wrapper 426BAB calls layer+104; RemoveCanvas
        // wrapper 4143FB calls layer+108. UpdateShadowIndex (7B467C..7B4748)
        // removes index -2 before inserting its replacement, preserving layer.
        auto red=Canvas(24,16),green=Canvas(12,32),blue=Canvas(12,32);
        Rectangle(red.p,0,0,24,16,0xffff0000);Rectangle(green.p,0,0,12,32,0xff00ff00);
        Rectangle(blue.p,0,0,12,32,0xff0000ff);
        auto references=[](void* p){auto object=static_cast<IUnknown*>(p);object->AddRef();return object->Release();};
        ULONG redRefs=references(red.p),greenRefs=references(green.p);
        {
            auto animated=RenderLayer(red.p,-150,-100,-0x3fe00000);
            void* identity=animated.p;
            auto insert=[&](void* frame) {
                Value result;
                Check(Method<HRESULT(__stdcall*)(void*,void*,VARIANT,VARIANT,VARIANT,VARIANT,VARIANT,VARIANT*)>(animated.p,0x104)
                    (animated.p,frame,Missing(),Missing(),Missing(),Missing(),Missing(),&result.v));
            };
            auto remove=[&](int index) {
                Object old;
                Check(Method<HRESULT(__stdcall*)(void*,VARIANT,void**)>(animated.p,0x108)(animated.p,Integer(index),&old.p));
            };
            auto frameAt=[&](int index) {
                Object out;
                auto result=Method<HRESULT(__stdcall*)(void*,VARIANT,void**)>(animated.p,0x100)(animated.p,Integer(index),&out.p);
                return SUCCEEDED(result)?out.p:nullptr;
            };
            auto image=sample();check((image[205*800+255]&0xffffff)==0xff0000,"real Gr2D initial animation frame pixels");
            remove(-2);insert(green.p);
            check(animated.p==identity&&frameAt(0)==green.p&&frameAt(1)==nullptr,"native replacement retains layer and exactly one canvas");
            check(Int(animated.p,0x20)==-144&&Int(animated.p,0x28)==-108,"native canvas resize retains center and adjusts top-left");
            Move(animated.p,-150,-100);
            image=sample();
            check((image[205*800+255]&0xffffff)==0x00ff00&&(image[228*800+255]&0xffffff)==0x00ff00,"replacement automatically draws taller canvas");
            check((image[205*800+268]&0xffffff)==0,"replacement clears pixels outside narrower canvas");
            // Compare the alternative ordering: inserting first temporarily
            // retains two canvases; removing zero explicitly returns to one.
            insert(red.p);
            check(frameAt(0)==green.p&&frameAt(1)==red.p,"append-before-remove temporarily retains two frames");
            remove(0);
            check(frameAt(0)==red.p&&frameAt(1)==nullptr,"remove-zero after append retains only new frame");
            Move(animated.p,-150,-100);
            // This alternative does not reliably refresh the native active
            // canvas on this renderer. Production follows remove-all first.
            for(int i=0;i<240;++i){remove(-2);insert(i%2?green.p:red.p);}
            check(frameAt(0)==green.p&&frameAt(1)==nullptr&&animated.p==identity,"repeated frame replacement never grows canvas list or rebuilds layer");
            Move(animated.p,-150,-100);
            int start=Int(gr,0x14);
            Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,start));
            Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(animated.p,0x90)(animated.p,-30,-40,Integer(start+120),Missing()));
            Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,start+60));
            remove(-2);insert(blue.p);
            check(Int(animated.p,0x20)>=-95&&Int(animated.p,0x20)<=-85,"frame replacement preserves in-flight movement interpolation");
            Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,start+120));
            check(Int(animated.p,0x20)==-30&&Int(animated.p,0x28)==-40,"frame replacement preserves interpolation destination");
            Sleep(130);Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,Int(gr,0x14)));
        }
        check(references(red.p)==redRefs&&references(green.p)==greenRefs,"repeated frame changes release all canvas references with layer");
        puts("PASS real Gr2D animation frame replacement, resized canvas pixels, single canvas ownership and movement continuity");
    }
    {
        auto moving=RenderLayer(canvas.p,0,0,-0x3fe00000);
        auto clockAt=[&](int value){Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,value));};
        auto toward=[&](int x,int y,int deadline){Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(moving.p,0x90)(moving.p,x,y,Integer(deadline),Missing()));};
        int start=Int(gr,0x14);clockAt(start);Move(moving.p,0,0);toward(100,200,start+50);
        clockAt(start+30);check(Int(moving.p,0x20)==60&&Int(moving.p,0x28)==120,"native first motion reaches expected intermediate position");
        toward(30,40,start+80);clockAt(start+80);
        check(Int(moving.p,0x20)==70&&Int(moving.p,0x28)==120,"reproduce native RelMove retaining prior motion delta after reschedule");
        // The public property setters call Shape2D 7282/7500 -> 6C64,
        // which destroys the pending animation list. RelMove with missing time
        // only offsets its base (7A34), so it cannot fix this overshoot.
        start+=100;clockAt(start);PlaceWeatherLayer(moving.p,0,0);toward(100,200,start+50);
        clockAt(start+30);PlaceWeatherLayer(moving.p,Int(moving.p,0x20),Int(moving.p,0x28));
        toward(30,40,start+80);clockAt(start+55);
        check(Int(moving.p,0x20)==45&&Int(moving.p,0x28)==80,"production weather placement clears old delta before smooth replacement");
        clockAt(start+80);check(Int(moving.p,0x20)==30&&Int(moving.p,0x28)==40,"rescheduled weather motion reaches only the new endpoint");
        clockAt(start+180);check(Int(moving.p,0x20)==30&&Int(moving.p,0x28)==40,"weather motion stays clamped after its deadline");
        Sleep(290);clockAt(Int(gr,0x14));
        puts("PASS native additive-motion reproduction and weather-only cancellation before interpolation");
    }
    {
        std::vector<WeatherParticles::Art> art={WeatherParticles::MakeSplash(2,2),WeatherParticles::MakeBolt(3),WeatherParticles::MakeDust(),WeatherParticles::MakeSplash(2,5)};
        for(const auto& frame:art)weatherArt.push_back(WeatherCanvas(frame));
        WeatherScene::View view;view.bounds={-400,-300,400,229};
        std::vector<WeatherParticles::Particle> events(3);
        const float xs[]={-300,-200,80};
        for(int i=0;i<3;++i){auto& p=events[i];p.x=xs[i];p.y=-180;p.art=i;p.width=art[i].width;p.height=art[i].height;p.opacity=1;p.generation=1;}
        {
            std::vector<Sprite> sprites;
            auto drawEvents=[&](){return RenderWeatherSprites(sprites,events,view,Int(gr,0x14)+50,true);};
            auto hasPixels=[&](const std::vector<unsigned>& image,const WeatherParticles::Particle& event) {
                int left=int(event.x)+400,top=int(event.y)+300;
                for(int y=top;y<top+event.height;++y)for(int x=left;x<left+event.width;++x)if(image[y*800+x]&0xffffff)return true;
                return false;
            };
            check(drawEvents()==3,"native water, lightning and dust use common visible effect path");
            auto image=sample();for(const auto& event:events)check(hasPixels(image,event),"native effect art produces actual pixels");
            for(int i=0;i<3;++i){auto r=events[i].Bounds();r.left-=3;r.top-=3;r.right+=3;r.bottom+=3;view.exclusions.push_back(r);}
            check(drawEvents()==0,"all effect kinds respect opened UI exclusions");
            image=sample();for(const auto& event:events)check(!hasPixels(image,event),"effect pixels fully disappear beneath UI panels");
            view.exclusions.clear();check(drawEvents()==3,"closing UI restores all cached effect layers");
            auto oldEvent=events[0];void* oldLayer=sprites[0].layer.p;
            events[0].x=250;events[0].y=-150;events[0].respawned=false;++events[0].generation;
            drawEvents();
            check(sprites[0].layer.p==oldLayer&&Int(oldLayer,0x20)==250&&Int(oldLayer,0x28)==-150,"reused effect slot starts new generation at new position without travel");
            Sleep(20); // Gr2D caches vector positions within one graphics tick.
            image=sample();check(!hasPixels(image,oldEvent)&&hasPixels(image,events[0]),"reused effect has no old-position pixels or connecting trail");
            // Same native slot can change dimensions (e.g. water to bolt) while
            // the production helper preserves the current top-left position.
            SetParticleArt(sprites[0],1);
            check(Int(oldLayer,0x20)==250&&Int(oldLayer,0x28)==-150,"production frame helper cancels native resize center shift");
            SetParticleArt(sprites[0],3);
            check(Int(oldLayer,0x20)==250&&Int(oldLayer,0x28)==-150,"production frame helper preserves coordinates on smaller replacement");
            events[0].art=3;drawEvents();image=sample();check(hasPixels(image,events[0]),"production animated splash replacement remains visible");
            for(auto& e:events)e.opacity=0;
            check(drawEvents()==0,"expired effects become hidden without reallocating native layers");
        }
        weatherArt.clear();
        puts("PASS native effect pixels, UI exclusion, generation reuse, resized frames and expiry");
    }
    auto pixels=sample();check((pixels[305*800+405]&0xffffff)==(color&0xffffff),"actual Gr2D night pixels");check((pixels[305*800+505]&0xffffff)==0xffffff,"actual UI pixels unchanged");
    // Only the game loop may consume the renderer's elapsed time. Exercise
    // both the first particle setup and subsequent updates after a sky change.
    auto grTable=*reinterpret_cast<void***>(gr);
    originalRenderTime=reinterpret_cast<GetRenderTime>(grTable[0x14/4]);
    replace(&grTable[0x14/4],reinterpret_cast<void*>(CountRenderTime));
    for(int sky:{0,2,1}) {
        auto weather=WorldPacket(100000000,sky);
        WorldEnvironment::HandlePacket(weather.data(),weather.size());
        for(int i=0;i<3;++i) {
            int fieldTime=Int(gr,0x14);
            Check(Method<HRESULT(__stdcall*)(void*,int)>(gr,0x18)(gr,fieldTime));
            renderTimeReads=0;
            lastFrame=0;
            WorldEnvironment::Update(fieldTime);
            check(particles.empty()==(sky==0),"expected weather layers are active");
            check(renderTimeReads==0,"weather must not consume the next render time");
        }
    }
    replace(&grTable[0x14/4],reinterpret_cast<void*>(originalRenderTime));
    puts("PASS clear, snow and rain leave the renderer clock to the game loop");
    auto rain=WorldPacket(100000000,1);WorldEnvironment::HandlePacket(rain.data(),rain.size());Frame();
    auto expectedRainCount=WeatherParticles::Count(1,{-400,-300,400,229});
    check(particles.size()==expectedRainCount,"rain density follows visible scene area");
    #include "WeatherSceneChecks.h"
    auto indoor=WorldPacket(100000000,1,false);WorldEnvironment::HandlePacket(indoor.data(),indoor.size());for(int i=0;i<30;++i)Frame();
    check(particles.empty()&&unsigned(Int(scene.p,0xdc))==0xffffffff,"interiors suppress weather and restore scenery");
    originalGraphicsCreate=reinterpret_cast<GraphicsCreate>(grTable[0x64/4]);replace(&grTable[0x64/4],reinterpret_cast<void*>(FaultCreate));
    auto canvasTable=*reinterpret_cast<void***>(canvas.p);originalCanvasCreate=reinterpret_cast<CanvasCreate>(canvasTable[0x2c/4]);replace(&canvasTable[0x2c/4],reinterpret_cast<void*>(FaultCanvas));
    auto layerTable=*reinterpret_cast<void***>(scene.p);originalGetColor=reinterpret_cast<GetColor>(layerTable[0xdc/4]);replace(&layerTable[0xdc/4],reinterpret_cast<void*>(FaultColor));
    colorReads=0;for(int i=0;i<10;++i)Frame();check(colorReads==0,"stable clear daytime performs no COM scenery color reads");
    Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(scene.p,0xe0)(scene.p,0x80123456));
    WorldEnvironment::HandlePacket(packet.data(),packet.size());Frame();
    check(light>0&&light<1&&(unsigned(Int(scene.p,0xdc))>>24)==128,"later day-night transition remains smooth and preserves native alpha");
    WorldEnvironment::HandlePacket(indoor.data(),indoor.size());for(int i=0;i<30;++i)Frame();
    check(unsigned(Int(scene.p,0xdc))==0x80123456,"dawn restores changed native layer color and alpha");
    auto danger=WarningPacket(1);
    WorldEnvironment::HandlePacket(danger.data(),danger.size());Frame();check(markers.size()==1,"ambush marker created indoors too");
    check(sentPackets.size()==1&&sentPackets.back().size()==12&&sentPackets.back()[0]==8&&sentPackets.back()[1]==16&&sentPackets.back()[2]==1
        &&EnvironmentModel::I32(sentPackets.back().data()+3)==100000000&&EnvironmentModel::I32(sentPackets.back().data()+7)==1&&sentPackets.back()[11]==1,"full marker creation sends exact visible receipt");
    pixels=sample();unsigned red=pixels[300*800+400]&0xffffff;check(((red>>16)&255)>(red&255),"actual ambush warning pixels");
    Object center;Check(Method<HRESULT(__stdcall*)(void*,void**)>(gr,0x5c)(gr,&center.p));Move(center.p,-200,0);
    pixels=sample();red=pixels[300*800+600]&0xffffff;
    check(((red>>16)&255)>(red&255),"world warning follows camera while screen particles stay anchored");
    warningTick=GetTickCount()-4000;Frame();check(markers.size()==1&&sentPackets.size()==1,"acknowledged warning survives local delay until server settles");
    auto clear=ClearPacket(2);WorldEnvironment::HandlePacket(clear.data(),clear.size());Frame();check(markers.size()==1,"wrong sequence clear ignored");
    clear=ClearPacket(1,999);WorldEnvironment::HandlePacket(clear.data(),clear.size());Frame();check(markers.size()==1,"wrong map clear ignored");
    clear=ClearPacket(1);for(unsigned n=6;n<clear.size();++n)WorldEnvironment::HandlePacket(clear.data(),n);Frame();check(markers.size()==1,"truncated clear ignored");
    auto invalidClear=clear;invalidClear[6]=2;WorldEnvironment::HandlePacket(invalidClear.data(),invalidClear.size());Frame();check(markers.size()==1,"future clear protocol ignored");
    WorldEnvironment::HandlePacket(clear.data(),clear.size());Frame();check(markers.empty()&&sentPackets.size()==1,"matching server clear releases marker without cancellation receipt");
    WorldEnvironment::HandlePacket(danger.data(),danger.size());Frame();check(markers.empty(),"delayed prepare cannot revive cleared sequence");
    danger=WarningPacket(2);WorldEnvironment::HandlePacket(danger.data(),danger.size());failCanvasCount=1;int canvasBefore=canvasCalls;
    Frame();check(markers.empty()&&sentPackets.size()==1&&markerRetry.failures==1,"failed canvas is not acknowledged");
    Frame();check(canvasCalls==canvasBefore+1,"failed canvas is not retried every frame");
    markerRetry.next=GetTickCount()-1;Frame();check(markers.size()==1&&sentPackets.size()==2,"canvas creation recovers on bounded retry");
    danger=WarningPacket(3,2);WorldEnvironment::HandlePacket(danger.data(),danger.size());failCreateAt=createCalls+2;
    Frame();check(markers.empty()&&sentPackets.size()==2,"partial warning creation is released without visible receipt");
    markerRetry.next=GetTickCount()-1;Frame();check(markers.size()==2&&sentPackets.size()==3,"all warning zones recover together before acknowledgement");
    WorldEnvironment::HandlePacket(rain.data(),rain.size());failCreateCount=4;int createBefore=createCalls;
    for(int i=0;i<4;++i){if(i)particleRetry.next=GetTickCount()-1;Frame();}
    check(createCalls==createBefore+4&&particles.empty()&&markers.size()==2&&sentPackets.size()==3,"weather failures never erase acknowledged ambush markers");
    particleRetry.next=GetTickCount()-1;for(int i=0;i<10;++i)Frame();
    check(createCalls==createBefore+4&&particleRetry.failures==4,"weather retries stop after four failures");
    WorldEnvironment::HandlePacket(rain.data(),rain.size());Frame();check(!particles.empty()&&particleRetry.failures==0,"fresh world snapshot after retry cooldown restores weather");
    failedColorLayer=scene.p;Frame();check(markers.size()==2&&sentPackets.size()==3,"scenery failure cannot erase acknowledged markers");failedColorLayer=nullptr;
    failedColorLayer=markers.front().layer.p;Frame();failedColorLayer=nullptr;
    check(markers.empty()&&sentPackets.size()==4&&sentPackets.back()[11]==0&&EnvironmentModel::I32(sentPackets.back().data()+7)==3,"lost acknowledged marker sends cancellation receipt");
    markerRetry.next=GetTickCount()-1;Frame();check(markers.empty()&&sentPackets.size()==4,"cancelled sequence cannot become lethal again on local retry");
    WorldEnvironment::HandlePacket(indoor.data(),indoor.size());danger=WarningPacket(4);WorldEnvironment::HandlePacket(danger.data(),danger.size());Frame();
    warningTick=GetTickCount()-10001;Frame();check(markers.empty()&&sentPackets.size()==6&&sentPackets.back()[11]==0,"missing server clear cancels at absolute protection timeout");
    danger=WarningPacket(5);WorldEnvironment::HandlePacket(danger.data(),danger.size());failCanvasCount=4;canvasBefore=canvasCalls;
    for(int i=0;i<4;++i){if(i)markerRetry.next=GetTickCount()-1;Frame();}
    markerRetry.next=GetTickCount()-1;Frame();check(canvasCalls==canvasBefore+4&&markers.empty()&&sentPackets.size()==6,"four failed warning attempts stop without enabling damage");
    danger=WarningPacket(6);WorldEnvironment::HandlePacket(danger.data(),danger.size());warningTick=GetTickCount()-3501;Frame();
    check(markers.empty()&&sentPackets.size()==6,"late warning creation never sends a visible receipt");
    replace(&grTable[0x64/4],reinterpret_cast<void*>(originalGraphicsCreate));replace(&canvasTable[0x2c/4],reinterpret_cast<void*>(originalCanvasCreate));replace(&layerTable[0xdc/4],reinterpret_cast<void*>(originalGetColor));
    // Reproduce the real handoff: destination WORLD_ENVIRONMENT precedes
    // SET_FIELD; old native layers remain drawable while OnLeave runs.
    Move(center.p,0,0);
    WorldEnvironment::HandlePacket(packet.data(),packet.size());for(int i=0;i<30;++i)Frame();
    unsigned departingColor=unsigned(Int(scene.p,0xdc)),departingPixel=sample()[305*800+405];
    auto nextNight=WorldPacket(211000100);
    WorldEnvironment::HandlePacket(nextNight.data(),nextNight.size());
    check(world.map==100000000&&preparedWorld.map==211000100,"destination preparation does not change the departing map");
    WorldEnvironment::Leave(&fieldA);
    check(unsigned(Int(scene.p,0xdc))==departingColor&&sample()[305*800+405]==departingPixel,"night scene stays dark throughout native fade-out");
    WorldEnvironment::Enter(&fieldB,211000100);
    check(worldReceived&&world.map==211000100&&monsters.empty()&&!warning.count,"entry consumes destination lighting without carrying encounter state");
    Check(Method<HRESULT(__stdcall*)(void*,int)>(scene.p,0x11c)(scene.p,0));
    auto arrival=RenderLayer(canvas.p,0,0,-0x3ff00000);rebuiltScene=arrival.p;
    RestoreScene(FakeSceneRestore,nullptr,nullptr,0);
    OnLoaded(); // Deliberately render BEFORE OnUpdate or a post-warp snapshot.
    auto nightColor=EnvironmentModel::Tint(0xffffffff,0x4a5a8c,.75f);
    check(unsigned(Int(arrival.p,0xdc))==nightColor&&(sample()[305*800+405]&0xffffff)==(nightColor&0xffffff),"destination's first actual frame is already night");
    check(unsigned(Int(ui.p,0xdc))==0xffffffff,"transition never dims UI");
    auto nextIndoor=WorldPacket(211000001,0,false);
    WorldEnvironment::HandlePacket(nextIndoor.data(),nextIndoor.size());
    WorldEnvironment::Leave(&fieldB);WorldEnvironment::Enter(&fieldA,211000001);
    Check(Method<HRESULT(__stdcall*)(void*,unsigned)>(arrival.p,0xe0)(arrival.p,0xffffffff));
    RestoreScene(FakeSceneRestore,nullptr,nullptr,0);OnLoaded();
    check(light==0&&unsigned(Int(arrival.p,0xdc))==0xffffffff,"indoor destination does not inherit outdoor darkness");
    auto nextDay=WorldPacket(100000000);nextDay[12]=0xd0;nextDay[13]=2; // 12:00
    WorldEnvironment::HandlePacket(nextDay.data(),nextDay.size());
    WorldEnvironment::Enter(&fieldB,100000000);
    RestoreScene(FakeSceneRestore,nullptr,nullptr,0);OnLoaded();
    check(world.minute==720&&light==0&&unsigned(Int(arrival.p,0xdc))==0xffffffff,"daytime destination keeps its authoritative first-frame colors");
    WorldEnvironment::HandlePacket(nextNight.data(),nextNight.size());preparedWorldTick=GetTickCount()-5001;
    WorldEnvironment::Enter(&fieldA,211000100);
    check(!worldReceived&&!preparedWorldReceived,"expired preparation cannot darken a later login or warp");
    WorldEnvironment::HandlePacket(nextNight.data(),nextNight.size());
    WorldEnvironment::Enter(&fieldB,999999999);
    check(!worldReceived&&!preparedWorldReceived,"mismatching destination consumes no stale lighting");
    WorldEnvironment::Leave(&fieldB);
    WorldEnvironment::HandlePacket(nextNight.data(),nextNight.size());
    WorldEnvironment::Enter(&fieldA,211000100);check(worldReceived,"preparation received between fields survives entry");
    WorldEnvironment::HandlePacket(nextNight.data(),nextNight.size());
    WorldEnvironment::Leave(&fieldA);WorldEnvironment::Enter(&fieldB,211000100);
    check(worldReceived,"same-map reload retains a fresh matching snapshot");
    WorldEnvironment::Leave(&fieldB);DreamCanvas::Release(arrival.detach());rebuiltScene=nullptr;
    WorldEnvironment::Enter(&fieldB,100000000);WorldEnvironment::Leave(&fieldA);check(currentField==&fieldB,"late old field exit cannot clear replacement");
    WorldEnvironment::Leave(&fieldB);check(scenery[0].empty()&&particles.empty()&&markers.empty()&&monsters.empty(),"map exit releases all state");
    {
        DiscardWeatherArt();
        replace(&canvasTable[0x2c/4],reinterpret_cast<void*>(FaultCanvas));
        WeatherScene::View view;view.bounds={-400,-300,400,229};
        weatherSimulation.Reset(6,view.bounds,71);
        failCanvasAt=canvasCalls+17;bool failedUpload=false;
        try{UseWeatherArt(6,gr);}catch(HRESULT){failedUpload=true;}
        check(failedUpload&&weatherArt.empty()&&weatherCanvasBanks.banks[6].empty()
            &&weatherCanvasBanks.canvasCounts[6]==0&&weatherCanvasBanks.active==-1,"partial native art upload never becomes a cached bank");
        failCanvasAt=0;
        std::array<std::vector<void*>,9> identities;
        std::array<std::vector<ULONG>,9> referenceCounts;
        std::array<int,9> uploadCalls{};
        auto references=[](void* p){auto object=static_cast<IUnknown*>(p);object->AddRef();return object->Release();};
        const int profiles[]={1,2,4,5,6,7,8};
        for(int sky:profiles){
            int beforeUpload=canvasCalls;
            weatherSimulation.Reset(sky,view.bounds,sky+100);UseWeatherArt(sky,gr);
            uploadCalls[sky]=canvasCalls-beforeUpload;
            for(auto& canvas:weatherArt){identities[sky].push_back(canvas.p);referenceCounts[sky].push_back(references(canvas.p));}
            ReturnWeatherArt();
        }
        const int warmedCanvasCalls=canvasCalls;
        size_t retainedCount=0,retainedBytes=0;
        for(size_t i=0;i<9;++i){retainedCount+=weatherCanvasBanks.canvasCounts[i];retainedBytes+=weatherCanvasBanks.pixelBytes[i];}
        check(retainedCount==1242&&retainedCount<=MaxWeatherCanvasCount&&retainedBytes<=MaxWeatherPixelBytes,"all seven immutable native art banks stay within explicit count and pixel budget");
        for(int cycle=0;cycle<21;++cycle){
            const int sky=profiles[cycle%7];
            WorldEnvironment::Enter(&fieldA,100000000);
            weatherSimulation.Reset(sky,view.bounds,cycle+200);UseWeatherArt(sky,gr);
            for(size_t i=0;i<weatherArt.size();++i)check(weatherArt[i].p==identities[sky][i],"map entry and weather switching reuse original native canvas identities");
            RenderWeatherSprites(particles,weatherSimulation.particles,view,Int(gr,0x14)+50,false);
            WorldEnvironment::Leave(&fieldA);
            check(particles.empty()&&weatherEffects.empty()&&weatherArt.empty(),"map exit releases all scene layers and returns active canvas bank");
            auto& bank=weatherCanvasBanks.banks[sky];
            for(size_t i=0;i<bank.size();++i)check(references(bank[i].p)==referenceCounts[sky][i],"cached art retains no references from departed particle layers");
        }
        check(canvasCalls==warmedCanvasCalls,"warm map entry and weather round trips allocate no native canvases");
        // A different graphics owner invalidates all native banks. An opaque
        // IUnknown fixture is sufficient: the cache only holds its identity.
        auto alternateOwner=New(create,L"Shape2D#Vector2D",VectorIID());
        weatherSimulation.Reset(6,view.bounds,400);UseWeatherArt(6,alternateOwner.p);
        check(canvasCalls==warmedCanvasCalls+uploadCalls[6]&&weatherCanvasBanks.graphics.p==alternateOwner.p
            &&weatherCanvasBanks.banks[1].empty()&&weatherCanvasBanks.canvasCounts[1]==0,"graphics owner change invalidates every old native bank");
        ReturnWeatherArt();int beforeRestore=canvasCalls;
        UseWeatherArt(6,gr);check(canvasCalls==beforeRestore+uploadCalls[6]&&weatherCanvasBanks.graphics.p==gr,"returning graphics context rebuilds compatible native canvases");
        ReturnWeatherArt();DiscardWeatherArt();weatherSimulation.Reset(0,{},1);
        check(!weatherCanvasBanks.graphics.p&&weatherArt.empty(),"explicit graphics teardown releases all cached native ownership");
        replace(&canvasTable[0x2c/4],reinterpret_cast<void*>(originalCanvasCreate));
        printf("PASS native weather art cache: 7 profiles, 21 map/weather round trips, %u canvases, %u pixel bytes, failed-upload rollback and owner invalidation\n",unsigned(retainedCount),unsigned(retainedBytes));
    }
    DreamCanvas::Release(scene.detach());DreamCanvas::Release(ui.detach());DreamCanvas::Release(canvas.detach());DreamCanvas::Release(center.detach());
    DreamCanvas::Release(uiOrigin.detach());
    DreamCanvas::Release(mapInfo.detach());
    DreamCanvas::Release(background.detach());DreamCanvas::Release(backgroundCanvas.detach());
    replace(&table[15],present);Check(Method<HRESULT(__stdcall*)(void*)>(gr,0x10)(gr));DreamCanvas::Release(gr);DestroyWindow(window);
    reinterpret_cast<void(__cdecl*)()>(GetProcAddress(pc,"PcTermModule"))();CoUninitialize();
    puts("PASS native signatures, rollback, packet bounds, target combat/MISS/Meso Guard, real night/rain/ambush rendering, bounded failures/recovery, receipt/clear lifecycle, camera and map lifecycle; no game process");
}
