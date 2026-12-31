#include "stdafx.h"
#include "MobDamageFixture.h"
#include <oleauto.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "gdi32.lib")
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "ClientLog.h"
static const wchar_t* traceDir = L"";
static std::string trace;
namespace ClientLog {
const wchar_t* Directory() { return traceDir; }
void Append(Component, const char*, ...) {}
HANDLE Open(Component) { return CreateEventW(nullptr, FALSE, FALSE, nullptr); }
void Write(HANDLE, const char* line) { trace += line; }
}
static DWORD g_time = 0;
static DWORD TestTickCount() { return g_time; }
#define GetTickCount TestTickCount
#include "DamageSyncUnderTest.h"
int Client::m_nGameHeight = 720;
namespace EvanPursuit { unsigned ActiveTarget(unsigned) { return 0; } }

static void Require(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
static Position g_positions[] = {{101, 1000}, {202, 1000}};
static TestMob g_mobs[2];
static unsigned char g_displayer[0x200];
static bool g_lookupAvailable = true;
static int g_positionReads = 0;
static int g_spacing = 30;
struct Displayed { int damage, line, critical; DWORD time; int x, y; };
static std::vector<Displayed> g_displayed;
static void* __fastcall FindMobStub(void*, void*, int oid) {
    return g_lookupAvailable && oid >= 1 && oid <= 2 ? &g_mobs[oid - 1] : nullptr;
}
static int __fastcall GetXStub(void* ptr, void*) { ++g_positionReads; return static_cast<Position*>(ptr)->x; }
static int __fastcall GetYStub(void* ptr, void*) { ++g_positionReads; return static_cast<Position*>(ptr)->y; }
static void __fastcall ShowNumberStub(void* ptr, void*, int x, int y, int damage, int type, int critical) {
    Require(ptr == g_displayer && type == 0, "native number ABI, displayer and mob damage type");
    g_displayed.push_back({damage, (985 - y) / g_spacing, critical, g_time, x, y});
}
static void __fastcall ShowMissStub(void* ptr, void*, int x, int y, int type) {
    Require(ptr == g_displayer && type == 0, "native MISS ABI and damage type");
    g_displayed.push_back({0, (985 - y) / g_spacing, 0, g_time, x, y});
}
static void Jump(DWORD address, void* target) {
    auto* code = reinterpret_cast<unsigned char*>(address);
    code[0] = 0xE9;
    *reinterpret_cast<DWORD*>(code + 1) = reinterpret_cast<DWORD>(target) - address - 5;
    FlushInstructionCache(GetCurrentProcess(), code, 5);
}
static bool ShouldSuppressBossVenomLocalDamage(void*, int) { return false; }
static void g_ShowMobDamage(void* ptr, void*, int damage, int line, int critical, int compact) {
    auto* position = static_cast<TestMob*>(ptr)->position;
    Require(position != nullptr, "native immediate draw owns a live position");
    g_displayed.push_back({damage, line, critical, g_time, position->x, position->y - 15 - line * (compact ? 15 : 30)});
}
namespace EvanAttackDiagnostics { static void RenderCall(void*, int, int, int, bool) {} }
namespace HurricaneDamageSync { static bool ShouldSuppressLocalDamage(void*, int) { return false; } }

static bool g_renderingServerMobDamage = false, weak = false;
namespace AbsoluteDefenseSync { bool ShouldSuppressLocalDamage(void*) { return weak; } }
namespace IntegratedFinalAttack { static bool TakeAdditionalDisplayedDamage(void*, int, int, int&) { return false; } }
namespace SnipeDamageSync { static bool TryResolveLocalDamage(void*, int, int&, bool&) { return false; } }
#include "ShadowPartnerDamageSync.h"
namespace ShadowPartnerDamageSync {
LocalResult ResolveAtNativeImpact(void*, int, int, int, int&, bool&) { return LocalResult::Unchanged; }
}
#include "DamageHooksUnderTest.h"

static void PutInt(std::vector<unsigned char>& bytes, size_t offset, int value) {
    memcpy(bytes.data() + offset, &value, sizeof(value));
}
static void Impact(int oid, int damage, int line, int critical = 0, int compact = 0) {
    ShowMobDamage_Hook(&g_mobs[oid - 1], nullptr, damage, line, critical, compact);
}
static void Frame(DWORD time) { g_time = time; UpdateChain(g_time); }
static void Resources(bool normal, bool critical) {
    for (int offset : {0x170, 0x174}) *reinterpret_cast<int*>(g_displayer + offset) = normal ? 1 : 0;
    for (int offset : {0x188, 0x18C}) *reinterpret_cast<int*>(g_displayer + offset) = critical ? 1 : 0;
}
static void ResetCase() {
    MageSynergy::Reset(); g_displayed.clear(); weak = false;
    g_time = 0; g_lookupAvailable = true; g_spacing = 30; g_positionReads = 0;
    for (int i = 0; i < 2; ++i) g_mobs[i].position = &g_positions[i];
    Resources(true, true);
}
using Bytes = std::vector<unsigned char>;
using Hits = std::vector<int>;
const Hits normal{100, 0, 200}, boosted{125 | INT_MIN, 0, 250};

static Bytes Cast(int targets = 1, int actor = 0, const Hits& hits = normal) {
    int header = actor ? 26 : 25, stride = actor ? 17 : 34;
    Bytes b(header + targets * stride);
    b[actor ? 4 : 0] = actor ? 0xbc : 0x2e;
    if (actor) { PutInt(b, 6, actor); b[12] = 30; }
    b[actor ? 10 : 3] = static_cast<unsigned char>((targets << 4) | 3);
    PutInt(b, actor ? 13 : 4, 2221006);
    for (int i = 0; i < targets; ++i) {
        int offset = header + i * stride;
        PutInt(b, offset, i + 1);
        for (int j = 0; j < 3; ++j) PutInt(b, offset + (actor ? 5 : 18) + j * 4, hits[j]);
    }
    return b;
}
static void Track(const Bytes& b) { MageSynergy::TrackOutgoingAttackPacket(b.data(), b.size()); }
static void Receive(const Bytes& b) { Require(MageSynergy::HandlePacket(b.data(), b.size()), "consumed mage packet"); }
static Bytes Reply(int oid, int extra = 188, int actor = 0, const Hits& before = normal, const Hits& after = boosted) {
    Bytes b(45);
    b[4] = 0x1a; b[5] = 0x10; b[6] = 1; b[7] = 3;
    PutInt(b, 8, actor); PutInt(b, 12, oid); b[16] = 3;
    for (int i = 0; i < 3; ++i) {
        PutInt(b, 17 + 8*i, before[i] & INT_MAX);
        PutInt(b, 21 + 8*i, after[i]);
    }
    PutInt(b, 41, extra);
    return b;
}
static void Mark(int ms = 15000) {
    Bytes b(16);
    b[4] = 0x1a; b[5] = 0x10; b[6] = b[7] = 1;
    PutInt(b, 8, 1); PutInt(b, 12, ms);
    Receive(b);
}
static void HitAll(int oid = 1, const Hits& lines = normal, int compact = 0) {
    for (int j = 0; j < 3; ++j) {
        g_time += 120;
        Impact(oid, lines[j] & INT_MAX, j, lines[j] < 0, compact);
    }
}
static void CheckFour(DWORD start) {
    Require(g_displayed.size() == 4, "exactly four lines");
    const int values[] = {125, 0, 250, 188};
    for (int i = 0; i < 4; ++i) {
        auto d = g_displayed[i];
        Require(d.damage == values[i] && d.line == i && d.time == start + 120*i, "hit values, order and timing");
        Require(d.critical == (i == 0) && d.y == 985 - i*g_spacing && d.x == 101, "critical/MISS and position");
    }
}
static void Timing() {
    unsigned info[6]{0, 0, 0, 8820001};
    for (int height : {600, 720}) for (int action : {-1, 22}) {
        ResetCase();
        Client::m_nGameHeight = height;
        g_mobs[0].action = action;
        g_mobs[0].info = info;
        Mark(); Track(Cast()); Receive(Reply(1)); HitAll();
        g_mobs[0].action = -1;
        g_mobs[0].info = nullptr;
        Frame(g_time + 120);
        Require(g_displayed.size() == 4, "Pink Bean lightning includes the deferred tail");
        for (int row = 0; row < 4; ++row)
            Require(g_displayed[row].y == 985 - (action == 22 ? 105 : 30) - (height == 600 ? 15 : 30)*row,
                "Pink Bean lightning and tail have the same lift and spacing");
    }
    ResetCase();
    Track(Cast()); Frame(100);
    Require(g_displayed.empty(), "no cast-time numbers");
    HitAll();
    Require(g_displayed.size() == 3 && g_displayed[0].time == 220 && g_displayed[0].damage == 100
        && g_displayed[2].time == 460 && g_positionReads == 0, "ordinary lightning stays native");
    ResetCase();
    const Hits misses{0,0,0};
    Mark(); Track(Cast(1, 0, misses)); Receive(Reply(1, 0, 0, misses, misses)); HitAll(1, misses);
    Require(g_displayed.size() == 3 && g_displayed[0].time == 120 && g_displayed[2].time == 360, "all misses stay native");
    ResetCase();
    Mark(130); Track(Cast()); g_time = 120; Impact(1, 100, 0); Frame(130);
    Require(g_displayed.size() == 1 && g_displayed[0].damage == 100, "expired mark releases unchanged hit");
    ResetCase();
    Mark(); Track(Cast()); HitAll(); Frame(870); Frame(990); Frame(1110);
    Require(g_displayed.size() == 3 && g_displayed[2].damage == 200, "missing correction falls back without losing rows");
    ResetCase();
    Mark(); Track(Cast(2)); Receive(Reply(1)); Receive(Reply(2, 0)); Frame(123);
    Require(g_displayed.empty(), "server packet alone draws nothing");
    HitAll(); Frame(602); Require(g_displayed.size() == 3, "tail waits after third hit");
    Frame(603); Frame(604); CheckFour(243);
    HitAll(2); Frame(1200);
    Require(g_displayed.size() == 7 && g_displayed[4].damage == 125 && g_displayed[4].x == 202, "second marked target has three hits");
    ResetCase();
    Mark(); Track(Cast()); g_spacing = 15; HitAll(1, normal, 1);
    Require(g_displayed.empty(), "late reply holds marked hits");
    g_mobs[0].position = nullptr; g_lookupAvailable = false;
    int reads = g_positionReads;
    Receive(Reply(1)); Frame(501); Frame(501); Frame(620);
    Require(g_displayed.size() == 1, "no burst on late reply");
    Frame(621); Frame(741); Frame(861); CheckFour(501);
    Require(reads == g_positionReads, "no stale monster access");
    ResetCase();
    Track(Cast()); Track(Cast()); Receive(Reply(1)); Receive(Reply(1, 0, 0, normal, {333, 0, 444}));
    HitAll(); Frame(480); CheckFour(120); HitAll(); Frame(1000);
    Require(g_displayed.size() == 7 && g_displayed[4].damage == 333, "identical repeated attacks stay distinct");
    ResetCase();
    auto observer = Cast(1, 77, boosted);
    Track(Cast(1, 0, boosted));
    MageSynergy::BeginIncomingPacket(observer.data(), observer.size());
    HitAll(1, boosted);
    MageSynergy::EndIncomingPacket();
    Receive(Reply(1, 188, 77, boosted)); Frame(480); CheckFour(120);
    HitAll(1, boosted); Frame(1000);
    Require(g_displayed.size() == 7, "no observer tail for local cast");
    ResetCase();
    MageSynergy::BeginIncomingPacket(observer.data(), observer.size());
    MageSynergy::EndIncomingPacket();
    Receive(Reply(1, 188, 77, boosted)); HitAll(1, boosted); Frame(480); CheckFour(120);
    ResetCase();
    weak = true; Track(Cast()); HitAll();
    Receive(Reply(1, 0, 0, normal, {20,0,40})); Frame(560); Frame(900); Frame(900);
    Require(g_displayed.size() == 2 && g_displayed[0].damage == 20, "weakened magic immunity and frame stall");
    Frame(1020); Require(g_displayed.size() == 3 && g_displayed[2].damage == 40, "no duplicate weak hit");
    ResetCase();
    auto truncated = Reply(1); truncated.pop_back();
    Track(Cast()); Receive(truncated); Receive(Reply(1, 188, 0, {100, 0, 199})); HitAll(); Frame(1000);
    Require(g_displayed.size() == 3 && g_displayed[0].damage == 100, "truncated and unrelated replies ignored");
    ResetCase();
    Mark(); Track(Cast()); Receive(Reply(1)); HitAll(); MageSynergy::Reset(); Frame(800);
    Require(g_displayed.size() == 3 && g_rows.empty(), "field reset removes tail and mark");
    ResetCase();
    Mark(); Track(Cast()); Receive(Reply(1)); Frame(2600); HitAll();
    Require(g_displayed.size() == 3 && g_displayed[0].damage == 100, "expired state cannot replace later hits");
    ResetCase();
    g_time = 0xfffffff0; Mark(); Track(Cast()); Receive(Reply(1)); HitAll(); Frame(464); CheckFour(104);
    Require(Marked(1, 464), "timer wraparound");
    Mark(3000); Require(Marked(1, 3463) && !Marked(1, 3464), "refresh and expiry");
    Bytes kill(10); kill[4] = 0xed; PutInt(kill, 6, 1);
    Require(!MageSynergy::HandlePacket(kill.data(), kill.size()) && g_rows.empty(), "kill clears mark and reaches native handler");
    ResetCase();
}

static unsigned __cdecl ReadTemplateStub(const void* data, unsigned) {
    return *static_cast<const unsigned*>(data);
}
static int __fastcall BodyStub(void*,void*,RECT* box,int) {
    *box = {110, 225, 230, 325};
    return 1;
}

static Bytes Snapshot(unsigned char flags, const Hits& skills) {
    Bytes b(14+skills.size()*4);
    b[4]=0x1a; b[5]=0x10; b[6]=1; b[7]=4; PutInt(b,8,1);
    b[12]=flags; b[13]=static_cast<unsigned char>(skills.size());
    for (size_t i=0; i<skills.size(); ++i) PutInt(b,14+i*4,skills[i]);
    return b;
}
static void RowTest() {
    using namespace MobStatusCanvas;
    ResetCase();
    Mark();
    Receive(Snapshot(7,{2101003}));
    auto* row = FindRow(1,false);
    auto layout = VisibleRow(*row,0,2);
    Require(layout.cells == 4 && layout.width() == 83 && layout.corners == 0
        && layout.ids[0]==Poison && layout.ids[1]==Imprint && layout.ids[2]==Frost
        && layout.ids[3]==2101003,"fixed status ordering, no false ownership");
    Bytes mine(16); mine[4]=0x1a;mine[5]=0x10;mine[6]=1;mine[7]=5;
    PutInt(mine,8,1); PutInt(mine,12,8000); Receive(mine);
    Require(VisibleRow(*row,7999,1).corners == 3 && VisibleRow(*row,8000,1).corners == 2,"independent personal timers");
    Receive(Snapshot(7,{2101003,2201004,2211004}));
    layout=VisibleRow(*row,100,1);
    Require(layout.ids[3]==0 && layout.more==3 && layout.corners==3,"three hidden, own poison retained");
    auto bad=Snapshot(0,{2101003}); bad.pop_back(); Receive(bad); Receive(Snapshot(7,{1,1}));
    Require(VisibleRow(*row,100,1)==layout,"invalid snapshots leave display untouched");
    Receive(Snapshot(3,{}));
    Require(VisibleRow(*row,100,1).corners==2 && !row->ownPoison.active(100),"other poison removes private corner");
    UpsertFrostMark(0,0,100);
    Require(VisibleRow(*row,100,2).cells==2,"clear private frost only");
    Mark(); Receive(Snapshot(0,{}));
    Require(VisibleRow(*row,100,1).ids[0]==Frost && VisibleRow(*row,15000,1).cells==0,"public removal preserves private mark");
    MageSynergy::Update(15000);
    Require(g_rows.empty(),"expired rows are freed");
    Jump(0x30664559, BodyStub);
    unsigned char mob[0x190]{}, info[0x20]{};
    *reinterpret_cast<void**>(mob+0x188)=info;
    *reinterpret_cast<void**>(mob+0x120)=g_positions;
    for (int base : {8800000,8800100}) for (int i=0; i<=11; ++i) {
        *reinterpret_cast<unsigned*>(info+12)=base+i;
        Anchor at{};
        Require(ReadStatusAnchor(mob,62,at),"valid status anchor");
        if (i>=3 && i<=10)
            Require(at.origin==g_positions && at.x==-31 && at.y==-10,"all eight arms use palm-relative placement");
        else Require(!at.origin && at.x==139 && at.y==171,"clear HP and monster buffs without moving sideways");
    }
    for (int width : {20,41,62,83}) {
        *reinterpret_cast<unsigned*>(info+12)=8190003;
        Anchor at{};
        Require(ReadStatusAnchor(mob,width,at) && !at.origin && at.x==(340-width)/2 && at.y+Size==191,
            "one through four debuffs stay centered in their own lane");
    }
    ResetCase();
}

static unsigned char iceMob[0x540]{}, icePosition[0x200]{}, iceInfo[0x20]{};
static double __cdecl CoordStub(const void* p, unsigned) { return *static_cast<const double*>(p); }
static void* LookupIce(unsigned oid) { return oid == 1 ? iceMob : nullptr; }
struct TestLayer { void** methods; DWORD color; };
static HRESULT __stdcall GetTestColor(void* layer, DWORD* color) {
    *color=static_cast<TestLayer*>(layer)->color;
    return S_OK;
}
static unsigned char fireMobs[3][0x540]{}, firePositions[3][0x200]{}, fireInfo[3][0x20]{};
static void* LookupFire(unsigned oid) { return oid>=1 && oid<=3 ? fireMobs[oid-1] : nullptr; }
static void FireDiagnosticsTest() {
    namespace diag = IceFreezeDiagnostics;
    void* methods[0xdc/sizeof(void*)+1]{};
    methods[0xdc/sizeof(void*)]=reinterpret_cast<void*>(&GetTestColor);
    TestLayer layers[]={{methods,0xffffa0a0},{methods,0xffffffff},{methods,0xffffa0a0}};
    auto native=[](const Bytes& b) {
        auto copy=b;
        Require(!MageSynergy::HandlePacket(copy.data(),copy.size()) && b==copy,"fire trace leaves native packet alone");
    };
    g_time=1000;
    for (int i=0; i<3; ++i) {
        auto* mob=fireMobs[i];
        *reinterpret_cast<void**>(mob+0x188)=fireInfo[i];
        *reinterpret_cast<unsigned*>(fireInfo[i]+12)=i==1 ? 8190004 : 8190003;
        *reinterpret_cast<void**>(mob+0x118)=firePositions[i]+12;
        *reinterpret_cast<double*>(firePositions[i]+0x20)=250+i*100;
        *reinterpret_cast<TestLayer**>(mob+0x4c0)=&layers[i];
        *reinterpret_cast<int*>(mob+0x240)=i==1 ? 0 : 1;
        *reinterpret_cast<int*>(mob+0x244)=i==1 ? 0 : 2121003;
        *reinterpret_cast<int*>(mob+0x274)=i==2 ? 0 : 20;
        *reinterpret_cast<int*>(mob+0x280)=i==2 ? 0 : 30;
        Bytes apply(39); apply[4]=0xf2; PutInt(apply,6,i+1); PutInt(apply,22,256); PutInt(apply,28,2121003);
        native(apply);
        auto row=Snapshot(0,{2121003}); PutInt(row,8,i+1); Receive(row);
    }
    diag::Sample(g_time,LookupFire);
    Bytes control(32); control[4]=0xee; control[6]=1; PutInt(control,7,2); PutInt(control,28,0x3000);
    native(control);
    Bytes move(10); move[0]=0xbc; PutInt(move,2,2); move[9]=24; Track(move);
    *reinterpret_cast<double*>(firePositions[1]+0x20)=370;
    g_time=1500; diag::Sample(g_time,LookupFire);
    Bytes cancel(30); cancel[4]=0xf3; PutInt(cancel,6,2); PutInt(cancel,22,256);
    native(cancel);
    Require(diag::Find(2) && !diag::Find(2)->wire && diag::Find(2)->row==2121003,"observe stale icon after cancel");
    auto clear=Snapshot(0,{}); PutInt(clear,8,2); Receive(clear);
    Require(!diag::Find(2) && diag::Find(1) && diag::Find(3),"clear just one target");
    MageSynergy::Reset();
    Require(trace.find("oid=1 wire=2121003 row=2121003 age=0 mob=8190003 native=1 source=2121003")!=std::string::npos &&
        trace.find("oid=2 wire=2121003 row=2121003 age=500 mob=8190004 native=0")!=std::string::npos &&
        trace.find("xy=370.0,0.0 stance=0 path=0 in=0 out=1 action=24 rgb=FFFFFF queued=0 attackUp=20 defenseUp=30")!=std::string::npos &&
        trace.find("rgb=FFA0A0 queued=0 attackUp=20 defenseUp=30")!=std::string::npos &&
        trace.find("rgb=FFA0A0 queued=0 attackUp=0 defenseUp=0")!=std::string::npos &&
        trace.find("event=control oid=2 wire=2121003 row=2121003 age=0 mask=00003000")!=std::string::npos,
        "distinguish a white mobile Fire Demon target from two red targets");
    std::puts("PASS Fire Demon observer, independent native state, color, buffs, movement and control refresh");
}
static void IceDiagnosticsTest(const wchar_t* folder) {
    namespace diag = IceFreezeDiagnostics;
    traceDir=folder;
    Bytes apply(39); apply[4]=0xf2; PutInt(apply,6,1); PutInt(apply,22,256); PutInt(apply,28,2211002);
    auto native = [](const Bytes& b) {
        Require(!MageSynergy::HandlePacket(b.data(),b.size()), "diagnosis must never consume native messages");
    };
    const std::wstring marker=std::wstring(folder)+L"\\ice-freeze.once";
    Require(GetFileAttributesW(marker.c_str())==INVALID_FILE_ATTRIBUTES,"clean test marker path");
    native(apply);
    Require(!diag::Active() && !diag::records, "diagnostic is off without local opt-in");
    diag::checked=false;
    auto f=CreateFileW(marker.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    Require(f!=INVALID_HANDLE_VALUE,"create test only marker");
    CloseHandle(f);
    Jump(0x30539338, CoordStub);
    *reinterpret_cast<void**>(iceMob+0x188)=iceInfo;
    *reinterpret_cast<unsigned*>(iceInfo+12)=8190003;
    *reinterpret_cast<void**>(iceMob+0x118)=icePosition+12;
    *reinterpret_cast<double*>(icePosition+0x20)=250;
    *reinterpret_cast<double*>(icePosition+0x38)=195;
    auto original=apply;
    for (size_t n=0;n<34;++n) native(Bytes(apply.begin(),apply.begin()+n));
    Require(!diag::records,"truncated packets ignored");
    native(apply);
    Require(apply==original && diag::Active() && GetFileAttributesW(marker.c_str())==INVALID_FILE_ATTRIBUTES,
        "one-shot observer leaves packet untouched");
    Receive(Snapshot(0,{2211002}));
    diag::Sample(1,LookupIce);
    Bytes move(10); move[0]=0xbc; PutInt(move,2,1); move[9]=24; Track(move);
    *reinterpret_cast<int*>(iceMob+0x240)=1;
    *reinterpret_cast<int*>(iceMob+0x244)=2211002;
    *reinterpret_cast<double*>(icePosition+0x20)=270;
    diag::Sample(220,LookupIce);
    Require(diag::records==3,"no per-frame trace");
    diag::Sample(800,LookupIce);
    Require(trace.find("wire=2211002 row=2211002")!=std::string::npos &&
        trace.find("mob=8190003 native=0")!=std::string::npos &&
        trace.find("native=1 source=2211002")!=std::string::npos &&
        trace.find("xy=270.0,195.0")!=std::string::npos &&
        trace.find("out=1 action=24")!=std::string::npos,"differentiate movement with/without real freeze");
    g_time=840;
    PutInt(apply,28,2221003); native(apply); Receive(Snapshot(0,{2221003}));
    auto cancel=apply; cancel[4]=0xf3; native(cancel);
    Receive(Snapshot(0,{}));
    Require(!diag::Find(1),"cancellation and row removal stop sampling");
    Receive(Snapshot(0,{2211002})); diag::Sample(900,LookupIce);
    MageSynergy::Reset();
    Require(trace.find("wire=2221003 row=2221003")!=std::string::npos &&
        trace.find("wire=0 row=2211002")!=std::string::npos && !diag::Find(1),"refresh, row-only reentry, map reset");
    FireDiagnosticsTest();
    for (int i=0;i<600;++i) native(apply);
    Require(diag::records==diag::kMaxRecords && !diag::Active(),"one session hard cap");
    std::puts("PASS one-shot freeze diagnostic, native flag, movement, refresh, expiry, row-only spawn, hard cap");
}

static void CanvasTest(const wchar_t* directory, const wchar_t* output, DreamCanvas::Factory factory) {
    using namespace MobStatusCanvas;
    ArtCache cache;
    auto load = [&](int id, const wchar_t* name) {
        std::wstring path=std::wstring(directory)+L"/"+name;
        Gdiplus::Bitmap png(path.c_str());
        Require(png.GetLastStatus()==Gdiplus::Ok,"exported icon");
        auto canvas=New(factory,L"Canvas",CanvasIID());
        int w=png.GetWidth(),h=png.GetHeight();
        Check(Method<HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT)>(canvas.p,0x2c)(canvas.p,w,h,Integer(0),Integer(2)));
        auto fill=Method<HRESULT(__stdcall*)(void*,int,int,int,int,unsigned)>(canvas.p,0x8c);
        Check(fill(canvas.p,0,0,w,h,0x00ffffff));
        for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
            Gdiplus::Color c; png.GetPixel(x,y,&c);
            if(c.GetAlpha())Check(fill(canvas.p,x,y,1,1,c.GetValue()));
        }
        cache[id]=Rasterize(id,canvas.p);
        Require(cache[id]!=Frame(id),"art differs from empty frame");
    };
    load(Poison,L"2101005/icon.png"); load(Imprint,L"22161002/0.png"); load(Frost,L"snow/hit_0_2.png");
    load(2101003,L"2101003/icon.png"); load(2201004,L"2201004/icon.png"); load(2211004,L"2211004/icon.png");
    const int ids[]={2101003,2201004,2211004};
    FILE* f=nullptr;
    Require(!_wfopen_s(&f,output,L"wb"),"open canvas samples");
    for(auto layout : {Arrange(0,ids,0,true,false,false), Arrange(3,ids,0,false,false,false),
                Arrange(3,ids,0,true,false,false), Arrange(7,ids,1,true,true,false),
                Arrange(3,ids,3,true,false,true), Arrange(0,ids,3,false,false,false)}) {
        auto canvas=Compose(factory,layout,cache);
        Require(Int(canvas.p,0x40)==layout.width() && Int(canvas.p,0x48)==Size,"variable status width");
        for(int y=0;y<Size;++y) for(int x=0;x<83;++x) {
            unsigned pixel=Pixel(canvas.p,x,y,layout.width(),Size);
            if(x%21==20 || x>=layout.width())Require(!pixel,"transparent spacing");
            if(y==17 && x%21==17 && x<layout.width())
                Require((pixel==0xffffcf29)==bool(layout.corners&(1u<<(x/21))),"private corner pixels");
            fwrite(&pixel,sizeof(pixel),1,f);
        }
    }
    fclose(f);
}

