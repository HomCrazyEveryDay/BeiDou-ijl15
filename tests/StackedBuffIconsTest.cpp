#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "../ezorsia/DualBladeState.h"

ULONGLONG g_now = 5000;
DWORD TestTickCount() { return static_cast<DWORD>(g_now); }
#define GetTickCount TestTickCount

namespace CouponState {
#include "CouponStateUnderTest.h"
}
namespace BuffCountdown {
void Reset() { CouponState::g_couponTimes.clear(); CouponState::g_hasCouponSnapshot = false; }
unsigned updates = 0, payloadSize = 0;
bool UpdateCoupons(const unsigned char* data, unsigned size) {
    ++updates; payloadSize = size;
    return CouponState::ReadCouponSnapshot(data, size, g_now);
}
bool ShouldRemoveCouponIcon(int nativeType, int iconId) {
    return CouponState::CouponIconExpiredOrAbsent(nativeType, iconId, g_now);
}
}

namespace {
void __fastcall TestNativeAddIcon(DWORD, void*, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD);
#include "BuffIconTypes.h"

void Require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

DWORD g_context[0x3000 / sizeof(DWORD)]{};
DWORD TestView() { return reinterpret_cast<DWORD>(g_context) + kTemporaryStatViewContextOffset; }
DWORD& Word(DWORD address) { return *reinterpret_cast<DWORD*>(address); }
struct TestNode {
    DWORD unused0, nextRaw, unused2, unused3, nodeData, entryPtr;
    DWORD entry[16];
};
std::vector<TestNode*> g_nodes;
bool g_canAdd = true;
bool g_canRemove = true;
int g_draws = 0;

void DebugLog(const char*, ...) {}
void __fastcall TestNativeDraw(DWORD view, void*) {
    Require(view == TestView(), "draw uses the context-owned buff bar");
    ++g_draws;
}
void __fastcall NativeDrawHook(DWORD, void*);
void DrawNativeTemporaryStatView(DWORD view) { NativeDrawHook(view, nullptr); }

void SetNativeAddIconStringDedupDisabled(bool disabled) { g_addIconStringDedupDisabled = disabled; }

void __fastcall TestNativeAddIcon(DWORD view, void*, int type, int id, int duration,
    DWORD mask0, DWORD mask1, DWORD mask2, DWORD mask3, DWORD unknown) {
    Require(view == TestView(), "add uses the context-owned buff bar");
    Require(!(mask0 | mask1 | mask2 | mask3 | unknown),
        "production x86 bridge passes no secondary-stat bits to independent icons");
    Require(g_callingVirtualAddIcon && g_addIconStringDedupDisabled,
        "production bridge isolates its native add from ordinary buff deduplication");
    if (!g_canAdd) { RaiseException(0xE0000001, 0, 0, nullptr); return; }
    auto* node = new TestNode{};
    const DWORD oldHead = Word(view + kTemporaryStatViewListHeadOffset);
    node->nextRaw = oldHead ? oldHead - 0x10 : 0;
    node->entryPtr = reinterpret_cast<DWORD>(node->entry);
    node->entry[0x1C / 4] = type;
    node->entry[0x20 / 4] = id;
    node->entry[0x38 / 4] = duration;
    Word(view + kTemporaryStatViewListHeadOffset) = reinterpret_cast<DWORD>(&node->nodeData);
    ++Word(view + kTemporaryStatViewListCountOffset);
    g_nodes.push_back(node);
    DrawNativeTemporaryStatView(view);
}
bool TryRemoveNativeNode(DWORD view, DWORD node) {
    if (!g_canRemove) return false;
    DWORD* link = reinterpret_cast<DWORD*>(view + kTemporaryStatViewListHeadOffset);
    DWORD current = *link;
    while (current) {
        const DWORD rawNext = Word(current - 0x0C);
        if (current == node) {
            *link = link == reinterpret_cast<DWORD*>(view + kTemporaryStatViewListHeadOffset)
                ? (rawNext ? rawNext + 0x10 : 0) : rawNext;
            --Word(view + kTemporaryStatViewListCountOffset);
            return true;
        }
        link = reinterpret_cast<DWORD*>(current - 0x0C);
        current = rawNext ? rawNext + 0x10 : 0;
    }
    return false;
}

// Exercise production packet parsing, pointer validation, native list reconciliation,
// draw interception, x86 native-call bridge and field lifecycle; native UI calls are substituted.
#include "BuffIconsUnderTest.h"

int CountIcon(int id, int type = kNativeIconTypeSkill) {
    const auto counts = CountNativeIconsByKey(TestView());
    const auto found = counts.find(NativeIconKey(type, id));
    return found == counts.end() ? 0 : found->second;
}
void SendFocus(BYTE stacks) {
    BYTE data[] = {0, 0, 0, 0, 0x09, 0x10, stacks};
    CInPacket packet{};
    packet.Data = data;
    packet.DataLen = sizeof(data);
    Require(StackedBuffIcons::HandlePacket(&packet), "focus packet is consumed");
}
void ResetCase() {
    DualBlade::Current() = {};
    DualBlade::detail::RuntimeReady().store(false);
    for (auto* node : g_nodes) delete node;
    g_nodes.clear();
    memset(g_context, 0, sizeof(g_context));
    Word(kWvsContextPtr) = reinterpret_cast<DWORD>(g_context);
    Word(TestView()) = kTemporaryStatViewVtable;
    Word(TestView() + 4) = kTemporaryStatViewListVtable;
    g_virtualNativeNodes.clear();
    g_icons.clear();
    g_canAdd = true;
    g_canRemove = true;
    g_draws = 0;
    g_now = 5000;
    g_syncingNativeIcons = false;
    g_lastNativeSyncAttempt = 0;
    g_lastCouponPruneAttempt = 0;
    StackedBuffIcons::OnFieldInit();
}

void TestEnrageCountdownOnNativeRebuild() {
    constexpr int enrage = 1121010;
    ResetCase();
    g_now = 0xfffffff0ULL;
    StackedBuffIcons::OnFieldUpdate();
    // Rage carries the total attack. Enrage has 120s left at the last snapshot.
    TryCallNativeAddIcon(TestView(), kNativeIconTypeSkill, 1101006, 240000);
    ReplaceIcons({{enrage, enrage, true, 120000, 240000, TestTickCount()}});
    Require(CountIcon(enrage) == 1, "Enrage is present beside Rage");

    // A native stat update removes the zero-mask supplemental icon and redraws.
    for (int elapsed : {1000, 30000, 119999, 120000}) {
        g_now = 0xfffffff0ULL + elapsed;
        const auto nodes = SnapshotNativeIconNodes(TestView(), kNativeIconTypeSkill, enrage);
        Require(nodes.size() == 1 && TryRemoveNativeNode(TestView(), *nodes.begin()), "remove old Enrage");
        NativeDrawHook(TestView(), nullptr);
        if (elapsed < 120000) {
            Require(CountIcon(enrage) == 1 && g_nodes.back()->entry[0x38 / 4] == 120000 - elapsed,
                "rebuilding Enrage preserves the deadline across repeated draws and tick rollover");
        } else {
            Require(!CountIcon(enrage), "expired Enrage is never restored");
        }
        Require(CountIcon(1101006) == 1, "Rage remains intact");
    }
}

void TestMapTransition() {
    ResetCase();
    StackedBuffIcons::OnFieldUpdate();
    // An earlier native buff draw establishes the view, then maps change without
    // native buff packets. This matches the missing-icon client log.
    TryCallNativeAddIcon(TestView(), kNativeIconTypeSkill, 3121002, 60000);
    StackedBuffIcons::OnFieldInit();
    StackedBuffIcons::OnFieldDispose();
    StackedBuffIcons::OnFieldUpdate();
    SendFocus(1);
    Require(CountIcon(kBowExpert) == 1, "focus appears after a map change without another native buff");
    for (BYTE stacks = 2; stacks <= 5; ++stacks) SendFocus(stacks);
    Require(CountIcon(kBowExpert) == 1 && g_hurricaneFocusStacks == 5,
        "stack updates reuse one icon and expose the latest stack value");
    Require(g_currentTemporaryStatView == TestView(), "synthetic draws retain the native view");
    StackedBuffIcons::OnFieldInit();
    StackedBuffIcons::OnFieldDispose();
    Require(!g_fieldActive && !g_currentTemporaryStatView, "map transition clears the native view");
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(kBowExpert) == 0 && CountIcon(3121002) == 1,
        "map reset removes owned focus while preserving an ordinary native buff");
    SendFocus(1);
    SendFocus(0);
    Require(CountIcon(kBowExpert) == 0 && g_hurricaneFocusStacks == 0,
        "zero stacks remove the icon after rebuilding it in the next map");
}

