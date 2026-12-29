#include "../ezorsia/EvanSpReset.cpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <string>
#include <cstdarg>
#include <array>
namespace {
void Require(bool value, const char* message) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
template<typename Value> void Set(void* object, size_t offset, Value value) {
    *reinterpret_cast<Value*>(static_cast<unsigned char*>(object) + offset) = value;
}
void Jump(DWORD address, void* target) {
    auto* site = reinterpret_cast<unsigned char*>(address);
    site[0] = 0xE9;
    *reinterpret_cast<DWORD*>(site + 1) = reinterpret_cast<DWORD>(target) - address - 5;
}
void* Target(DWORD address) {
    const auto* site = reinterpret_cast<unsigned char*>(address);
    Require(site[0] == 0xE8, "CALL patch, not JMP");
    return const_cast<unsigned char*>(site + 5 + *reinterpret_cast<const int*>(site + 1));
}
void* LoadImage(const char* filename) {
    auto* mapped = static_cast<unsigned char*>(VirtualAlloc(reinterpret_cast<void*>(Native(0x400000)),
        0xA94000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    Require(mapped == reinterpret_cast<void*>(Native(0x400000)), "reserve native fixture before file allocations");
    FILE* file = nullptr;
    Require(fopen_s(&file, filename, "rb") == 0, "open disk EXE as data only");
    fseek(file, 0, SEEK_END);
    std::vector<unsigned char> bytes(ftell(file));
    rewind(file);
    Require(fread(bytes.data(), 1, bytes.size(), file) == bytes.size(), "read EXE");
    fclose(file);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(bytes.data());
    const auto* image = reinterpret_cast<const IMAGE_NT_HEADERS32*>(bytes.data() + dos->e_lfanew);
    Require(image->Signature == IMAGE_NT_SIGNATURE && image->OptionalHeader.ImageBase == 0x400000, "083 PE");
    Require(image->OptionalHeader.SizeOfImage == 0xA94000, "fixture image size");
    std::memcpy(mapped, bytes.data(), image->OptionalHeader.SizeOfHeaders);
    const auto* sections = IMAGE_FIRST_SECTION(image);
    for (unsigned index = 0; index < image->FileHeader.NumberOfSections; ++index)
        std::memcpy(mapped + sections[index].VirtualAddress, bytes.data() + sections[index].PointerToRawData,
            sections[index].SizeOfRawData);
    return mapped;
}


int notices = 0, expectedJob = 0, expectedStage = 0, expectedGroup = 0;
std::string formatted;
void* __cdecl Format(char** out, const char* format, ...) {
    char buffer[512]; va_list args; va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args); va_end(args);
    formatted = buffer; *out = buffer; return out;
}
int __cdecl Show(char*, int a, int b, int c, int d) {
    Require(a == 0 && b == 0 && c == 0 && d == 0, "notice ABI"); ++notices; return 1;
}
int __fastcall Job(void* chr, void*) { Require(chr == &expectedJob, "job receiver"); return expectedJob; }
__declspec(naked) void Finish() { __asm {

pop edi
pop esi
pop ebx
pop ebp
ret
} }
__declspec(naked) void EvanEnd() { __asm {

pop eax
cmp eax, 0d4h
jne fail
mov eax, esi
add eax,100h
jmp Finish
fail:
int 3
} }
__declspec(naked) void OrdinaryEnd() { __asm {

pop eax
cmp eax, 0d4h
jne fail
mov eax, esi
jmp Finish
fail:
int 3
} }
__declspec(naked) void RejectEnd() { __asm {

mov eax,-1
jmp Finish
} }
__declspec(naked) int RunGate(int unused, void* chr, int group, int stage) {
    __asm {

push ebp
mov ebp,esp
push ebx
push esi
push edi
mov esi,[ebp+10h]
mov eax,[ebp+14h]
mov ebx,0
mov edi,1
jmp Gate
}
}
void __fastcall Draw(void* dialog, void*, int stage) {
    Require(stage == expectedStage, "heading stage untouched");
    char* text = nullptr;
    FormatHeading(&text, "UI/UIWindow.img/Reset/SP/Tab/disabled/%d", stage);
}
__declspec(naked) void TabEnd() {
    __asm {
        pop eax
        pop edx
        lea ecx, [esp+8]
        cmp edx, ecx
        jne broken
        cmp dword ptr [esp], 0
        jne broken
        cmp dword ptr [esp+4], 0
        jne broken
        add esp, 8
        pop edi
        pop esi
        ret
    broken:
        int 3
    }
}
__declspec(naked) int RunTab(int pair) {
    __asm {
        push esi
        push edi
        mov esi, [esp+0ch]
        shl esi, 1
        xor edi, edi
        jmp TabNumber
    }
}

// Run the disk image's CCtrlTab::SetCurSel, child notifications and list
// selection. Substitute only the external resources, storage and rendering.
struct Label : IUnknown {
    unsigned refs=0;
    std::wstring name;
    HRESULT __stdcall QueryInterface(REFIID iid, void** out) override {
        Require(IsEqualGUID(iid, MixedDyeResources::CanvasIID()), "query canvas");
        *out=this; AddRef(); return S_OK;
    }
    ULONG __stdcall AddRef() override {return ++refs;}
    ULONG __stdcall Release() override { Require(refs>0,"canvas reference balance");return --refs;}
} labels[12];
int loads=0, missingLabel=-1, ownerCount=0, substitutes=0;
HRESULT __stdcall Fetch(void*, BSTR key, VARIANT a, VARIANT b, VARIANT* out) {
    Require(a.vt==VT_ERROR && b.vt==VT_ERROR, "optional arguments");
    const bool fallback=std::wcsstr(key,L"/Skill/")!=nullptr;
    const int index=(fallback?loads-1:loads++)%12;
    if(!fallback && index==missingLabel)return E_FAIL;
    auto& value=labels[index];value.name=key;
    if(fallback) {
        Require(value.name==std::wstring(L"UI/UIWindow.img/Skill/DualTab/")+
            (index%2?L"enabled/":L"disabled/")+std::to_wstring(1+index/2),"equivalent skill canvas");
        ++substitutes;
    } else Require(value.name==std::wstring(L"UI/UIWindow.img/Reset/SP/DualTab/")+
        (index%2?L"disabled/":L"enabled/")+std::to_wstring(index/2),"six pairs of reset labels");
    out->vt=VT_UNKNOWN;out->punkVal=&value;value.AddRef();return S_OK;
}
struct Control {
    unsigned char native[0x68]{};
    bool enabled[6]{};
    void Attach(void* parent) {
        Set(this,0x14,2000);Set(this,0x24,parent);
    }
} sourceTab, targetTab;
void* __fastcall Allocate(void* that,void*,int size){
    Require(that==reinterpret_cast<void*>(Native(0xbf0b00)) && size==0x68,"native tab allocation");
    targetTab={};return &targetTab;
}
void* __fastcall Construct(void* mem,void*){return mem;}
void* __fastcall Hold(void* holder,void*,void* tab){
    Require(tab==&targetTab,"tab ownership");Set(holder,4,tab);++ownerCount;return holder;
}
void __fastcall Drop(void* holder,void*){
    Require(At<void*>(holder,4)==&targetTab,"release local tab");--ownerCount;
}
void __fastcall Create(Control* tab,void*,void* parent,int id,int style,int x,int y,int w,int flags){
    Require(tab==&targetTab && id==2000 && style==1 && x==5 && y==63 && w==170 && !flags,"original tab placement");
    tab->Attach(parent);
}
void __fastcall Clear(Control* tab,void*){Set(tab,0x3c,0);Set(tab,0x48,0);}
void __fastcall Append(Control* tab,void*,Label* off,Label* on,int enabled) {
    int& count=At<int>(tab,0x48);
    Require(count>=0 && count<6 && on==&labels[count*2] && off==on+1,"ordered pair of canvases");
    tab->enabled[count++]=enabled!=0;on->Release();off->Release();
}
int selectedJob=0, filled=0, ordinary=0, forwarded=0;
int fixtureCharacter=1;
void* __fastcall Acquire(void*,void*,void* ref) {Set(ref,4,&fixtureCharacter);return ref;}
void __fastcall Fill(void*,void*,int job,void* character,void*){
    Require(character==&fixtureCharacter,"same character");selectedJob=job;++filled;
}
void __fastcall Ignore(void*,void*) {}
void __fastcall IgnoreInt(void*,void*,int) {}
void __fastcall Ordinary(void*,void*) {++ordinary;}
void __fastcall Forward(void*,void*,int,int,int) {++forwarded;}
__declspec(naked) int DrawBudget(void* dialog) {
    __asm {
        push ebp
        mov ebp,esp
        sub esp,10h
        mov eax,[ebp+8]
        mov [ebp-10h],eax
        mov eax,[eax+84h]
        call DrawSourceGroup
        cmp ecx,[ebp+8]
        je good
        int 3
    good:
        leave
        ret
    }
}
__declspec(naked) int CheckBudget(void* dialog) {
    __asm {
        push ebp
        mov ebp,esp
        push esi
        push edi
        mov esi,[ebp+8]
        mov eax,[esi+84h]
        call CheckSourceGroup
        cmp edi,esi
        je good
        int 3
    good:
        pop edi
        pop esi
        leave
        ret
    }
}
void BladeResetTests() {
    using Notify=void(__thiscall*)(void*,int,int,int);
    void* methods[8]{};methods[7]=Fetch;
    void** manager=methods;
    *reinterpret_cast<void**>(Native(0xbf14e8))=&manager;
    Jump(Native(0x403065),Allocate);Jump(Native(0x4dd4ff),Construct);
    Jump(Native(0x42854d),Hold);Jump(Native(0x42893b),Drop);
    Jump(Native(0x4dd790),Create);Jump(Native(0x4de491),Clear);Jump(Native(0x4de0e2),Append);
    Jump(Native(0x4e0120),Ignore);Jump(Native(0x8b56ee),Ignore);
    Jump(Native(0x425d0b),Acquire);Jump(Native(0x428c44),IgnoreInt);
    Jump(Native(0x75c7c5),Fill);Jump(Native(0x9e04c9),IgnoreInt);
    for (DWORD address : {0x8b2841,0x8b286e,0x8b5744,0x8b5771}) Jump(Native(address),Ignore);
    for (DWORD addr : {0x8b2c83,0x8b2ca5,0x8b5848,0x8b586a}) {
        auto& reference=*reinterpret_cast<DWORD*>(Native(addr));
        Require(reference==0xbe7918 || reference==0xbe78dc,"native skill list context");
        reference=Native(reference);
    }
    Jump(Native(0x8b24b1),Ordinary);Jump(Native(0x8b42fd),Forward);
    auto initSource=reinterpret_cast<Refresh>(Native(0x8b23c3));
    auto initTarget=reinterpret_cast<Refresh>(Target(Native(0x8b42d4)));
    auto notify=*reinterpret_cast<Notify*>(Native(0xb3fb28));
    auto select=reinterpret_cast<Select>(Native(0x4de4a1));
    Require(Target(Native(0x8b19ed))==DrawSourceGroup && Target(Native(0x8b294a))==CheckSourceGroup,
        "both group checks installed");
    const int budgets[]={0,0,1,1,2,3};
    int jobs[]={2,400,430,431,432,433,434};
    unsigned char disabled[0xd4]{};
    Set(disabled,0x7c,jobs+1);
    Require(!BladePages(disabled) && SelectGroup(430,0,2)<0,"failed install disables special reset pages");
    DualBlade::detail::RuntimeReady().store(true);
    int cases=0;
    for(int count=1;count<=6;++count) {
        jobs[0]=count;
        auto& state=DualBlade::Current();state={};state.identity.job=jobs[count];state.branch=true;
        for(int suffix=0;suffix<9;++suffix) {
            expectedJob=jobs[count];
            int group=RunGate(0,&expectedJob,suffix,count);
            Require(group==(suffix<=budgets[count-1]?suffix:-1),"job and scroll eligibility");
            if(group<0) continue;
            unsigned char src[0xd4]{}, dst[0xcc]{}, scroll1[0x74]{}, scroll2[0x74]{};
            void* sourceMethods[8]{};sourceMethods[7]=reinterpret_cast<void*>(Native(0x8b160c));
            void* targetMethods[8]{};targetMethods[7]=reinterpret_cast<void*>(notify);
            Set(src,0,sourceMethods);Set(dst,0,targetMethods);
            Set(src,0x7c,jobs+1);Set(dst,0x7c,jobs+1);Set(src,0xd0,group);
            sourceTab={};sourceTab.Attach(src);Set(src,0x84,&sourceTab);
            Set(src,0x8c,scroll1);Set(dst,0x84,scroll2);
            initSource(src);
            Require(At<int>(&sourceTab,0x48)==6 && selectedJob==400,"source opens at thief");
            for(int page=0;page<6;page++) {
                const bool allowed=page<count && budgets[page]<=group;
                Require(sourceTab.enabled[page]==allowed,"source availability");
                const int before=filled,last=At<int>(src,0xc8);
                Set(src,0xcc,1234);Set(scroll1,0x38,2);
                select(&sourceTab,page);
                if(!allowed){
                    Require(filled==before && At<int>(&sourceTab,0x3c)==last,"locked page never dereferenced");
                    continue;
                }
                Require(selectedJob==jobs[page+1] && filled==before+1,"native source contains one real job only");
                Require(DrawBudget(src)==budgets[page] && CheckBudget(src)==budgets[page],"hint and source check use same group");
                if (last!=page) Require(!At<int>(scroll1,0x38) && !At<int>(src,0xcc),"source scroll and stale choice cleared");
                int fetches=loads;initSource(src);
                Require(loads==fetches && selectedJob==jobs[page+1] && At<int>(src,0xd0)==group,"scroll keeps selection and group");
                Set(dst,0xc4,jobs[page+1]*10000+1000);Set(dst,0xc8,group);
                initTarget(dst);
                int chosen=budgets[page]==group?page:(group<2?group*2:group+2);
                Require(At<int>(&targetTab,0x48)==6 && !ownerCount && At<int>(dst,0xc8)==chosen,"target default and ownership");
                reinterpret_cast<Refresh>(Native(0x8b568c))(dst);
                Require(selectedJob==jobs[chosen+1],"native target initial list");
                for(int target=0;target<6;target++){
                    const bool ok=target<count && budgets[target]==group;
                    Require(targetTab.enabled[target]==ok,"target restricted to scroll group");
                    int previous=chosen,calls=filled;
                    Set(scroll2,0x38,3);Set(dst,0xc0,9876);
                    select(&targetTab,target);
                    if(ok) chosen=target;
                    Require(At<int>(dst,0xc8)==chosen && selectedJob==jobs[chosen+1],"no out-of-group access");
                    if(chosen!=previous)
                        Require(filled==calls+1 && !At<int>(scroll2,0x38) && !At<int>(dst,0xc0),"reset target scroll and stale selection");
                    else Require(filled==calls,"blocked or same page cannot reload skills");
                    ++cases;
                }
                notify(dst,2000,500,-1);notify(dst,2000,500,6);
                Require(At<int>(dst,0xc8)==chosen,"invalid target indices ignored");
                const int old=forwarded;
                notify(dst,2001,301,0);notify(dst,2,100,0);
                Require(forwarded==old+2,"scroll and cancellation delegated to original dialog");
            }
        }
    }
    DualBlade::Current()={};
    unsigned char other[0xd4]{};
    Set(other,0x7c,jobs+1);
    jobs[0]=1;SourceTabs(other,nullptr);TargetTabs(other,nullptr);
    jobs[0]=3;jobs[2]=410;jobs[3]=411;SourceTabs(other,nullptr);TargetTabs(other,nullptr);
    Require(ordinary==2 && !ownerCount && !BladePages(other),"ordinary thieves keep native tabs");
    Require(!substitutes,"primary reset images used when available");
    Control probe{};
    unsigned char holder[0xd4]{};
    void* holderMethods[8]{};holderMethods[7]=Forward;
    Set(holder,0,holderMethods);probe.Attach(holder);
    for (int i=0;i<12;++i) {
        missingLabel=i;
        Require(PopulateTabs(&probe,6,3,false,0),"matching skill art fallback");
    }
    Require(substitutes==12,"all six colors paired with their actual counterpart");
    for(const auto& label:labels)Require(label.refs==0,"all canvas references released");
    std::printf("PASS: %d Dual Blade source/target cases, six tabs, four scrolls, native list selection\n",cases);
}
}
void __cdecl ClientLog::Append(Component, const char*, ...) {}

int main(int argc, char** argv) {
    Require(argc == 2, "EXE fixture argument");
    void* image = LoadImage(argv[1]);
    std::vector<Signature> signatures(std::begin(dependencies), std::end(dependencies));
    for (const auto& p : patches) signatures.push_back(p.signature);
    for (const auto& sig : signatures) {
        Require(std::memcmp(reinterpret_cast<void*>(sig.address), sig.expected, sig.size)==0, "exact disk signature");
        for (size_t i=0;i<sig.size;i++) {
            auto* site=reinterpret_cast<unsigned char*>(sig.address);
            site[i]^=1;
            Require(!EvanSpReset::Install(static_cast<HMODULE>(image)), "mismatch rejected");
            site[i]^=1;
            for(const auto& p:patches) Require(std::memcmp(reinterpret_cast<void*>(p.signature.address),p.signature.expected,p.signature.size)==0,"no partial installation");
        }
    }
    Require(EvanSpReset::Install(static_cast<HMODULE>(image)), "install");
    Jump(Native(0x8D8298), Job); Jump(Native(0xA0C7EB),EvanEnd);
    Jump(Native(0xA0C892),OrdinaryEnd); Jump(Native(0xA0C73D),RejectEnd);
    Jump(Native(0x445B4B),Format); Jump(Native(0x9929DD),Show);
    Jump(Native(0x8B4E13),Draw);
    Jump(Native(0x8B3E1E),TabEnd);
    for (int pair=0;pair<5;pair++) Require(RunTab(pair)==pair*2+1,"source tab number and native stack");
    int cases=0;
    for(int stage=1;stage<=10;stage++) {
        expectedJob=stage==1?2200:2208+stage;
        for(int group=0;group<9;group++) {
            int want=group>=4 && (group-4)*2+1<=stage ? 0x100+group-4 : -1;
            int before=notices;
            Require(RunGate(0,&expectedJob,group,stage)==want,"native Evan gate group / stack");
            Require(notices-before==(want<0),"notice only for invalid use"); ++cases;
        }
    }
    for(int stage=1;stage<=4;stage++) {
        expectedJob=stage==1?100:108+stage;
        for(int group=0;group<9;group++) {
            int want=group<4 && group<stage?group:-1;
            Require(RunGate(0,&expectedJob,group,stage)==want,"native ordinary gate"); ++cases;
        }
    }
    unsigned char dialog[0xCC]{};
    for(int stage=0;stage<10;stage++) {
        expectedStage=stage;
        *reinterpret_cast<int*>(dialog+0xC4)=(stage==0?2200:2209+stage)*10000+1000;
        DrawHeading(dialog,nullptr,stage);
        Require(formatted=="UI/UIWindow.img/SkillEx/Tab/disabled/"+std::to_string(stage+1),"all ten original target tabs");
        Require(!evanHeading,"heading scope restored");
    }
    expectedStage=3; *reinterpret_cast<int*>(dialog+0xC4)=1121000;
    DrawHeading(dialog,nullptr,3);
    Require(formatted=="UI/UIWindow.img/Reset/SP/Tab/disabled/3","ordinary heading unchanged");
    BladeResetTests();
    std::printf("PASS: signatures, %d native gate cases, notices, target headings\n",cases);
}
