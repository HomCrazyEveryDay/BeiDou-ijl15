// Production renderer + actual client Canvas.dll. The EXE is mapped as data,
// and CWnd/network entry points are replaced by bounded local test doubles.
#define NOMINMAX
#define DAILY_ADVENTURE_TEST
#include <windows.h>
#include <fstream>
#include <iterator>
#include <cstdio>
#include "../ezorsia/DailyAdventure.cpp"
namespace ClientLog {void Append(Component,const char*,...) {}}
int Client::m_nGameWidth=800;int Client::m_nGameHeight=600;
void check(bool ok,const char* text){if(!ok){printf("FAIL: %s\n",text);exit(1);}}
std::vector<unsigned char> ReadFileBytes(const std::string& name){std::ifstream f(name,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
void MapExe(const char* path){
    auto bytes=ReadFileBytes(path);check(bytes.size()>4096,"client readable");
    auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(bytes.data()+reinterpret_cast<IMAGE_DOS_HEADER*>(bytes.data())->e_lfanew);
    auto base=static_cast<unsigned char*>(VirtualAlloc(reinterpret_cast<void*>(Native(0x400000)),nt->OptionalHeader.SizeOfImage,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));
    check(base==reinterpret_cast<void*>(Native(0x400000)),"isolated image base");
    std::memcpy(base,bytes.data(),nt->OptionalHeader.SizeOfHeaders);
    auto sec=IMAGE_FIRST_SECTION(nt);for(unsigned i=0;i<nt->FileHeader.NumberOfSections;i++)
        if(sec[i].SizeOfRawData)std::memcpy(base+sec[i].VirtualAddress,bytes.data()+sec[i].PointerToRawData,sec[i].SizeOfRawData);
}
void Patch(DWORD address,void* replacement){auto p=reinterpret_cast<unsigned char*>(Native(address));p[0]=0xe9;*reinterpret_cast<int*>(p+1)=int(reinterpret_cast<unsigned char*>(replacement)-p-5);FlushInstructionCache(GetCurrentProcess(),p,5);}
Object output;
int creates=0,destroys=0,claims=0,acks=0,readyPackets=0;
void* __fastcall FakeCtor(void* p,void*){return p;}
void __fastcall FakeCreate(void*,void*,int,int,int w,int h,int,int,void*,int){++creates;check(w==312&&h==344,"native dialog bounds");}
void __fastcall FakeDestroy(void*,void*){++destroys;}
void __fastcall FakeInvalidate(void*,void*,const RECT*){}
void __fastcall FakeDraw(void*,void*,const RECT*){}
void** __fastcall FakeCanvas(void*,void*,void** p){*p=output.p;static_cast<IUnknown*>(*p)->AddRef();return p;}
void __cdecl FakeSound(const wchar_t*){}
struct SentPacket {int loopback;unsigned char* data;unsigned long size;unsigned offset;int shanda;};
void __fastcall FakeSend(void*,void*,SentPacket* p){check(p->size==14,"outgoing wire length");if(p->data[5]==1)++claims;if(p->data[5]==2)++acks;if(p->data[5]==0)++readyPackets;}
std::string Gbk(const std::wstring& s){int n=WideCharToMultiByte(936,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);std::string b(n,'\0');WideCharToMultiByte(936,0,s.data(),int(s.size()),&b[0],n,nullptr,nullptr);return b;}
void Save(void* canvas,const std::string& file){
    int w=Int(canvas,0x40),h=Int(canvas,0x48);std::vector<unsigned> pixels(w*h);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)pixels[y*w+x]=Pixel(canvas,x,y,w,h);
    BITMAPFILEHEADER bf{};BITMAPINFOHEADER bi{};bf.bfType=0x4d42;bf.bfOffBits=sizeof(bf)+sizeof(bi);bf.bfSize=bf.bfOffBits+w*h*4;
    bi.biSize=sizeof(bi);bi.biWidth=w;bi.biHeight=-h;bi.biPlanes=1;bi.biBitCount=32;bi.biSizeImage=w*h*4;
    std::ofstream out(file,std::ios::binary);out.write(reinterpret_cast<char*>(&bf),sizeof(bf));out.write(reinterpret_cast<char*>(&bi),sizeof(bi));out.write(reinterpret_cast<char*>(pixels.data()),pixels.size()*4);
}
void MakeOutput(int height){DreamCanvas::Release(output.p);std::vector<unsigned> clear(312*height);output.p=Pixels(312,height,clear.data()).detach();}
int main(int argc,char** argv){
    setvbuf(stdout,nullptr,_IONBF,0);check(argc==4,"client, output and Java packet paths");MapExe(argv[1]);
    check(!DailyAdventure::Initialize(false),"requires field lifecycle");check(DailyAdventure::Initialize(true),"real native signatures");
    auto packet=ReadFileBytes(argv[3]);packet.insert(packet.begin(),4,0);Snapshot snapshot;
    check(DailyAdventureModel::Decode(packet.data(),unsigned(packet.size()),snapshot),"actual Java packet decoded");
    check(snapshot.Hard()&&snapshot.Night()&&snapshot.Open()&&snapshot.rates[0]==330&&snapshot.rates[2]==150,"server multipliers");
    for(unsigned n=0;n<packet.size();n++){Snapshot invalid;check(!DailyAdventureModel::Decode(packet.data(),n,invalid),"truncated payload rejected");}
    auto extra=packet;extra.push_back(0);check(!DailyAdventureModel::Decode(extra.data(),unsigned(extra.size()),snapshot),"trailing bytes rejected");
    check(DailyAdventureModel::Decode(packet.data(),unsigned(packet.size()),snapshot),"restore packet");
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);auto pc=LoadLibraryW(L"PCOM.dll");check(pc!=nullptr,"PCOM present");
    Check(reinterpret_cast<HRESULT(__cdecl*)()>(GetProcAddress(pc,"PcInitModule"))());
    *reinterpret_cast<Factory*>(Native(0x00bf0cc0))=reinterpret_cast<Factory>(GetProcAddress(pc,"PcCreateObject"));
    *reinterpret_cast<void**>(Native(0x00be7914))=reinterpret_cast<void*>(1);
    *reinterpret_cast<void**>(Native(0x00bec20c))=nullptr;*reinterpret_cast<void**>(Native(0x00bec33c))=nullptr;
    Patch(0x009de383,FakeCtor);Patch(0x009de4d2,FakeCreate);Patch(0x009e00af,FakeDestroy);Patch(0x009e04c9,FakeInvalidate);
    Patch(0x009e0502,FakeDraw);Patch(0x00425c4c,FakeCanvas);Patch(0x00989588,FakeSound);Patch(0x0049637b,FakeSend);
    for(int id:{2430033,5120000,5120001,5120002,5120003,5120004}){
        auto bytes=ReadFileBytes(std::string(argv[2])+"/icon"+std::to_string(id)+".argb");check(bytes.size()>=8,"real exported item icon");
        int w,h;std::memcpy(&w,bytes.data(),4);std::memcpy(&h,bytes.data()+4,4);check(bytes.size()==unsigned(8+w*h*4),"icon byte count");
        state.art.emplace(L"icon"+std::to_wstring(id),Pixels(w,h,reinterpret_cast<const unsigned*>(bytes.data()+8)));
    }
    // Verify every generated skin pixel after upload through the real canvas API.
    for(const auto* skin:{&DailyAdventureSkin::Summary,
        &DailyAdventureSkin::Start_normal,&DailyAdventureSkin::Start_mouseOver,&DailyAdventureSkin::Start_pressed,&DailyAdventureSkin::Start_disabled,
        &DailyAdventureSkin::Cancel_normal,&DailyAdventureSkin::Cancel_mouseOver,&DailyAdventureSkin::Cancel_pressed,&DailyAdventureSkin::Cancel_disabled}){
        auto pixels=DailyAdventureSkin::Decode(*skin);auto c=Pixels(skin->width,skin->height,pixels.data());
        for(int y=0;y<skin->height;++y)for(int x=0;x<skin->width;++x)
            check(Pixel(c.p,x,y,skin->width,skin->height)==pixels[y*skin->width+x],"pixel-exact native skin upload");
    }
    check(DailyAdventureModel::Hit(48,302,344,true)==1&&DailyAdventureModel::Hit(149,333,344,true)==1,"enlarged claim corners");
    check(DailyAdventureModel::Hit(162,302,344,true)==2&&DailyAdventureModel::Hit(263,333,344,true)==2,"enlarged close corners");
    check(DailyAdventureModel::Hit(150,316,344,true)==0&&DailyAdventureModel::Hit(161,316,344,true)==0,"button gap is inactive");
    check(DailyAdventureModel::Hit(100,334,344,true)==0&&DailyAdventureModel::Hit(100,301,344,true)==0,"outside button is inactive");
    check(BonusValue(100,true)==L"正常"&&BonusValue(100,false)==L"正常","baseline values stay visible as normal");
    check(BonusValue(110,true)==L"+10%"&&BonusValue(105,true)==L"+5%"&&BonusValue(200,true)==L"×2","percent bonus below double only");
    check(BonusValue(150,false)==L"×1.5"&&BonusValue(105,false)==L"×1.05"&&BonusValue(300,false)==L"×3","exact multiplier formatting");
    auto bonus=MakeBonuses(snapshot);
    check(bonus.rewards.size()==3&&bonus.monsters.size()==3,"hard night has three benefit columns and three monster changes");
    check(bonus.rewards[0].label==L"经验"&&bonus.rewards[0].value==L"+10%"
        &&bonus.rewards[1].label==L"掉率"&&bonus.rewards[1].value==L"×2"
        &&bonus.rewards[2].label==L"金币"&&bonus.rewards[2].value==L"×2","authoritative benefit values and separate drop/meso columns");
    check(bonus.monsters[0].label==L"生命"&&bonus.monsters[0].value==L"×3.3"
        &&bonus.monsters[1].label==L"伤害"&&bonus.monsters[1].value==L"+10%"
        &&bonus.monsters[2].label==L"命中"&&bonus.monsters[2].value==L"×1.5","authoritative stacked monster values");
    Snapshot scenario;bonus=MakeBonuses(scenario);
    check(bonus.rewards.size()==3&&bonus.monsters.size()==3,"ordinary day preserves all six stat positions");
    check(bonus.rewards[0].label==L"经验"&&bonus.rewards[1].label==L"掉率"&&bonus.rewards[2].label==L"金币"
        &&bonus.monsters[0].label==L"生命"&&bonus.monsters[1].label==L"伤害"&&bonus.monsters[2].label==L"命中","stat order is stable at baseline");
    for(const auto& item:bonus.rewards)check(item.value==L"正常","ordinary day benefit is explicitly normal");
    for(const auto& item:bonus.monsters)check(item.value==L"正常","ordinary day monster stat is explicitly normal");
    scenario.rates={{110,110,100,110,100}};bonus=MakeBonuses(scenario);
    check(bonus.rewards.size()==3&&bonus.monsters.size()==3
        &&bonus.rewards[0].label==L"经验"&&bonus.rewards[0].value==L"+10%"
        &&bonus.rewards[1].label==L"掉率"&&bonus.rewards[1].value==L"正常"
        &&bonus.rewards[2].label==L"金币"&&bonus.rewards[2].value==L"正常"
        &&bonus.monsters[0].label==L"生命"&&bonus.monsters[0].value==L"+10%"
        &&bonus.monsters[1].label==L"伤害"&&bonus.monsters[1].value==L"+10%"
        &&bonus.monsters[2].label==L"命中"&&bonus.monsters[2].value==L"正常","ordinary night retains unmodified stats in place");
    scenario.rates={{300,100,175,100,200}};bonus=MakeBonuses(scenario);
    check(bonus.rewards.size()==3&&bonus.monsters.size()==3
        &&bonus.rewards[0].label==L"经验"&&bonus.rewards[0].value==L"正常"
        &&bonus.rewards[1].label==L"掉率"&&bonus.rewards[1].value==L"×2"
        &&bonus.rewards[2].label==L"金币"&&bonus.rewards[2].value==L"×2"
        &&bonus.monsters[0].label==L"生命"&&bonus.monsters[0].value==L"×3"
        &&bonus.monsters[1].label==L"伤害"&&bonus.monsters[1].value==L"正常"
        &&bonus.monsters[2].label==L"命中"&&bonus.monsters[2].value==L"×1.75","hard day retains baseline EXP and damage and honors configured accuracy");
    for(int rate:{199,9999,10000}){
        scenario.rates={{rate,rate,rate,rate,rate}};bonus=MakeBonuses(scenario);
        for(const auto& item:bonus.rewards)check(TextWidth(item.value,16)<=80,"extreme benefit value fits column");
        for(const auto& item:bonus.monsters)check(TextWidth(item.label)+1+TextWidth(item.value)<=80,"extreme monster value fits row cell");
    }
    int field=1;OnEnter(&field,snapshot.map);OnLoaded();state.retryAt=0;Tick();check(readyPackets==1,"ready only after map load");
    DailyAdventure::HandlePacket(packet.data(),unsigned(packet.size()));Tick();check(state.ready&&state.shown&&creates==1,"authoritative auto-open");check(acks==0,"allocation does not acknowledge display");
    MakeOutput(344);state.snapshot.text={{Gbk(L"冰封雪域"),Gbk(L"雪夜"),Gbk(L"北京时间 20:36"),Gbk(L"高难频道效果"),Gbk(L"已含夜间加成"),Gbk(L"突袭：出现红圈后 3.5 秒内离开范围！"),Gbk(L"天气只改变画面，不影响属性。"),Gbk(L"祝你冒险愉快！")}};
    Draw(state.window,nullptr,nullptr);Tick();check(acks==1,"successful paint acknowledges once");Draw(state.window,nullptr,nullptr);Tick();check(acks==1,"redraw does not spam acknowledgement");
    state.snapshot.channel=20;Render(output.p);Save(output.p,std::string(argv[2])+"/hard-unclaimed.bmp");
    {
        const auto saved=state.snapshot;
        state.localStatus=L"特殊栏空间不足，请先整理背包。";
        Render(output.p);Save(output.p,std::string(argv[2])+"/claim-error.bmp");state.localStatus.clear();
        state.snapshot.rates={{9999,9999,9999,9999,9999}};
        Render(output.p);Save(output.p,std::string(argv[2])+"/extreme-rates.bmp");
        state.snapshot=saved;
    }
    state.snapshot.rates={{300,100,150,100,200}};state.snapshot.sky=0;state.snapshot.text[1]=Gbk(L"晴天");state.snapshot.text[2]=Gbk(L"北京时间 17:47");state.snapshot.flags&=~4;
    Render(output.p);Save(output.p,std::string(argv[2])+"/hard-day.bmp");
    state.snapshot.rates=snapshot.rates;state.snapshot.sky=snapshot.sky;state.snapshot.text[1]=Gbk(L"雪夜");state.snapshot.text[2]=Gbk(L"北京时间 20:36");state.snapshot.flags|=4;
    state.hover=1;Render(output.p);Save(output.p,std::string(argv[2])+"/button-hover.bmp");
    state.pressed=1;Render(output.p);Save(output.p,std::string(argv[2])+"/button-pressed.bmp");state.hover=state.pressed=0;
    int y=state.height-20;Mouse(nullptr,nullptr,WM_LBUTTONDOWN,0,55,y);Mouse(nullptr,nullptr,WM_LBUTTONUP,0,55,y);
    check(claims==1&&state.pending,"claim sends one request");
    Mouse(nullptr,nullptr,WM_LBUTTONDOWN,0,110,y);Mouse(nullptr,nullptr,WM_LBUTTONUP,0,110,y);check(claims==1,"double click locked while pending");
    state.pending=false;state.snapshot.flags|=2;Render(output.p);Save(output.p,std::string(argv[2])+"/hard-claimed.bmp");
    Mouse(nullptr,nullptr,WM_LBUTTONDOWN,0,110,y);Mouse(nullptr,nullptr,WM_LBUTTONUP,0,110,y);check(claims==1,"claimed button disabled");
    Mouse(nullptr,nullptr,WM_LBUTTONDOWN,0,250,y);Mouse(nullptr,nullptr,WM_LBUTTONUP,0,250,y);Tick();check(!state.ready&&!state.shown&&destroys==1,"close destroys native registration on update");
    DailyAdventure::HandlePacket(packet.data(),unsigned(packet.size()));Tick();check(!state.shown,"late duplicate cannot reopen closed window");
    OnLeave(&field);OnEnter(&field,100000000);OnLoaded();DailyAdventure::HandlePacket(packet.data(),unsigned(packet.size()));Tick();check(!state.shown,"old map snapshot ignored");
    state.snapshot=snapshot;state.snapshot.flags=4|16|32;state.snapshot.channel=1;state.snapshot.rates={{110,110,100,110,100}};state.shown=true;
    state.snapshot.text={{Gbk(L"冰封雪域"),Gbk(L"雪夜"),Gbk(L"北京时间 20:36"),Gbk(L"夜间效果"),Gbk(L"18:00 至次日 06:00"),Gbk(L"Boss、副本同样生效。"),Gbk(L"天气只改变画面，不影响属性。"),Gbk(L"祝你冒险愉快！")}};
    MakeOutput(344);Render(output.p);Save(output.p,std::string(argv[2])+"/normal-night.bmp");
    state.snapshot.flags=16|32;state.snapshot.sky=3;state.snapshot.rates={{100,100,100,100,100}};
    state.snapshot.text[0]=Gbk(L"射手村");state.snapshot.text[1]=Gbk(L"阴天");state.snapshot.text[2]=Gbk(L"北京时间 14:05");state.snapshot.text[3]=Gbk(L"白天");state.snapshot.text[4]=Gbk(L"06:00 至 18:00");state.snapshot.text[5]=Gbk(L"18:00 入夜后怪物变强，经验 +10%。");
    Render(output.p);Save(output.p,std::string(argv[2])+"/normal-day.bmp");
    for(int sky=0;sky<=8;++sky){state.snapshot.sky=sky;Render(output.p);}
    check(state.failures==0,"no rendering/lifecycle failures");printf("PASS: server wire, malformed packets, native pixels, fixed benefit and monster columns, 9 skies, CH20, claim/close/map lifecycle\n");
}