void TestFirstLoginAndDeferredSync() {
    ResetCase();
    SendFocus(3);
    Require(CountIcon(kBowExpert) == 0 && g_nativeSyncPending, "packets before field activation are deferred");
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(kBowExpert) == 1 && g_hurricaneFocusStacks == 3,
        "first login displays focus even if no ordinary buff was ever cast");
    SendFocus(6);
    Require(g_hurricaneFocusStacks == 3, "invalid stack count is ignored");

    ResetCase();
    Word(kWvsContextPtr) = 0;
    StackedBuffIcons::OnFieldUpdate();
    SendFocus(2);
    Require(CountIcon(kBowExpert) == 0 && g_nativeSyncPending, "absent context defers focus");
    Word(kWvsContextPtr) = reinterpret_cast<DWORD>(g_context);
    Word(TestView() + 4) = 0;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(kBowExpert) == 0, "partially initialized native view is rejected");
    Word(TestView() + 4) = kTemporaryStatViewListVtable;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(kBowExpert) == 1 && !g_nativeSyncPending,
        "deferred focus retries when the native view becomes usable");

    ResetCase();
    StackedBuffIcons::OnFieldUpdate();
    g_canAdd = false;
    SendFocus(1);
    Require(g_nativeSyncPending && CountIcon(kBowExpert) == 0, "failed native add remains pending");
    g_canAdd = true;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(kBowExpert) == 0, "native add retries are rate limited");
    g_now += kNativeSyncRetryInterval;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(kBowExpert) == 1, "failed native add recovers without another stack packet");
    const int draws = g_draws;
    g_now += 1000;
    StackedBuffIcons::OnFieldUpdate();
    Require(g_draws == draws, "steady state does not rebuild the buff bar every frame");
}

