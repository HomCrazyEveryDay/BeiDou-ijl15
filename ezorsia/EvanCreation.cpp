#include "stdafx.h"
#include "EvanCreation.h"
#include "DualBladeRuntime.h"
#include "MapleClientCollectionTypes/ZXString.h"
#include <array>
#include <cstring>
#include <cwchar>
#include "EvanCreationOptions.h"
#include "CrashReporter.h"
#include "MixedDyeResources.h"

// Keep the 700x460 v83 camera. The fifth choice reuses the explorer
// editor and emits only a different creation type, never an extra short.
namespace {
// Offline tests project the client image away from the test runner's own heap.
constexpr DWORD CreationAddress(DWORD raw) {
#ifdef DUAL_BLADE_CREATION_TEST
    return raw + 0x10000000;
#else
    return raw;
#endif
}
struct Variant { DWORD data[4]{}; };
struct Card { DWORD normal=0, hover=0, pressed=0, focused=0, disabled=0; };
std::array<Card,5> cards;
std::array<Card,4> originalCards;
bool useOriginal=false, dualReady=false;
struct Confirmation {
    DWORD background=0;
    Card buttons[2]{};
    bool visible=false;
    int focus=0, hover=-1, down=-1;
    void Reset() { visible=false; focus=0; hover=down=-1; }
    bool Loaded() const {
        if (!background) return false;
        for (const auto& button:buttons)
            if (!button.normal) return false;
        return true;
    }
} confirm;
constexpr int dialogX=(700-214)/2, dialogY=(460-112)/2;
constexpr int buttonX[]={dialogX+37,dialogX+112}, buttonY=dialogY+76;
int ButtonHit(int x,int y) {
    if(y<buttonY || y>=buttonY+24)return -1;
    for(int i=0;i<2;++i)if(x>=buttonX[i] && x<buttonX[i]+65)return i;
    return -1;
}
constexpr int lefts[]={4,238,472,121,355}, tops[]={48,48,48,243,243};
constexpr wchar_t const* paths[5]={L"BtKnight",L"BtNormal",L"BtAran",L"BtEvan",L"BtDual"};
unsigned char* window=nullptr;
unsigned char* login=nullptr;
int selected=1,hovered=-1,pressed=-1;
bool evan=false,dual=false,ready=false;
DWORD wireReturn=CreationAddress(0x005F7F0A);
using StageFn=void(__fastcall*)(void*,void*,int);
using ResetFn=void(__fastcall*)(void*,void*);
using StringFn=ZXString<wchar_t>*(__fastcall*)(void*,void*,ZXString<wchar_t>*,unsigned int,char);
auto changeStage=reinterpret_cast<StageFn>(CreationAddress(0x005F53C0));
auto resetChoices=reinterpret_cast<ResetFn>(CreationAddress(0x005FCF8A));
auto getStringW=reinterpret_cast<StringFn>(CreationAddress(0x0079EA63));

void Release(DWORD& p) {
    if(p) { auto v=*reinterpret_cast<DWORD**>(p);reinterpret_cast<ULONG(__stdcall*)(DWORD)>(v[2])(p);p=0; }
}
DWORD LoadCanvas(const wchar_t* path) {
    return reinterpret_cast<DWORD>(MixedDyeResources::ReadCanvas(CreationAddress(0x00BF14E8),path).detach());
}
void DrawCanvas(DWORD target,DWORD source,int x,int y,int opacity) {
    if(!source)return;
    auto v=*reinterpret_cast<DWORD**>(target);Variant alpha;alpha.data[0]=3;alpha.data[2]=opacity;
    reinterpret_cast<HRESULT(__stdcall*)(DWORD,int,int,DWORD,Variant)>(v[0x80/4])(target,x,y,source,alpha);
}
void Invalidate() {
    if(window)reinterpret_cast<void(__fastcall*)(void*,void*,const RECT*)>(CreationAddress(0x009E04C9))(window,nullptr,nullptr);
}
bool CanSelect() {
    return ready && login && *reinterpret_cast<int*>(login+0x168)==3
        && *reinterpret_cast<int*>(login+0x16c)==0 && *reinterpret_cast<int*>(login+0x170)==0;
}
int ChoiceCount() { return dualReady && DualBlade::CreateEnabled() ? 5 : 4; }
RECT CardBounds(int i) {
    if (useOriginal) {
        const int x=48+(i%2)*304, y=8+(i/2)*228;
        return {x,y,x+286,y+216};
    }
    return {lefts[i],tops[i],lefts[i]+224,tops[i]+169};
}
int Hit(int x,int y) {
    for(int i=0;i<ChoiceCount();++i) {
        const auto bounds=CardBounds(i);
        if(x>=bounds.left && x<bounds.right && y>=bounds.top && y<bounds.bottom)return i;
    }
    return -1;
}
void EnterEditor(int index) {
    if(index<0||index>=ChoiceCount()||!CanSelect())return;
    selected=index;evan=index==3;dual=index==4;
    // Logical wire type is separate from the reused native editor geometry.
    *reinterpret_cast<int*>(login+0x214)=index>=3?1:index;
    *reinterpret_cast<int*>(window+0x70)=index>=3?1:index;
    changeStage(login,nullptr,4);
}
void Choose(int index) {
    if(index<0 || index>=ChoiceCount() || !CanSelect() || confirm.visible)return;
    if(index!=4){EnterEditor(index);return;}
    selected=index;
    hovered=pressed=-1;
    confirm.Reset();
    confirm.visible=true;
    Invalidate();
}
void Answer(int button) {
    if(!confirm.visible)return;
    confirm.Reset();
    hovered=pressed=-1;
    if(button==0 && ChoiceCount()==5 && CanSelect()){EnterEditor(4);return;}
    if(selected>=ChoiceCount())selected=1;
    Invalidate();
}
constexpr wchar_t racePath[]=L"UI/DualBlade.img/RaceSelect";
constexpr wchar_t originalPath[]=L"UI/Login.img/RaceSelectV84";
bool LoadCard(Card& card,const wchar_t* root,const wchar_t* name,bool disabled=false) {
    DWORD* targets[]={&card.normal,&card.hover,&card.pressed,&card.focused,&card.disabled};
    const wchar_t* states[]={L"normal",L"mouseOver",L"pressed",L"keyFocused",L"disabled"};
    for(int i=0;i<(disabled?5:4);++i)if(!*targets[i]){
        wchar_t path[180];
        swprintf_s(path,L"%ls/%ls/%ls/0",root,name,states[i]);
        *targets[i]=LoadCanvas(path);
        if(i==0 && !card.normal)return false;
    }
    return true;
}
void __fastcall OnCreate(void* self,void*,void*) {
    window=static_cast<unsigned char*>(self);login=*reinterpret_cast<unsigned char**>(window+0x6c);
    selected=1;hovered=pressed=-1;evan=dual=false;ready=true;dualReady=false;
    confirm.Reset();
    for(int i=0;i<4;++i)
        if(!LoadCard(cards[i],racePath,paths[i])){ready=false;break;}
    useOriginal=!ready;
    if(useOriginal) {
        // The complete four-card login screen is independent of DualBlade.img.
        ready=true;
        for(int i=0;i<4;++i)
            if(!LoadCard(originalCards[i],originalPath,paths[i]))ready=false;
    } else if(LoadCard(cards[4],racePath,paths[4],true)) {
        if(!confirm.background)confirm.background=LoadCanvas(L"UI/DualBlade.img/RaceSelect/confirm/backgrnd");
        LoadCard(confirm.buttons[0],racePath,L"confirm/BtOK");
        LoadCard(confirm.buttons[1],racePath,L"confirm/BtCancel");
        dualReady=confirm.Loaded();
    }
    // Mirror only CRaceSelect::OnSetFocus's remembered login target. Do not
    // call SetFocus here: CreateWnd registers this window AFTER OnCreate at
    // 9DE78D. Activating it early inserts a duplicate into the native list,
    // leaving a layerless entry after Destroy removes only one occurrence.
    *reinterpret_cast<unsigned char**>(login+0x188)=window+4;
    CrashReporter::RecordEvent("creation.focus", "race target bound ready=%d dual=%d original=%d",ready,dualReady,useOriginal);
}
void __fastcall OnDestroy(void* self,void*) {
    auto dying=static_cast<unsigned char*>(self);
    auto owner=*reinterpret_cast<unsigned char**>(dying+0x6c);
    if(owner && *reinterpret_cast<unsigned char**>(owner+0x188)==dying+4)
        *reinterpret_cast<unsigned char**>(owner+0x188)=nullptr;
    if(window==dying){window=nullptr;ready=false;confirm.Reset();}
    reinterpret_cast<void(__thiscall*)(void*)>(CreationAddress(0x00461BA1))(self);
    CrashReporter::RecordEvent("creation.focus", "race destroyed");
}
void __fastcall Draw(void* self,void*,const RECT* rect) {
    reinterpret_cast<void(__fastcall*)(void*,void*,const RECT*)>(CreationAddress(0x009E0502))(self,nullptr,rect);
    DWORD target=0;
    reinterpret_cast<DWORD*(__fastcall*)(void*,void*,DWORD*)>(CreationAddress(0x00425C4C))(self,nullptr,&target);
    if(!target)return;
    const int count=ChoiceCount();
    for(int i=0;i<(useOriginal?4:5);++i){
        const auto& card=useOriginal?originalCards[i]:cards[i];
        if(!card.normal)continue;
        const auto bounds=CardBounds(i);
        DWORD canvas=card.normal;
        if(i>=count)canvas=card.disabled;
        else if(i==pressed&&i==hovered)canvas=card.pressed;
        else if(i==hovered)canvas=card.hover;
        else if(i==selected)canvas=card.focused;
        // The source disabled canvas is identical to normal. Fade the locked choice.
        DrawCanvas(target,canvas?canvas:card.normal,bounds.left,bounds.top,i>=count?90:confirm.visible?107:255);
    }
    if(confirm.visible && self==window){
        DrawCanvas(target,confirm.background,dialogX,dialogY,255);
        for(int i=0;i<2;++i){
            const auto& button=confirm.buttons[i];
            bool focus=confirm.hover<0 && confirm.focus==i;
            DWORD image=confirm.hover==i ? (confirm.down==i?button.pressed:button.hover)
                                        : (focus?button.focused:button.normal);
            // The keyboard focus border extends one pixel on each side.
            const int border=focus && button.focused ? 1 : 0;
            DrawCanvas(target,image?image:button.normal,buttonX[i]-border,buttonY-border,255);
        }
    }
    Release(target);
}
void __fastcall Update(void*,void*) {} // v83's three-card animation updater must not run.
// CRaceSelect constructs its IUIMsgHandler vtable at +4 (615641). Input
// callbacks receive that subobject, while creation and drawing receive CWnd.
bool IsInputTarget(void* self) { return window && self==window+4; }
void __fastcall MouseButton(void* self,void*,unsigned int message,unsigned int,int x,int y) {
    if(!IsInputTarget(self) || !CanSelect())return;
    if(confirm.visible){
        const int index=ButtonHit(x,y);
        if(message==WM_LBUTTONDOWN){
            confirm.down=confirm.hover=index;
            if(index>=0)confirm.focus=index;
            Invalidate();
        }else if(message==WM_LBUTTONUP){
            int was=confirm.down;
            confirm.down=-1;
            confirm.hover=index;
            if(index>=0 && was==index)Answer(index);else Invalidate();
        }
        return;
    }
    int index=Hit(x,y);
    if(message==WM_LBUTTONDOWN){pressed=index;hovered=index;Invalidate();}
    else if(message==WM_LBUTTONUP){int was=pressed;pressed=-1;Invalidate();if(index>=0&&index==was)Choose(index);}
}
int __fastcall MouseMove(void* self,void*,int x,int y) {
    if(!IsInputTarget(self))return 0;
    int index=confirm.visible?ButtonHit(x,y):Hit(x,y);
    int& hover=confirm.visible?confirm.hover:hovered;
    if(index!=hover){hover=index;Invalidate();}
    return 0;
}
void __fastcall MouseEnter(void* self,void*,int enter) {
    if(!enter && IsInputTarget(self)){hovered=pressed=confirm.hover=confirm.down=-1;Invalidate();}
}
void __fastcall Key(void* self,void*,unsigned int key,unsigned int flags) {
    if(!IsInputTarget(self) || (flags&0x80000000U) || !CanSelect())return;
    if((key==VK_RETURN || key==VK_ESCAPE || key==VK_SPACE) && (flags&0x40000000U))return;
    if(confirm.visible){
        if(key==VK_ESCAPE)Answer(1);
        else if(key==VK_RETURN || key==VK_SPACE)Answer(confirm.focus);
        else if(key==VK_TAB || key==VK_LEFT || key==VK_RIGHT){
            confirm.focus=key==VK_TAB ? 1-confirm.focus : int(key==VK_RIGHT);
            confirm.hover=confirm.down=-1;
            Invalidate();
        }
        return;
    }
    if(key==VK_ESCAPE){
        evan=dual=false;
        // Native CancelRaceSelect recreates character-selection windows before
        // changing stage; directly setting stage 2 leaves the old focus alive.
        reinterpret_cast<void(__fastcall*)(void*,void*)>(CreationAddress(0x005F9805))(login,nullptr);
        return;
    }
    const int count=ChoiceCount();
    if(selected>=count)selected=1;
    if(key==VK_RETURN){Choose(selected);return;}
    if(key==VK_LEFT||key==VK_RIGHT) {
        if(useOriginal)selected^=1;
        else {
            const int begin=selected<3?0:3, width=selected<3?3:count-3;
            selected=begin+(selected-begin+width+(key==VK_RIGHT?1:-1))%width;
        }
    } else if(key==VK_UP||key==VK_DOWN) {
        if(useOriginal)selected^=2;
        else selected=selected<3?(selected==2&&count==5?4:3):(selected==3?0:2);
    } else if(key==VK_TAB)selected=(selected+1)%count;
    else return;
    Invalidate();
}
void __fastcall Button(void*,void*,unsigned int) {}
void __fastcall DoubleClick(void*,void*,unsigned int) {}
void __fastcall Stage(void* self,void*,int stage) {
    int old=*reinterpret_cast<int*>(static_cast<unsigned char*>(self)+0x168);
    int next=stage<0?(old+1)%6:stage;
    if(old!=next){window=nullptr;ready=false;confirm.Reset();}
    if(next!=4&&next!=5){evan=dual=false;selected=1;hovered=pressed=-1;}
    changeStage(self,nullptr,stage);
    // Native stage changes animate first and recreate windows later. OnCreate
    // owns the new pointer; never invalidate the outgoing cached window here.
    CrashReporter::RecordEvent("creation.stage", "old=%d next=%d",old,next);
}
void __fastcall ResetChoices(void* self,void*) {
    resetChoices(self,nullptr);
    if(!evan||self!=login)return;
    auto clear=reinterpret_cast<void(__fastcall*)(void*,void*)>(CreationAddress(0x005FE122));
    auto append=reinterpret_cast<void*(__fastcall*)(void*,void*,int)>(CreationAddress(0x005FE15C));
    for(int gender=0;gender<2;++gender)for(int part=0;part<9;++part){
        void* list=login+(gender?0x268:0x244)+part*4;clear(list,nullptr);
        const auto& values=kEvanOptions[gender][part];
        for(int j=0;j<values.count;++j){
            auto item=static_cast<unsigned char*>(append(list,nullptr,-1));
            *reinterpret_cast<int*>(item)=values.values[j];
            char text[48];
            if(part==8)strcpy_s(text,gender?"\xC5\xAE":"\xC4\xD0");
            else sprintf_s(text,"%s %d",kEvanOptionLabels[part],j+1);
            *reinterpret_cast<ZXString<char>*>(item+4)=text;
        }
    }
}
ZXString<wchar_t>* __fastcall StringW(void* self,void*,ZXString<wchar_t>* result,unsigned int id,char formal) {
    auto value=getStringW(self,nullptr,result,id,formal);
    if(evan&&id>=1334&&id<=1344&&value){
        const wchar_t* suffix[]={L"charName",L"charSet",L"avatarSel",L"BtLeft",L"BtRight",L"scroll/0",L"BtCheck",L"BtYes",L"BtNo",L"dice",L"statTb"};
        wchar_t path[128];swprintf_s(path,L"UI/Login.img/NewCharEvan/%ls",suffix[id-1334]);*value=path;
    }
    return value;
}
__declspec(naked) void WireRace() {
    __asm {
        pushfd
        cmp esi,dword ptr [login]
        jne original
        cmp byte ptr [dual],0
        je checkEvan
        popfd
        push 4
        jmp dword ptr [wireReturn]
    checkEvan:
        cmp byte ptr [evan],0
        je original
        popfd
        push 3
        jmp dword ptr [wireReturn]
    original:
        popfd
        push dword ptr [esi+214h]
        jmp dword ptr [wireReturn]
    }
}
}
bool EvanCreation::Install() {
    struct Patch {DWORD address,expected;void* replacement;};
    const Patch patches[]={
        {0x00AF7360,0x006173B3,reinterpret_cast<void*>(&Update)},
        {0x00AF736C,0x006157C9,reinterpret_cast<void*>(&OnCreate)},
        {0x00AF7370,0x00461BA1,reinterpret_cast<void*>(&OnDestroy)},
        {0x00AF7380,0x0061747F,reinterpret_cast<void*>(&Button)},
        {0x00AF738C,0x009E0502,reinterpret_cast<void*>(&Draw)},
        {0x00AF7394,0x006174CF,reinterpret_cast<void*>(&DoubleClick)},
        {0x00AF7314,0x00617514,reinterpret_cast<void*>(&Key)},
        {0x00AF731C,0x00424443,reinterpret_cast<void*>(&MouseButton)},
        {0x00AF7320,0x00424446,reinterpret_cast<void*>(&MouseMove)},
        {0x00AF7328,0x009E01C8,reinterpret_cast<void*>(&MouseEnter)}
    };
    for(auto& p:patches)if(*reinterpret_cast<DWORD*>(CreationAddress(p.address))!=p.expected)return false;
    const unsigned char inputOwner[]={0xc7,0x46,0x04,0x14,0x73,0xaf,0x00};
    if(memcmp(reinterpret_cast<void*>(CreationAddress(0x00615641)),inputOwner,sizeof(inputOwner)))return false;
    const unsigned char wire[]={0xff,0xb6,0x14,0x02,0x00,0x00};
    if(memcmp(reinterpret_cast<void*>(CreationAddress(0x005F7F04)),wire,sizeof(wire)))return false;
    const unsigned char stageBytes[]={0xb8,0x6b,0x77,0xa9,0,0xe8,0xce,0xb7,0x46,0};
    const unsigned char resetBytes[]={0xb8,0xe8,0x81,0xa9,0,0xe8,0x04,0x3c,0x46,0};
    const unsigned char stringBytes[]={0xb8,0xc6,0x70,0xab,0,0xe8,0x2b,0x21,0x2c,0};
    if(memcmp(reinterpret_cast<void*>(CreationAddress(0x005F53C0)),stageBytes,sizeof(stageBytes))
        ||memcmp(reinterpret_cast<void*>(CreationAddress(0x005FCF8A)),resetBytes,sizeof(resetBytes))
        ||memcmp(reinterpret_cast<void*>(CreationAddress(0x0079EA63)),stringBytes,sizeof(stringBytes)))return false;
    if(!Memory::SetHook(true,reinterpret_cast<void**>(&changeStage),reinterpret_cast<void*>(&Stage)))return false;
    if(!Memory::SetHook(true,reinterpret_cast<void**>(&resetChoices),reinterpret_cast<void*>(&ResetChoices))){
        Memory::SetHook(false,reinterpret_cast<void**>(&changeStage),reinterpret_cast<void*>(&Stage));return false;}
    if(!Memory::SetHook(true,reinterpret_cast<void**>(&getStringW),reinterpret_cast<void*>(&StringW))){
        Memory::SetHook(false,reinterpret_cast<void**>(&resetChoices),reinterpret_cast<void*>(&ResetChoices));
        Memory::SetHook(false,reinterpret_cast<void**>(&changeStage),reinterpret_cast<void*>(&Stage));return false;}
    Memory::CodeCave(&WireRace,CreationAddress(0x005F7F04),6);
    for(auto& p:patches)Memory::WriteInt(CreationAddress(p.address),reinterpret_cast<DWORD>(p.replacement));
    return true;
}
