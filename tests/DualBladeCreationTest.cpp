// Load the v83 image as bytes only. No client process, credentials or network.
#include "../ezorsia/EvanCreation.cpp"
#include "../ezorsia/DualBladeState.h"
#include <cstdlib>
#include <vector>

namespace {
void Require(bool value, const char* what) {
    if (!value) { std::fprintf(stderr,"FAIL: %s\n",what); std::exit(1); }
}
DualBlade::State features;
int hooks=0, slots=0, stages=0, drawCount=0, released=0, cancelled=0;
void* wireGate=nullptr;
int lastStage=-1;
DWORD canvasVtable[33]{};
DWORD* destination=canvasVtable;
struct Copy { int x, y; DWORD source; unsigned opacity; };
Copy rendered[8]{};
unsigned char screen[0x100]{}, other[0x100]{}, owner[0x300]{}, otherOwner[0x300]{};

void MapData(const char* filename) {
    FILE* file=nullptr;
    Require(!fopen_s(&file,filename,"rb"),"open game image read only");
    fseek(file,0,SEEK_END);
    std::vector<BYTE> data(ftell(file));
    rewind(file);
    Require(fread(data.data(),1,data.size(),file)==data.size(),"read image");
    fclose(file);
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(data.data());
    Require(dos->e_magic==IMAGE_DOS_SIGNATURE && unsigned(dos->e_lfanew)<data.size()-sizeof(IMAGE_NT_HEADERS32),"DOS header");
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS32*>(data.data()+dos->e_lfanew);
    Require(nt->Signature==IMAGE_NT_SIGNATURE && nt->OptionalHeader.ImageBase==0x400000 &&
            nt->FileHeader.Machine==IMAGE_FILE_MACHINE_I386,"v83 PE");
    auto* base=static_cast<BYTE*>(VirtualAlloc(reinterpret_cast<void*>(CreationAddress(0x400000)),nt->OptionalHeader.SizeOfImage,
        MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    Require(base==reinterpret_cast<BYTE*>(CreationAddress(0x400000)),"isolated address space");
    const auto* sections=IMAGE_FIRST_SECTION(nt);
    for (unsigned i=0;i<nt->FileHeader.NumberOfSections;++i) {
        const auto& s=sections[i];
        Require(size_t(s.PointerToRawData)+s.SizeOfRawData<=data.size() &&
                size_t(s.VirtualAddress)+s.SizeOfRawData<=nt->OptionalHeader.SizeOfImage,"valid image section");
        std::memcpy(base+s.VirtualAddress,data.data()+s.PointerToRawData,s.SizeOfRawData);
    }
}
// Only the five fake UI calls below run in the mapped address range.
void FakeAt(DWORD at, void* replacement) {
    at=CreationAddress(at);
    auto* site=reinterpret_cast<BYTE*>(at);
    DWORD old;
    Require(VirtualProtect(site,5,PAGE_EXECUTE_READWRITE,&old)!=FALSE,"mock UI address");
    auto rel=reinterpret_cast<DWORD>(replacement)-at-5;
    site[0]=0xe9;
    std::memcpy(site+1,&rel,4);
    FlushInstructionCache(GetCurrentProcess(),site,5);
}
void __fastcall NoDraw(void*,void*,const RECT*) {}
void __fastcall NoDestroy(void*,void*) {}
void __fastcall Cancel(void*,void*) { ++cancelled; }
void __fastcall StageTaken(void* self,void*,int stage) {
    Require(self==owner,"correct login editor");
    ++stages;
    lastStage=stage;
}
DWORD* __fastcall GetTarget(void*,void*,DWORD* out) {
    *out=reinterpret_cast<DWORD>(&destination);
    return out;
}
ULONG __stdcall FakeRelease(DWORD) { return ++released; }
HRESULT __stdcall FakeCopy(DWORD,int x,int y,DWORD source,Variant alpha) {
    Require(drawCount<8 && alpha.data[0]==3,"native copy overload and draw count");
    rendered[drawCount++]={x,y,source,alpha.data[2]};
    return S_OK;
}
__declspec(naked) void ReadType() {
    __asm {
        pop eax
        ret
    }
}
__declspec(naked) int __cdecl SendType(void*) {
    __asm {
        push esi
        mov esi, [esp+8]
        call dword ptr [wireGate]
        pop esi
        ret
    }
}
void Toggle(bool on) {
    unsigned char packet[]={0,0,0,0,0x19,0x10,1,0,BYTE(on)};
    Require(features.Receive(packet,sizeof(packet),0),"creation feature message");
}
template<typename Fn> Fn InputMethod(int slot) {
    auto* handler=*reinterpret_cast<unsigned char**>(owner+0x188);
    auto* methods=*reinterpret_cast<DWORD**>(handler);
    return reinterpret_cast<Fn>(methods[slot]);
}
void Press(unsigned key,unsigned flags) {
    InputMethod<void(__thiscall*)(void*,unsigned,unsigned)>(0)(screen+4,key,flags);
}
void Mouse(unsigned message,unsigned flags,int x,int y) {
    InputMethod<void(__thiscall*)(void*,unsigned,unsigned,int,int)>(2)(screen+4,message,flags,x,y);
}
void Open() {
    // Project the actual CRaceSelect constructor's handler vtable into the
    // isolated image. The focus pointer, not the CWnd address, receives input.
    auto* ctor=reinterpret_cast<const BYTE*>(CreationAddress(0x615641));
    Require(ctor[0]==0xc7 && ctor[1]==0x46 && ctor[2]==4,"native input handler offset");
    *reinterpret_cast<DWORD*>(screen+ctor[2])=CreationAddress(*reinterpret_cast<const DWORD*>(ctor+3));
    *reinterpret_cast<unsigned char**>(screen+0x6c)=owner;
    *reinterpret_cast<int*>(owner+0x168)=3;
    *reinterpret_cast<int*>(owner+0x16c)=*reinterpret_cast<int*>(owner+0x170)=0;
    stages=0; lastStage=-1;
    OnCreate(screen,nullptr,nullptr);
    Require(CanSelect() && selected==1 && hovered==-1 && !evan && !dual,"editor reset");
    Require(*reinterpret_cast<unsigned char**>(owner+0x188)==screen+4,"focus ownership");
}
void Click(int i) {
    int x=lefts[i]+112,y=tops[i]+84;
    Mouse(WM_LBUTTONDOWN,0,x,y);
    Mouse(WM_LBUTTONUP,0,x,y);
}
void ClickButton(int button) {
    Mouse(WM_LBUTTONDOWN,0,buttonX[button]+10,buttonY+10);
    Mouse(WM_LBUTTONUP,0,buttonX[button]+10,buttonY+10);
}
int reads=0;
HRESULT __stdcall MissingResource(void*,BSTR path,VARIANT first,VARIANT second,VARIANT*) {
    ++reads;
    Require(path && first.scode==DISP_E_PARAMNOTFOUND && second.scode==DISP_E_PARAMNOTFOUND,"missing resource arguments");
    Require(!wcsstr(path,L"confirm/BtOK/disabled") && !wcsstr(path,L"confirm/BtCancel/disabled"),"no unused confirmation frames");
    if(wcsstr(path,L"BtDual/normal"))RaiseException(0xe0010010,0,0,nullptr);
    return E_FAIL;
}
void CheckMissingImages() {
    void* methods[8]{};
    methods[7]=MissingResource;
    void** manager=methods;
    auto& slot=*reinterpret_cast<void**>(CreationAddress(0x00BF14E8));
    slot=&manager;
    Toggle(true);
    confirm.buttons[0].disabled=confirm.buttons[1].disabled=0;
    cards[1].focused=0;
    cards[4].disabled=0;
    Open();
    Require(ChoiceCount()==5 && reads==2,"optional states do not block an editor");
    drawCount=0;
    Draw(screen,nullptr,nullptr);
    Require(rendered[1].source==cards[1].normal,"missing selection uses base card");
    confirm.buttons[0].normal=0;
    Open();
    Click(4);
    Require(ChoiceCount()==4 && !confirm.visible && !stages,"missing confirmation only blocks fifth card");
    confirm.buttons[0].normal=70;
    cards[4].normal=0;
    Open();
    Require(!useOriginal && ChoiceCount()==4 && !dualReady,"missing fifth card survives resource exception");
    for(int i=0;i<4;++i){
        Open();
        Click(i);
        Require(stages==1 && SendType(owner)==i,"four ordinary choices survive missing fifth image");
        originalCards[i]={DWORD(100+i)};
    }
    slot=nullptr;
    cards={};
    Open();
    Require(useOriginal && ChoiceCount()==4,"use original login resources if the entire file is absent");
    drawCount=0;
    Draw(screen,nullptr,nullptr);
    Require(drawCount==4,"no fifth image in original layout");
    for(int i=0;i<4;++i){
        Open();
        int x=48+(i%2)*304, y=8+(i/2)*228;
        Require(rendered[i].x==x && rendered[i].y==y && rendered[i].source==100+i,"original card is drawn");
        Require(Hit(x,y)==i && Hit(x+285,y+215)==i && Hit(x+286,y+216)==-1,"original card hit bounds");
        Mouse(WM_LBUTTONDOWN,0,x,y);
        Mouse(WM_LBUTTONUP,0,x,y);
        Require(stages==1 && SendType(owner)==i,"original card click enters correct editor");
    }
    Open();
    Press(VK_DOWN,0);
    Require(selected==3,"original vertical navigation");
    Press(VK_LEFT,0);
    Press(VK_RETURN,0);
    Require(stages==1 && SendType(owner)==2,"original horizontal navigation and wire type");
}
void CheckCards() {
    confirm.background=60;
    confirm.buttons[0]={70,71,72,73,74};
    confirm.buttons[1]={80,81,82,83,84};
    for (int i=0; i<5; ++i) {
        auto k=DWORD(10*(i+1));
        cards[i]={k,k+1,k+2,k+3,k+4};
    }
    canvasVtable[2]=reinterpret_cast<DWORD>(FakeRelease);
    canvasVtable[0x80/4]=reinterpret_cast<DWORD>(FakeCopy);
    changeStage=StageTaken;
    wireReturn=reinterpret_cast<DWORD>(ReadType);
    FakeAt(0x009E04C9,NoDraw);
    FakeAt(0x009E0502,NoDraw);
    FakeAt(0x00425C4C,GetTarget);
    FakeAt(0x00461BA1,NoDestroy);
    FakeAt(0x005F9805,Cancel);
    Toggle(false);
    Open();
    MouseButton(other+4,nullptr,WM_LBUTTONDOWN,0,420,300);
    Key(other+4,nullptr,VK_RIGHT,0);
    Require(selected==1 && pressed==-1,"ignore input from an outgoing dialog");
    InputMethod<int(__thiscall*)(void*,int,int)>(3)(screen+4,20,60);
    Require(hovered==0,"native mouse move");
    InputMethod<void(__thiscall*)(void*,int)>(5)(screen+4,0);
    Require(hovered==-1,"native mouse leave");
    Click(4);
    Require(!stages && Hit(400,300)==-1,"locked card ignores mouse");
    for (int t=0; t<12; ++t) {
        Press(VK_TAB,0);
        Require(selected<4,"locked card skipped by keyboard");
    }
    Draw(screen,nullptr,nullptr);
    Require(drawCount==5 && released==1 && rendered[4].opacity==90 && rendered[4].source==54,"dim locked card");
    Toggle(true);
    Open();
    for (int i=0; i<5; ++i) {
        Open();
        Require(Hit(lefts[i],tops[i])==i && Hit(lefts[i]+223,tops[i]+168)==i,"inclusive interior");
        Require(Hit(lefts[i]+224,tops[i])==-1 && Hit(lefts[i],tops[i]+169)==-1,"exclusive lower bounds");
        Click(i);
        if(i==4){
            Require(!stages && confirm.visible && !dual,"fifth card waits for consent");
            ClickButton(0);
            Require(!confirm.visible,"consumed confirmation");
        }
        Require(stages==1 && lastStage==4 && selected==i,"mouse selects exactly one editor");
        Require(*reinterpret_cast<int*>(owner+0x214)==(i>=3?1:i),"native geometry");
        Require(SendType(owner)==i && SendType(otherOwner)==0,"independent wire type");
        OnDestroy(screen,nullptr);
        Require(!CanSelect() && !*reinterpret_cast<void**>(owner+0x188),"release old focus");
        Require(SendType(owner)==i,"selection survives editor animation");
    }
    Open();
    Mouse(WM_LBUTTONDOWN,0,420,300);
    drawCount=0;
    Draw(screen,nullptr,nullptr);
    Require(drawCount==5 && released==2 && rendered[4].opacity==255 && rendered[4].source==52,"pressed card");
    for (int i=0;i<5;++i)
        Require(rendered[i].x==lefts[i] && rendered[i].y==tops[i],"image and click rectangles agree");
    Mouse(WM_LBUTTONUP,0,245,100);
    Require(!stages && pressed==-1,"release on a different card cancels");
    Press(VK_RIGHT,0);
    Press(VK_DOWN,0);
    Press(VK_RETURN,0x80000000u);
    Require(selected==4 && !stages,"navigate and ignore key up");
    Press(VK_RETURN,0);
    Require(!stages && confirm.visible && !dual,"keyboard opens dialog");
    Press(VK_RETURN,0x40000000u);
    Require(!stages && confirm.visible,"key repeat cannot confirm");
    drawCount=0;
    Draw(screen,nullptr,nullptr);
    Require(drawCount==8 && rendered[0].opacity==107 && rendered[5].source==60 &&
            rendered[5].x==243 && rendered[5].y==174 &&
            rendered[6].source==73 && rendered[7].source==80,"modal and focus render above cards");
    Press(VK_TAB,0);
    Press(VK_RETURN,0);
    Require(!stages && !confirm.visible && !dual && selected==4,"keyboard cancel keeps card");
    Click(4);
    Press(VK_ESCAPE,0);
    Require(!confirm.visible && !cancelled,"escape cancels only dialog");
    Click(4);
    Click(1);
    Require(confirm.visible && !stages && !dual && selected==4,"blocked underlying cards");
    Mouse(WM_LBUTTONDOWN,0,buttonX[0],buttonY);
    drawCount=0;
    Draw(screen,nullptr,nullptr);
    Require(rendered[6].source==72,"pressed confirm button");
    Mouse(WM_LBUTTONUP,0,buttonX[1],buttonY);
    Require(confirm.visible && !stages,"press and release must match");
    ClickButton(1);
    Require(!confirm.visible && !stages,"cancel by mouse");
    Click(4);
    Toggle(false);
    ClickButton(0);
    Require(!stages && !dual && selected==1 && !confirm.visible,"recheck feature on confirmation");
    Toggle(true);
    Click(4);
    Press(VK_RIGHT,0);
    Press(VK_LEFT,0);
    Press(VK_RETURN,0);
    Require(stages==1 && SendType(owner)==4,"keyboard wire type");
    Open();
    *reinterpret_cast<int*>(owner+0x170)=1;
    Click(4);
    Require(!stages,"animation blocks choice");
    *reinterpret_cast<int*>(owner+0x170)=0;
    Press(VK_ESCAPE,0);
    Require(cancelled==1 && !dual && !evan,"back to list");
    *reinterpret_cast<unsigned char**>(other+0x6c)=owner;
    OnDestroy(other,nullptr);
    Require(window==screen && *reinterpret_cast<unsigned char**>(owner+0x188)==screen+4,"outgoing window cannot clear another focus");
}
}
bool DualBlade::CreateEnabled() { return features.create; }
void CrashReporter::RecordEvent(const char*, const char*, ...) {}
bool Memory::SetHook(bool attach,void**,void*) { hooks+=attach?1:-1;return true; }
void Memory::WriteInt(DWORD destination,unsigned int value) {
    DWORD old;
    auto* slot=reinterpret_cast<DWORD*>(destination);
    Require(VirtualProtect(slot,sizeof(value),PAGE_READWRITE,&old)!=FALSE,"fixture vtable");
    *slot=value;
    ++slots;
}
void Memory::CodeCave(void* gate,DWORD at,int n) {
    Require(at==CreationAddress(0x005F7F04) && n==6,"wire insertion point");
    wireGate=gate;
}
int main(int argc,char** argv) {
    Require(argc==2,"need v83 image path");
    MapData(argv[1]);
    Require(EvanCreation::Install() && hooks==3 && slots==10 && wireGate,"v83 creation entry checks");
    CheckCards();
    CheckMissingImages();
    std::puts("PASS five cards, missing resources, legacy four cards: draw, click, keyboard, locks, focus lifecycle and all wire types");
}