void TestRelogSnapshotAndCouponDispatch() {
    ResetCase();
    StackedBuffIcons::OnFieldUpdate();
    StackedBuffIcon old{};
    old.sourceId = old.iconId = 3121002;
    old.skill = true;
    old.leftDuration = old.duration = 60000;
    old.receivedAt = g_now;
    ReplaceIcons({old});
    Require(CountIcon(old.iconId) == 1, "previous session has a supplemental icon");
    StackedBuffIcons::OnFieldDispose();
    StackedBuffIcons::OnFieldInit();

    BYTE data[] = {0, 0, 0, 0, BYTE(kOpcodeUpdateStackedBuffIcons),
        BYTE(kOpcodeUpdateStackedBuffIcons >> 8), BYTE(kStackedBuffIconPacketMagic), BYTE(kStackedBuffIconPacketMagic >> 8), 0, 0};
    CInPacket packet{};
    packet.Data = data;
    packet.DataLen = sizeof(data);
    Require(StackedBuffIcons::HandlePacket(&packet), "empty login snapshot is consumed");
    StackedBuffIcons::OnFieldUpdate();
    Require(g_icons.empty() && CountIcon(old.iconId) == 0,
        "empty login snapshot removes previous session supplemental icons");

    ReplaceIcons({old});
    BYTE coupon[] = {0, 0, 0, 0, 0x0a, 0x10, 0, 0};
    packet.Data = coupon;
    packet.DataLen = sizeof(coupon);
    BuffCountdown::updates = 0;
    Require(StackedBuffIcons::HandlePacket(&packet), "coupon packet must not reach native unknown-opcode handler");
    Require(BuffCountdown::updates == 1 && BuffCountdown::payloadSize == 2,
        "coupon decoder receives just the payload");
    Require(g_icons.size() == 1 && CountIcon(old.iconId) == 1,
        "coupon metadata must not overwrite ordinary supplemental icons");
    packet.DataLen = 2;
    Require(!StackedBuffIcons::HandlePacket(&packet), "short unrelated packet is ignored");
    Require(BuffCountdown::updates == 1, "short packet never reads coupon opcode past its end");
}

