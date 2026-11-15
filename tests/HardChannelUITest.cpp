// Tests the production observers/draw wrappers and actual Canvas.dll pixels.
// The client EXE is mapped only as data for signatures; no game is launched.
#define NOMINMAX
#define HARD_CHANNEL_UI_TEST
#include <windows.h>
#include <fstream>
#include <iterator>
#include <cstdio>
#include "../ezorsia/Memory.h"
int hookCalls=0,failHook=0,detached=0;
bool Memory::SetHook(bool attach,void**,void*){if(!attach){++detached;return true;}return ++hookCalls!=failHook;}
#include "../ezorsia/HardChannelUI.cpp"
namespace ClientLog {void Append(Component,const char*,...) {}}
void check(bool ok,const char* message){if(!ok){printf("FAIL: %s\n",message);exit(1);}}
void MapExe(const char* path){
    std::ifstream in(path,std::ios::binary);std::vector<char> bytes((std::istreambuf_iterator<char>(in)),{});
    check(bytes.size()>4096,"client image readable");
    auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(bytes.data()+reinterpret_cast<IMAGE_DOS_HEADER*>(bytes.data())->e_lfanew);
    auto base=VirtualAlloc(reinterpret_cast<void*>(Native(0x400000)),nt->OptionalHeader.SizeOfImage,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    check(base==reinterpret_cast<void*>(Native(0x400000)),"isolated image");
    std::memcpy(base,bytes.data(),nt->OptionalHeader.SizeOfHeaders);
    auto section=IMAGE_FIRST_SECTION(nt);
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i)std::memcpy(static_cast<char*>(base)+section[i].VirtualAddress,bytes.data()+section[i].PointerToRawData,section[i].SizeOfRawData);
}
void String(std::vector<unsigned char>& p,const std::string& s){p.push_back(s.size()&255);p.push_back(s.size()>>8);p.insert(p.end(),s.begin(),s.end());}
std::vector<unsigned char> Packet(int world,int count,int hard,const char* suffix=" \xb8\xdf\xc4\xd1\xa1\xa4\xcd\xbb\xcf\xae"){
    std::vector<unsigned char> p(6);p[4]=0x0a;p.push_back(world);String(p,"BeiDou");p.push_back(0);String(p,"event");
    p.insert(p.end(),{100,0,100,0,0});p.push_back(count);
    for(int i=0;i<count;++i){String(p,"BeiDou-"+std::to_string(i+1)+(i==hard?suffix:""));p.insert(p.end(),{0,0,0,0,1,static_cast<unsigned char>(i),0});}
    p.insert(p.end(),{0,0});return p;
}
Object mainCanvas,cellCanvas;
void* __fastcall FakeCanvas(void*,void*,void** out){*out=mainCanvas.p;static_cast<IUnknown*>(*out)->AddRef();return out;}
HRESULT __stdcall LayerCanvas(void*,VARIANT index,void** out){check(index.vt==VT_I4&&index.lVal==0,"native layer canvas index");*out=cellCanvas.p;static_cast<IUnknown*>(*out)->AddRef();return S_OK;}
void Clear(void* c){Check(Method<HRESULT(__stdcall*)(void*,int,int,int,int,unsigned)>(c,0x8c)(c,0,0,Int(c,0x40),Int(c,0x48),0xffd6d6d6));}
int draws=0;
void __fastcall FakeDraw(void*,void*,const RECT*){
    ++draws;Clear(mainCanvas.p);Clear(cellCanvas.p);
    using Rectangle=HRESULT(__stdcall*)(void*,int,int,int,int,unsigned);
    // Protect the complete native number region, including both digits, and
    // the login load bar. Real CH.10--CH.20 art is 25x10 at cell+(8,5).
    for(unsigned slot=0;slot<20;++slot){
        auto l=HardChannelModel::Cell(true,slot),c=HardChannelModel::Cell(false,slot);
        Check(Method<Rectangle>(mainCanvas.p,0x8c)(mainCanvas.p,l.x+8,l.y+4,27,10,0xff356b91));
        Check(Method<Rectangle>(mainCanvas.p,0x8c)(mainCanvas.p,l.x+8,l.y+17,73,9,0xff358c51));
        Check(Method<Rectangle>(cellCanvas.p,0x8c)(cellCanvas.p,c.x+8,c.y+5,25,10,0xff356b91));
    }
}
unsigned BadgeCenter(void* c,HardChannelModel::Rect r){return Pixel(c,r.x+r.w/2,r.y+8,448,254);}
void CheckNumbers(bool login){
    void* target=login?mainCanvas.p:cellCanvas.p;
    for(unsigned slot=0;slot<20;++slot){
        auto c=HardChannelModel::Cell(login,slot);
        for(int y=0;y<10;++y)for(int x=0;x<(login?27:25);++x)
            check(Pixel(target,c.x+8+x,c.y+(login?4:5)+y,448,254)==0xff356b91,"full channel number region remains intact");
        if(login)for(int y=0;y<9;++y)for(int x=0;x<73;++x)
            check(Pixel(target,c.x+8+x,c.y+17+y,448,254)==0xff358c51,"login load gauge remains intact");
    }
}
void Save(void* canvas,const std::string& file){
    int w=Int(canvas,0x40),h=Int(canvas,0x48);std::vector<unsigned> pixels(w*h);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)pixels[y*w+x]=Pixel(canvas,x,y,w,h);
    BITMAPFILEHEADER bf{};BITMAPINFOHEADER bi{};bf.bfType=0x4d42;bf.bfOffBits=sizeof(bf)+sizeof(bi);bf.bfSize=bf.bfOffBits+w*h*4;
    bi.biSize=sizeof(bi);bi.biWidth=w;bi.biHeight=-h;bi.biPlanes=1;bi.biBitCount=32;bi.biSizeImage=w*h*4;
    std::ofstream out(file,std::ios::binary);out.write(reinterpret_cast<char*>(&bf),sizeof(bf));out.write(reinterpret_cast<char*>(&bi),sizeof(bi));out.write(reinterpret_cast<char*>(pixels.data()),pixels.size()*4);
}
int main(int argc,char** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    check(argc==3,"client and output paths");MapExe(argv[1]);
    failHook=2;check(!HardChannelUI::Initialize()&&detached==1,"hook rollback");
    hookCalls=failHook=0;check(HardChannelUI::Initialize()&&hookCalls==2,"native ABI signatures");
    auto p=Packet(0,4,3),copy=p;HardChannelModel::List result;
    check(HardChannelModel::Decode(p.data(),p.size(),result)&&result.channels.hardSlots==8,"server GBK suffix and slot");
    for(unsigned n=0;n<p.size();++n)check(!HardChannelModel::Decode(p.data(),n,result),"truncated packet rejected");
    for(const char* suffix:{" Hard ? Ambush"," Hard \xa1\xa4 Ambush"," Hard \xc2\xb7 Ambush"," \xe9\xab\x98\xe9\x9a\xbe\xc2\xb7\xe7\xaa\x81\xe8\xa2\xad"}){
        auto en=Packet(2,20,19,suffix);check(HardChannelModel::Decode(en.data(),en.size(),result)&&result.world==2&&result.channels.hardSlots==(1u<<19),"both server locales and encodings");
    }
    auto ordinary=Packet(0,4,-1);check(HardChannelModel::Decode(ordinary.data(),ordinary.size(),result)&&result.channels.hardSlots==0,"disabled feature has no labels");
    auto bad=p;bad.push_back(0);check(!HardChannelModel::Decode(bad.data(),bad.size(),result),"unexpected trailing bytes rejected");
    bad=Packet(0,21,20);check(!HardChannelModel::Decode(bad.data(),bad.size(),result),"oversized channel list rejected");
    check(!HardChannelModel::HardName("BeiDou Hard \xa1\xa4 Ambush-4"),"world name cannot mark an ordinary channel");
    for(bool login:{false,true})for(unsigned slot=0;slot<20;++slot){
        auto r=HardChannelModel::Cell(login,slot),b=HardChannelModel::Badge(login,slot);
        check(b.x>=r.x+36&&b.x+b.w<=r.x+r.w&&b.y>=r.y-(login?3:0)&&b.y+b.h<=r.y+(login?17:20),"ribbon clears two-digit labels, gauge and adjacent rows");
    }
    HardChannelUI::ObservePacket(p.data(),p.size());check(p==copy,"observer never alters native packet");
    Check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED));auto pc=LoadLibraryW(L"PCOM.dll");check(pc!=nullptr,"PCOM");
    Check(reinterpret_cast<HRESULT(__cdecl*)()>(GetProcAddress(pc,"PcInitModule"))());
    auto create=reinterpret_cast<Factory>(GetProcAddress(pc,"PcCreateObject"));*reinterpret_cast<Factory*>(Native(0x00bf0cc0))=create;
    mainCanvas.p=New(create,L"Canvas",CanvasIID()).detach();cellCanvas.p=New(create,L"Canvas",CanvasIID()).detach();
    for(void* c:{mainCanvas.p,cellCanvas.p})Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(c,0x2c)(c,448,254,Integer(0),Integer(2)));
    unsigned char login[0x120]{},change[0xc0]{},info[0x20]{},context[0x2060]{};
    int entries[21]{};entries[0]=4;*reinterpret_cast<void**>(info+0x1c)=entries+1;*reinterpret_cast<void**>(login+0xe0)=info;
    *reinterpret_cast<int*>(change+0x84)=4;*reinterpret_cast<void**>(Native(0x00be7918))=context;
    void* layerMethods[0x104/4]{};layerMethods[0x100/4]=reinterpret_cast<void*>(LayerCanvas);void** layer=layerMethods;*reinterpret_cast<void**>(change+0xa8)=&layer;
    loginDraw=changeDraw=FakeDraw;getCanvas=FakeCanvas;
    LoginDraw(login,nullptr,nullptr);check(failures==1,"drawing succeeds after rollback log"); // failed installation reported once
    auto r=HardChannelModel::Badge(true,3);check(BadgeCenter(mainCanvas.p,r)!=0xffd6d6d6,"login badge painted after native draw");CheckNumbers(true);
    check(Pixel(mainCanvas.p,r.x,r.y,448,254)==0xffd6d6d6,"transparent ribbon corner preserves background");
    auto plain=HardChannelModel::Badge(true,2);check(BadgeCenter(mainCanvas.p,plain)==0xffd6d6d6,"ordinary login cell untouched");
    ChangeDraw(change,nullptr,nullptr);r=HardChannelModel::Badge(false,3);check(BadgeCenter(cellCanvas.p,r)!=0xffd6d6d6,"change badge uses actual cell layer");CheckNumbers(false);
    for(unsigned i=0;i<2;++i){
        const auto& art=i?HardChannelRibbon::Change:HardChannelRibbon::Login;
        check(Int(badges[i].p,0x40)==art.width&&Int(badges[i].p,0x48)==art.height,"native ribbon dimensions");
        for(int y=0;y<art.height;++y)for(int x=0;x<art.width;++x)
            check(Pixel(badges[i].p,x,y,art.width,art.height)==art.pixels[y*art.width+x],"embedded art retains exact color and alpha in Canvas");
        Save(badges[i].p,std::string(argv[2])+(i?"/ribbon-change.bmp":"/ribbon-login.bmp"));
    }
    CheckNumbers(true); // A wrongly targeted change badge would overwrite these background sentinels.
    HardChannelUI::ObservePacket(ordinary.data(),ordinary.size());ChangeDraw(change,nullptr,nullptr);
    check(BadgeCenter(cellCanvas.p,r)==0xffd6d6d6,"disabled profile removes old badge on redraw");
    HardChannelUI::ObservePacket(p.data(),p.size());*reinterpret_cast<int*>(login+0xd8)=1;LoginDraw(login,nullptr,nullptr);
    r=HardChannelModel::Badge(true,3);check(BadgeCenter(mainCanvas.p,r)==0xffd6d6d6,"different world never inherits hard channel");
    *reinterpret_cast<int*>(login+0xd8)=0;entries[0]=3;LoginDraw(login,nullptr,nullptr);
    check(BadgeCenter(mainCanvas.p,r)==0xffd6d6d6,"list mismatch cannot mark nonexistent cell");
    for(int hard:{9,10,19}){
        auto last=Packet(0,20,hard);HardChannelUI::ObservePacket(last.data(),last.size());entries[0]=20;*reinterpret_cast<int*>(change+0x84)=20;
        LoginDraw(login,nullptr,nullptr);r=HardChannelModel::Badge(true,hard);check(BadgeCenter(mainCanvas.p,r)!=0xffd6d6d6,"two-digit login channel paints within canvas");CheckNumbers(true);
        ChangeDraw(change,nullptr,nullptr);r=HardChannelModel::Badge(false,hard);check(BadgeCenter(cellCanvas.p,r)!=0xffd6d6d6,"two-digit change channel paints within canvas");CheckNumbers(false);
    }
    check(nextAttempt==0&&draws==11,"all draw paths keep native calls");
    for(auto& b:badges)DreamCanvas::Release(b.detach());DreamCanvas::Release(mainCanvas.detach());DreamCanvas::Release(cellCanvas.detach());
    reinterpret_cast<void(__cdecl*)()>(GetProcAddress(pc,"PcTermModule"))();CoUninitialize();
    puts("PASS channel-list bounds/locales/world isolation, native signatures/rollback, exact ribbon ARGB pixels, CH.10/11/20 number/gauge clearance, layer order and redraw cleanup; no game process");
}
