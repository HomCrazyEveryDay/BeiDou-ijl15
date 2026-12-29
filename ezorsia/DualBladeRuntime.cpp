#include "stdafx.h"
#include "DualBladeRuntime.h"
#include "DualBladeState.h"
#include "ClientLog.h"
#include "V83Patches.h"
#include <cstdio>
#include <cstring>

namespace {
using DualBlade::detail::Native;
using namespace DualBlade;
const DWORD jobResume = Native(0x004A77F4), stageResume = Native(0x004E8F6B);
const DWORD slotResume = Native(0x0046035F), equipResume = Native(0x004606A7);
const DWORD avatarResume = Native(0x00451705), visibleResume = Native(0x007619B6);
const DWORD selectResume = Native(0x00766036), validResume = Native(0x0076652A);
const DWORD dispatchResume = Native(0x00968220), dispatchFail = Native(0x00967B8B);
const DWORD masteryResume = Native(0x0076480A), hitsResume = Native(0x00951C12), noTarget = Native(0x00951CA2);
const DWORD chargingResume = Native(0x004FB098);
template<typename T> T Field(const void* object, int offset) {
    T result;
    std::memcpy(&result, static_cast<const unsigned char*>(object) + offset, sizeof(T));
    return result;
}
bool Pair(const void* avatar) {
    return avatar && Paired(Field<int>(avatar, 0x49), Field<int>(avatar, 0x45));
}
bool UserPair(const void* user) { return user && Pair(static_cast<const unsigned char*>(user) + 0x88); }
bool LocalPair() { return UserPair(*reinterpret_cast<void**>(Native(0x00BEBF98))); }

// The v83 lookup returns a borrowed narrow string. Keep the CP936 storage for
// the entire process just like the native name map.
const char* names[] = {
    "\xbc\xfb\xcf\xb0\xb5\xb6\xbf\xcd", "\xcb\xab\xb5\xb6\xbf\xcd", "\xcb\xab\xb5\xb6\xcf\xc0",
    "\xd1\xaa\xb5\xb6", "\xb0\xb5\xd3\xb0\xcb\xab\xb5\xb6"
};
__declspec(naked) const char* __cdecl JobName(int) {
    __asm {
        mov eax, [esp+4]
        sub eax, 430
        cmp eax, 4
        ja original
        mov eax, [names+eax*4]
        ret
    original:
        mov eax, 0a82770h
        jmp dword ptr [jobResume]
    }
}
__declspec(naked) int __cdecl AdvancementStage(int) {
    __asm {
        mov eax, [esp+4]
        sub eax, 430
        cmp eax, 4
        ja original
        shr eax, 1
        add eax, 2
        ret
    original:
        push esi
        mov esi, [esp+8]
        jmp dword ptr [stageResume]
    }
}
// All v92 kataras are gender neutral. Keep the original gender checks for
// every other item and never advertise the four Wp samples as offhands.
__declspec(naked) int __cdecl NativeSlot(int,int,int) {
    __asm {
        push ebp
        mov ebp, esp
        push esi
        mov esi, [ebp+8]
        jmp dword ptr [slotResume]
    }
}
__declspec(naked) int __cdecl NativeEquip(int,int,int*) {
    __asm {
        push ebp
        mov ebp, esp
        push esi
        mov esi, [ebp+8]
        jmp dword ptr [equipResume]
    }
}
int __cdecl ValidSlot(int item, int position, int gender) {
    if (KataraFamily(item)) return Katara(item) && position == OffhandSlot;
    return NativeSlot(item, position, gender);
}
int __cdecl EquipSlot(int item, int gender, int* slot) {
    if (!KataraFamily(item)) return NativeEquip(item, gender, slot);
    if (!Katara(item) || !slot) return 0;
    *slot = OffhandSlot;
    return 1;
}
// As in v92 CItemInfo (00598959), the shared body-part classifier
// distinguishes kataras from shields after resolving slot 10. Leave the
// weapon-name switch and all individual UI callers on their native paths.
const DWORD slotLabelPool = Native(0x005CA00E), slotLabelDone = Native(0x005CA020);
char** __stdcall KataraLabel(char** result, int item) {
    if (!Katara(item)) return nullptr;
    *result = nullptr; // caller provides uninitialized ZXString<char> storage
    using Assign = void(__thiscall*)(void*, const char*, int);
    const char* name = Client::SwitchChinese ? "\xb8\xb1\xca\xd6\xb5\xb6" : "Katara";
    reinterpret_cast<Assign>(Native(0x00414617))(result, name, -1);
    return result;
}
__declspec(naked) void OffhandLabelGate() {
    __asm {
        push dword ptr [ebp+0ch]
        push dword ptr [ebp+8]
        call KataraLabel
        test eax, eax
        jnz katara
        push 627
        jmp dword ptr [slotLabelPool]
    katara:
        jmp dword ptr [slotLabelDone]
    }
}
int __stdcall Category(const void* avatar, int original) { return Pair(avatar) ? 10 : original; }
__declspec(naked) void CategoryGate() {
    __asm {
        push eax
        push edx
        push ecx
        push esi
        call Category
        mov ecx, eax
        pop edx
        pop eax
        mov [esi+470h], ecx
        jmp dword ptr [avatarResume]
    }
}
__declspec(naked) void MasteryGate() {
    __asm {
        push eax
        push ecx
        push edx
        call LocalPair
        test al, al
        pop edx
        pop ecx
        pop eax
        jz original
        push 4300000
        jmp dword ptr [masteryResume]
    original:
        push 4200000
        jmp dword ptr [masteryResume]
    }
}
int __stdcall IsHidden(int skill) { return Hidden(skill, Current().IsBlade()); }
__declspec(naked) void VisibleGate() {
    __asm {
        push ecx
        push dword ptr [esp+0ch]
        call IsHidden
        pop ecx
        test eax, eax
        jz original
        xor eax, eax
        ret 0ch
    original:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        jmp dword ptr [visibleResume]
    }
}
__declspec(naked) int __cdecl NativeSelect(int,int,void*,int,unsigned) {
    __asm {
        push ebp
        mov ebp, esp
        push esi
        push edi
        jmp dword ptr [selectResume]
    }
}
__declspec(naked) int __cdecl NativeCheck(int,int,int,void*,int) {
    __asm {
        push ebp
        mov ebp, esp
        push esi
        push edi
        jmp dword ptr [validResume]
    }
}
int __cdecl Select(int category, int weapon, void* entry, int level, unsigned random) {
    const int id = entry ? Field<int>(entry, 0) : 0;
    if (Skill(id)) return level < 1 || (RequiresPair(id) && (category != 10 || weapon != 33))
        ? -1 : MeleeAction(id, level);
    if (category == 10 && !entry) return weapon == 33 ? BasicAction(random) : -1;
    // Shared rogue skills use the dagger's action set, never table index 10.
    return NativeSelect(category == 10 ? 1 : category, weapon, entry, level, random);
}
int __cdecl Check(int category, int weapon, int action, void* entry, int level) {
    const int id = entry ? Field<int>(entry, 0) : 0;
    if (id == 4341005 && action == AvatarActionIds::ChainPull) action = AvatarActionIds::ChainAttack;
    if (Skill(id)) return action >= 0 && Select(category, weapon, entry, level, 0) == action;
    if (category == 10 && !entry)
        return weapon == 33 && action >= AvatarActionIds::SwingD1 && action <= AvatarActionIds::StabD1;
    return NativeCheck(category == 10 ? 1 : category, weapon, action, entry, level);
}

// Only these two v92 skills use CharLevel/skillLV. v83's character-level
// cache also tries to take hit from the tier, but neither tier contains hit.
// Keep the unmodified hit, effect0 and default effect on their native paths.
void* __fastcall CharacterTier(const int* entry, void*, int characterLevel) {
    if (*entry == 4311003 || *entry == 4321002) return nullptr;
    using Lookup = void*(__thiscall*)(const int*,int);
    return reinterpret_cast<Lookup>(Native(0x00761332))(entry,characterLevel);
}
void* EffectPath(void* result, const wchar_t* path) {
    using MakePath = void*(__thiscall*)(void*,const wchar_t*);
    return reinterpret_cast<MakePath>(Native(0x00402BE8))(result,path);
}
void* __fastcall HitEffect(const int* entry, void*, void* result, int characterLevel, int skillLevel) {
    // Flash Bang has one animation directly under hit. Selecting a random
    // hit/N like v83 would return a single canvas instead of an animation.
    if (*entry == 4321002) return EffectPath(result,L"Skill/432.img/skill/4321002/hit");
    using GetHit = void*(__thiscall*)(const int*,void*,int,int);
    return reinterpret_cast<GetHit>(Native(0x0050570F))(entry,result,characterLevel,skillLevel);
}
void* __fastcall CastEffect(const int* entry, int skillLevel, void* result, int characterLevel) {
    if (*entry == 4311003 && skillLevel >= 11)
        return EffectPath(result,L"Skill/431.img/skill/4311003/CharLevel/11/effect");
    using GetEffect = void*(__thiscall*)(const int*,void*,int);
    return reinterpret_cast<GetEffect>(Native(0x00932D40))(entry,result,characterLevel);
}
__declspec(naked) void CastEffectGate() {
    __asm {
        // CUser::ShowSkillEffect receives the skill level for local and remote casts.
        mov edx, [ebp+0ch]
        jmp CastEffect
    }
}

// v83 has no jump table entries between 4221007 and 5001001. Resume inside
// the existing DoActiveSkill frame to preserve costs, cooldowns and rollback.
int CurrentJump() {
    // Use the same SecondaryStat getter as movement and the ability window.
    auto* context = *reinterpret_cast<unsigned char**>(Native(0x00BE7918));
    if (!context) return 0;
    using GetJump = int(__thiscall*)(void*);
    return reinterpret_cast<GetJump>(Native(0x008C45E8))(context + 0x2134);
}
bool ResumeLanding(void* user, int skill, int level) {
    if (!Current().CanFollow(skill,level,GetTickCount())) return false;
    if (!Grounded(Controller(user))) return false;
    auto* avatar = static_cast<unsigned char*>(user) + 0x88;
    const int action = Field<int>(avatar,0x4ec);
    if (action == AvatarActionIds::FlyingAssaulter) {
        // End only this landing animation. Keep mount, stun, field and MP checks.
        using Stop = void(__thiscall*)(void*);
        using ResetAction = void(__thiscall*)(void*,int,int,int);
        Field<Stop*>(user,0)[0x44/4](user);
        Field<ResetAction*>(avatar,0)[0x14/4](avatar,6,100,0);
    }
    return action < 0 || action == AvatarActionIds::FlyingAssaulter;
}
DWORD __stdcall Destination(void* user, int id, int level = 0) {
    if (!Skill(id)) return 0;
    if (RequiresPair(id) && !UserPair(user)) return dispatchFail;
    if (id == 4341005 && !Current().darkSight) return dispatchFail;
    if (id == 4341006 && !Current().mirror) return dispatchFail;
    if (id == 4321001 && !Current().CanSpin(GetTickCount()) && !ResumeLanding(user,id,level))
        return dispatchFail;
    if (id == 4331000) ResumeLanding(user,id,level);
    if (id == 4331005) {
        const auto* physics = Controller(user);
        if (!physics || Grounded(physics) || detail::OnRope(physics) || CurrentJump() < 120) return dispatchFail;
    }
    switch (id) {
    case 4301002: case 4311001: case 4321000: case 4331002: case 4341008:
        return Native(0x009691AC);
    case 4341000: case 4341007: return Native(0x00969275);
    case 4321003: return Native(0x0096897A);
    case 4341002: case 4341003: return Native(0x00969229);
    case 4341006: return Native(0x009689DF);
    default: return MeleeAction(id, 1) >= 0 ? Native(0x009690AE) : dispatchFail;
    }
}
__declspec(naked) void Dispatch() {
    __asm {
        push ecx
        push edx
        push dword ptr [ebp-14h]
        push esi
        push ebx
        call Destination
        pop edx
        pop ecx
        test eax, eax
        jz original
        jmp eax
    original:
        mov eax, 4dd5cdh
        jmp dword ptr [dispatchResume]
    }
}
__declspec(naked) void Charged() {
    __asm {
        mov eax, [esp+4]
        cmp eax, 4341002
        je yes
        cmp eax, 4341003
        je yes
        mov ecx, 4dd5cch
        jmp dword ptr [chargingResume]
    yes:
        mov eax, 1
        ret
    }
}
// v83 copies the ordinary attack rectangle from level/lt,rb and mirrors it
// before OffsetRect. The v92 chain has a separate per-level reach for pulling.
// Change only this cast's search rectangle, never the shared skill definition.
const DWORD chainBoxResume = Native(0x009512CD);
void __stdcall AdjustChainBox(int* frame) {
    const int skill = frame[-0x10/4];
    auto* box = reinterpret_cast<RECT*>(frame - 0x6c/4);
    if (skill == 4341003) {
        // v92 throws Monster Bomb strictly forward before applying its symmetric blast at impact.
        // Trim the v83 anchor search box to the facing side so it never throws backwards.
        if (frame[-0x18/4]) {
            if (box->right > 0) box->right = 0;
        } else {
            if (box->left < 0) box->left = 0;
        }
        return;
    }
    if (skill != 4341005) return;
    const int level = frame[0x0c/4];
    if (level < 1 || level > 30) return;
    const int reach = 350 + 50 * ((level - 1) / 10);
    if (frame[-0x18/4]) box->left = -reach;
    else box->right = reach;
}
__declspec(naked) void ChainBoxGate() {
    __asm {
        pushfd
        pushad
        push ebp
        call AdjustChainBox
        popad
        popfd
        push edi
        push esi
        lea eax, [ebp-6ch]
        jmp dword ptr [chainBoxResume]
    }
}
// v83 FindHitMobInRect stops in m_lMob spawn order with no distance sort.
// Pick the nearest mob for 4341005 and put the nearest forward anchor at out[0] for 4341003.
using FindHitMob = unsigned(__thiscall*)(void*, const RECT*, void**, int, unsigned, unsigned, unsigned, unsigned, unsigned);
unsigned FindNearestMobIndex(void** mobs, unsigned count, int* frame, const RECT* rc) {
    int px = frame[-0x18 / 4] ? rc->right : rc->left;
    int py = rc->bottom;
    __try {
        if (auto* user = *reinterpret_cast<unsigned char**>(Native(0x00BEBF98))) {
            if (auto* foot = *reinterpret_cast<void**>(user + 0x11a4)) {
                using Coord = int(__thiscall*)(void*);
                const int x = reinterpret_cast<Coord>(Native(0x00403CB7))(foot);
                py = reinterpret_cast<Coord>(Native(0x00403CDE))(foot);
                px = x;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // Keep the attack rectangle's origin if the avatar is being removed.
    }
    using GetBody = int(__thiscall*)(void*, RECT*, int);
    auto getBody = reinterpret_cast<GetBody>(Native(0x00664559));
    unsigned bestIdx = 0;
    long long bestDist = -1;
    for (unsigned i = 0; i < count && i < 64u; ++i) {
        RECT body{};
        __try {
            if (!mobs[i] || !getBody(mobs[i], &body, 1)) continue;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            continue;
        }
        const long long dx = px < body.left ? body.left - px : (px > body.right ? px - body.right : 0);
        const long long dy = py < body.top ? body.top - py : (py > body.bottom ? py - body.bottom : 0);
        const long long dist = dx * dx + dy * dy;
        if (bestDist < 0 || dist < bestDist) {
            bestDist = dist;
            bestIdx = i;
        }
    }
    return bestIdx;
}
unsigned __stdcall SelectNearestChainMob(void* pool, int* frame, const RECT* rc, void** out, int maxCount,
        unsigned a4, unsigned a5, unsigned a6, unsigned a7, unsigned a8) {
    auto find = reinterpret_cast<FindHitMob>(Native(0x00678476));
    if (!rc || !out || maxCount < 1) return find(pool, rc, out, maxCount, a4, a5, a6, a7, a8);
    const bool bomb = frame[-0x10 / 4] == 4341003;
    if (!bomb && maxCount != 1) return find(pool, rc, out, maxCount, a4, a5, a6, a7, a8);
    void* candidates[64]{};
    const unsigned packed = find(pool, rc, candidates, _countof(candidates), a4, a5, a6, a7, a8);
    const unsigned count = packed & 0xFFFFu;
    if (!count) return packed;
    if (count > _countof(candidates)) return 0;
    const unsigned best = FindNearestMobIndex(candidates, count, frame, rc);
    void* first = candidates[0];
    candidates[0] = candidates[best];
    candidates[best] = first;
    const unsigned kept = count < static_cast<unsigned>(maxCount) ? count : static_cast<unsigned>(maxCount);
    for (unsigned i = 0; i < kept; ++i) out[i] = candidates[i];
    if (bomb && kept == count) return packed;
    // A special target outside the returned sublist must not set the high word.
    unsigned special = 0;
    if (a6) {
        for (unsigned i = 0; i < kept; ++i) {
            __try {
                if (out[i] && Field<unsigned>(out[i], 0x250) == a6) special += 0x10000u;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                continue;
            }
        }
    }
    return special | kept;
}
const DWORD findMobInRectAddr = Native(0x00678476);
__declspec(naked) void FindChainTargetGate() {
    __asm {
        cmp dword ptr [ebp-10h], 4341005
        je chain
        cmp dword ptr [ebp-10h], 4341003
        je chain
        jmp dword ptr [findMobInRectAddr]
    chain:
        push dword ptr [esp+20h]
        push dword ptr [esp+20h]
        push dword ptr [esp+20h]
        push dword ptr [esp+20h]
        push dword ptr [esp+20h]
        push dword ptr [esp+20h]
        push dword ptr [esp+20h]
        push dword ptr [esp+20h]
        push ebp
        push ecx
        call SelectNearestChainMob
        ret 20h
    }
}
void __stdcall SetHits(int* frame) {
    const int skill = frame[-0x10 / 4];
    if (skill == 0 && frame[-0xb8 / 4] == 10) frame[0x18 / 4] = frame[-0x58 / 4] = 2;
    int& count = frame[-0x58 / 4];
    if (Current().IsBlade() && count >= 1 && count <= 15)
        count = Hits(count, skill, Current().mirror);
}
__declspec(naked) void CountGate() {
    __asm {
        pushad
        push ebp
        call SetHits
        popad
        cmp dword ptr [ebp-14h], 0
        jle empty
        jmp dword ptr [hitsResume]
    empty:
        jmp dword ptr [noTarget]
    }
}
// v92 snapshots the result just after monster defence, before the skill,
// critical and temporary multipliers. The v83 physical calculator has the
// same integer conversion. Record it only for the current mirror target.
struct MirrorRolls {
    int* destination;
    int count;
    int base[15];
};
thread_local MirrorRolls* rolls = nullptr;
void __stdcall RememberRoll(int* destination, unsigned line, int value) {
    if (rolls && rolls->destination == destination && line < unsigned(rolls->count) && line < 15)
        rolls->base[line] = value;
}
const DWORD mirrorBaseResume = Native(0x00790002);
__declspec(naked) void MirrorBaseGate() {
    __asm {
        pushad
        push eax
        push dword ptr [ebp+24h]
        push dword ptr [ebp+40h]
        call RememberRoll
        popad
        mov ecx, [ebp+38h]
        test ecx, ecx
        mov [ebp-8], eax
        jmp dword ptr [mirrorBaseResume]
    }
}
void MirrorDamage(int* damage, int* crit, int original, int total, int percent, const int* base) {
    for (int i = original; i < total; ++i) {
        const int source = i - original;
        damage[i] = damage[source] > 0 ? Scaled((std::max)(1,base[source]),percent) : 0;
        crit[i] = 0;
    }
}
using Calculate = void(__thiscall*)(void*, void*,void*,void*,int,int*,int,int,int,int,int,int,int,int*,int,int*,int*,int,int,int,int);
void __fastcall MeleeDamage(void* calculator, void*, void* character, void* basic, void* secondary, int status,
        int* target, int defense, int total, int weapon, int a9, int a10, int action, int shadow, int* entry,
        int level, int* damage, int* crit, int charge, int a18, int a19, int a20) {
    const int skill = entry ? *entry : 0;
    auto& state = Current();
    if (state.finalMs) state.ExpireTimed(GetTickCount());
    const bool blade = state.IsBlade() && (Skill(skill) || skill == 4001334 || !skill);
    const int mirror = blade && Copyable(skill) ? state.mirror : 0;
    // 8+7 and 12+3 are ambiguous on the wire. Obtain the original count
    // from the level data instead of dividing a truncated packet count.
    int original = total;
    if (mirror && total >= 2 && total <= 15) {
        if (total == 15) original = skill == 4341005 ? 12 : 8;
        else original = total / 2;
    }
    // v92 throws the bomb with the gauge, then calculates a fresh, uncharged
    // impact. Final Cut is scaled once by the server using the measured hold.
    const int nativeCharge = blade && (skill == 4341002 || skill == 4341003) ? 0 : charge;
    MirrorRolls captured{damage, original, {}};
    auto* previous = rolls;
    rolls = mirror && total > original && original > 0 && total <= 15 ? &captured : nullptr;
    __try {
        reinterpret_cast<Calculate>(Native(0x0078DF87))(calculator, character, basic, secondary, status,
            target, defense, original, weapon, a9, a10, action, blade ? 0 : shadow, entry, level,
            damage, crit, nativeCharge, a18, a19, a20);
    } __finally {
        rolls = previous;
    }
    if (!blade || original < 1 || total > 15) return;
    if (ReceivesDamageBonus(skill)) {
        for (int i = 0; i < original; ++i)
            damage[i] = Scaled(Scaled(damage[i], state.finalPercent), state.owlPercent);
    }
    MirrorDamage(damage, crit, original, total, mirror, captured.base);
}

const DWORD tabResume = Native(0x008AD5A8);
const DWORD tabCount = Native(0x00BE2C68);
bool __cdecl BranchTabs() { return Current().IsBlade(); }
__declspec(naked) void TabLimit() {
    __asm {
        pushad
        call BranchTabs
        test al, al
        jz original
        cmp edi, 7
        jmp done
    original:
        mov eax, [tabCount]
        cmp edi, [eax]
    done:
        popad
        jmp dword ptr [tabResume]
    }
}

// Keep the real skill ID throughout the v83 routines. Aliasing a skill in the
// skill database would send a pirate/archer ID to the server on key release.
const DWORD flashResume = Native(0x0096BEFD);
const DWORD puppetCastResume = Native(0x0096B1EF), puppetMoveResume = Native(0x007A6526);
const DWORD puppetOffsetResume = Native(0x0096B22C);
const DWORD puppetSpawnResume = Native(0x0095AEBC);
const DWORD holdResume = Native(0x0096AA4E), holdBegin = Native(0x0096AE6D);
const DWORD releaseResume = Native(0x0095BFF3), releaseMelee = Native(0x0095C11D);
const DWORD durationResume = Native(0x005009C4), durationDone = Native(0x005009F8);
const DWORD chargeWidthReady = Native(0x0094BA53);
const DWORD subChargeSlow = Native(0x0050092A), subChargeReady = Native(0x00500955);
__declspec(naked) void FlashGate() {
    __asm {
        mov ebx, 3eba9eh
        cmp eax, 4321003
        jne done
        mov ebx, eax
    done:
        jmp dword ptr [flashResume]
    }
}
__declspec(naked) void PuppetCastGate() {
    __asm {
        cmp eax, 4341006
        je done
        cmp eax, 2f785ah
    done:
        jmp dword ptr [puppetCastResume]
    }
}
// v92 0091B31D uses -50 for Mirrored Target. Let v83 handle facing,
// bounds and the foothold search just as it does for archer puppets.
__declspec(naked) void PuppetOffsetGate() {
    __asm {
        cmp dword ptr [ebx], 4341006
        jne original
        mov eax, -50
        jmp dword ptr [puppetOffsetResume]
    original:
        add eax, 200
        jmp dword ptr [puppetOffsetResume]
    }
}
__declspec(naked) void PuppetMoveGate() {
    __asm {
        cmp eax, 4341006
        je done
        cmp eax, 2f785ah
    done:
        jmp dword ptr [puppetMoveResume]
    }
}
// v92 008FF25B includes Mirrored Target when notifying the local mob pool
// of a new decoy. Reuse v83's archer path with the actual summon object.
__declspec(naked) void PuppetSpawnGate() {
    __asm {
        cmp dword ptr [ebp-10h], 4341006
        je done
        cmp dword ptr [ebp-10h], 2f785ah
    done:
        jmp dword ptr [puppetSpawnResume]
    }
}
__declspec(naked) void HoldGate() {
    __asm {
        cmp eax, 4341002
        je hold
        cmp eax, 4341003
        je hold
        cmp eax, 312609h
        jmp dword ptr [holdResume]
    hold:
        jmp dword ptr [holdBegin]
    }
}
__declspec(naked) void ReleaseGate() {
    __asm {
        cmp eax, 4341002
        je melee
        cmp eax, 4341003
        je melee
        mov ecx, 4dd5cch
        jmp dword ptr [releaseResume]
    melee:
        jmp dword ptr [releaseMelee]
    }
}
__declspec(naked) void DurationGate() {
    __asm {
        cmp esi, 4341002
        je slash
        cmp esi, 4341003
        je bomb
        cmp esi, 4dd5cch
        jmp dword ptr [durationResume]
    slash:
        mov eax, 600
        jmp dword ptr [durationDone]
    bomb:
        mov eax, 1200
        jmp dword ptr [durationDone]
    }
}

// v92 009189FA: scale the 15 ms ticks by 1000 / duration. v83 handles
// 1000 and 2000 itself. Its other branches read a stale stack slot or a
// timestamp as a pixel count and perform a Canvas copy for every pixel.
int __stdcall ChargeWidth(int duration, DWORD started) {
    const DWORD now = reinterpret_cast<DWORD(__cdecl*)()>(Native(0x00987257))();
    const int elapsed = static_cast<int>(now - started);
    if (duration <= 0 || elapsed <= 0) return 2;
    const auto pixels = std::int64_t(elapsed / 15) * 1000 / duration;
    return 2 + static_cast<int>((std::min)(pixels, std::int64_t(67)));
}
__declspec(naked) void ChargeWidthGate() {
    __asm {
        push ecx
        push edx
        push dword ptr [ebx+312ch]
        push eax
        call ChargeWidth
        pop edx
        pop ecx
        jmp dword ptr [chargeWidthReady]
    }
}
__declspec(naked) void SubChargeWidthGate() {
    __asm {
        cmp eax, 2000
        je slow
        push edx
        push dword ptr [ebp+0ch]
        push eax
        call ChargeWidth
        mov ecx, eax
        pop edx
        jmp dword ptr [subChargeReady]
    slow:
        jmp dword ptr [subChargeSlow]
    }
}

// Keep the native direction and key repeat checks, including the spacesuit dash.
using UserTest = int(__thiscall*)(void*);
const DWORD nativeDashActive = Native(0x0095F900);
const DWORD dashBuffResume = Native(0x00969E59), dashCheckResume = Native(0x0096A034);
int DashForJob(void* user, int skill) {
    if (!user || skill != 5001005) return skill;
    const auto table = Field<UserTest*>(user, 0);
    const int job = table[16](user);
    return job >= 432 && job <= 434 ? 4321000 : skill;
}
int __fastcall DashSkill(void* user, void*) {
    return DashForJob(user, reinterpret_cast<UserTest>(Native(0x009433A2))(user));
}
// The v83 command builder checks a fixed Pirate Dash ID before it registers
// either direction. Use the same job mapping here as at cast and cancel time.
int __fastcall DashCommandLevel(void* database, void*, void* character, int skill, void** entry) {
    using GetLevel = int(__thiscall*)(void*, void*, int, void**);
    auto* user = *reinterpret_cast<void**>(Native(0x00BEBF98));
    return reinterpret_cast<GetLevel>(Native(0x007616F6))(database, character, DashForJob(user, skill), entry);
}
__declspec(naked) void DashCancelGate() {
    __asm {
        // The server consumes Spin after validating the hit. Sending the
        // native cancel first would leave no running dash to validate.
        cmp esi, 4321001
        jne original
        xor eax, eax
        ret
    original:
        jmp dword ptr [nativeDashActive]
    }
}
__declspec(naked) void DashBuffGate() {
    __asm {
        mov ebx, 4c4f2dh
        cmp eax, 4321000
        jne done
        mov ebx, eax
    done:
        jmp dword ptr [dashBuffResume]
    }
}
__declspec(naked) void DashBuffCheck() {
    __asm {
        mov ebx, 4c4f2dh
        cmp dword ptr [edi], 4321000
        jne done
        mov ebx, 4321000
    done:
        jmp dword ptr [dashCheckResume]
    }
}
bool AllowHiddenAttack(int id) {
    const auto& state = Current();
    if (!state.IsBlade() || !state.darkSight) return false;
    if (id == 4341005) return true;
    return state.darkSight == 2 && (!id || id == 4001334 || MeleeAction(id,1) >= 0);
}
int __stdcall Sight(void* user, int skill) {
    if (AllowHiddenAttack(skill)) return 0;
    return reinterpret_cast<UserTest>(Native(0x004F0D45))(user);
}
__declspec(naked) void NormalSight() {
    __asm {
        push 0
        push ecx
        call Sight
        ret
    }
}
__declspec(naked) void SkillSight() {
    __asm {
        push esi
        push ecx
        call Sight
        ret
    }
}
__declspec(naked) void MacroSight() {
    __asm {
        push dword ptr [ebp-1ch]
        push ecx
        call Sight
        ret
    }
}
// The low two bits of an enemy attack select its victim. Encode the
// puppet before FindPuppet resolves it for the projectile and impact.
int __cdecl SummonTargetType(int skill) {
    if (skill == 4341006) return 1; // v92 006E1E80
    return reinterpret_cast<int(__cdecl*)(int)>(Native(0x00765C29))(skill);
}
int __cdecl FindPuppet(void* character, int type) {
    using Find = int(__cdecl*)(void*, int);
    if (type == 1 && Current().identity.job == 434) return 4341006;
    return reinterpret_cast<Find>(Native(0x00765D49))(character, type);
}

struct Impulse { int x, y; };
Impulse MeleeImpulse(int id, int level, bool left) {
    // v83 impulse units. Short horizontal bursts use the same physics and
    // foothold collision handling as the original rush, never teleport.
    int x = 0, y = 0;
    switch (id) {
    case 4311003: x = level >= 11 ? 480 : 410; break;
    case 4321001: x = 450 + 7 * level; break;
    case 4331000: x = 600; break;
    case 4331005: x = 580; y = 540; break;
    case 4341002: x = 660; break;
    }
    return { left ? -x : x, y };
}
void __stdcall MoveAfterAttack(void* user, int id, int level) {
    auto& state = Current();
    if (!state.IsBlade() || !user) return;
    state.SentAttack(id, level, GetTickCount());
    const auto motion = MeleeImpulse(id, level, (Field<int>(user,0x570) & 1) != 0);
    if (!motion.x) return;
    auto* physics = Controller(user);
    // Pending impulses and rope attachment are different native fields.
    if (!physics || Grounded(physics) == (id == 4331005) || detail::OnRope(physics)) return;
    // A short dive may already be grounded by the time its server echo arrives.
    if (id == 4331005) DualBlade::detail::TrackLanding(state.identity.character,true,GetTickCount());
    if (Field<int>(physics,0x188)) return;
    using Mode = void(__thiscall*)(void*,int);
    using Apply = void(__thiscall*)(void*,double,double);
    reinterpret_cast<Mode>(Native(0x0052EF17))(physics, id == 4331005 ? 6 : 20);
    reinterpret_cast<Apply>(Native(0x007A6353))(physics, motion.x, motion.y);
}
const DWORD meleeCleanup = Native(0x00960027);
__declspec(naked) void AfterMelee() {
    __asm {
        pushad
        push dword ptr [ebp+0ch]
        push dword ptr [ebp-10h]
        push ecx
        call MoveAfterAttack
        popad
        jmp dword ptr [meleeCleanup]
    }
}

// Keep normal attack encoding intact. Only the server knows the actual
// hold time, which targets survive to detonation, or whether a distant mob can be pulled.
const DWORD impactResume = Native(0x00952757), impactCleanup = Native(0x009527B1);
const DWORD displayResume = Native(0x00952796);
__declspec(naked) void ImpactGate() {
    __asm {
        cmp dword ptr [ebp-10h], 4341002
        je delayed
        cmp dword ptr [ebp-10h], 4341003
        je delayed
        cmp dword ptr [ebp-10h], 4341005
        je delayed
        push dword ptr [ebp-94h]
        jmp dword ptr [impactResume]
    delayed:
        jmp dword ptr [impactCleanup]
    }
}
int __stdcall DisplayChase(unsigned char* mob, int damage, int skill) {
    const auto& state = Current();
    if (skill == 4331004 || !mob || !state.cursor || damage <= 0 || !state.IsBlade()) return damage;
    using MobId = unsigned(__cdecl*)(const void*,unsigned);
    const auto id = reinterpret_cast<MobId>(Native(0x004E8152))(mob+0x17c,Field<unsigned>(mob,0x184));
    return Scaled(damage, 100 + state.Chase(id, GetTickCount()));
}
__declspec(naked) void ChaseDisplayGate() {
    __asm {
        push dword ptr [edi+3ch]
        push eax
        push edx
        push dword ptr [ebp-10h]
        push dword ptr [edi]
        push dword ptr [esi]
        call DisplayChase
        pop edx
        xchg eax, [esp]
        mov ecx, ebx
        jmp dword ptr [displayResume]
    }
}

using V83Patches::Patch;
const Patch patches[] = {
    {Native(0x004A77EF), "\xb8\x70\x27\xa8\x00", JobName, 0xE9},
    {Native(0x004E8F66), "\x56\x8b\x74\x24\x08", AdvancementStage, 0xE9},
    {Native(0x00460ACA), "\x83\xf8\x21", nullptr, KataraType},
    {Native(0x00460358), "\x55\x8b\xec\x56\x8b\x75\x08", ValidSlot, 0xE9},
    {Native(0x004606A0), "\x55\x8b\xec\x56\x8b\x75\x08", EquipSlot, 0xE9},
    {Native(0x005C9F9C), "\x68\x73\x02\x00\x00", OffhandLabelGate, 0xe9},
    {Native(0x004516FF), "\x89\x8e\x70\x04\x00\x00", CategoryGate, 0xE9},
    {Native(0x007647DD), "\x68\x40\x16\x40\x00", MasteryGate, 0xE9},
    {Native(0x007619B0), "\x55\x8b\xec\x53\x56\x57", VisibleGate, 0xE9},
    {Native(0x00766031), "\x55\x8b\xec\x56\x57", Select, 0xE9},
    {Native(0x00766525), "\x55\x8b\xec\x56\x57", Check, 0xE9},
    {Native(0x0050578E), "\xe8\x9f\xbb\x25\x00", CharacterTier, 0xe8},
    {Native(0x0075A768), "\xe8\xa2\xaf\xda\xff", HitEffect, 0xe8},
    {Native(0x00932D50), "\xe8\xdd\xe5\xe2\xff", CharacterTier, 0xe8},
    {Native(0x009339C8), "\xe8\x73\xf3\xff\xff", CastEffectGate, 0xe8},
    {Native(0x0096821B), "\xb8\xcd\xd5\x4d\x00", Dispatch, 0xE9},
    {Native(0x004FB08F), "\x8b\x44\x24\x04\xb9\xcc\xd5\x4d\x00", Charged, 0xE9},
    {Native(0x009512C8), "\x57\x56\x8d\x45\x94", ChainBoxGate, 0xE9},
    {Native(0x00951330), "\xe8\x41\x71\xd2\xff", FindChainTargetGate, 0xe8},
    {Native(0x00951794), "\xe8\x19\xd6\xfd\xff", DualBlade::detail::StartMelee, 0xe8},
    {Native(0x009519D3), "\xe8\xb8\x1f\xfe\xff", DualBlade::detail::ShowMelee, 0xe8},
    {Native(0x00951C08), "\x83\x7d\xec\x00\x0f\x8e\x90\x00\x00\x00", CountGate, 0xE9},
    {Native(0x00951E42), "\xe8\x40\xc1\xe3\xff", MeleeDamage, 0xe8},
    {Native(0x0078FFFA), "\x8b\x4d\x38\x85\xc9\x89\x45\xf8", MirrorBaseGate, 0xe9},
    {Native(0x008AD5A2), "\x3b\x3d\x68\x2c\xbe\x00", TabLimit, 0xE9},
    {Native(0x0096BEF8), "\xbb\x9e\xba\x3e\x00", FlashGate, 0xE9},
    {Native(0x0096B1EA), "\x3d\x5a\x78\x2f\x00", PuppetCastGate, 0xE9},
    {Native(0x0096B227), "\x05\xc8\x00\x00\x00", PuppetOffsetGate, 0xE9},
    {Native(0x007A6521), "\x3d\x5a\x78\x2f\x00", PuppetMoveGate, 0xE9},
    {Native(0x0095AEB5), "\x81\x7d\xf0\x5a\x78\x2f\x00", PuppetSpawnGate, 0xE9},
    {Native(0x0096AA49), "\x3d\x09\x26\x31\x00", HoldGate, 0xE9},
    {Native(0x0095BFEE), "\xb9\xcc\xd5\x4d\x00", ReleaseGate, 0xE9},
    {Native(0x005009BE), "\x81\xfe\xcc\xd5\x4d\x00", DurationGate, 0xE9},
    {Native(0x0094BA4D), "\x8b\x85\x6c\xff\xff\xff", ChargeWidthGate, 0xE9},
    {Native(0x00500923), "\x3d\xd0\x07\x00\x00\x75\x28", SubChargeWidthGate, 0xE9},
    {Native(0x0074C384), "\xe8\x6d\x53\x01\x00", DashCommandLevel, 0xe8},
    {Native(0x0074C76C), "\xe8\x31\x6c\x1f\x00", DashSkill, 0xe8},
    {Native(0x009310F3), "\xe8\xaa\x22\x01\x00", DashSkill, 0xe8},
    {Native(0x0094CDB4), "\xe8\xe9\x65\xff\xff", DashSkill, 0xe8},
    {Native(0x0094E2F6), "\xe8\xa7\x50\xff\xff", DashSkill, 0xe8},
    {Native(0x009678D9), "\xe8\xc4\xba\xfd\xff", DashSkill, 0xe8},
    {Native(0x009678CE), "\xe8\x2d\x80\xff\xff", DashCancelGate, 0xe8},
    {Native(0x00969E54), "\xbb\x2d\x4f\x4c\x00", DashBuffGate, 0xE9},
    {Native(0x0096A02F), "\xbb\x2d\x4f\x4c\x00", DashBuffCheck, 0xE9},
    {Native(0x0094E32C), "\xe8\x14\x2a\xba\xff", NormalSight, 0xe8},
    {Native(0x0096705F), "\xe8\xe1\x9c\xb8\xff", SkillSight, 0xe8},
    {Native(0x00631998), "\xe8\xa8\xf3\xeb\xff", MacroSight, 0xe8},
    {Native(0x0066AD86), "\xe8\x9e\xae\x0f\x00", SummonTargetType, 0xe8},
    {Native(0x006673CE), "\xe8\x76\xe9\x0f\x00", FindPuppet, 0xe8},
    {Native(0x0066DB2A), "\xe8\x1a\x82\x0f\x00", FindPuppet, 0xe8},
    {Native(0x00952BD5), "\xe8\x4d\xd4\x00\x00", AfterMelee, 0xe8},
    {Native(0x00952751), "\xff\xb5\x6c\xff\xff\xff", ImpactGate, 0xE9},
    {Native(0x0095278F), "\xff\x77\x3c\x8b\xcb\xff\x37", ChaseDisplayGate, 0xE9}
};

}

bool DualBlade::detail::OnRope(const unsigned char* physics) {
    const auto checksum = Field<unsigned>(physics, 0x12c);
    using GetRope = void*(__cdecl*)(const void*, unsigned);
    return checksum && reinterpret_cast<GetRope>(Native(0x004B1FE1))(physics + 0x124, checksum);
}

bool DualBlade::Install(HMODULE module) {
    if (reinterpret_cast<DWORD>(module) != Native(0x00400000)) return false;
    if (Installed()) return true;
    const bool success = V83Patches::Install(module, "dual_blade_install", patches);
    detail::RuntimeReady().store(success, std::memory_order_release);
    return success;
}

bool DualBlade::CreateEnabled() { return Installed() && Current().create; }
bool DualBlade::HandlePacket(const unsigned char* data, unsigned long size) {
    // Consume only the private opcode if installation failed. Native packets
    // must continue to the client dispatcher without binding any blade state.
    if (!Installed()) return data && size >= 6 && SkillPointSync::Read16(data + 4) == 0x1019;
    if (data && size >= 8 && SkillPointSync::Read16(data + 4) == 0x1019 && data[6] == 1 && data[7] >= 3) {
        // Nearby players of any job see these events. Never bind them as local buffs.
        if (Current().identity.character) detail::PlayEffect(data, size);
        return true;
    }
    unsigned now = GetTickCount();
    unsigned op = data && size >= 6 ? SkillPointSync::Read16(data + 4) : ~0u;
    if (op == 0x7d || op == 0) ClearEffects();
    if (op == 0xa1 && size >= 10) detail::RemoveVisuals(SkillPointSync::Read32(data + 6));
    auto& local = Current();
    bool snapshotApplied = false;
    bool handled = local.Receive(data, size, now, &snapshotApplied);
    if (snapshotApplied && local.IsBlade() && local.identity.character) {
        const unsigned elapsed = now - local.snapshotAt;
        detail::SetVisuals(local.identity.character, local.owlHits > 0,
            elapsed < local.finalMs ? local.finalMs - elapsed : 0,
            local.CanSpin(now) ? local.tornadoEnd - now : 0, now);
    }
    return handled;
}
void DualBlade::Reset() { ClearEffects(); Current() = {}; }