void SendCoupons(std::initializer_list<std::pair<int, long long>> coupons) {
    std::vector<BYTE> data(8 + 12 * coupons.size());
    data[4] = 0x0a; data[5] = 0x10;
    data[6] = static_cast<BYTE>(coupons.size());
    size_t offset = 8;
    for (const auto& coupon : coupons) {
        std::memcpy(data.data() + offset, &coupon.first, 4);
        std::memcpy(data.data() + offset + 4, &coupon.second, 8);
        offset += 12;
    }
    CInPacket packet{};
    packet.Data = data.data(); packet.DataLen = static_cast<unsigned>(data.size());
    Require(StackedBuffIcons::HandlePacket(&packet), "coupon snapshot is consumed");
}

void SendCouponIcons(std::initializer_list<std::pair<int, int>> coupons) {
    std::vector<BYTE> data(10 + 17 * coupons.size());
    data[4] = 0x02; data[5] = 0x10;
    data[6] = BYTE(kStackedBuffIconPacketMagic); data[7] = BYTE(kStackedBuffIconPacketMagic >> 8);
    data[8] = static_cast<BYTE>(coupons.size());
    size_t offset = 10;
    for (const auto& coupon : coupons) {
        const int sourceId = -coupon.first;
        const int duration = coupon.second > 0 ? coupon.second : 0x7fffffff;
        std::memcpy(data.data() + offset, &sourceId, 4);
        std::memcpy(data.data() + offset + 4, &coupon.first, 4);
        std::memcpy(data.data() + offset + 9, &coupon.second, 4);
        std::memcpy(data.data() + offset + 13, &duration, 4);
        offset += 17;
    }
    CInPacket packet{};
    packet.Data = data.data(); packet.DataLen = static_cast<unsigned>(data.size());
    Require(StackedBuffIcons::HandlePacket(&packet), "coupon display uses the existing complete icon packet");
}

// Use the same character-bound 0x1019 decoder as the combat code. A local
// cast attempt alone must never create an icon.
void SendThorns(unsigned ms, unsigned id = 91) {
    const auto& identity = DualBlade::Current().identity;
    BYTE data[38]{0, 0, 0, 0, 0x19, 0x10, 1, 1};
    std::memcpy(data + 8, &id, 4);
    std::memcpy(data + 12, &identity.job, 2);
    data[14] = identity.job == 434;
    data[17] = data[18] = 100;
    if (ms) {
        data[20] = data[14] ? 34 : 17;
        data[21] = data[14] ? 245 : 172;
        data[29] = 1;
        std::memcpy(data + 34, &ms, 4);
    }
    Require(DualBlade::Current().Receive(data, ms ? 38 : 30, TestTickCount()), "blade snapshot consumed");
    StackedBuffIcons::OnFieldUpdate();
}

void TestThornsIcon() {
    constexpr int thorns = 4341007;
    ResetCase();
    DualBlade::detail::RuntimeReady().store(true);
    auto& local = DualBlade::Current();
    local.identity.character = 91;
    local.identity.job = 434;
    StackedBuffIcons::OnFieldUpdate();
    SendThorns(120000, 92);
    SendThorns(120001);
    Require(!CountIcon(thorns), "foreign and invalid timers do not grant Thorns");
    g_now += 1000;
    SendThorns(120000);
    Require(CountIcon(thorns) == 1 && g_nodes.back()->entry[0x38 / 4] == 120000,
        "self cast gets one native skill icon with the confirmed time");
    const int draws = g_draws;
    g_now += 3000;
    SendThorns(117025);
    Require(g_draws == draws, "unrelated snapshots and network jitter do not restart the icon");
    TryCallNativeAddIcon(TestView(), 2, 3121002, 120000);
    SendCoupons({{5211060, 7200000}});
    SendCouponIcons({{5211060, 7200000}});
    Require(CountIcon(thorns) == 1 && CountIcon(3121002) == 1 && CountIcon(5211060, 1) == 1,
        "ordinary buffs and full coupon snapshots coexist with Thorns");
    g_now += 20000;
    SendThorns(119935);
    Require(CountIcon(thorns) == 1 && g_nodes.back()->entry[0x20 / 4] == thorns
        && g_nodes.back()->entry[0x38 / 4] == 119935, "a recast updates only the Thorns timer");
    g_now += 100000;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(thorns) == 1, "renewed icon outlives the original cast");
    g_now += 1000;
    SendThorns(0);
    Require(!CountIcon(thorns) && CountIcon(3121002) == 1 && CountIcon(5211060, 1) == 1,
        "cancellation removes only Thorns");
}

