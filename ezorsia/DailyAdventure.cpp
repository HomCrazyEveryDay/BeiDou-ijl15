#include "stdafx.h"
#include "DailyAdventure.h"
#include "DailyAdventureModel.h"
#include "DailyAdventureSkin.h"
#include "HardChannelRibbon.h"
#include "MixedDyeResources.h"
#include "ClientLog.h"
#include <mutex>

namespace {
using namespace MixedDyeResources;
using DailyAdventureModel::Snapshot;
#ifdef DAILY_ADVENTURE_TEST
constexpr DWORD Native(DWORD address){return address+0x10000000;}
#else
constexpr DWORD Native(DWORD address){return address;}
#endif
constexpr int Width=312;
struct State {
    bool installed=false,ready=false,shown=false,close=false,loaded=false,received=false,pending=false,dragging=false,painted=false,ackSent=false;
    void* field=nullptr;int map=0,x=0,y=0,dragX=0,dragY=0,hover=0,pressed=0,height=DailyAdventureModel::PanelHeight;
    DWORD mainTable[14]{},uiTable[19]{},refTable[1]{};
    unsigned char* window=nullptr;
    Snapshot snapshot;
    DWORD sentAt=0,refreshAt=0,retryAt=0;unsigned attempts=0,failures=0;
    std::wstring localStatus;
    std::map<std::wstring,Object> art,texts;
};
// PCOM is unloaded before CRT globals; release per-window data during field leave,
// while immutable skin canvases may safely live for the process lifetime.
State& state=*new State;
std::mutex queueMutex;Snapshot queued;bool haveQueued=false;
void Invalidate();void Close();void Tables();
Factory FactoryFn(){auto f=*reinterpret_cast<Factory*>(Native(0x00bf0cc0));if(!f)throw E_POINTER;return f;}
void Report(const char* stage){if(state.failures++<6)ClientLog::Append(ClientLog::Component::Lifecycle,"event=daily_adventure failure=%s map=%d",stage,state.map);}
void Sound(const wchar_t* name){reinterpret_cast<void(__cdecl*)(const wchar_t*)>(Native(0x00989588))(name);}
std::wstring Wide(const std::string& s){
    if(s.empty())return {};int n=MultiByteToWideChar(936,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);
    if(n<=0)throw E_INVALIDARG;std::wstring w(n,L'\0');MultiByteToWideChar(936,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),&w[0],n);return w;
}
Object Pixels(int w,int h,const unsigned* pixels){
    if(w<=0||h<=0||w>1024||h>1024||!pixels)throw E_INVALIDARG;
    auto c=New(FactoryFn(),L"Canvas",CanvasIID());
    Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(c.p,0x2c)(c.p,w,h,Integer(0),Integer(2)));
    Check(Method<HRESULT(__stdcall*)(void*,LONG)>(c.p,0x54)(c.p,2));
    int tw=Int(c.p,0x38),th=Int(c.p,0x3c);if(tw<=0||th<=0)throw E_INVALIDARG;
    for(int ty=0;ty<h;ty+=th)for(int tx=0;tx<w;tx+=tw){
        Object raw;Check(Method<HRESULT(__stdcall*)(void*,int,int,void**)>(c.p,0x34)(c.p,tx,ty,&raw.p));
        LONG pitch=0;Value address;Check(Method<HRESULT(__stdcall*)(void*,LONG*,VARIANT*)>(raw.p,0x1c)(raw.p,&pitch,&address.v));
        struct Unlock{void* p;RECT r;~Unlock(){Method<HRESULT(__stdcall*)(void*,RECT*)>(p,0x20)(p,&r);}} unlock{raw.p,{0,0,(std::min)(tw,w-tx),(std::min)(th,h-ty)}};
        if(address.v.vt!=(VT_BYREF|VT_UI4)||!address.v.byref||pitch<unlock.r.right*4||pitch>16384)throw E_INVALIDARG;
        for(int y=0;y<unlock.r.bottom;y++)std::memcpy(static_cast<char*>(address.v.byref)+y*pitch,pixels+(ty+y)*w+tx,unlock.r.right*4);
    }
    return c;
}
void* Skin(const std::wstring& key,const DailyAdventureSkin::Art& a){
    auto f=state.art.find(key);if(f!=state.art.end())return f->second.p;
    auto pixels=DailyAdventureSkin::Decode(a);return state.art.emplace(key,Pixels(a.width,a.height,pixels.data())).first->second.p;
}
void* Ribbon(){
    auto f=state.art.find(L"ribbon");if(f!=state.art.end())return f->second.p;
    const auto& a=HardChannelRibbon::Login;return state.art.emplace(L"ribbon",Pixels(a.width,a.height,a.pixels)).first->second.p;
}
void* Icon(int id){
    auto key=L"icon"+std::to_wstring(id);auto f=state.art.find(key);if(f!=state.art.end())return f->second.p;
    auto info=*reinterpret_cast<void**>(Native(0x00be78d8));if(!info)throw E_POINTER;
    Object icon;reinterpret_cast<void**(__thiscall*)(void*,void**,int,int,int)>(Native(0x005d3bd8))(info,&icon.p,id,1,0);
    if(!icon.p)throw E_POINTER;return state.art.emplace(key,std::move(icon)).first->second.p;
}
void Copy(void* dst,void* src,int x,int y){Check(Method<HRESULT(__stdcall*)(void*,int,int,void*,VARIANT)>(dst,0x80)(dst,x,y,src,Integer(255)));}
void Rect(void* dst,int x,int y,int w,int h,unsigned color){Check(Method<HRESULT(__stdcall*)(void*,int,int,int,int,unsigned)>(dst,0x8c)(dst,x,y,w,h,color));}
Object TextCanvas(const std::wstring& text,unsigned color,int size){
    const int w=(std::min)(768,int(text.size())*size+2),h=size+4;
    HDC dc=CreateCompatibleDC(nullptr);if(!dc)throw E_OUTOFMEMORY;
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* bits=nullptr;HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    HFONT font=CreateFontW(-size,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,GB2312_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,NONANTIALIASED_QUALITY,DEFAULT_PITCH,L"SimSun");
    if(!bitmap||!font){if(bitmap)DeleteObject(bitmap);if(font)DeleteObject(font);DeleteDC(dc);throw E_OUTOFMEMORY;}
    auto oldBitmap=SelectObject(dc,bitmap),oldFont=SelectObject(dc,font);
    struct Cleanup{HDC dc;HBITMAP bm;HFONT font;HGDIOBJ ob,of;~Cleanup(){SelectObject(dc,ob);SelectObject(dc,of);DeleteObject(bm);DeleteObject(font);DeleteDC(dc);}} cleanup{dc,bitmap,font,oldBitmap,oldFont};
    std::memset(bits,0,w*h*4);SetTextColor(dc,RGB(255,255,255));SetBkMode(dc,TRANSPARENT);
    RECT r{0,0,w,h};DrawTextW(dc,text.c_str(),-1,&r,DT_LEFT|DT_TOP|DT_SINGLELINE|DT_NOPREFIX);GdiFlush();
    auto p=static_cast<unsigned*>(bits);for(int i=0;i<w*h;i++)p[i]=(p[i]&0xffffff)?0xff000000|(color&0xffffff):0;
    return Pixels(w,h,p);
}
int TextWidth(const std::wstring& s,int size=12){int n=0;for(auto c:s)n+=c<128?size/2:size;return n;}
std::wstring Fit(std::wstring s,int width){if(TextWidth(s)<=width)return s;while(!s.empty()&&TextWidth(s)+12>width)s.pop_back();return s+L"…";}
void Text(void* dst,const std::wstring& s,int x,int y,unsigned color=0x333333,bool bold=false,int size=12){
    if(s.empty())return;auto key=std::to_wstring(size)+L":"+std::to_wstring(color)+L":"+s;auto f=state.texts.find(key);
    if(f==state.texts.end()){if(state.texts.size()>96)state.texts.clear();f=state.texts.emplace(key,TextCanvas(s,color,size)).first;}
    Copy(dst,f->second.p,x,y);if(bold)Copy(dst,f->second.p,x+1,y);
}
void Right(void* dst,const std::wstring& s,int x,int y,unsigned color){Text(dst,s,x-TextWidth(s),y,color);}
void Center(void* dst,void* src,int x,int y,int w,int h){Copy(dst,src,x+(w-Int(src,0x40))/2,y+(h-Int(src,0x48))/2);}
bool Claimable(){return state.shown&&!state.pending&&!state.snapshot.Claimed();}
void Button(void* dst,int id,int x,int y,const std::wstring& text,bool enabled){
    using namespace DailyAdventureSkin;
    int variant=!enabled?3:state.pressed==id?2:state.hover==id?1:0;
    const Art* green[]={&Start_normal,&Start_mouseOver,&Start_pressed,&Start_disabled};
    const Art* grey[]={&Cancel_normal,&Cancel_mouseOver,&Cancel_pressed,&Cancel_disabled};
    const Art& art=*(id==1?green[variant]:grey[variant]);
    Copy(dst,Skin(std::wstring(id==1?L"start":L"cancel")+std::to_wstring(variant),art),x,y);
    const int size=14,offset=variant==2?1:0;
    const int tx=x+(art.width-TextWidth(text,size))/2+offset,ty=y+(art.height-size)/2+offset;
    Text(dst,text,tx,ty+1,!enabled?0x777777:id==1?0x6b8318:0x666666,false,size);
    Text(dst,text,tx,ty,!enabled?0xe0e0e0:0xffffff,false,size);
}
std::wstring Multiplier(int percent){
    std::wstring result=std::to_wstring(percent/100);
    if(percent%100){
        auto fraction=std::to_wstring(percent%100+100).substr(1);
        if(fraction.back()==L'0')fraction.pop_back();
        result+=L"."+fraction;
    }
    return L"×"+result;
}
std::wstring BonusValue(int percent,bool preferPercent){
    if(percent==100)return L"正常";
    if(preferPercent&&percent>100&&percent<200)return L"+"+std::to_wstring(percent-100)+L"%";
    return Multiplier(percent);
}
struct BonusItem {std::wstring label,value;};
struct BonusLayout {std::vector<BonusItem> rewards,monsters;};
BonusLayout MakeBonuses(const Snapshot& snapshot){
    BonusLayout layout;
    auto add=[](std::vector<BonusItem>& items,const wchar_t* label,int percent,bool preferPercent){
        items.push_back({label,BonusValue(percent,preferPercent)});
    };
    add(layout.rewards,L"经验",snapshot.rates[3],true);
    add(layout.rewards,L"掉率",snapshot.rates[4],false);
    add(layout.rewards,L"金币",snapshot.rates[4],false);
    add(layout.monsters,L"生命",snapshot.rates[0],true);
    add(layout.monsters,L"伤害",snapshot.rates[1],true);
    add(layout.monsters,L"命中",snapshot.rates[2],false);
    return layout;
}
void CenterText(void* dst,const std::wstring& text,int x,int y,unsigned color,int size=12){
    Text(dst,text,x-TextWidth(text,size)/2,y,color,false,size);
}
void Bonuses(void* dst,const Snapshot& snapshot){
    const auto layout=MakeBonuses(snapshot);
    Text(dst,L"冒险加成",27,186,0x224477,true);
    // Keep all six fields in fixed positions as day/night and channel rules change.
    for(int i=0;i<3;++i){
        const int x=60+i*96;
        const auto& item=layout.rewards[i];
        CenterText(dst,item.label,x,214,0x66798b);
        CenterText(dst,item.value,x,230,item.value==L"正常"?0x84919b:0x285fab,16);
        if(i<2)Rect(dst,108+i*96,214,1,31,0xffdce4ec);
    }
    Rect(dst,20,252,272,1,0xffc5d0da);
    Text(dst,L"怪物：",19,264,0x66798b);
    for(int i=0;i<3;++i){
        const auto& item=layout.monsters[i];
        const int x=57+i*80;
        Text(dst,item.label,x,264,0x555555);
        Text(dst,item.value,x+25,264,item.value==L"正常"?0x84919b:0xa85042);
    }
}
void* Background(){return Skin(L"summary",DailyAdventureSkin::Summary);}
void Render(void* dst){
    const auto& s=state.snapshot;const bool hard=s.Hard();const int height=s.Height();
    Copy(dst,Background(),0,0);
    Text(dst,L"每日冒险",8,7,0);
    static const int weatherIcons[]={5120000,5120001,5120003,5120000,5120001,5120003,5120002,5120004,5120000};
    Center(dst,Icon(weatherIcons[s.sky]),17,40,48,49);
    Text(dst,Fit(Wide(s.text[1]),160),81,46,0x1b4470,true);Text(dst,Fit(Wide(s.text[1]),160),80,45,0xffffff,true);
    Text(dst,Wide(s.text[2]),80,72,0xddeeff);
    if(hard)Copy(dst,Ribbon(),256,37);
    Right(dst,L"CH."+std::to_wstring(s.channel),296,72,0xddeeff);
    Text(dst,L"今日奖励",27,108,0x224477,true);
    Center(dst,Icon(s.reward),19,128,37,35);
    if(s.Claimed()){
        Rect(dst,19,128,37,37,0x78ffffff);
        for(int i=0;i<4;++i)Rect(dst,42+i,156+i,2,2,0xff33aa44);
        for(int i=0;i<8;++i)Rect(dst,45+i,159-i,2,2,0xff33aa44);
    }
    const int rewardY=state.localStatus.empty()?140:133;
    Text(dst,L"北斗卫星指导书",65,rewardY,0x333333,true);Text(dst,L"×1",165,rewardY);
    if(!state.localStatus.empty())Text(dst,Fit(state.localStatus,226),65,152,0xbb3333);
    Bonuses(dst,s);
    int by=height-DailyAdventureModel::ButtonBottom-DailyAdventureModel::ButtonHeight;
    Button(dst,1,DailyAdventureModel::ClaimX,by,state.pending?L"领取中":s.Claimed()?L"已领取":L"领取",Claimable());
    Button(dst,2,DailyAdventureModel::CloseX,by,L"关闭",true);
}
bool Send(unsigned action){
    if(!state.loaded)return false;auto socket=*reinterpret_cast<void**>(Native(0x00be7914));if(!socket)return false;
    auto p=DailyAdventureModel::Request(action,state.map,action==0?0:state.snapshot.token);
    struct Packet{int loopback;unsigned char* data;unsigned long size;unsigned offset;int shanda;} packet{0,p.data(),unsigned(p.size()),0,0};
    reinterpret_cast<void(__thiscall*)(void*,Packet*)>(Native(0x0049637b))(socket,&packet);
    return true;
}
void Invalidate(){if(state.ready)reinterpret_cast<void(__thiscall*)(void*,const RECT*)>(Native(0x009e04c9))(state.window,nullptr);}
void Focus(bool on){
    auto m=*reinterpret_cast<unsigned char**>(Native(0x00bec20c));if(!m||!state.window)return;
    if(on||*reinterpret_cast<void**>(m+0x88)==state.window+4)
        reinterpret_cast<void(__thiscall*)(void*,void*)>(Native(0x009e3264))(m,on?state.window+4:m+4);
}
void Cursor(int shape){auto input=*reinterpret_cast<void**>(Native(0x00bec33c));if(input)reinterpret_cast<void(__thiscall*)(void*,int)>(Native(0x0059a6d9))(input,shape);}
void Visible(bool show){
    state.shown=show;if(!state.ready)return;
    for(int offset:{0x18,0x1c,0x20})if(auto layer=*reinterpret_cast<void**>(state.window+offset))
        Check(Method<HRESULT(__stdcall*)(void*,int)>(layer,0x11c)(layer,show?1:0));
}
void DestroyWindow(){
    Visible(false);Focus(false);
    auto m=*reinterpret_cast<unsigned char**>(Native(0x00bec20c));
    if(m&&state.window&&*reinterpret_cast<void**>(m+0x90)==state.window+4)
        reinterpret_cast<void(__thiscall*)(void*)>(Native(0x009e3ac0))(m);
    if(state.ready){state.ready=false;reinterpret_cast<void(__thiscall*)(void*)>(Native(0x009e00af))(state.window);}
    state.dragging=false;state.hover=state.pressed=0;Cursor(0);
}
void Close(){
    DestroyWindow();
    state.close=state.pending=state.painted=state.ackSent=false;
    state.localStatus.clear();state.texts.clear();
}
void __fastcall Draw(void* window,void*,const RECT* rect){
    if(state.close||!state.shown)return;
    try {reinterpret_cast<void(__thiscall*)(void*,const RECT*)>(Native(0x009e0502))(window,rect);
        Object canvas;reinterpret_cast<void**(__thiscall*)(void*,void**)>(Native(0x00425c4c))(window,&canvas.p);
        if(!canvas.p)throw E_POINTER;Render(canvas.p);state.painted=true;
    }catch(...){Report("draw");state.close=true;}
}
void __fastcall Key(void*,void*,unsigned key,unsigned flags){
    if(state.shown&&key==VK_ESCAPE){if(!(flags&0xc0000000u)){Send(4);Sound(L"MenuDown");state.close=true;}return;}
    auto m=*reinterpret_cast<unsigned char**>(Native(0x00bec20c));
    if(m)reinterpret_cast<void(__thiscall*)(void*,unsigned,unsigned)>(Native(0x009e2f05))(m+4,key,flags);
}
void __fastcall Mouse(void*,void*,unsigned msg,unsigned,int x,int y){
    if(!state.shown||state.close)return;
    try {
        int hit=DailyAdventureModel::Hit(x,y,state.height,Claimable());
        if(msg==WM_LBUTTONDOWN){state.pressed=hit;if(!hit&&y>=0&&y<30){state.dragging=true;state.dragX=x;state.dragY=y;}}
        if(msg==WM_LBUTTONUP){state.dragging=false;if(hit&&hit==state.pressed){
            if(hit==2){Send(4);Sound(L"MenuDown");state.close=true;}
            else if(hit==1&&Claimable()){
                if(Send(1)){state.pending=true;state.sentAt=GetTickCount();state.localStatus.clear();Sound(L"BtMouseClick");}
                else state.localStatus=L"发送失败，请重试。";
            }
        }state.pressed=0;}
        Invalidate();
    }catch(...){Report("mouse");state.close=true;}
}
int __fastcall Move(void*,void*,int x,int y){
    if(!state.shown||state.close)return 0;
    try {
        if(state.dragging&&(GetAsyncKeyState(VK_LBUTTON)&0x8000)){
            state.x=(std::max)(0,(std::min)(state.x+x-state.dragX,Client::m_nGameWidth-Width));
            state.y=(std::max)(0,(std::min)(state.y+y-state.dragY,Client::m_nGameHeight-state.height));
            auto layer=*reinterpret_cast<void**>(state.window+0x18);VARIANT none{};
            if(layer)Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(layer,0x90)(layer,state.x,state.y,none,none));
        }else{state.dragging=false;int hit=DailyAdventureModel::Hit(x,y,state.height,Claimable());Cursor(hit?4:0);
            if(hit!=state.hover){state.hover=hit;if(hit)Sound(L"BtMouseOver");Invalidate();}}
    }catch(...){Report("move");state.close=true;}return 0;
}
void __fastcall MouseEnter(void*,void*,int entered){if(!entered){state.hover=0;Cursor(0);Invalidate();}}
void __fastcall UpdateWindow(void*,void*){}
int __fastcall Noop4(void*,void*,int,int,int,int){return 0;}
void __fastcall Create(void*,void*,void*){}
void __fastcall Click(void*,void*,unsigned){}
int __fastcall OnFocus(void*,void*,int focused){return !focused||state.shown?1:0;}
void __fastcall Show(void*,void*,int show){if(!show)state.close=true;}
int __fastcall IsShown(void*,void*){return state.shown&&!state.close?1:0;}
void __fastcall IME(void*,void*,const char*){}
const void* __fastcall RTTI(void*,void*){return nullptr;}
int __fastcall KindOf(void*,void*,const void*){return 0;}
void* __fastcall RefDestructor(void* ref,void*,unsigned){return static_cast<unsigned char*>(ref)-8;}
void Tables(){
    const DWORD main[]={0x009e067e,0x004243fe,0x009de7fb,0x00a4f19c,0x00424408,0x009deb57,0x009e00a6,0x0042444e,0x00a4f236,0x00424461,0x009e03a6,0x00a4f291,0x00424403,0x004244b1};
    const DWORD ui[]={0x00a4f261,0x009e0369,0x00424443,0x00424446,0x009e02ae,0x009e01c8,0x004286f7,0x004286fa,0x004286fd,0x00428701,0x00428704,0x009e03c5,0x009e0447,0x00428708,0x00428709,0x0042870c,0x0042870f,0x00a4f091,0x00a4f097};
    for(unsigned i=0;i<14;++i)state.mainTable[i]=Native(main[i]);for(unsigned i=0;i<19;++i)state.uiTable[i]=Native(ui[i]);
    state.mainTable[0]=(DWORD)&UpdateWindow;state.mainTable[1]=(DWORD)&Noop4;state.mainTable[3]=(DWORD)&Create;state.mainTable[8]=(DWORD)&Click;state.mainTable[11]=(DWORD)&Draw;
    state.uiTable[0]=(DWORD)&Key;state.uiTable[1]=(DWORD)&OnFocus;state.uiTable[2]=(DWORD)&Mouse;state.uiTable[3]=(DWORD)&Move;state.uiTable[5]=(DWORD)&MouseEnter;
    state.uiTable[9]=(DWORD)&Show;state.uiTable[10]=(DWORD)&IsShown;state.uiTable[15]=(DWORD)&IME;state.uiTable[17]=(DWORD)&RTTI;state.uiTable[18]=(DWORD)&KindOf;
    state.refTable[0]=(DWORD)&RefDestructor;
}
void Open(){
    if(state.ready)return;state.close=false;
    if(!state.window){state.window=new unsigned char[0x100]{};reinterpret_cast<void*(__thiscall*)(void*)>(Native(0x009de383))(state.window);}
    *reinterpret_cast<DWORD*>(state.window)=(DWORD)state.mainTable;*reinterpret_cast<DWORD*>(state.window+4)=(DWORD)state.uiTable;*reinterpret_cast<DWORD*>(state.window+8)=(DWORD)state.refTable;
    auto back=Background();
    auto& old=*reinterpret_cast<void**>(state.window+0x68);DreamCanvas::Release(old);old=back;static_cast<IUnknown*>(back)->AddRef();
    state.height=state.snapshot.Height();
    state.x=(std::max)(0,(Client::m_nGameWidth-Width)/2);state.y=(std::max)(0,(Client::m_nGameHeight-state.height)/2);
    // Preflight required assets before acknowledging this login's display.
    Icon(state.snapshot.reward);Icon(5120000);Icon(5120003);Ribbon();
    reinterpret_cast<void(__thiscall*)(void*,int,int,int,int,int,int,void*,int)>(Native(0x009de4d2))(state.window,state.x,state.y,Width,state.height,10,1,nullptr,0);
    state.ready=true;Visible(true);Focus(true);Invalidate();Sound(L"MenuUp");
    state.refreshAt=GetTickCount();
}
void Tick(){
    if(!state.field||!state.loaded)return;DWORD now=GetTickCount();
    if(state.close){Close();return;}
    // Acknowledgement follows a successful native paint, never mere allocation.
    if(state.painted&&!state.ackSent)state.ackSent=Send(2);
    Snapshot next;bool have=false;{std::lock_guard<std::mutex> lock(queueMutex);if(haveQueued){next=std::move(queued);haveQueued=false;have=true;}}
    if(have&&next.map==state.map){
        bool open=next.Open()&&!state.shown&&!state.received;
        const bool claimReply=state.pending;
        state.received=true;state.snapshot=std::move(next);state.pending=false;
        if(state.snapshot.Claimed())state.localStatus.clear();
        else if(claimReply)state.localStatus=Wide(state.snapshot.text[7]);
        if(open)Open();else if(state.ready)Invalidate();
    }
    if(!state.received&&state.attempts<3&&LONG(now-state.retryAt)>=0){Send(0);++state.attempts;state.retryAt=now+5000;}
    if(state.shown&&now-state.refreshAt>=15000){Send(3);state.refreshAt=now;}
    if(state.pending&&now-state.sentAt>=5000){state.pending=false;state.localStatus=L"查询领取状态中…";Send(3);Invalidate();}
}
void OnEnter(void* field,int map){
    try{Close();}catch(...){Report("enter_close");}
    {std::lock_guard<std::mutex> lock(queueMutex);haveQueued=false;}
    state.field=field;state.map=map;state.loaded=state.received=state.pending=false;state.snapshot={};state.attempts=0;
}
void OnLoaded(){state.loaded=true;state.retryAt=GetTickCount()+1200;}
void OnLeave(void* field){if(field!=state.field)return;try{Close();}catch(...){Report("leave");}state.field=nullptr;state.loaded=false;{std::lock_guard<std::mutex> lock(queueMutex);haveQueued=false;}}
void OnUpdate(){try{Tick();}catch(...){Report("update");state.close=true;}}
}
bool DailyAdventure::HandlePacket(const unsigned char* bytes,unsigned long length){
    if(!bytes||length<6||bytes[4]!=0x17||bytes[5]!=0x10)return false;
    if(!state.installed)return true;Snapshot next;if(!DailyAdventureModel::Decode(bytes,length,next))return true;
    std::lock_guard<std::mutex> lock(queueMutex);queued=std::move(next);haveQueued=true;return true;
}
bool DailyAdventure::Initialize(bool fieldReady){
    if(state.installed)return true;if(!fieldReady)return false;
    struct Signature{DWORD address;const char* bytes;unsigned length;};
    const Signature signatures[]={{0x009de383,"\xb8\x4a\x68\xae\x00\xe8",6},{0x009de4d2,"\xb8\xd8\x68\xae\x00\xe8",6},{0x009e0ab2,"\xb8\x14\x6d\xae\x00\xe8",6}};
    for(const auto& s:signatures)if(std::memcmp(reinterpret_cast<void*>(Native(s.address)),s.bytes,s.length)){Report("signature");return false;}
    Tables();Hooks()={OnEnter,OnLoaded,OnLeave,OnUpdate};state.installed=true;
    ClientLog::Append(ClientLog::Component::Lifecycle,"event=daily_adventure initialized=1");return true;
}
