#include "../ezorsia/DualBladeRuntime.cpp"
#include "../ezorsia/DreamCanvas.h"
#include <oaidl.h>
#include <cstdarg>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {
void Require(bool value, const char* message) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
struct Registers { DWORD eax, ebx, ecx, edx, esi, edi, ebp, flags; };
__declspec(naked) void Invoke(void* gate, Registers* state) {
    __asm {
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        push dword ptr [ebp+0ch]
        push ebp
        push dword ptr [ebp+8]
        mov eax, [ebp+0ch]
        push dword ptr [eax+1ch]
        popfd
        mov ebx, [eax+4]
        mov ecx, [eax+8]
        mov edx, [eax+0ch]
        mov esi, [eax+10h]
        mov edi, [eax+14h]
        mov ebp, [eax+18h]
        mov eax, [eax]
        call dword ptr [esp]
        pushfd
        pushad
        mov eax, [esp+2ch]
        mov edx, [esp+1ch]
        mov [eax], edx
        mov edx, [esp+10h]
        mov [eax+4], edx
        mov edx, [esp+18h]
        mov [eax+8], edx
        mov edx, [esp+14h]
        mov [eax+0ch], edx
        mov edx, [esp+4]
        mov [eax+10h], edx
        mov edx, [esp]
        mov [eax+14h], edx
        mov edx, [esp+8]
        mov [eax+18h], edx
        mov edx, [esp+20h]
        mov [eax+1ch], edx
        popad
        popfd
        add esp, 4
        pop ebp
        add esp, 4
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret
    }
}