void TestPartyThornsIcon() {
    constexpr int thorns = 4341007;
    ResetCase();
    g_now = 0xfffffff0ULL;
    auto& local = DualBlade::Current();
    local.identity.character = 91;
    local.identity.job = 312;
    SendThorns(60000);
    Require(!CountIcon(thorns), "uninstalled runtime cannot contribute icons");
    DualBlade::detail::RuntimeReady().store(true);
    Word(kWvsContextPtr) = 0;
    SendThorns(60000);
    g_now += 1500;
    Word(kWvsContextPtr) = reinterpret_cast<DWORD>(g_context);
    StackedBuffIcons::OnFieldUpdate();
    Require(!local.IsBlade() && CountIcon(thorns) == 1 && g_nodes.back()->entry[0x38 / 4] == 58500,
        "non-blade ally binds late using only time left, even across tick rollover");
    SendFocus(3);
    StackedBuffIcons::OnFieldDispose();
    StackedBuffIcons::OnFieldInit();
    g_now += 1000;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(thorns) == 1 && !CountIcon(kBowExpert), "only persistent effects survive map change");
    g_now += 57499;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(thorns) == 1, "visible through last active millisecond");
    g_now += 1;
    StackedBuffIcons::OnFieldUpdate();
    Require(!CountIcon(thorns), "idle expiry does not depend on an attack or a server clear packet");
    g_now += 1000;
    SendThorns(50000);
    Require(CountIcon(thorns) == 1, "channel restore repaints the remaining timer");
    BYTE login[89]{};
    login[4] = 0x7d; login[11] = 1; login[35] = 92; login[87] = 100;
    std::memset(login + 26, 0xff, 8);
    local.Receive(login, sizeof(login), TestTickCount());
    g_now += 1000;
    SendThorns(40000, 91);
    Require(!CountIcon(thorns), "changing characters clears old Thorns and ignores late packets");
}

void TestThornsRetry() {
    constexpr int thorns = 4341007;
    ResetCase();
    DualBlade::detail::RuntimeReady().store(true);
    auto& local = DualBlade::Current();
    local.identity.character = 91;
    local.identity.job = 434;
    StackedBuffIcons::OnFieldUpdate();
    g_canAdd = false;
    SendThorns(60000);
    Require(g_nativeSyncPending && !CountIcon(thorns), "unavailable native add defers confirmed Thorns");
    g_canAdd = true;
    g_now += kNativeSyncRetryInterval;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(thorns) == 1 && g_nodes.back()->entry[0x38 / 4] == 60000 - kNativeSyncRetryInterval,
        "retry does not give extra time");
    g_now += 2000;
    g_canRemove = false;
    SendThorns(120000);
    Require(g_nativeSyncPending && CountIcon(thorns) == 1, "failed renewal cannot duplicate the icon");
    g_canRemove = true;
    g_now += kNativeSyncRetryInterval;
    StackedBuffIcons::OnFieldUpdate();
    Require(!g_nativeSyncPending && CountIcon(thorns) == 1
        && g_nodes.back()->entry[0x38 / 4] == 120000 - kNativeSyncRetryInterval, "renewal recovers");
    g_canRemove = false;
    SendThorns(0);
    Require(g_nativeSyncPending && CountIcon(thorns) == 1, "failed removal retains ownership");
    g_canRemove = true;
    g_now += kNativeSyncRetryInterval;
    StackedBuffIcons::OnFieldUpdate();
    Require(!g_nativeSyncPending && !CountIcon(thorns), "canceled icon disappears on retry");
}

void RemoveNativeItemIcon(int id) {
    DWORD node = GetNativeListHead(TestView());
    while (node) {
        const DWORD next = GetNativeNodeNext(node);
        const DWORD entry = GetNativeNodeEntry(node);
        if (Word(entry + 0x1C) == 1 && Word(entry + 0x20) == static_cast<DWORD>(id))
            Require(TryRemoveNativeNode(TestView(), node), "simulate native item reset");
        node = next;
    }
    DrawNativeTemporaryStatView(TestView());
}