int wmain(int argc, wchar_t** argv) {
    Require(argc == 4, "client folder, snowflake and output required");
    for (DWORD base : {0x30400000u, 0x30430000u, 0x30440000u, 0x304E0000u, 0x30530000u, 0x30660000u, 0x30BE0000u}) {
        Require(VirtualAlloc(reinterpret_cast<void*>(base), 0x10000, MEM_RESERVE | MEM_COMMIT,
            PAGE_EXECUTE_READWRITE) == reinterpret_cast<void*>(base), "reserve native stubs");
    }
    *reinterpret_cast<void**>(0x30BEBFA4) = g_mobs;
    *reinterpret_cast<void**>(0x30BEBF6C) = g_displayer;
    Jump(0x30441AE8, FindMobStub); Jump(0x30403CB7, GetXStub); Jump(0x30403CDE, GetYStub);
    Jump(0x30437D0F, ShowNumberStub); Jump(0x30438A21, ShowMissStub);


    Jump(0x304E8152, ReadTemplateStub);
    Timing();
    RowTest();
    IceDiagnosticsTest(argv[2]);
    std::puts("PASS native lightning, replies, ordered fourth line, delayed, death, casts, targets, observers, immunity, wraparound, reset");
    SetDllDirectoryW(argv[1]);
    auto module = LoadLibraryW(L"PCOM.dll");
    Require(module && SUCCEEDED(reinterpret_cast<HRESULT(__cdecl*)()>(GetProcAddress(module, "PcInitModule"))()), "PCOM startup");
    std::atexit([]{ reinterpret_cast<void(__cdecl*)()>(GetProcAddress(GetModuleHandleW(L"PCOM.dll"), "PcTermModule"))(); });
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    Require(Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok, "PNG decoder");
    CanvasTest(argv[2], argv[3], reinterpret_cast<DreamCanvas::Factory>(GetProcAddress(module, "PcCreateObject")));
    Gdiplus::GdiplusShutdown(token);
    std::puts("PASS real Canvas.dll status cells, private corners, old skill art, overflow and Zakum palm anchors");
}
