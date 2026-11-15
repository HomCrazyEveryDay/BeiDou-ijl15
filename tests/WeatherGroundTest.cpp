// Reads the installed map IMG through the same PCOM Property reader as the
// DLL. No client window, game process, network or gameplay state is used.
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include "../ezorsia/WeatherGround.h"
using namespace MixedDyeResources;
void Require(bool ok,const char* message) {if(!ok){std::fprintf(stderr,"FAIL: %s\n",message);std::exit(1);}}
Object Property(Factory factory,void* parent,const wchar_t* name) {
    auto child=New(factory,L"Property",PropertyIID());if(parent)PutObject(parent,name,child.p);return child;
}
Object Map(void* rm,const wchar_t* path) {
    Value value;BSTR name=SysAllocString(path);VARIANT missing{};missing.vt=VT_ERROR;missing.scode=DISP_E_PARAMNOTFOUND;
    auto hr=Method<HRESULT(__stdcall*)(void*,BSTR,VARIANT,VARIANT,VARIANT*)>(rm,0x1c)(rm,name,missing,missing,&value.v);
    SysFreeString(name);Check(hr);return Query(value.v,PropertyIID());
}
void AddFloor(Factory factory,void* chain,const wchar_t* sn,int x1,int y1,int x2,int y2) {
    auto floor=Property(factory,chain,sn);Put(floor.p,L"x1",Integer(x1));Put(floor.p,L"y1",Integer(y1));
    Put(floor.p,L"x2",Integer(x2));Put(floor.p,L"y2",Integer(y2));
}
void CheckFixture(Factory factory) {
    auto root=Property(factory,nullptr,L"");auto fhs=Property(factory,root.p,L"foothold");
    auto layer=Property(factory,fhs.p,L"0");auto chain=Property(factory,layer.p,L"0");
    AddFloor(factory,chain.p,L"1",-100,0,0,50);
    AddFloor(factory,chain.p,L"2",0,50,0,100); // vertical wall
    AddFloor(factory,chain.p,L"3",100,0,0,0); // downward/reverse surface
    AddFloor(factory,chain.p,L"4",0,100,100,100); // moving platform start
    AddFloor(factory,chain.p,L"5",0,50,100,50);
    auto page=Property(factory,root.p,L"0"),objects=Property(factory,page.p,L"obj"),moving=Property(factory,objects.p,L"0");
    Put(moving.p,L"dynamic",Integer(1));Put(moving.p,L"move",Integer(1));Put(moving.p,L"SN_count",Integer(1));Put(moving.p,L"SN0",Integer(4));
    alignas(void*) unsigned char field[0x40]{};std::memcpy(field+0x30,&root.p,sizeof(root.p));
    auto result=WeatherGround::Load(field);
    Require(result.size()==2,"sloped/flat floors kept; wall, reverse face and moving platform omitted");
    Require(result[0].x1==-100&&result[0].y1==0&&result[0].x2==0&&result[0].y2==50,"sloped map coordinates kept without quantization");
    auto visible=WeatherGround::Select(result,{-120,-10,-10,60});Require(visible.size()==1,"offscreen floors filtered without changing slope endpoints");
    Require(WeatherGround::Select(result,{1000,1000,1100,1100}).empty(),"empty view has no invented ground");
    Require(WeatherGround::Select(result,{}).empty(),"invalid view has no ground");
    auto entry=WeatherGround::Child(chain.p,L"1");Put(entry.p,L"x1",Integer(-1000001));bool failed=false;
    try{WeatherGround::Load(field);}catch(HRESULT){failed=true;}Require(failed,"invalid resource coordinates reject the whole snapshot");
    void* rootPointer=nullptr;Require(!WeatherGround::MapRoot(nullptr,&rootPointer)&&!WeatherGround::MapRoot(reinterpret_cast<void*>(1),&rootPointer),"bad field cannot dereference unchecked memory");
    auto empty=Property(factory,nullptr,L"");Require(WeatherGround::LoadProperty(empty.p).empty(),"map without footholds remains empty");
    std::vector<WeatherGround::Segment> dense;
    for(int i=0;i<513;++i)dense.push_back({float(i),50,float(i)+.5f,51});
    auto complete=WeatherGround::Select(dense,{-1,0,800,100});
    Require(complete.size()==513,"513 distinct visible floors are retained rather than cleared");
    for(size_t i=0;i<dense.size();++i)Require(complete[i].x1==dense[i].x1&&complete[i].x2==dense[i].x2&&complete[i].y1==dense[i].y1&&complete[i].y2==dense[i].y2,"dense selection preserves every exact slope and its order");
    dense.resize(WeatherGround::MaxTerrain,{-100,50,100,50});
    Require(WeatherGround::Select(dense,{-200,0,800,100}).size()==WeatherGround::MaxTerrain,"full supported terrain budget remains intact");
    dense.push_back({-100,50,100,50});failed=false;
    try{WeatherGround::Select(dense,{-200,0,800,100});}catch(HRESULT){failed=true;}
    Require(failed,"invalid over-budget input raises an error instead of silently returning no ground");
}
void CheckAmoria(const std::vector<WeatherGround::Segment>& terrain) {
    struct ViewCase {WeatherParticles::Rect bounds;size_t count;};
    // Reproduces the reported normal 800x600 client view (71px HUD excluded),
    // a 1920x1080 view, and the entire map. Counts were independently read
    // from server WZ XML; this test supplies installed client IMG coordinates.
    const ViewCase views[]={{{2052,-1651,2852,-1122},558},{{852,-1651,2772,-642},962},{{-1800,-1700,5000,600},1382}};
    for(const auto& v:views) {
        auto selected=WeatherGround::Select(terrain,v.bounds);
        Require(selected.size()==v.count,"real Amoria dense view retains every installed foothold");
        WeatherParticles::System simulation;simulation.SetGround(selected);simulation.Reset(1,v.bounds,719);
        size_t grounded=0;
        for(const auto& p:simulation.particles) {
            const auto tip=WeatherParticles::ContactPoint(p,1);
            const float x=tip.x;float ground=v.bounds.bottom+1;
            for(const auto& g:selected)if(x>=g.x1&&x<=g.x2) {
                float y=g.y1+(x-g.x1)*(g.y2-g.y1)/(g.x2-g.x1);
                if(y>=v.bounds.top-32&&y<ground)ground=y;
            }
            if(ground<v.bounds.bottom+1){++grounded;Require(tip.y<ground,"simulation keeps real Amoria rain above its ground, including geometry beyond 1024 segments");}
        }
        Require(grounded>20,"real dense-map fixture exercises many supported terrain columns");
    }
}
int main(int argc,char** argv) {
    Require(argc==2,"client path argument");Require(SetCurrentDirectoryA(argv[1]),"client resource directory");Check(CoInitialize(nullptr));
    auto pc=LoadLibraryW(L"PCOM.dll");Require(pc!=nullptr,"PCOM loaded");
    Check(reinterpret_cast<HRESULT(__cdecl*)()>(GetProcAddress(pc,"PcInitModule"))());
    {
        auto factory=reinterpret_cast<Factory>(GetProcAddress(pc,"PcCreateObject"));
        const GUID rmId={0x57dfe40b,0x3e20,0x4dbc,{0x97,0xe8,0x80,0x5a,0x50,0xf3,0x81,0xbf}};
        const GUID nsId={0x2aeeeb36,0xa4e1,0x4e2b,{0x8f,0x6f,0x2e,0x7b,0xde,0xc5,0xc5,0x3d}};
        const GUID fsId={0x352d8655,0x51e4,0x4668,{0x8c,0xe4,0x08,0x66,0xe2,0xb6,0xa5,0xb5}};
        auto rm=New(factory,L"ResMan",rmId),ns=New(factory,L"NameSpace",nsId),fs=New(factory,L"NameSpace#FileSystem",fsId);
        Check(Method<HRESULT(__stdcall*)(void*,int,int,int)>(rm.p,0x14)(rm.p,0x11,-1,-1));
        Check(reinterpret_cast<HRESULT(__cdecl*)(void**,int)>(GetProcAddress(pc,"PcRootNameSpace"))(&ns.p,1));
        BSTR path=SysAllocString(L"Data");Check(Method<HRESULT(__stdcall*)(void*,BSTR)>(fs.p,0x34)(fs.p,path));SysFreeString(path);
        path=SysAllocString(L"/");Check(Method<HRESULT(__stdcall*)(void*,BSTR,void*,int)>(ns.p,0x18)(ns.p,path,fs.p,0));SysFreeString(path);
        CheckFixture(factory);
        struct Case{const wchar_t* resource;int count;float firstX,firstY;};
        // Independent server WZ XML counts/endpoints, matched against the
        // installed binary IMG. Laboratory has 9 SN-bound moving footholds.
        const Case cases[]={
            {L"Map/Map/Map1/100000000.img",248,-1028,274},
            {L"Map/Map/Map2/211000000.img",219,-4000,94},
            {L"Map/Map/Map5/502023000.img",15,-400,1404},
            {L"Map/Map/Map6/680000000.img",1382,-1748,514}};
        for(const auto& test:cases) {
            auto root=Map(rm.p,test.resource);Require(root.p!=nullptr,"installed map IMG root");
            alignas(void*) unsigned char field[0x40]{};std::memcpy(field+0x30,&root.p,sizeof(root.p));
            auto terrain=WeatherGround::Load(field);
            if(terrain.size()!=test.count)std::printf("Map count expected=%d actual=%u\n",test.count,unsigned(terrain.size()));
            Require(terrain.size()==test.count,"installed IMG floor count matches server XML");
            Require(terrain.front().x1==test.firstX&&terrain.front().y1==test.firstY,"installed IMG first floor matches source XML");
            if(std::wcscmp(test.resource,L"Map/Map/Map6/680000000.img")==0)CheckAmoria(terrain);
        }
    }
    reinterpret_cast<void(__cdecl*)()>(GetProcAddress(pc,"PcTermModule"))();CoUninitialize();
    std::puts("PASS weather ground: real Henesys/El Nath/laboratory/Amoria IMG; dense 558/962/1382-floor views, slopes, walls, moving SN exclusion, full budget, invalid resource and memory guards");return 0;
}