void TestIndependentCouponIconsAndMonsterCards() {
    ResetCase();
    StackedBuffIcons::OnFieldUpdate();
    SendCoupons({{5211060, 7200000}, {5360003, -1}});
    SendCouponIcons({{5211060, 7200000}, {5360003, 0}});
    Require(CountIcon(5211060, 1) == 1 && CountIcon(5360003, 1) == 1,
        "coupons are created without a native GIVE_BUFF or a monster-card secondary stat");
    TryCallNativeAddIcon(TestView(), 1, 2382021, 1200000);
    Require(CountIcon(2382021, 1) == 1 && CountIcon(5360003, 1) == 1,
        "monster card and drop coupon coexist");
    RemoveNativeItemIcon(2382021);
    Require(CountIcon(2382021, 1) == 0 && CountIcon(5360003, 1) == 1,
        "card expiry or right-click does not remove the coupon");
    // A node left over from an older server may still carry the shared native mask.
    RemoveNativeItemIcon(5360003);
    Require(CountIcon(5360003, 1) == 1,
        "native reset of a legacy coupon is recovered from the independent display snapshot");
    TryCallNativeAddIcon(TestView(), 1, 2382021, 1200000);
    SendCoupons({{5211060, 7200000}});
    SendCouponIcons({{5211060, 7200000}});
    Require(CountIcon(5360003, 1) == 0 && CountIcon(2382021, 1) == 1,
        "17:00 or coupon removal clears only the coupon, retaining the monster card");
}

void TestVirtualCouponLongExpiryDoesNotReappear() {
    ResetCase();
    g_now = 0xfffffff0ULL;
    StackedBuffIcons::OnFieldUpdate();
    const long long thirtyDays = 30LL * 24 * 60 * 60 * 1000;
    SendCoupons({{5211060, thirtyDays}, {5360003, -1}});
    SendCouponIcons({{5211060, 0x7fffffff}, {5360003, 0}});
    g_now += 0x7fffffffULL;
    DrawNativeTemporaryStatView(TestView());
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 1 && SnapshotIcons().size() == 2,
        "independent coupon uses 64-bit validity beyond its 32-bit display duration");
    g_now += thirtyDays - 0x7fffffffLL;
    StackedBuffIcons::OnFieldUpdate();
    DrawNativeTemporaryStatView(TestView());
    Require(CountIcon(5211060, 1) == 0 && CountIcon(5360003, 1) == 1,
        "expired independent coupon cannot be resurrected by draw resynchronization");
    SendCoupons({}); // Even before the next full icon packet, expiry is authoritative.
    g_now += 250;
    StackedBuffIcons::OnFieldUpdate();
    DrawNativeTemporaryStatView(TestView());
    Require(CountIcon(5360003, 1) == 0 && SnapshotIcons().empty(),
        "empty lifetime snapshot removes permanent coupon from both native and requested icons");
}

void TestIdleCouponExpiry() {
    ResetCase();
    StackedBuffIcons::OnFieldUpdate();
    TryCallNativeAddIcon(TestView(), 1, 5211060, 1000);
    TryCallNativeAddIcon(TestView(), 1, 5360042, 10000);
    TryCallNativeAddIcon(TestView(), 2, 3121002, 1000);
    TryCallNativeAddIcon(TestView(), 1, 2022450, 1000);
    // No authoritative metadata: even a zero native timer is insufficient.
    g_now += 10000;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 1, "missing coupon snapshot never removes a native icon");
    SendCoupons({{5211060, 1000}, {5360042, 10000}});
    g_now += 999;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 1, "coupon remains visible until its real expiry");
    const int draws = g_draws;
    g_now += 251;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 0 && CountIcon(5360042, 1) == 1,
        "idle expiry removes only EXP without another server packet or player action");
    Require(CountIcon(3121002) == 1 && CountIcon(2022450, 1) == 1,
        "coupon cleanup preserves ordinary native skills and consumables");
    Require(g_draws == draws + 1, "removal redraws the remaining native buff bar once");
    g_now += 3600000;
    StackedBuffIcons::OnFieldUpdate();
    const int expiredDraws = g_draws;
    g_now += 3600000;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5360042, 1) == 0 && g_draws == expiredDraws,
        "hours of idle time cannot retain or repeatedly redraw expired coupons");
}