Registers MakeRegisters(int* frame) {
    return {0x1111,0x2222,0x3333,0x4444,0x5555,0x6666,reinterpret_cast<DWORD>(frame),0x202};
}
void* LoadImage(const char* filename) {
    FILE* file = nullptr;
    Require(fopen_s(&file, filename, "rb") == 0, "read original EXE without launching");
    fseek(file, 0, SEEK_END);
    std::vector<unsigned char> bytes(ftell(file));
    rewind(file);
    Require(fread(bytes.data(), 1, bytes.size(), file) == bytes.size(), "read complete EXE");
    fclose(file);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(bytes.data());
    const auto* image = reinterpret_cast<const IMAGE_NT_HEADERS32*>(bytes.data() + dos->e_lfanew);
    Require(image->Signature == IMAGE_NT_SIGNATURE && image->OptionalHeader.ImageBase == 0x400000, "GMS083 PE");
    auto* mapped = static_cast<unsigned char*>(VirtualAlloc(reinterpret_cast<void*>(Native(0x00400000)),
        image->OptionalHeader.SizeOfImage, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    Require(mapped != nullptr, "isolated image mapping");
    std::memcpy(mapped, bytes.data(), image->OptionalHeader.SizeOfHeaders);
    const auto* sections = IMAGE_FIRST_SECTION(image);
    for (unsigned index = 0; index < image->FileHeader.NumberOfSections; ++index)
        std::memcpy(mapped + sections[index].VirtualAddress, bytes.data() + sections[index].PointerToRawData,
            sections[index].SizeOfRawData);
    // These two v83 legacy slot switches use absolute table addresses. Rebase
    // the tables and each code target in the isolated copy, never the EXE.
    for (DWORD table : {0x4605fc,0x4609fc}) {
        const DWORD jump = table == 0x4605fc ? 0x46039f : 0x4606e9;
        *reinterpret_cast<DWORD*>(Native(jump + 3))=Native(table);
        auto* targets = reinterpret_cast<DWORD*>(Native(table));
        for (int i=0;i<15;++i) targets[i]=Native(targets[i]);
    }
    return mapped;
}


void Jump(DWORD address, void* dest) {
    auto* p=reinterpret_cast<unsigned char*>(Native(address));
    *p=0xe9;
    *reinterpret_cast<int*>(p+1)=static_cast<unsigned char*>(dest)-p-5;
}
void Mark(DWORD address) {
    auto* p=reinterpret_cast<unsigned char*>(Native(address));
    p[0]=0xb8;
    std::memcpy(p+1,&address,4);
    p[5]=0xc3;
}
void __fastcall AssignLabel(char** result, void*, const char* label, int length) {
    Require(!*result && length == -1, "construct a fresh native string");
    *result = const_cast<char*>(label);
}
void* __fastcall MakeEffectPath(const wchar_t** result,void*,const wchar_t* path) {
    *result=path;
    return result;
}
int simulatedTier[3]{};
void* __fastcall NativeEffectTier(int* entry,void*,int level) {
    Require(*entry==4001334 && level==128,"only legacy skills select by character level");
    return simulatedTier;
}
void* __fastcall EmptyLevel(void*,void*,int) {
    static int data[112]{};
    return data;
}
void EffectLevelTests() {
    Jump(0x402be8,MakeEffectPath);
    Jump(0x761332,NativeEffectTier);
    Jump(0x760f23,EmptyLevel);
    *reinterpret_cast<unsigned char*>(Native(0x9339cd))=0xc3;
    *reinterpret_cast<unsigned char*>(Native(0x75a76d))=0xc3;
    using Hit=void*(__thiscall*)(int*,int,int);
    auto hit=reinterpret_cast<Hit>(Native(0x505765));
    for(int id:{4311003,4321002,4001334}) for(int level:{1,10,11,20}) {
        int skill[40]{id}, values[16]{}, *frame=values+10;
        frame[2]=reinterpret_cast<int>(skill);
        frame[3]=level;
        auto regs=MakeRegisters(frame);
        regs.eax=128; // v83 obtains this from CUser::GetLevel.
        Invoke(reinterpret_cast<void*>(Native(0x9339c0)),&regs);
        auto** output=reinterpret_cast<const wchar_t**>(frame-6);
        Require(regs.eax==reinterpret_cast<DWORD>(output),"effect result pointer and stack");
        if (id==4311003 && level>=11)
            Require(*output && !wcscmp(*output,L"Skill/431.img/skill/4311003/CharLevel/11/effect"),
                    "Slash Storm uses the level 11 effect");
        else Require(!*output,"leave the native base effect untouched");
        Require(hit(skill,128,level)==(id==4001334?simulatedTier:skill+0x7c/4),
                "skill tiers without hit retain the base hit array");
        frame[3]=128; frame[4]=level;
        regs.ecx=reinterpret_cast<DWORD>(skill);
        Invoke(reinterpret_cast<void*>(Native(0x75a75e)),&regs);
        output=reinterpret_cast<const wchar_t**>(frame-10);
        Require(regs.eax==reinterpret_cast<DWORD>(output),"hit result and stack");
        if (id==4321002) Require(*output && !wcscmp(*output,L"Skill/432.img/skill/4321002/hit"),
                "Flash Bang plays all three hit frames as one animation");
        else Require(!*output,"native hit selector for ordinary grouped animations");
    }
}
void EquipmentLabels() {
    Jump(0x414617, AssignLabel);
    // Run the original v83 body-part dispatch starting at its resolved slot.
    // For legacy items, return the string-pool index that v83 would load.
    auto* pool = reinterpret_cast<unsigned char*>(Native(0x5ca00e));
    pool[0] = 0x58; pool[1] = 0xc3; // pop eax / ret
    *reinterpret_cast<unsigned char*>(Native(0x5ca020)) = 0xc3;
    *reinterpret_cast<DWORD*>(Native(0x5c9eb8)) = Native(0x5ca07e);
    *reinterpret_cast<DWORD*>(Native(0x5c9ebf)) = Native(0x5ca02e);
    auto* targets = reinterpret_cast<DWORD*>(Native(0x5ca02e));
    for (int i = 0; i < 20; ++i) targets[i] = Native(targets[i]);
    int storage[16]{}, *frame = storage + 8;
    char* name = nullptr;
    auto classify = [&](int id, int slot) {
        name = reinterpret_cast<char*>(1);
        frame[2] = reinterpret_cast<int>(&name);
        frame[3] = id;
        frame[-5] = slot;
        auto regs = MakeRegisters(frame);
        Invoke(reinterpret_cast<void*>(Native(0x5c9e97)), &regs);
        Require(regs.ebx == 0x2222 && regs.esi == 0x5555 && regs.edi == 0x6666, "type dispatch preserves registers");
        return regs.eax;
    };
    for (bool chinese : {true, false}) {
        Client::SwitchChinese = chinese;
        for (int id = 1342000; id <= 1342033; ++id) {
            int slots[4]{};
            if (!EquipSlot(id, 2, slots)) continue;
            const auto result = classify(id, slots[0]);
            Require(result == reinterpret_cast<DWORD>(&name) &&
                !std::strcmp(name, chinese ? "\xb8\xb1\xca\xd6\xb5\xb6" : "Katara"), "katara equipment class");
        }
        Require(classify(1092003, 10) == 627, "wooden shield still uses shield string");
        Require(classify(1003075, 1) == 617, "headband still uses cap string");
        Require(classify(1102000, 9) == 626, "cape still uses cape string");
    }
}
int simulatedJob=434, dashId=5001005, mode=0;
double impulseX, impulseY;
void* controller;
int __fastcall JobForTest(void*,void*) { return simulatedJob; }
int __fastcall DashForTest(void*,void*) { return dashId; }
struct LearnedDash { int id, level; };
struct DashCommands { int count = 0, slots[2]{}; };
int __fastcall ReadDashLevel(void* database, void*, const LearnedDash* learned, int id, void** entry) {
    Require(database == reinterpret_cast<void*>(0x1234) && !entry, "dash registration lookup");
    return learned->id == id ? learned->level : 0;
}
int* __fastcall AppendDash(DashCommands* list, void*, int index) {
    Require(index == -1 && list->count < 2, "append each direction once");
    return &list->slots[list->count++];
}
void DashRegistration(void* player) {
    // Run the v83 command builder from its first skill lookup to the Aran checks.
    auto& local = *reinterpret_cast<void**>(Native(0x00BEBF98));
    auto* previous = local;
    local = player;
    Jump(0x7616f6, ReadDashLevel);
    Jump(0x474c2e, AppendDash);
    *reinterpret_cast<unsigned char*>(Native(0x74c3e3)) = 0xc3;
    auto check = [](int job, int id, int level, bool enabled) {
        simulatedJob = job;
        LearnedDash learned{id, level};
        DashCommands commands;
        int storage[32]{}, *frame = storage + 24;
        frame[-0x14/4] = reinterpret_cast<int>(&learned);
        frame[-0x1c/4] = reinterpret_cast<int>(&commands);
        auto regs = MakeRegisters(frame);
        regs.esi = 0x1234;
        regs.edi = 0;
        regs.ebx = 0xffffffff;
        Invoke(reinterpret_cast<void*>(Native(0x74c379)), &regs);
        Require(enabled ? commands.count == 2 && commands.slots[0] == 0 && commands.slots[1] == 1
                        : commands.count == 0, "double tap registration follows learned dash and job");
    };
    for (int job : {432,433,434}) {
        check(job,4321000,1,true);
        check(job,4321000,20,true);
        check(job,4321000,0,false);
        check(job,4321001,1,false);
    }
    for (int job : {400,421,430,431,500,1512,2218}) check(job,4321000,1,false);
    check(500,5001005,1,true);
    check(1512,15001003,1,true);
    check(432,1014,1,true);
    check(1000,10001015,1,true);
    local = previous;
}
int __fastcall Yes(void*,void*) { return 1; }
void __fastcall SetMode(void* self,void*,int value) {
    Require(self==controller,"move controller");
    mode=value;
}
void __fastcall ApplyMotion(void* self,void*,double x,double y) {
    Require(self==controller,"controller calling convention");
    impulseX=x;
    impulseY=y;
}
struct SkillPages { int length=0, entries[8]{}; };
int* __fastcall AppendPage(SkillPages* pages,void*,int index) {
    Require(index==-1 && pages->length<8,"native skill page append");
    return pages->entries+pages->length++;
}
void SkillTree() {
    Jump(0x474c2e,AppendPage);
    using Populate=void(__cdecl*)(int,SkillPages*);
    auto native=reinterpret_cast<Populate>(Native(0x4a8c4f));
    for(int job=430;job<=434;job++) {
        SkillPages pages;
        native(job,&pages);
        Require(pages.length==job-428 && pages.entries[0]==400,"v83 skill list size and first job");
        for(int i=1;i<pages.length;i++)
            Require(pages.entries[i]==429+i,"v83 tab order");
    }
}
DWORD displayDamage,displayCritical,impactArgument;
__declspec(naked) void CollectImpact() {
    __asm {
        pop dword ptr [impactArgument]
        ret
    }
}
__declspec(naked) void CollectDisplay() {
    __asm {
        pop dword ptr [displayDamage]
        pop dword ptr [displayCritical]
        ret
    }
}
unsigned __cdecl ReadObjectId(const unsigned* oid,unsigned stamp) {
    Require(stamp==0xabcdef,"monster id location");
    return *oid;
}
DWORD chainX,chainY;
__declspec(naked) void CollectChainBox() {
    __asm {
        pop dword ptr [chainX]
        pop dword ptr [chainY]
        ret
    }
}
void ChainBoxTests() {
    Jump(0x9512cd,CollectChainBox);
    int words[96]{}, *frame=words+64;
    auto* box=reinterpret_cast<RECT*>(frame-0x6c/4);
    for (int skill : {4341005, 4301001, 4221007, 0}) for (int lv=0;lv<=31;++lv) for (int left : {0,1}) {
        *box={left?-140:0,-110,left?0:140,0};
        frame[-4]=skill;frame[-6]=left;frame[3]=lv;
        auto regs=MakeRegisters(frame);
        Invoke(reinterpret_cast<void*>(Native(0x9512c8)),&regs);
        int reach=skill==4341005 && lv>=1 && lv<=30 ? (lv<=10?350:lv<=20?400:450) : 140;
        Require(box->left==(left?-reach:0) && box->right==(left?0:reach) &&
                box->top==-110 && box->bottom==0,"directional chain reach and private attack box");
        Require(chainX==regs.esi && chainY==regs.edi && regs.eax==reinterpret_cast<DWORD>(box) &&
                regs.ecx==0x3333 && regs.edx==0x4444,"chain OffsetRect arguments and registers");
    }
    for (int left : {0,1}) {
        *box={-220,-150,220,0};
        frame[-4]=4341003;frame[-6]=left;frame[3]=30;
        auto regs=MakeRegisters(frame);
        Invoke(reinterpret_cast<void*>(Native(0x9512c8)),&regs);
        Require(box->left==(left?-220:0) && box->right==(left?0:220) &&
                box->top==-150 && box->bottom==0,"monster bomb search box trims behind side");
    }
}
void DisplayTests() {
    Jump(0x952757,CollectImpact);
    *reinterpret_cast<unsigned char*>(Native(0x9527b1))=0xc3;
    Jump(0x952796,CollectDisplay);
    Jump(0x4e8152,ReadObjectId);
    int words[96]{}, *frame=words+64;
    frame[-0x94/4]=0xbbaa;
    for(int skill : {4341002,4341003,4341004,4341005,4301001,0,4221001}) {
        frame[-4]=skill;
        auto regs=MakeRegisters(frame);
        impactArgument=0;
        Invoke(reinterpret_cast<void*>(Native(0x952751)),&regs);
        Require(impactArgument==(skill==4341002 || skill==4341003 || skill==4341005 ? 0 : 0xbbaa),"delayed impact stack");
        Require(regs.eax==0x1111 && regs.ebx==0x2222 && regs.ecx==0x3333 && regs.edx==0x4444,"impact registers");
    }
    int lines[30]{};
    lines[0]=250;lines[15]=1;
    unsigned monster[110]{};
    monster[0x184/4]=0xabcdef;
    auto* object=monster;
    auto& state=Current();state={};state.identity.job=434;
    for(int job : {434,422}) for(unsigned oid : {12u,13u}) for(int skill : {4331004,4301001,0}) {
        frame[-4]=skill;
        monster[0x17c/4]=oid;
        auto regs=MakeRegisters(frame);
        regs.edi=reinterpret_cast<DWORD>(lines);
        regs.esi=reinterpret_cast<DWORD>(&object);
        state.identity.job=job;
        state.Mark(12,70,GetTickCount());
        Invoke(reinterpret_cast<void*>(Native(0x95278f)),&regs);
        Require(displayDamage==(job==434 && oid==12 && skill!=4331004?425:250) && displayCritical==1,"only the launched target gets the display bonus");
        Require(lines[0]==250 && lines[15]==1 && regs.eax==0x1111 && regs.edx==0x4444 && regs.ecx==regs.ebx,
            "display push order, registers and outgoing damage remain intact");
    }
}
int originalCount, originalShadow, originalCharge;
void __fastcall DamageStub(void*,void*,void*,void*,void*,int,int*,int,int count,int,int,int,int,int shadow,
        int*,int,int* damage,int* crit,int charge,int,int,int) {
    originalCount=count;originalShadow=shadow;originalCharge=charge;
    for(int i=0;i<count;i++) {
        RememberRoll(damage,i,80+i);
        RememberRoll(damage+1,i,999);
        RememberRoll(damage,15,999);
        damage[i]=101+i;crit[i]=1;
    }
}
void MeleeTests() {
    *reinterpret_cast<unsigned char*>(Native(0x790002))=0xc3;
    int body[96]{}, *frame=body+48, destination[15]{};
    MirrorRolls snapshot{destination,3,{}};
    rolls=&snapshot;
    frame[0x40/4]=reinterpret_cast<int>(destination);
    for (int line : {-1,0,1,2,3,15}) {
        frame[0x24/4]=line;
        frame[0x38/4]=line ? 22 : 0;
        auto regs=MakeRegisters(frame);
        regs.eax=121+line;
        Invoke(reinterpret_cast<void*>(Native(0x78fffa)), &regs);
        Require(regs.eax==121+line && regs.ebx==0x2222 && regs.ecx==frame[0x38/4] &&
                regs.edx==0x4444 && regs.esi==0x5555 && regs.edi==0x6666 && frame[-2]==121+line &&
                bool(regs.flags & 0x40)==(line==0),"post-defence gate preserves registers, local and original test flags");
    }
    rolls=nullptr;
    Require(snapshot.base[0]==121 && snapshot.base[1]==122 && snapshot.base[2]==123 &&
            !snapshot.base[3] && !destination[0],"post-defence roll captured only for current source lines");
    Jump(0x78df87,DamageStub);
    auto& state=Current();
    struct Example { int job,skill,total,base; };
    const Example cases[]={{430,0,4,2},{434,4301001,6,3},{434,4311002,15,8},{434,4341005,15,12},
        {434,4341002,2,1},{434,4341003,1,1},{434,4341004,1,1},{422,4221001,6,6},{421,0,1,1},
        {510,5101004,1,1},{434,4311002,10,5},{434,4311002,12,6},{434,4311002,14,7}};
    for(auto sample:cases) {
        int damage[16]{},crit[16]{};
        state={};state.identity.job=sample.job;state.mirror=60;state.finalPercent=200;state.owlPercent=150;
        MeleeDamage(nullptr,nullptr,nullptr,nullptr,nullptr,0,nullptr,0,sample.total,33,0,0,0,1,
            sample.skill ? &sample.skill : nullptr,10,damage,crit,237,0,0,0);
        const bool blade=Job(sample.job);
        Require(originalCharge==((sample.skill==4341002 || sample.skill==4341003)?0:237),"charge scaling belongs to one stage only");
        Require(originalCount==sample.base && originalShadow==!blade,"disable original shadow partners only for blades");
        for(int i=0;i<sample.total;i++) {
            const int base=101+i%sample.base;
            int expected=blade && (sample.skill < 4341002 || sample.skill > 4341004) ? base*3 : base;
            if(i>=sample.base) expected=(80+i%sample.base)*60/100;
            Require(damage[i]==expected && crit[i]==(i<sample.base),"native fallback and single mirror multiplication");
        }
        Require(!damage[sample.total] && !crit[sample.total],"no write beyond declared lines");
    }
}
void* __cdecl RopeForTest(const void* field, unsigned checksum) {
    Require(field==static_cast<unsigned char*>(controller)+0x124 && checksum==17,"native rope arguments");
    return controller;
}
unsigned char jumpContext[0x2138]{};
int simulatedJump;
int __fastcall JumpForTest(void* secondary, void*) {
    Require(secondary == jumpContext + 0x2134, "character secondary stats");
    return simulatedJump;
}
void FlyingAssaulterTests(unsigned char* player, unsigned char* physics) {
    for (DWORD address : {0x8c429e, 0x94d44e}) {
        auto* call = reinterpret_cast<unsigned char*>(Native(address));
        Require(*call == 0xe8 && address + 5 + Field<int>(call, 1) == 0x8c45e8,
                "movement and ability window use the same jump getter");
    }
    Jump(0x8c45e8, JumpForTest);
    auto& context = *reinterpret_cast<unsigned char**>(Native(0x00BE7918));
    auto* saved = context;
    *reinterpret_cast<int*>(player+0x88+0x49) = 1332063;
    auto& offhand = *reinterpret_cast<int*>(player+0x88+0x45);
    offhand = 1342000;
    context = nullptr;
    Require(Destination(player,4331005) == dispatchFail, "missing jump stats");
    context = jumpContext;
    for (int jump : {100,119,120,123,100}) {
        simulatedJump = jump;
        Require(Destination(player,4331005) == (jump >= 120 ? Native(0x9690ae) : dispatchFail),
                "flying assaulter rechecks jump at each cast");
        Require(Destination(player,4301001) == Native(0x9690ae), "triple stab ignores jump");
    }
    simulatedJump = 123;
    offhand = 0;
    Require(Destination(player,4331005) == dispatchFail, "missing katara");
    offhand = 1342000;
    *reinterpret_cast<int*>(physics+0x110) = 1;
    Require(Destination(player,4331005) == dispatchFail, "grounded with haste");
    *reinterpret_cast<int*>(physics+0x110) = 0;
    Jump(0x4B1FE1,RopeForTest);
    *reinterpret_cast<unsigned*>(physics+0x12c) = 17;
    Require(Destination(player,4331005) == dispatchFail, "on rope with haste");
    *reinterpret_cast<unsigned*>(physics+0x12c) = 0;
    context = saved;
}
void PuppetPlacementTests() {
    // Execute cast classification, facing and map bounds up to ground selection.
    *reinterpret_cast<DWORD*>(Native(0x96b21e))=Native(0xbebfa0);
    *reinterpret_cast<BYTE*>(Native(0x96b25f))=0xc3;
    *reinterpret_cast<BYTE*>(Native(0x96b303))=0xc3;
    int words[32]{}, *frame=words+24, user[0x574/4]{}, field[12]{};
    field[0x24/4]=-501; field[0x2c/4]=501;
    auto& space=*reinterpret_cast<int*>(Native(0xbebfa0));
    const int saved=space;
    space=reinterpret_cast<int>(field);
    for (auto placement : {std::pair{3111002,200}, {3211002,200}, {13111004,200},
                           {5211001,45}, {5220002,45}, {3111005,0}, {4341006,-50}}) {
        for (int facing : {-1,1}) for (int x : {70,-490,490}) {
            auto regs=MakeRegisters(frame);
            user[0x570/4]=facing<0;
            regs.esi=reinterpret_cast<DWORD>(user);
            regs.ebx=reinterpret_cast<DWORD>(&placement.first);
            regs.ecx=x;
            Invoke(reinterpret_cast<void*>(Native(0x96b1e8)),&regs);
            const int expected=std::clamp(x+facing*placement.second,-500,500);
            if (frame[-0x28/4]!=expected)
                std::fprintf(stderr,"summon=%d facing=%d from=%d expected=%d actual=%d\n",
                        placement.first,facing,x,expected,frame[-0x28/4]);
            Require(frame[-0x28/4]==expected,"v92 Mirrored Target placement and untouched v83 summons");
        }
    }
    space=saved;
}
unsigned __stdcall PuppetRef(void*) { return 1; }
void PuppetAggroTests() {
    // Run the v83 summon arrival and removal paths through the real mob pool,
    // target setter and controller. Only skip the RNG lock and the redraw.
    *reinterpret_cast<DWORD*>(Native(0x95aee1))=Native(0xbebfa4);
    *reinterpret_cast<DWORD*>(Native(0x7a658c))=Native(0xbebfa4);
    *reinterpret_cast<BYTE*>(Native(0x95aeeb))=0xc3;
    *reinterpret_cast<BYTE*>(Native(0x7a6598))=0xc3;
    *reinterpret_cast<BYTE*>(Native(0x6642b0))=0xc3;
    Mark(0x4165ec);
    DWORD pool[11]{}, node[6]{}, mob[0x120/4]{}, controller[0x500/4]{};
    void* vtable[]={nullptr,PuppetRef,PuppetRef};
    controller[3]=reinterpret_cast<DWORD>(vtable);
    mob[0x11c/4]=reinterpret_cast<DWORD>(controller+3);
    node[5]=reinterpret_cast<DWORD>(mob);
    pool[0x28/4]=reinterpret_cast<DWORD>(node+4);
    auto& localPool=*reinterpret_cast<DWORD*>(Native(0xbebfa4));
    const DWORD saved=localPool;
    localPool=reinterpret_cast<DWORD>(pool);
    int words[24]{}, *frame=words+16, puppet[2]{};
    frame[-0x28/4]=reinterpret_cast<int>(puppet);
    auto& target=controller[0x250/4];
    auto& type=controller[0x254/4];
    const DWORD player=0x11112222, decoy=reinterpret_cast<DWORD>(puppet+1);
    for (int id : {3111002,3211002,13111004,3111005,5211001,4331002,4341006}) {
        const bool attracts=id==3111002 || id==3211002 || id==13111004 || id==4341006;
        frame[-0x10/4]=id;
        for (int mode : {0,1,2}) { // Remote-controlled, idle, already chasing the player.
            controller[0x18/4]=mode!=0;
            target=mode==1 ? 0 : player;
            type=0;
            const DWORD before=target;
            auto regs=MakeRegisters(frame);
            regs.ebx=1;
            Invoke(reinterpret_cast<void*>(Native(0x95aeb5)),&regs);
            const bool redirected=attracts && mode==2;
            if (target!=(redirected?decoy:before) || type!=DWORD(redirected))
                std::fprintf(stderr,"puppet skill=%d mode=%d target=%08lx type=%lu\n",id,mode,target,type);
            Require(target==(redirected?decoy:before) && type==DWORD(redirected),
                    "only a puppet redirects an already engaged local mob at spawn");
            regs.esi=reinterpret_cast<DWORD>(puppet);
            Invoke(reinterpret_cast<void*>(Native(0x7a657f)),&regs);
            Require(target==(redirected?0:before) && !type,"removal clears only this puppet's target");
        }
    }
    localPool=saved;
}
void* __fastcall TargetCharacter(void*,void*,DWORD* out) {
    out[1]=0; // The blade lookup uses the current character identity.
    return out;
}
void PuppetAttackTests() {
    // Use the real v83 enemy attack encoder. A type of zero sends the hit
    // back to the player even when the monster is chasing the decoy.
    *reinterpret_cast<BYTE*>(Native(0x66ae4a))=0xc3;
    int words[80]{}, *frame=words+60, user[0x11ac/4]{}, summon[0xb8/4]{};
    const int owner=91;
    user[0x11a8/4]=owner;
    frame[-0x38/4]=reinterpret_cast<int>(user);
    int encodedBlade=0;
    for (auto sample : {std::pair{0,0}, {2311006,1}, {3111002,1}, {3211002,1}, {13111004,1},
                        {3111005,2}, {3211005,2}, {5211001,0}, {4331002,0}, {4341006,1}}) {
        summon[0xb4/4]=sample.first;
        frame[-0x24/4]=sample.first ? reinterpret_cast<int>(summon) : 0;
        auto regs=MakeRegisters(frame);
        Invoke(reinterpret_cast<void*>(Native(0x66ad79)),&regs);
        const int encoded=frame[-0xc0/4];
        if (encoded!=(owner*4+sample.second))
            std::fprintf(stderr,"skill=%d owner=%d targetType=%d\n",sample.first,encoded>>2,encoded&3);
        Require(encoded==owner*4+sample.second,"monster attack must encode the correct summon type");
        if (sample.first==4341006) encodedBlade=encoded;
    }
    // Feed that target to both native paths up to their summon lookup.
    Require(encodedBlade!=0,"Mirrored Target was included in the target encoding cases");
    int hit[3]={0,0,encodedBlade};
    Current()={}; Current().identity.job=434; Current().identity.character=owner;
    Jump(0x425d0b,TargetCharacter);
    auto& player=*reinterpret_cast<int*>(Native(0xbebf98));
    const int saved=player;
    player=reinterpret_cast<int>(user);
    *reinterpret_cast<DWORD*>(Native(0x66dabe))=Native(0xbebf98);
    for (DWORD ptr : {0x6673b3,0x66db12}) *reinterpret_cast<DWORD*>(Native(ptr))=Native(0xbe7918);
    for (DWORD stop : {0x6673d5,0x66db31,0x66738a,0x66dafa}) *reinterpret_cast<BYTE*>(Native(stop))=0xc3;
    for (DWORD entry : {0x667364,0x66dab9}) {
        auto regs=MakeRegisters(frame);
        regs.ebx=0;
        regs.esi=reinterpret_cast<DWORD>(hit);
        regs.edi=player;
        frame[0x10/4]=hit[2];
        Invoke(reinterpret_cast<void*>(Native(entry)),&regs);
        Require(regs.eax==4341006,"trajectory and impact both resolve Mirrored Target after Mirror Image is spent");
    }
    player=saved;
    Current()={};
}
DWORD gaugeClock;
int gaugeRefreshes;
DWORD __cdecl GaugeTime() { return gaugeClock; }
void __fastcall DrawGaugeStub(void* owner,void*) {
    ++gaugeRefreshes;
}
void ChargeGaugeTests() {
    // Execute the actual duration checks and cache writes. Stop at the drawing
    // calls so even a regression cannot copy the canvas a billion times.
    Jump(0x987257,GaugeTime);
    Jump(0x95c3e3,DrawGaugeStub);
    Jump(0x4fffc8,DrawGaugeStub);
    gaugeClock = 42;
    Require(ChargeWidth(0,0)==2 && ChargeWidth(600,43)==2 && ChargeWidth(1200,43)==2,
            "invalid duration and a future start use the minimum gauge width");
    *reinterpret_cast<BYTE*>(Native(0x94ba6a))=0xc3;
    int words[96]{},*frame=words+64;
    frame[-0x94/4]=0x670e6261; // Width in the stuck player's v83 update frame.
    DWORD user[0x3144/4]{},gauge[0xd8/4]{};
    using SubGauge=void(__thiscall*)(void*,int,DWORD);
    auto sub=reinterpret_cast<SubGauge>(Native(0x50090d));
    struct Hold { int id, duration; };
    for (auto cast : {Hold{4341003,1200},Hold{4341002,600},Hold{5101004,1000},Hold{2121001,1000},Hold{3121004,2000}}) {
        auto duration=reinterpret_cast<int(__cdecl*)(int)>(Native(0x500971));
        Require(duration(cast.id)==cast.duration,"duration used for this gauge");
        for (DWORD start : {78273865u,0xfffffff0u}) {
            user[0x2ae8/4]=cast.id;
            user[0x312c/4]=start;
            user[0x3140/4]=gauge[0xd4/4]=0x670e6261;
            for (int elapsed : {0,1,14,15,30,cast.duration/2,cast.duration-1,cast.duration,cast.duration+30,90000,0x7fffffff}) {
                gaugeClock=start+elapsed;
                const int expected=static_cast<int>((std::min)(69LL,2+elapsed/15*1000LL/cast.duration));
                const int refreshes=gaugeRefreshes+(user[0x3140/4]==expected ? 0 : 2);
                auto regs=MakeRegisters(frame);
                regs.ebx=reinterpret_cast<DWORD>(user);
                Invoke(reinterpret_cast<void*>(Native(0x94ba06)),&regs);
                if (user[0x3140/4]!=expected)
                    std::fprintf(stderr,"gauge skill=%d ms=%d duration=%d actual=%lu expected=%d start=%lu now=%lu\n",
                        cast.id,elapsed,cast.duration,user[0x3140/4],expected,start,gaugeClock);
                Require(user[0x3140/4]==expected,"v83 player gauge must not draw the previous frame's stack value");
                Require(regs.ebx==reinterpret_cast<DWORD>(user) && regs.esi==0x5555 && regs.edi==0x6666 &&
                        regs.ebp==reinterpret_cast<DWORD>(frame),"charge caller preserves nonvolatile registers");
                sub(gauge,cast.id,start);
                Require(gauge[0xd4/4]==expected,"v83 secondary gauge must never draw the charge start timestamp");
                Require(gaugeRefreshes==refreshes,"redraw only on width changes");
            }
        }
    }
}
void AdditionalGates() {
    int storage[128]{}, *frame=storage+100;
    auto regs=MakeRegisters(frame);
    auto duration=reinterpret_cast<int(__cdecl*)(int)>(Native(0x500971));
    Require(duration(4341002)==600 && duration(4341003)==1200 && duration(5101004)==1000,"v92 hold limits and original pirate duration");
    Require(duration(4301001)==0,"unrelated skill has no charge");
    for (DWORD address : {0x96aa4e,0x96ae6d,0x95bff3,0x95c11d}) Mark(address);
    for (int id : {4341002,4341003,5101004,3221001}) {
        regs=MakeRegisters(frame); regs.eax=id;
        Invoke(reinterpret_cast<void*>(Native(0x96aa49)),&regs);
        Require(regs.eax==(Skill(id)?0x96ae6d:0x96aa4e),"key down path");
        regs.eax=id;
        Invoke(reinterpret_cast<void*>(Native(0x95bfee)),&regs);
        Require(regs.eax==(Skill(id)?0x95c11d:0x95bff3) && (Skill(id)||regs.ecx==5101004),"release dispatch");
    }
    for (DWORD address : {0x96b1ef,0x7a6526,0x96befd,0x969e59,0x96a034})
        *reinterpret_cast<unsigned char*>(Native(address))=0xc3;
    for (int id : {4341006,3111002,4321003,4111006,4321000,5001005,4341003}) {
        regs=MakeRegisters(frame); regs.eax=id;
        for (DWORD gate : {0x96b1ea,0x7a6521}) {
            Invoke(reinterpret_cast<void*>(Native(gate)),&regs);
            Require(bool(regs.flags&64)==(id==4341006 || id==3111002),"puppet compare preserves ZF");
        }
        Invoke(reinterpret_cast<void*>(Native(0x96bef8)),&regs);
        Require(regs.ebx==(id==4321003?id:4111006) && regs.eax==id,"flash jump keeps its real id");
        regs.edi=reinterpret_cast<DWORD>(&id);
        for (DWORD gate : {0x969e54,0x96a02f}) {
            Invoke(reinterpret_cast<void*>(Native(gate)),&regs);
            Require(regs.ebx==(id==4321000?id:5001005),"dash action classification");
        }
    }
    unsigned char player[0x1200]{}, physics[0x1b0]{};
    void* methods[18]{};
    methods[16]=JobForTest;
    *reinterpret_cast<void***>(player)=methods;
    *reinterpret_cast<void**>(player+0x11a4)=physics+12;
    controller=physics;
    Jump(0x9433a2,DashForTest); Jump(0x4f0d45,Yes);
    Jump(0x52ef17,SetMode); Jump(0x7a6353,ApplyMotion);
    DashRegistration(player);
    for (int job : {400,421,431,432,433,434,500,1512,2218}) {
        simulatedJob=job;
        Require(DashSkill(player,nullptr)==(job>=432 && job<=434 ?4321000:5001005),"double tap by job");
    }
    simulatedJob=434; dashId=1014;
    Require(DashSkill(player,nullptr)==1014,"spacesuit preferred");
    auto& state=Current(); state={}; state.identity.job=434;
    for (int sight : {0,1,2}) {
        state.darkSight=sight;
        Require(Sight(player,4341005)==!sight && Sight(player,0)==(sight!=2) &&
            Sight(player,4301001)==(sight!=2) && Sight(player,4341007) && Sight(player,4221001),"sight permissions");
    }
    Require(FindPuppet(player,1)==4341006,"target selection for puppet");
    FlyingAssaulterTests(player,physics);
    MoveAfterAttack(player,4331005,10);
    Require(impulseX>0 && impulseY>0 && mode==6,"diagonal air move");
    Require(state.CanFollow(4321001,20,state.flightAt+799) && !state.CanFollow(4321001,19,state.flightAt+10)
        && !state.CanFollow(4331000,10,state.flightAt+800),"combo level and time window");
    Require(!ResumeLanding(player,4331000,10),"wait for a foothold");
    *reinterpret_cast<int*>(physics+0x110)=1;
    *reinterpret_cast<int*>(player+0x574)=-1;
    *reinterpret_cast<int*>(player+0x570)=1;
    Require(ResumeLanding(player,4331000,10) && !ResumeLanding(player,4331000,9),"landing combo");
    MoveAfterAttack(player,4331000,10);
    Require(impulseX<0 && impulseY==0 && mode==20 && !state.flightAt,"left dash consumes combo");
    Require(MeleeImpulse(4311003,11,false).x>MeleeImpulse(4311003,10,false).x,"slash range threshold");
    mode=0;
    *reinterpret_cast<int*>(physics+0x188)=1;
    MoveAfterAttack(player,4341002,30);
    Require(mode==0,"no accumulating impulses");
    *reinterpret_cast<int*>(physics+0x188)=0;
    *reinterpret_cast<int*>(physics+0x110)=0;
    *reinterpret_cast<unsigned*>(physics+0x12c)=17;
    MoveAfterAttack(player,4331005,10);
    Require(!mode,"attached to rope is not free flight");
}
int writes=0, restores=0, flushes=0, failAt=0;
BOOL WINAPI CheckProtect(void* page, SIZE_T size, DWORD mode, DWORD* old) {
    Require(!(reinterpret_cast<DWORD>(page)&4095) && size==4096,"one aligned page per request");
    if(mode==PAGE_EXECUTE_READWRITE) {
        ++writes;
        if(writes==failAt)return FALSE;
    } else ++restores;
    return VirtualProtect(page,size,mode,old);
}
BOOL WINAPI FailFirstFlush(HANDLE, const void*, SIZE_T) { return ++flushes>1; }
void CheckRollback(HMODULE module) {
    using namespace V83Patches;
    const char bytes[]="0123456789abcdefghij";
    const Signature sample(bytes,20);
    Require(std::strlen(sample.text)==48 && !std::strncmp(sample.text,"30 31",5),"bounded long signature diagnostic");
    // Unused test data inside the private fixture, spanning two different pages.
    auto* region=reinterpret_cast<unsigned char*>(Native(0x00e80000));
    std::memcpy(region+4090,bytes,20);
    std::memcpy(region+4010,bytes,20);
    DWORD old;
    Require(VirtualProtect(region,4096,PAGE_READONLY,&old) &&
        VirtualProtect(region+4096,4096,PAGE_EXECUTE_READ,&old),"fixture permissions");
    const Patch sites[]={
        {reinterpret_cast<DWORD>(region+4090),"0123456789abcdefghij",nullptr,7},
        {reinterpret_cast<DWORD>(region+4010),"0123456789abcdefghij",nullptr,8}
    };
    System api{CheckProtect,FailFirstFlush};
    for(int failure : {2,0}) {
        failAt=failure; writes=restores=flushes=0;
        Require(!V83Patches::Install(module,"fixture",sites,api),"failed installation reported");
        Require(writes==2 && restores==(failure?1:2) && flushes==(failure?0:2),"page dedup and rollback flush");
        Require(!std::memcmp(region+4090,bytes,20) && !std::memcmp(region+4010,bytes,20),"both writes restored");
        MEMORY_BASIC_INFORMATION first{},second{};
        Require(VirtualQuery(region,&first,sizeof(first)) && VirtualQuery(region+4096,&second,sizeof(second)) &&
            first.Protect==PAGE_READONLY && second.Protect==PAGE_EXECUTE_READ,"per-page originals restored");
    }
}
void __cdecl CheckNative(HMODULE module) {
    CheckRollback(module);
    auto* last = reinterpret_cast<unsigned char*>(patches[sizeof(patches)/sizeof(*patches)-1].address);
    last[0] ^= 1;
    Require(!DualBlade::Install(module), "refuse unexpected instruction");
    Require(*reinterpret_cast<unsigned char*>(patches[0].address) == 0xb8, "no partial install");
    unsigned char extension[]={0,0,0,0,0x19,0x10,1,0,1};
    unsigned char ordinary[]={0,0,0,0,0x1f,0,0,0x20,0,0,0,0xb2,1};
    Require(!DualBlade::Installed() && HandlePacket(extension,sizeof(extension)) &&
            !Current().create && !CreateEnabled(),"disabled module consumes extension without changing state");
    Require(!HandlePacket(ordinary,sizeof(ordinary)) && !Current().identity.job &&
            !HandlePacket(extension,5) && !HandlePacket(nullptr,6),"disabled module ignores native and truncated packets");
    last[0] ^= 1;
    Require(DualBlade::Install(module) && DualBlade::Install(module), "install, idempotence");
    Require(DualBlade::Installed(),"runtime ready only after install");
    auto stage = reinterpret_cast<int(__cdecl*)(int)>(Native(0x4e8f66));
    auto name = reinterpret_cast<const char*(__cdecl*)(int)>(Native(0x4a77ef));
    for (int i = 0; i < 5; ++i) {
        Require(stage(430+i)==2+i/2 && name(430+i)==names[i], "stages and names");
    }
    Require(stage(400)==1 && stage(421)==3 && stage(422)==4 && stage(2218)==10, "native jobs");
    auto type = reinterpret_cast<int(__cdecl*)(int)>(Native(0x460aa0));
    auto slot = reinterpret_cast<int(__cdecl*)(int,int,int)>(Native(0x460358));
    auto equip = reinterpret_cast<int(__cdecl*)(int,int,int*)>(Native(0x4606a0));
    Require(type(1342000)==34 && type(1332000)==33 && type(1352000)==0, "weapon class");
    for (int i = 1342000; i <= 1342033; ++i) {
        int slots[4]{};
        int valid = i<1342025 || i>1342028;
        Require(slot(i,10,2)==valid && !slot(i,11,2) && equip(i,2,slots)==valid && slots[0]==(valid?10:0), "katara slots");
    }
    int slots[4]{};
    Require(slot(1332000,11,2) && !slot(1332000,10,2) && equip(1092000,2,slots)==1 && slots[0]==10,"normal equipment");
    auto select = reinterpret_cast<decltype(&Select)>(Native(0x766031));
    auto check = reinterpret_cast<decltype(&Check)>(Native(0x766525));
    for (unsigned random = 0; random < 12; ++random) {
        int a = select(10,33,nullptr,0,random);
        Require(a==169+random%3 && check(10,33,a,nullptr,0) && !check(10,33,172,nullptr,0), "basic attack");
    }
    for (int id : {4301001,4311002,4311003,4321001,4321002,4331000,4331003,4331004,4331005,4341002,4341003,4341004,4341005}) {
        for (int level : {1,10,11,20}) {
            int action = select(10,33,&id,level,3);
            Require(action >= 172 && action <= 190 && check(10,33,action,&id,level), "melee permissions");
            if (RequiresPair(id)) Require(!check(1,33,action,&id,level), "two weapons required");
        }
    }
    auto charge = reinterpret_cast<int(__cdecl*)(int)>(Native(0x4fb08f));
    Require(charge(4341002) && charge(4341003) && charge(5101004) && !charge(4301001), "key-down predicate");
    unsigned char user[0x580]{};
    *reinterpret_cast<int*>(user+0x88+0x45)=1342000;
    *reinterpret_cast<int*>(user+0x88+0x49)=1332000;
    *reinterpret_cast<void**>(Native(0x00BEBF98))=user;
    int storage[128]{}, *frame=storage+100;
    Registers regs=MakeRegisters(frame);
    regs.esi=reinterpret_cast<DWORD>(user+0x88);
    *reinterpret_cast<unsigned char*>(Native(0x451705))=0xc3;
    Invoke(reinterpret_cast<void*>(Native(0x4516ff)), &regs);
    Require(*reinterpret_cast<int*>(user+0x4f8)==10 && regs.eax==0x1111 && regs.ecx==10, "both avatar slots");
    Require(Destination(user,4301001)==Native(0x9690ae) && Destination(user,4301002)==Native(0x9691ac)
        && Destination(user,4341005)==dispatchFail && Destination(user,4111006)==0, "dispatch");
    for (DWORD addr : {0x9690ae,0x9691ac,0x969275,0x96897a,0x969229,0x9689df,0x967b8b,0x968220}) {
        auto* code=reinterpret_cast<unsigned char*>(Native(addr));
        code[0]=0xb8;
        std::memcpy(code+1,&addr,4);
        code[5]=0xc3;
    }
    Current().darkSight=1;
    Current().mirror=60;
    for (int id : {4301001,4301002,4311001,4321000,4321003,4341000,4341002,4341003,4341005,4341006,4341007,4341008,5001001}) {
        regs=MakeRegisters(frame);
        regs.esi=id; regs.ebx=reinterpret_cast<DWORD>(user);
        Invoke(reinterpret_cast<void*>(Native(0x96821b)),&regs);
        Require(regs.eax==(Skill(id)?Destination(user,id)-0x10000000:0x968220) && regs.ecx==0x3333 && regs.edx==0x4444,"dispatch gate");
    }
    auto visible=reinterpret_cast<int(__thiscall*)(void*,void*,int,void*)>(Native(0x7619b0));
    Current().identity.job=434;
    for (int id : {4000001,4001344,4321001}) Require(!visible(user,user,id,nullptr),"hidden skill");
    *reinterpret_cast<unsigned char*>(Native(0x951c12))=0xc3;
    *reinterpret_cast<unsigned char*>(Native(0x951ca2))=0xc3;
    struct Sample { int skill, input, expected; };
    const Sample samples[]={{0,1,4},{4301001,3,6},{4311002,8,15},{4341005,12,15},{4321002,1,1},{4331003,1,1},{4341003,1,1},{4341004,1,1}};
    for (const auto sample : samples) {
        regs=MakeRegisters(frame);
        frame[-0xb8/4]=10; frame[-4]=sample.skill; frame[-0x58/4]=sample.input;
        frame[6]=sample.input; frame[-5]=1;
        Invoke(reinterpret_cast<void*>(Native(0x951c08)),&regs);
        Require(frame[-0x58/4]==sample.expected && frame[6]==(sample.skill?sample.input:2),"original and total hits");
    }
    int damage[16]{},crit[16]{};
    for (int i=0;i<16;++i) { damage[i]=101+i*10; crit[i]=1; }
    MirrorDamage(damage,crit,8,15,60,damage);
    Require(damage[7]==171 && damage[8]==60 && damage[14]==96 && !crit[14] && damage[15]==251 && crit[7],"15-hit truncation");
    MirrorDamage(damage,crit,12,15,60,damage);
    Require(damage[12]==60 && damage[14]==72 && damage[15]==251,"12+3 chains");
}
struct EffectObject {
    void** vtable;
    int refs;
    IUnknown* ptr() { return reinterpret_cast<IUnknown*>(this); }
};
struct VisualFixture {
    EffectObject parent, center, overlay, layers[3];
    struct { unsigned char prefix[12]; EffectObject foot; unsigned char rest[0x190]; } motion;
    unsigned char user[0x11ac]{}, mob[0x124]{};
    int tiles, shots, moves, startX, startY, endX, endY, duration;
    int fuses, bursts, hits, cuts, flash, highFlash, balls, chains, links, impact, landings, stops, flips, loads;
    bool failMove, failAnimate, failFactory;
    int& platform() { return *reinterpret_cast<int*>(reinterpret_cast<unsigned char*>(&motion)+0x110); }
    void setId(unsigned id) { *reinterpret_cast<unsigned*>(user+0x11a8)=id; }
} visuals{};
ULONG __stdcall EffectAdd(EffectObject* self) { return ++self->refs; }
ULONG __stdcall EffectRelease(EffectObject* self) {
    Require(self->refs>0,"only release owned references");
    return --self->refs;
}
HRESULT __stdcall FieldTime(void*,unsigned* now) { *now=777; return S_OK; }
unsigned char* __fastcall FindVisualMob(void* self, void*, unsigned id) {
    Require(self==&visuals,"use mob pool");
    return id==41 ? visuals.mob : nullptr;
}
unsigned char* __fastcall FindVisualUser(void* self, void*, unsigned id) {
    Require(self==&visuals,"use player pool");
    return id && id==*reinterpret_cast<unsigned*>(visuals.user+0x11a8) ? visuals.user : nullptr;
}
void __fastcall TileStub(void* self, void*, const wchar_t* path, RECT* box, int delay, int time, int a, int b, int c) {
    Require(self==&visuals && !wcscmp(path,L"Skill/434.img/skill/4341004/tile"),"raid uses native tile group");
    Require(box->left==-300 && box->top==-250 && box->right==500 && box->bottom==350,"raid signed rectangle");
    Require(delay==1400 && time==1500 && a==128 && b==255 && !c,"v92 tile timing");
    visuals.tiles++;
}
HRESULT __cdecl MakeVector(const wchar_t* name,const GUID* iid,void** output,void* outer) {
    Require(!wcscmp(name,L"Shape2D#Vector2D") && iid && iid->Data1==0xf28bd1ed && !outer,"projectile parent factory");
    Require(!visuals.parent.refs && !*output,"no leaked parent");
    if (visuals.failFactory) return E_FAIL;
    *output=&visuals.parent;
    visuals.parent.refs=1; visuals.moves=0;
    return S_OK;
}
HRESULT __stdcall MoveStub(void* layer,int x,int y,VARIANT time,VARIANT type) {
    auto& v=visuals;
    Require(layer==&v.parent && v.parent.refs==1 && type.vt==VT_ERROR,"move parent, not animation");
    if (!v.moves) {
        Require(time.vt==VT_ERROR,"set immediate origin");
        v.endX=v.startX=x; v.endY=v.startY=y;
    } else {
        const int count=v.duration==300?1:6;
        Require(time.vt==VT_I4 && time.lVal==777+v.duration*v.moves/count,"timed move");
        if (v.failMove) return E_FAIL;
        v.endX+=x-v.startX; v.endY+=y-v.startY;
    }
    ++v.moves;
    return S_OK;
}
void __fastcall EffectStub(void* self,void*,const wchar_t* path,int flip,IUnknown* origin,int x,int y,void* overlay,int z) {
    auto& v=visuals;
    Require(self==&v && !overlay && unsigned(z)==0xc00614a4,"native field effect");
    if (origin) {
        Require(!x && !y,"relative to mobile origin");
        if (origin==v.parent.ptr()) {
            Require(v.parent.refs==2 && v.moves==(v.duration==300?2:7),"effect consumes one reference after complete trajectory");
            if (!wcscmp(path,L"Skill/432.img/skill/4321002/ball")) ++v.balls;
            else if (!wcscmp(path,L"Skill/434.img/skill/4341005/ball/0")) {
                Require(flip==1,"chain points toward victim");
                ++v.chains;
            } else {
                Require(!flip && !wcscmp(path,v.shots ? L"Skill/434.img/skill/4341003/flipBall"
                    : L"Skill/434.img/skill/4341003/ball"),"direction-specific bomb art");
                ++v.shots;
            }
        } else if (origin==v.motion.foot.ptr()) {
            Require(v.motion.foot.refs==1,"use live character origin");
            if (!wcscmp(path,L"Skill/433.img/skill/4331005/special")) ++v.landings;
            else { Require(!wcscmp(path,L"Skill/432.img/skill/4321000/stopEffect"),"end of dash"); ++v.stops; }
        } else {
            Require(origin==v.center.ptr() && v.center.refs==1,"use live mob origin");
            if (!wcscmp(path,L"Skill/434.img/skill/4341003/mob")) ++v.fuses;
            else if (!wcscmp(path,L"Skill/434.img/skill/4341002/hit/0")) ++v.cuts;
            else { Require(!wcscmp(path,L"Skill/434.img/skill/4341003/hit/0"),"individual bomb impact"); ++v.hits; }
        }
        origin->Release();
    } else if (!wcscmp(path,L"Skill/434.img/skill/4341005/ball/1")) {
        Require(flip && x>90 && x<180 && y==60,"chain body between ends"); ++v.links;
    } else if (!wcscmp(path,L"Skill/434.img/skill/4341005/ball/2")) {
        Require(flip && x==180 && y==60,"chain impact at old position"); ++v.impact;
    } else {
        Require(!flip && x==-10 && y==23,"world impact coordinates");
        if (!wcscmp(path,L"Skill/432.img/skill/4321002/special")) ++v.flash;
        else if (!wcscmp(path,L"Skill/432.img/skill/4321002/CharLevel/11/special")) ++v.highFlash;
        else { Require(!wcscmp(path,L"Skill/434.img/skill/4341003/special"),"bomb blast"); ++v.bursts; }
    }
}
void* __cdecl LayerStub(IUnknown** out,const wchar_t* path,int flip,IUnknown* origin,int x,int y,IUnknown* overlay,int z,int alpha,int mode) {
    auto& v=visuals;
    int index=!wcscmp(path,L"Skill/433.img/skill/4331003/repeat") ? 0 :
        !wcscmp(path,L"Skill/434.img/skill/4341002/repeat") ? 1 :
        !wcscmp(path,L"Skill/432.img/skill/4321000/special") ? 2 : -1;
    Require(index>=0 && !x && !y && !mode && z==(index==2?1:-1) && alpha==255,"loop artwork and depth");
    Require(origin==v.motion.foot.ptr() && overlay==v.overlay.ptr() && v.motion.foot.refs==1 &&
            v.overlay.refs==1 && flip==!(v.user[0x570]&1),"own vector and overlay for load");
    origin->Release(); overlay->Release();
    Require(!*out && !v.layers[index].refs,"never duplicate a loop");
    *out=v.layers[index].ptr();
    (*out)->AddRef(); ++v.loads;
    return out;
}
HRESULT __stdcall AnimateStub(void* layer,int mode,VARIANT a,VARIANT b) {
    Require(static_cast<EffectObject*>(layer)->refs==1 && mode==0x20 && a.vt==VT_ERROR && b.vt==VT_ERROR,"repeat mode");
    return visuals.failAnimate ? E_FAIL : S_OK;
}
HRESULT __stdcall FlipStub(void* layer,int flip) {
    Require(static_cast<EffectObject*>(layer)->refs==1 && flip==!(visuals.user[0x570]&1),"follow facing");
    ++visuals.flips;
    return S_OK;
}
DWORD chainClock = 0xfffffff0;
DWORD WINAPI ReadChainClock() { return chainClock; }
int chainSkill = 4341005, chainStrikes, ordinaryCasts;
int& CurrentAction() { return *reinterpret_cast<int*>(visuals.user+0x574); }
void __fastcall SetChainAction(void* avatar,void*,int action) {
    Require(avatar==visuals.user+0x88,"only the selected avatar");
    Require((CurrentAction()==-1 && action==AvatarActionIds::ChainPull) ||
            (CurrentAction()==AvatarActionIds::ChainPull && action==AvatarActionIds::ChainAttack),
            "never overwrite a different action");
    CurrentAction()=action;
}
const int* __fastcall FindChain(void* db,void*,int id) {
    Require(db==&visuals && id==4341005,"fresh chain lookup");
    return &chainSkill;
}
int __fastcall StartActionStub(void* user, void*, int action, int speed, const int* entry, int level) {
    Require(user==visuals.user && entry && level==30,"native attack ABI");
    if (*entry==4341005) {
        Require(speed==(action==AvatarActionIds::ChainPull?6:4),"use pull speed only for first action");
        Require(Check(10,33,action,const_cast<int*>(entry),level) &&
                !Check(1,33,action,const_cast<int*>(entry),level),"chain still needs the pair");
    } else Require(action==21 && speed==4 && *entry==1121008,"legacy action unchanged");
    CurrentAction()=action;
    return 1;
}
void __fastcall ShowSkillStub(void* user,void*,const int* entry,int level,int speed,int left,int limit) {
    Require(user==visuals.user && level==30 && speed==4 && !left && limit==INT_MAX,"native effect ABI");
    if (*entry==4341005) {
        Require(CurrentAction()==AvatarActionIds::ChainAttack,"strike only after pull");
        ++chainStrikes;
    } else { Require(*entry==1121008,"legacy effect unchanged"); ++ordinaryCasts; }
}
void ChainActionTests() {
    using namespace AvatarActionIds;
    auto& v=visuals;
    *reinterpret_cast<void**>(Native(0xbebf98))=v.user;
    *reinterpret_cast<void**>(Native(0xbe78dc))=&v;
    Jump(0x92edb2,StartActionStub); Jump(0x4571ab,SetChainAction);
    Jump(0x75c755,FindChain); Jump(0x933990,ShowSkillStub);
    *reinterpret_cast<unsigned char*>(Native(0x951799))=0xc3;
    *reinterpret_cast<unsigned char*>(Native(0x9519d8))=0xc3;
    DualBlade::detail::effectTime=ReadChainClock;
    auto begin=[](int id=4341005) {
        int storage[48]{}, *frame=storage+40;
        frame[2]=reinterpret_cast<int>(&id); frame[3]=30; frame[-0x8c/4]=4;
        auto regs=MakeRegisters(frame);
        regs.esi=id==4341005?ChainAttack:21;
        regs.ebx=reinterpret_cast<DWORD>(visuals.user);
        Invoke(reinterpret_cast<void*>(Native(0x951785)),&regs);
        Require(regs.eax==1 && CurrentAction()==(id==4341005?ChainPull:21),"local pull starts before strike");
        regs.esi=reinterpret_cast<DWORD>(&id); regs.edi=INT_MAX; regs.ecx=0;
        Invoke(reinterpret_cast<void*>(Native(0x9519c5)),&regs);
    };
    unsigned char end[]={0,0,0,0,0x19,0x10,1,12,91,0,0,0};
    auto reply=[&](int ms) { chainClock+=ms; HandlePacket(end,sizeof end); };
    begin(); reply(100);
    Require(!chainStrikes,"never strike before the pull is confirmed");
    end[8]=92; reply(550); end[8]=91;
    HandlePacket(end,sizeof end-1);
    Require(!chainStrikes,"ignore foreign and partial chain responses");
    reply(10); reply(10);
    Require(chainStrikes==1,"exactly one strike across timer wrap");
    begin(); CurrentAction()=-1; reply(700);
    Require(chainStrikes==2,"resume after natural animation end");
    begin(); CurrentAction()=UpperStab; UpdateEffects(chainClock+150); CurrentAction()=-1; reply(660);
    begin(); CurrentAction()=UpperStab; reply(660);
    Require(CurrentAction()==UpperStab && chainStrikes==2,"do not interrupt later actions");
    begin(); ClearEffects(); reply(660);
    begin(); reply(1500);
    begin(); begin(1121008); reply(660);
    Require(ordinaryCasts==1 && chainStrikes==2,"field change, stale reply and other attacks cancel the follow-up");
    DualBlade::detail::effectTime=GetTickCount;
    CurrentAction()=-1;
}
int preparedPose, refreshes;
void __fastcall PrepareDash(void* avatar,void*,int speed,int scale,int reset) {
    Require(avatar==visuals.user+0x88 && speed==6 && scale==100 && !reset,"native avatar layer refresh");
    preparedPose=TornadoPose(avatar,visuals.user[0x570]>=4?2:0);
    ++refreshes;
}
void TornadoPoseTests() {
    using namespace AvatarActionIds;
    auto& v=visuals;
    void* table[6]{};
    table[5]=PrepareDash;
    auto* avatar=v.user+0x88;
    *reinterpret_cast<void***>(avatar)=table;
    CurrentAction()=-1;
    v.user[0x570]=3; v.platform()=1;
    const unsigned start=0xfffffff0;
    auto tick=[&](unsigned elapsed) {UpdateEffects(start+elapsed);};
    auto sync=[&](unsigned t,unsigned ms) {DualBlade::detail::SetVisuals(91,false,0,ms,start+t);tick(t);};
    sync(0,2000);
    Require(preparedPose==TornadoDash && refreshes==1,"walk swaps at both render sites");
    Require(TornadoPose(avatar,1)==TornadoDash && TornadoPose(avatar,2)==2 &&
            TornadoPose(avatar,33)==33 && TornadoPose(v.mob,0)==0,"only selected walking user");
    sync(100,1900); tick(1999);
    Require(refreshes==1 && CurrentAction()==-1,"no animation resets during refresh or gameplay change");
    v.user[0x570]=4;
    tick(2000); tick(2399);
    Require(preparedPose==TornadoDashStop && refreshes==2 && TornadoPose(avatar,3)==TornadoDashStop,"400 ms brake across tick wrap");
    tick(2400);
    Require(preparedPose==2 && refreshes==3 && TornadoPose(avatar,3)==3,"brake expires into original stance");
    v.user[0x570]=2;
    sync(2500,2000);
    CurrentAction()=TornadoRush;
    sync(2550,0);
    Require(TornadoPose(avatar,0)==0 && refreshes==4 && CurrentAction()==TornadoRush,"rush beats brake");
    CurrentAction()=-1;
    tick(2600);
    Require(TornadoPose(avatar,0)==0,"no late brake after another action");
    v.platform()=0;
    sync(2700,2000);
    v.platform()=1;
    auto* rope=reinterpret_cast<unsigned*>(reinterpret_cast<unsigned char*>(&v.motion)+0x12c);
    *rope=17; tick(2710); *rope=0;
    for (int offset:{0x4a0,0x4b4}) {
        avatar[offset]=1; tick(2720); avatar[offset]=0;
    }
    v.user[0x570]=18; tick(2730);
    Require(refreshes==4,"do not override air, rope, ride, morph or chair");
    v.user[0x570]=2; tick(2740);
    Require(refreshes==5 && TornadoPose(avatar,0)==TornadoDash,"re-enter walking");
    sync(2750,0);
    Require(refreshes==6 && preparedPose==TornadoDashStop,"cancel while grounded starts brake");
    CurrentAction()=UpperStab; tick(2751); CurrentAction()=-1;
    Require(refreshes==6 && TornadoPose(avatar,0)==0,"subsequent attack interrupts brake");
    sync(2900,2000);
    ClearEffects();
    Require(TornadoPose(avatar,0)==0 && !v.layers[2].refs,"map reset removes movement override");
    *reinterpret_cast<void***>(avatar)=nullptr;
}
void VisualTests() {
    auto& v=visuals;
    void* table[0x114/4]{};
    table[1]=EffectAdd; table[2]=EffectRelease; table[0x58/4]=FieldTime;
    table[0x90/4]=MoveStub; table[0x110/4]=AnimateStub; table[0xd8/4]=FlipStub;
    for(auto* obj:{&v.parent,&v.motion.foot,&v.center,&v.overlay,&v.layers[0],&v.layers[1],&v.layers[2]}) obj->vtable=table;
    *reinterpret_cast<void**>(v.mob+0x120)=&v.center;
    *reinterpret_cast<void**>(v.user+0x1150)=&v.overlay;
    *reinterpret_cast<void**>(v.user+0x11a4)=&v.motion.foot;
    for (DWORD p:{0xbebf6c,0xbebfa4,0xbe7b38,0xbebfa8}) *reinterpret_cast<void**>(Native(p))=&v;
    Jump(0x441ae8,FindVisualMob); Jump(0x9716ed,FindVisualUser); Jump(0x436ce9,TileStub); Jump(0x439750,EffectStub);
    Jump(0x43e86f,LayerStub);
    DualBlade::detail::vectorFactory=MakeVector;
    unsigned char raid[]={0,0,0,0,0x19,0x10,1,3,0xd4,0xfe,6,0xff,0xf4,1,0x5e,1};
    unsigned char shot[]={0,0,0,0,0x19,0x10,1,4,90,0,100,0,246,255,23,0,0xb0,4};
    unsigned char fuse[]={0,0,0,0,0x19,0x10,1,5,41,0,0,0};
    unsigned char burst[]={0,0,0,0,0x19,0x10,1,6,246,255,23,0,2,41,0,0,0,42,0,0,0};
    unsigned char aura[]={0,0,0,0,0x19,0x10,1,7,92,0,0,0,1,0x60,0xea,0xd0,7};
    unsigned char flash[]={0,0,0,0,0x19,0x10,1,8,90,0,100,0,246,255,23,0,10};
    unsigned char chain[]={0,0,0,0,0x19,0x10,1,9,90,0,100,0,180,0,100,0,92,0,0,0};
    unsigned char land[]={0,0,0,0,0x19,0x10,1,10,92,0,0,0};
    Reset();
    Require(HandlePacket(raid,sizeof raid) && !v.tiles,"ignore pre-login event");
    Current().identity.character=91; Current().identity.job=112;
    v.setId(92);
    auto truncate=[](auto& packet) {
        for(unsigned n=8;n<sizeof packet;++n) Require(HandlePacket(packet,n),"consume truncated effect");
    };
    truncate(raid); truncate(shot); truncate(fuse); truncate(burst); truncate(aura); truncate(flash); truncate(chain); truncate(land);
    UpdateEffects(GetTickCount());
    Require(!v.tiles && !v.fuses && !v.shots && !v.bursts && !v.loads && !v.balls && !v.chains,"never render partial payloads");
    v.duration=240;
    HandlePacket(raid,sizeof raid); HandlePacket(shot,sizeof shot);
    Require(v.tiles==1 && v.startX==90 && v.startY==32 && v.endX==-10 && v.endY==-45 && !v.parent.refs,"non-blade sees raid and left throw");
    shot[12]=120;shot[13]=0;shot[16]=shot[17]=0;
    HandlePacket(shot,sizeof shot);
    Require(v.startX==-47 && v.endX==-17 && v.shots==2 && !v.parent.refs,"right throw");
    v.failMove=true; HandlePacket(shot,sizeof shot); v.failMove=false;
    v.failFactory=true; HandlePacket(shot,sizeof shot); v.failFactory=false;
    Require(v.shots==2 && !v.parent.refs,"trajectory failures release origin");
    HandlePacket(fuse,sizeof fuse); HandlePacket(burst,sizeof burst);
    Require(v.fuses==1 && v.bursts==1 && v.hits==1 && !v.center.refs,"skip missing mob and consume references");
    v.duration=90;
    HandlePacket(flash,sizeof flash); flash[16]=11; HandlePacket(flash,sizeof flash);
    flash[16]=21; HandlePacket(flash,sizeof flash); flash[16]=1;
    Require(v.balls==2 && v.startY==50 && v.endY==-9 && !v.flash && !v.highFlash,"only validated flash projectiles");
    v.duration=300;
    Jump(0x4571ab,SetChainAction); CurrentAction()=-1;
    HandlePacket(chain,sizeof chain);
    Require(CurrentAction()==AvatarActionIds::ChainPull,"spectator sees pull before normal attack broadcast");
    Require(v.chains==1 && v.links==5 && !v.impact && !v.parent.refs,"outgoing chain");
    unsigned now=GetTickCount();
    UpdateEffects(now+100);
    Require(v.flash==1 && v.highFlash==1 && !v.impact,"level 11 flash variant, no early chain");
    UpdateEffects(now+310); UpdateEffects(now+320);
    Require(v.impact==1,"one impact");
    aura[8]=91; HandlePacket(aura,sizeof aura); aura[8]=92;
    aura[12]=2; HandlePacket(aura,sizeof aura); aura[12]=1;
    UpdateEffects(GetTickCount());
    Require(!v.loads,"ignore self and malformed remote states");
    HandlePacket(aura,sizeof aura); now=GetTickCount(); UpdateEffects(now);
    Require(v.loads==3 && v.layers[0].refs && v.layers[1].refs && v.layers[2].refs,"three simultaneous loops");
    v.user[0x570]=1; HandlePacket(aura,sizeof aura); now=GetTickCount(); UpdateEffects(now);
    Require(v.loads==3 && v.flips==3,"refresh does not recreate layers");
    UpdateEffects(now+2001); UpdateEffects(now+2002);
    Require(!v.layers[2].refs && v.stops==1 && v.layers[1].refs,"one dash stop");
    UpdateEffects(now+60001);
    Require(!v.layers[1].refs && v.layers[0].refs,"owl persists until last hit");
    unsigned char leave[]={0,0,0,0,0xa1,0,92,0,0,0};
    Require(!HandlePacket(leave,sizeof leave) && !v.layers[0].refs,"despawn releases remote layer");
    HandlePacket(land,sizeof land); now=GetTickCount(); UpdateEffects(now); v.platform()=1;
    UpdateEffects(now+10); UpdateEffects(now+20);
    Require(v.landings==1 && !v.motion.foot.refs,"one landing after flight");
    HandlePacket(land,sizeof land); now=GetTickCount(); UpdateEffects(now);
    UpdateEffects(now+1400); v.platform()=0; UpdateEffects(now+1500); v.platform()=1; UpdateEffects(now+1600);
    Require(v.landings==1,"unrelated jump cannot use an expired landing");
    Require(!Current().IsBlade() && Current().identity.character==91,"event never changes viewer state");
    unsigned char cut[]={0,0,0,0,0x19,0x10,1,11,41,0,0,0};
    HandlePacket(cut,sizeof cut);
    Current().identity.job=434; v.setId(91); controller=&v.motion;
    ChainActionTests();
    truncate(cut);
    HandlePacket(cut,sizeof cut); cut[8]=42; HandlePacket(cut,sizeof cut);
    Require(v.cuts==1 && !v.center.refs,"caster-only Final Cut hit requires a live target");
    v.platform()=0;
    MoveAfterAttack(v.user,4331005,10);
    v.platform()=1;
    UpdateEffects(GetTickCount());
    Require(v.landings==2,"short local dive lands before any server reply");
    land[8]=91; HandlePacket(land,sizeof land);
    v.platform()=0; UpdateEffects(GetTickCount()); v.platform()=1; UpdateEffects(GetTickCount());
    Require(v.landings==2,"late landing echo cannot affect another jump");
    TornadoPoseTests();
    unsigned char state[]={0,0,0,0,0x19,0x10,1,1,91,0,0,0,0xb2,1,1,60,9,150,100,0,0,0,0,0,0,0,0,0,0,0};
    v.failAnimate=true;
    HandlePacket(state,sizeof state); now=GetTickCount(); UpdateEffects(now);
    Require(!v.layers[0].refs && !v.overlay.refs && !v.motion.foot.refs,"failed loop releases all references");
    v.failAnimate=false;
    UpdateEffects(now+499); Require(!v.layers[0].refs,"retry throttled");
    UpdateEffects(now+500); Require(v.layers[0].refs,"loop retry succeeds");
    state[16]=0; HandlePacket(state,sizeof state); UpdateEffects(GetTickCount());
    Require(!v.layers[0].refs,"last owl hit clears local layer");
    state[16]=9; HandlePacket(state,sizeof state); UpdateEffects(GetTickCount());
    v.duration=90; HandlePacket(flash,sizeof flash);
    unsigned char field[]={0,0,0,0,0x7d,0};
    Require(!HandlePacket(field,sizeof field) && !v.layers[0].refs,"map change clears field layers");
    UpdateEffects(GetTickCount()+120);
    Require(v.flash==1,"no late flash on next map");
    *reinterpret_cast<void**>(Native(0xbebf6c))=nullptr;
    HandlePacket(burst,sizeof burst);
    Require(v.bursts==1,"field already gone");
    Reset();
    DualBlade::detail::vectorFactory=nullptr;
}
// Mocked calls alone cannot prove how the shipped Shape2D interpolates
// overlapping moves. Exercise the real parent vector without opening the game.
int realTrajectories;
void __fastcall RealProjectile(void*,void*,const wchar_t* path,int,IUnknown* origin,int,int,void*,int) {
    using Get=HRESULT(__stdcall*)(void*,int*);
    using Set=HRESULT(__stdcall*)(void*,int);
    auto get=[&](unsigned offset) {
        int value=0;
        Require(SUCCEEDED(DreamCanvas::Method<Get>(origin,offset)(origin,&value)),"real vector property");
        return value;
    };
    const bool chain=wcsstr(path,L"4341005")!=nullptr;
    const bool flash=wcsstr(path,L"4321002")!=nullptr;
    const int duration=chain?300:flash?90:240;
    int now=get(0x58);
    auto advance=[&](int elapsed) {
        Require(SUCCEEDED(DreamCanvas::Method<Set>(origin,0x5c)(origin,now+elapsed)),"advance isolated clock");
    };
    Require(get(0x20)==90 && get(0x28)==(chain?60:flash?50:32),"real launch origin");
    advance(duration/2);
    const int midY=get(0x28);
    Require(std::abs(get(0x20)-40)<=1 && (chain?std::abs(midY-22)<=1:flash?std::abs(midY-6)<=3:
            std::abs(midY+15)<=3),"real projectile midpoint");
    advance(duration);
    Require(get(0x20)==-10 && get(0x28)==(chain?-17:flash?-9:-45),"real projectile hits target");
    origin->Release();
    ++realTrajectories;
}
void __fastcall RealPath(void* self,void* r,const wchar_t* path,int flip,IUnknown* origin,int x,int y,void* layer,int z) {
    if (origin) RealProjectile(self,r,path,flip,origin,x,y,layer,z);
}
void ShapeTests(const char* exe) {
    std::string file(exe);
    Require(SetDllDirectoryA(file.substr(0,file.find_last_of("\\/")).c_str()),"client library path");
    auto pc=LoadLibraryW(L"PCOM.dll");
    Require(pc && SUCCEEDED(reinterpret_cast<HRESULT(__cdecl*)()>(GetProcAddress(pc,"PcInitModule"))()),"PCOM");
    std::atexit([]{reinterpret_cast<void(__cdecl*)()>(GetProcAddress(GetModuleHandleW(L"PCOM.dll"),"PcTermModule"))();});
    DualBlade::detail::vectorFactory=reinterpret_cast<DreamCanvas::Factory>(GetProcAddress(pc,"PcCreateObject"));
    Jump(0x439750,RealPath);
    *reinterpret_cast<void**>(Native(0xbebf6c))=&visuals;
    Current().identity.character=91;
    unsigned char event[]={0,0,0,0,0x19,0x10,1,4,90,0,100,0,246,255,23,0,0xb0,4,0,0};
    HandlePacket(event,18);
    event[7]=8; event[16]=11; HandlePacket(event,17);
    event[7]=9; event[16]=91; event[17]=0; HandlePacket(event,sizeof event);
    Require(realTrajectories==3,"bomb, flash and chain use real PCOM trajectories");
    Reset();
    DualBlade::detail::vectorFactory=nullptr;
}
void PacketTests() {
    Reset();
    unsigned char login[] = {0,0,0,0,0x19,0x10,1,0,1};
    Require(HandlePacket(login,sizeof(login)) && CreateEnabled(), "creation enable");
    login[8]=0; HandlePacket(login,sizeof(login));
    Require(!CreateEnabled(),"creation disable");
    unsigned char native[89]{}; native[4]=0x7d; native[11]=1;
    std::memset(native+26,0xff,8);
    native[35]=91; native[87]=0xb2; native[88]=1;
    Require(!HandlePacket(native,sizeof(native)) && Current().identity.job==434,"native login");
    unsigned char state[]={0,0,0,0,0x19,0x10,1,1,91,0,0,0,0xb2,1,1,60,9,150,200,0,35,250,0,2,20,0xe8,3,0,0,1,
                           0xe8,3,0,0,0xd0,7,0,0};
    Require(HandlePacket(state,sizeof(state)) && Current().mirror==60 && Current().tornadoLevel==20,"state");
    constexpr unsigned start = 0xfffffe00u;
    auto& local = Current();
    bool applied = false;
    Require(local.Receive(state,sizeof(state),start,&applied) && applied,"timed snapshot");
    local.ExpireTimed(start+999u);
    Require(local.finalPercent==200 && local.thornsRate==35,"last active tick");
    local.ExpireTimed(start+1000u);
    Require(local.finalPercent==100 && local.thornsRate==35 && local.thornsDamage==250,"independent expiration");
    local.ExpireTimed(start+2000u);
    Require(!local.thornsRate && !local.thornsDamage && !local.thornsMs,"thorns expire across rollover");
    Require(local.Receive(state,sizeof(state)-1,0,&applied) && !applied, "truncated snapshot cannot redraw visuals");
    local.Receive(state,30,0);
    Require(!local.thornsRate && local.finalPercent==100,"reject truncated remaining times");
    state[36]=2;
    local.Receive(state,sizeof(state),0);
    Require(!local.thornsRate && local.finalPercent==100,"reject excessive duration");
    state[36]=0;
    Require(HandlePacket(state,sizeof(state)) && local.thornsRate==35,"reapply timed snapshot");
    unsigned char plain[30]{};
    std::memcpy(plain,state,sizeof(plain));
    plain[18]=100; plain[20]=plain[21]=plain[29]=0;
    Require(HandlePacket(plain,sizeof(plain)) && !local.thornsRate && !local.finalMs && !local.thornsMs &&
            local.finalPercent==100 && local.mirror==60,"untimed snapshot clears timed bonuses");
    unsigned char lift[]={0,0,0,0,0x19,0x10,1,2,91,0,0,0,0x41,0,0,0,70};
    Require(Current().Receive(lift,sizeof(lift),1000) && Current().Chase(65,2199)==70 &&
            !Current().Chase(65,2200) && !Current().Chase(64,1100),"one launched target, 1200ms");
    lift[8]=92; lift[12]=66; Current().Receive(lift,sizeof(lift),1000);
    Require(!Current().Chase(66,1100),"other character cannot grant a chase");
    state[8]=90; state[15]=0; HandlePacket(state,sizeof(state));
    Require(Current().mirror==60,"ignore stale state");
    HandlePacket(native,sizeof(native));
    Require(Current().mirror==0 && Current().finalPercent==100 && !Current().darkSight && !Current().Chase(65,1200),"re-entry clears buffs and targets");
}
}
bool Client::SwitchChinese = false;
void ClientLog::Append(Component, const char*, ...) {}
struct FakeMobTarget {
    unsigned char raw[0x254]{};
    RECT body{};
};
FakeMobTarget chainMobs[64]{};
int availableMobs = 3;
int chainPlayerX = 100, chainPlayerY = 100, rawFindCalls = 0, rawFindMax = 0;
unsigned __stdcall FakeFindMobInRect(void*, const RECT*, void** out, int maxCount,
        unsigned, unsigned, unsigned, unsigned, unsigned) {
    ++rawFindCalls; rawFindMax = maxCount;
    if (maxCount <= 0 || maxCount > 64) return 0;
    if (chainPlayerX < 0) return 0;
    const int n = maxCount < availableMobs ? maxCount : availableMobs;
    for (int i = 0; i < n; ++i) out[i] = &chainMobs[i];
    return static_cast<unsigned>(n);
}
unsigned __fastcall FakeFindMobDispatch(void* pool, void*, const RECT* rc, void** out, int maxCount,
        unsigned a4, unsigned a5, unsigned a6, unsigned a7, unsigned a8) {
    return FakeFindMobInRect(pool, rc, out, maxCount, a4, a5, a6, a7, a8);
}
int __fastcall FakeGetBodyRect(void* mob, void*, RECT* out, int absFlag) {
    Require(absFlag == 1 && out != nullptr, "absolute mob body rect");
    *out = static_cast<FakeMobTarget*>(mob)->body;
    return 1;
}
int __fastcall FakeFootX(void*, void*) { return chainPlayerX; }
int __fastcall FakeFootY(void*, void*) { return chainPlayerY; }
__declspec(naked) unsigned __stdcall CallChainGateAsm(
        DWORD gate, void* pool, int* frame, const RECT* rc, void** targetOut,
        int maxCount, unsigned specialFlag) {
    __asm {
        push ebp
        push ebx
        mov ebx, [esp+10h] // pool
        mov ebp, [esp+14h] // frame
        push 0
        push 0
        push dword ptr [esp+2ch] // specialFlag (original esp+24h + 8)
        push 0
        push 0
        push dword ptr [esp+34h] // maxCount (original esp+20h + 14h)
        push dword ptr [esp+34h] // targetOut (original esp+1ch + 18h)
        push dword ptr [esp+34h] // rc (original esp+18h + 1ch)
        mov ecx, ebx
        mov eax, dword ptr [esp+2ch] // gate (original esp+0ch + 20h)
        call eax
        pop ebx
        pop ebp
        ret 1ch
    }
}
unsigned InvokeChainGate(int skill, const RECT* rc, void** targetOut, unsigned specialFlag, int maxCount) {
    int words[48]{}, *frame = words + 40;
    frame[-0x10 / 4] = skill;
    frame[-0x18 / 4] = 0;
    auto* site = reinterpret_cast<unsigned char*>(Native(0x00951330));
    Require(site[0] == 0xE8, "0x951330 patched with call");
    const DWORD target = reinterpret_cast<DWORD>(site + 5) + *reinterpret_cast<int*>(site + 1);
    return CallChainGateAsm(target, &chainMobs[0], frame, rc, targetOut, maxCount, specialFlag);
}
void NearestChainTargetTests() {
    chainMobs[0].body = {460, 20, 540, 100}; // far, earliest in list
    chainMobs[1].body = {240, 20, 320, 100}; // middle
    chainMobs[2].body = {130, 20, 190, 100}; // nearest
    *reinterpret_cast<unsigned*>(chainMobs[2].raw + 0x250) = 777;
    unsigned char fakeUser[0x11ac]{};
    int dummyFoot = 1;
    *reinterpret_cast<void**>(fakeUser + 0x11a4) = &dummyFoot;
    *reinterpret_cast<void**>(Native(0x00BEBF98)) = fakeUser;
    Jump(0x00678476, FakeFindMobDispatch);
    Jump(0x00664559, FakeGetBodyRect);
    Jump(0x00403CB7, FakeFootX);
    Jump(0x00403CDE, FakeFootY);
    *reinterpret_cast<unsigned char*>(Native(0x00951335)) = 0xc3;

    RECT rc{100, -10, 550, 100};
    void* picked[1]{};
    rawFindCalls = 0;
    chainPlayerX = 100; chainPlayerY = 100;
    unsigned r = InvokeChainGate(4341005, &rc, picked, 777, 1);
    Require(r == 0x10001u && picked[0] == &chainMobs[2] && rawFindCalls == 1 && rawFindMax == 64,
        "4341005 selects nearest mob and preserves HIWORD flag");
    picked[0] = nullptr; rawFindCalls = 0;
    r = InvokeChainGate(4301001, &rc, picked, 777, 1);
    Require(r == 1u && picked[0] == &chainMobs[0] && rawFindCalls == 1 && rawFindMax == 1,
        "other skills stay on native FindHitMobInRect path");
    picked[0] = nullptr; chainPlayerX = -1;
    r = InvokeChainGate(4341005, &rc, picked, 777, 1);
    Require(r == 0u && picked[0] == nullptr, "empty rect returns zero");
    void* bombPicked[3]{}; rawFindCalls = 0; chainPlayerX = 100;
    r = InvokeChainGate(4341003, &rc, bombPicked, 777, 15);
    Require(r == 3u && bombPicked[0] == &chainMobs[2] && bombPicked[1] == &chainMobs[1] &&
            bombPicked[2] == &chainMobs[0] && rawFindCalls == 1 && rawFindMax == 64,
        "4341003 places nearest forward mob at out[0] while keeping all targets");
    availableMobs = 20;
    for (int i = 3; i < availableMobs; ++i) chainMobs[i].body = chainMobs[0].body;
    chainMobs[19].body = {101, 20, 125, 100};
    *reinterpret_cast<unsigned*>(chainMobs[1].raw + 0x250) = 987;
    *reinterpret_cast<unsigned*>(chainMobs[19].raw + 0x250) = 987;
    void* crowded[16]{};
    crowded[15] = &chainMobs[63];
    r = InvokeChainGate(4341003, &rc, crowded, 987, 15);
    Require(r == 0x2000fu && crowded[0] == &chainMobs[19] && crowded[1] == &chainMobs[1]
            && crowded[14] == &chainMobs[14] && crowded[15] == &chainMobs[63],
        "bomb scans past 15, counts all special hits, and preserves the caller buffer");
    for (int i=0;i<15;++i) for (int k=i+1;k<15;++k)
        Require(crowded[i] != crowded[k], "no duplicate targets in the returned sublist");
    availableMobs = 3;
}
struct LiveVec { EffectObject obj; int x, y; };
LiveVec liveVecs[64]{};
EffectObject liveLayers[64]{};
int liveVecUsed = 0, liveLayerUsed = 0, liveMobX = 240, liveMobY = 60, liveUserX = 90, liveUserY = 100;
int liveHeadLoads = 0, liveLinkLoads = 0, liveMobImpacts = 0;
HRESULT __cdecl MakeLiveVector(const wchar_t* name, const GUID* iid, void** output, void* outer) {
    Require(!wcscmp(name, L"Shape2D#Vector2D") && iid && iid->Data1 == 0xf28bd1ed && !outer, "live chain vector");
    for (int i = 0; i < 64; ++i) {
        if (!liveVecs[i].obj.refs) {
            liveVecs[i].obj = {visuals.parent.vtable, 1};
            liveVecs[i].x = liveVecs[i].y = 0;
            *output = &liveVecs[i].obj;
            ++liveVecUsed;
            return S_OK;
        }
    }
    return E_FAIL;
}
HRESULT __stdcall LiveMoveStub(void* self, int x, int y, VARIANT time, VARIANT type) {
    Require(time.vt == VT_ERROR && type.vt == VT_ERROR, "live chain immediate move");
    auto* v = reinterpret_cast<LiveVec*>(self);
    v->x = x; v->y = y;
    return S_OK;
}
int __fastcall LiveGetX(void* self, void*) {
    if (self == visuals.center.ptr()) return liveMobX;
    if (self == visuals.motion.foot.ptr()) return liveUserX;
    return reinterpret_cast<LiveVec*>(self)->x;
}
int __fastcall LiveGetY(void* self, void*) {
    if (self == visuals.center.ptr()) return liveMobY;
    if (self == visuals.motion.foot.ptr()) return liveUserY;
    return reinterpret_cast<LiveVec*>(self)->y;
}
int liveFailure = 0;
void* __cdecl LiveLayerStub(IUnknown** out, const wchar_t* path, int flip, IUnknown* origin, int, int, IUnknown*, int z, int alpha, int mode) {
    Require(flip == 1 && unsigned(z) == 0xc00614a4 && alpha == 255 && !mode, "live chain layer style");
    if (!wcscmp(path, L"Skill/434.img/skill/4341005/ball/0")) ++liveHeadLoads;
    else if (!wcscmp(path, L"Skill/434.img/skill/4341005/ball/1")) ++liveLinkLoads;
    else Require(false, "unexpected live chain layer path");
    origin->Release();
    if (liveFailure == 1 && wcsstr(path, L"ball/1")) return nullptr;
    for (int i = 0; i < 64; ++i) {
        if (!liveLayers[i].refs) {
            liveLayers[i] = {visuals.layers[0].vtable, 1};
            *out = liveLayers[i].ptr();
            ++liveLayerUsed;
            if (liveFailure == 2 && wcsstr(path, L"ball/1")) {
                // Model 0x0043E86F's unwind funclet (0x00A7A8AC -> 0x004145C6):
                // Release() runs on the return slot without zeroing *out.
                (*out)->Release();
                RaiseException(0xe0000001,0,0,nullptr);
            }
            return out;
        }
    }
    return nullptr;
}
void __fastcall LiveEffectStub(void* self, void*, const wchar_t* path, int flip, IUnknown* origin, int, int, void*, int) {
    Require(flip == 1 && self == &visuals && origin == visuals.center.ptr() && !wcscmp(path, L"Skill/434.img/skill/4341005/ball/2"),
        "live chain impact attaches to mob center");
    origin->Release();
    ++liveMobImpacts;
}
void LiveChainVisualTests() {
    auto& v = visuals;
    void* liveTable[0x114 / 4]{};
    liveTable[1] = EffectAdd;
    liveTable[2] = EffectRelease;
    liveTable[0x58 / 4] = FieldTime;
    liveTable[0x90 / 4] = reinterpret_cast<void*>(LiveMoveStub);
    liveTable[0x110 / 4] = AnimateStub;
    liveTable[0xd8 / 4] = FlipStub;
    for (auto* obj : {&v.parent, &v.motion.foot, &v.center, &v.overlay, &v.layers[0], &v.layers[1], &v.layers[2]})
        obj->vtable = liveTable;
    auto savedFactory = DualBlade::detail::vectorFactory;
    auto savedClock = DualBlade::detail::effectTime;
    DualBlade::detail::vectorFactory = MakeLiveVector;
    DualBlade::detail::effectTime = ReadChainClock;
    Jump(0x0043E86F, LiveLayerStub);
    Jump(0x00439750, LiveEffectStub);
    Jump(0x00403CB7, LiveGetX);
    Jump(0x00403CDE, LiveGetY);
    *reinterpret_cast<void**>(v.mob + 0x120) = v.center.ptr();
    v.center.refs = 1; v.motion.foot.refs = 1;
    Current().identity.character = 91;
    v.setId(92);
    liveMobX = 240; liveMobY = 60; liveUserX = 90; liveUserY = 100;
    liveHeadLoads = liveLinkLoads = liveMobImpacts = 0;
    auto liveRefs = []() {
        int n = 0;
        for (auto& lv : liveVecs) n += lv.obj.refs;
        for (auto& ll : liveLayers) n += ll.refs;
        return n;
    };
    unsigned char pkt[] = {0,0,0,0,0x19,0x10,1,9,90,0,100,0,240,0,100,0,92,0,0,0,41,0,0,0};
    HandlePacket(pkt, sizeof pkt);
    Require(liveHeadLoads == 1 && !liveLinkLoads && !liveMobImpacts, "live chain starts with head only");
    UpdateEffects(chainClock + 150);
    const int linksAt150 = liveRefs();
    Require(linksAt150 > 2, "live chain extends links behind claw head");
    UpdateEffects(chainClock + 300);
    Require(liveMobImpacts == 1, "ball/2 attaches to moving mob at 300 ms");
    const int linksAt300 = liveRefs();
    liveMobX = 146; // mob pulled close to player
    UpdateEffects(chainClock + 480);
    const int linksAt480 = liveRefs();
    Require(linksAt480 < linksAt300 && linksAt480 > 0, "live chain retracts and frees links as mob approaches");
    UpdateEffects(chainClock + 660);
    Require(liveRefs() == 0, "all live chain layers and vectors released at landing");
    Require(v.center.refs == 1 && v.motion.foot.refs == 1, "live chain never leaks actor or mob vectors");
    liveMobX = 240;
    liveFailure = 1;
    HandlePacket(pkt, sizeof pkt);
    UpdateEffects(chainClock + 150);
    const int failedLoads = liveLinkLoads;
    UpdateEffects(chainClock + 151);
    Require(liveLinkLoads == failedLoads && liveRefs() == 2, "missing link is throttled and owns no vector");
    liveFailure = 2;
    UpdateEffects(chainClock + 240);
    Require(liveLinkLoads == failedLoads + 1 && liveRefs() == 0, "loader exception frees pending layer and vector");
    liveFailure = 0;
    DualBlade::detail::vectorFactory = savedFactory;
    DualBlade::detail::effectTime = savedClock;
    v.center.refs = 0; v.motion.foot.refs = 0;
    ClearEffects();
}
int main(int argc, char** argv) {
    Require(argc==2,"v83 image path");
    CheckNative(static_cast<HMODULE>(LoadImage(argv[1])));
    PuppetPlacementTests();
    PuppetAggroTests();
    PuppetAttackTests();
    AdditionalGates();
    ChargeGaugeTests();
    SkillTree();
    ChainBoxTests();
    DisplayTests();
    MeleeTests();
    PacketTests();
    EquipmentLabels();
    VisualTests();
    ShapeTests(argv[1]);
    EffectLevelTests();
    NearestChainTargetTests();
    LiveChainVisualTests();
    std::puts("Dual Blade v83 native gates, packet bounds, legacy jobs, offhand and mirror tests passed.");
    return 0;
}