void TestCashShopCouponExpiry() {
    ResetCase();
    StackedBuffIcons::OnFieldUpdate();
    SendCoupons({{5211060, 1000}, {5360042, 1000}});
    TryCallNativeAddIcon(TestView(), 1, 5211060, 1000);
    TryCallNativeAddIcon(TestView(), 1, 5360042, 1000);
    TryCallNativeAddIcon(TestView(), 2, 5211060, 60000);
    StackedBuffIcons::OnFieldDispose();
    g_now += 3600000;
    StackedBuffIcons::OnFieldInit();
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 1, "field reset cannot apply a previous session's expired snapshot");
    SendCoupons({{5211060, 0}}); // Invalid lifetime is not an empty snapshot.
    g_now += 250;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 1, "malformed first snapshot cannot authorize removal");
    SendCoupons({}); // Server no longer has a registered coupon to CANCEL_BUFF.
    const int draws = g_draws;
    g_now += 250;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 0 && CountIcon(5360042, 1) == 0,
        "empty cash shop return snapshot clears persistent native coupon nodes");
    Require(CountIcon(5211060) == 1 && g_draws == draws + 1,
        "batch coupon removal redraws once and does not match skill ids");

    SendCoupons({{5211060, 7200000}});
    TryCallNativeAddIcon(TestView(), 1, 5211060, 7200000);
    g_now += 250;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 1, "repurchase displays the new native coupon normally");
}

void TestCouponRenewalAndLongLifetimes() {
    ResetCase();
    g_now = 0xfffffff0ULL;
    StackedBuffIcons::OnFieldUpdate();
    SendCoupons({{5211060, 1000}, {5360042, -1}});
    TryCallNativeAddIcon(TestView(), 1, 5211060, 1000);
    TryCallNativeAddIcon(TestView(), 1, 5360042, 0x7fffffff);
    g_now += 500;
    SendCoupons({{5211060, 2000}, {5360042, -1}});
    g_now += 750;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 1, "renewal survives the old expiry and 32-bit tick rollover");
    SendCoupons({{5211060, 3000}, {5211060, 3000}});
    g_now += 1500;
    g_canRemove = false;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 1, "failed native removal is recoverable");
    g_canRemove = true;
    g_now += 250;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 0 && CountIcon(5360042, 1) == 1,
        "retry clears expired coupon; rejected duplicate snapshot preserves the original state");
    const long long thirtyDays = 30LL * 24 * 60 * 60 * 1000;
    SendCoupons({{5211060, thirtyDays}, {5360042, -1}});
    TryCallNativeAddIcon(TestView(), 1, 5211060, 0x7fffffff);
    g_now += 0x7fffffffULL;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 1, "long coupon uses its 64-bit lifetime beyond native timer capacity");
    g_now += thirtyDays - 0x7fffffffLL;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5211060, 1) == 0 && CountIcon(5360042, 1) == 1,
        "long coupon clears at real expiry while permanent coupon persists");
    SendCoupons({});
    g_now += 250;
    StackedBuffIcons::OnFieldUpdate();
    Require(CountIcon(5360042, 1) == 0, "authoritative inventory removal also clears a permanent coupon");
}
} // namespace

int main() {
    const DWORD page = kWvsContextPtr & ~0xFFFFu;
    Require(VirtualAlloc(reinterpret_cast<void*>(page), 0x10000, MEM_RESERVE | MEM_COMMIT,
        PAGE_READWRITE) != nullptr, "reserve native context pointer address");
    InitializeCriticalSection(&g_iconLock);
    g_iconLockInitialized = true;
    g_nativeDraw = TestNativeDraw;
    TestEnrageCountdownOnNativeRebuild();
    TestMapTransition();
    TestFirstLoginAndDeferredSync();
    TestRelogSnapshotAndCouponDispatch();
    TestThornsIcon();
    TestPartyThornsIcon();
    TestThornsRetry();
    TestIdleCouponExpiry();
    TestCashShopCouponExpiry();
    TestCouponRenewalAndLongLifetimes();
    TestIndependentCouponIconsAndMonsterCards();
    TestVirtualCouponLongExpiryDoesNotReappear();
    ResetCase();
    DeleteCriticalSection(&g_iconLock);
    VirtualFree(reinterpret_cast<void*>(page), 0, MEM_RELEASE);
    std::puts("PASS: Thorns self/party/refresh/expiry, focus transitions, coupon expiry, cleanup recovery and 64-bit lifetimes");
}
