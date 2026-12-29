#include "stdafx.h"
#include "VisitorsMorph.h"
#include "VisitorsShuttle.h"
#include "DualBladeState.h"
#include "ClientLog.h"
#include "V83Patches.h"
#include <cstdio>
#include <cstring>

namespace {
#ifdef VISITORS_MORPH_TEST
constexpr DWORD Native(DWORD address) { return address + 0x10000000; }
#else
constexpr DWORD Native(DWORD address) { return address; }
#endif

using GetJob = int(__thiscall*)(void*);
using FindSkill = void*(__thiscall*)(void*, int);
using CastSkill = int(__thiscall*)(void*, int, int, void*);
using SelectAction = int(__cdecl*)(int, int, void*, int, unsigned);
using ReadInt = int(__cdecl*)(const void*, unsigned);
const auto findSkill = reinterpret_cast<FindSkill>(Native(0x0075C755));
const auto castSkill = reinterpret_cast<CastSkill>(Native(0x00966F7A));
const auto selectAction = reinterpret_cast<SelectAction>(Native(0x00766031));
const auto readInt = reinterpret_cast<ReadInt>(Native(0x00416563));
const DWORD normalResume = Native(0x0094E2B9), normalReturn = Native(0x0094E45A);
const DWORD morphNative = Native(0x004520A4);
const DWORD levelResume = Native(0x007616FD);
const DWORD dispatchResume = Native(0x009678FF), meleeDispatch = Native(0x009690AE);
const DWORD permissionResume = Native(0x0092EE2C), permissionAccepted = Native(0x0092EE96);
const DWORD damageResume = Native(0x0078E6C2), damageStore = Native(0x0079059E);
bool installed = false;
LONG missingResourceLogged = 0;

template<typename Value> Value Field(const void* object, size_t offset) {
    return *reinterpret_cast<const Value*>(static_cast<const unsigned char*>(object) + offset);
}

void* LocalUser() { return *reinterpret_cast<void**>(Native(0x00BEBF98)); }

int MorphLevel(const void* user) {
    if (!user) return 0;
    const int morph = Field<int>(user, 0x528);
    return morph >= 64 && morph <= 67 ? morph - 63 : 0;
}

int SkillBase(int skill) {
    switch (skill) {
    case 1066: case 10001066: case 20001066: case 20011066: return 1066;
    case 1067: case 10001067: case 20001067: case 20011067: return 1067;
    default: return 0;
    }
}

int __cdecl InputSkill(void* user, int baseSkill) {
    if (!MorphLevel(user)) {
        // A running Tornado Spin consumes only the normal attack key.
        if (!DualBlade::Installed() || baseSkill != 1066 || !user || user != LocalUser() || Field<int>(user, 0x528)) return 0;
        const auto& state = DualBlade::Current();
        const auto now = GetTickCount();
        if (state.CanSpin(now)) return 4321001;
        if (state.CanFollow(4321001, 20, now)) {
            using Level = int(__thiscall*)(void*, int);
            if (DualBlade::Grounded(DualBlade::Controller(user)) &&
                    reinterpret_cast<Level>(Native(0x0096004B))(user, 4321000) == 20) return 4321001;
        }
        return 0;
    }
    const auto methods = *reinterpret_cast<void***>(user);
    const int job = reinterpret_cast<GetJob>(methods[16])(user);
    if (job < 0 || job >= 3000) return 0;
    return (job / 100 == 22 || job == 2001 ? 20010000 : (job / 1000) * 10000000) + baseSkill;
}

int __cdecl Matches(void* user, int skill) {
    const int baseSkill = SkillBase(skill);
    return baseSkill && InputSkill(user, baseSkill) == skill;
}

bool LocalCharacter(const void* character) {
    const auto context = *reinterpret_cast<void**>(Native(0x00BE7918));
    return character && context && Field<void*>(context, 0x20B8) == character;
}

__declspec(naked) int __fastcall OriginalLevel(void*, void*, void*, int, void**) {
    __asm {
        push ebp
        mov ebp, esp
        push ecx
        mov [ebp-4], ecx
        jmp dword ptr [levelResume]
    }
}

int VisitorLevel(void* database, void* character, int skill, void** entry, bool casting) {
    // The follow-up has its own WZ animation and attack data but no SP entry.
    if (DualBlade::Installed() && skill == 4321001 && character) {
        int level = OriginalLevel(database, nullptr, character, 4321000, nullptr);
        void* resource = findSkill(database, skill);
        if (entry) *entry = resource;
        return resource && level > 0 && level <= 20 ? level : 0;
    }
    if (!SkillBase(skill) || !LocalCharacter(character)) return -1;
    void* user = LocalUser();
    if (!Matches(user, skill)) return -1;
    void* resource = findSkill(database, skill);
    if (entry) *entry = resource;
    if (!resource) {
        if (InterlockedCompareExchange(&missingResourceLogged, 1, 0) == 0)
            ClientLog::Append(ClientLog::Component::Lifecycle,
                "event=visitors_morph_missing_resource skill=%d", skill);
        return 0;
    }
    return casting ? MorphLevel(user) : 1;
}

int __fastcall QueryLevel(void* database, void*, void* character, int skill, void** entry) {
    const int level = VisitorLevel(database, character, skill, entry, false);
    return level >= 0 ? level : OriginalLevel(database, nullptr, character, skill, entry);
}

int __fastcall CastingLevel(void* database, void*, void* character, int skill, void** entry) {
    const int level = VisitorLevel(database, character, skill, entry, true);
    return level >= 0 ? level : OriginalLevel(database, nullptr, character, skill, entry);
}

int __fastcall SkillKey(void* user, void*, int skill, int scanCode, void* result) {
    const int replacement = InputSkill(user, 1067);
    return replacement ? castSkill(user, replacement, 0, nullptr) : castSkill(user, skill, scanCode, result);
}

int __cdecl VisitorAction(void* user, void* entry, int level) {
    if (!entry || level < 1 || level > 4 || !Matches(user, Field<int>(entry, 0))) return -1;
    return SkillBase(Field<int>(entry, 0)) == 1066 ? 16 : 17;
}

int __cdecl ChooseAction(int category, int weapon, void* entry, int level, unsigned random) {
    const int action = VisitorAction(LocalUser(), entry, level);
    return action >= 0 ? action : selectAction(category, weapon, entry, level, random);
}

int __cdecl AcceptAction(void* user, void* entry, int level, int action) {
    return action >= 0 && VisitorAction(user, entry, level) == action;
}

int __cdecl FixedDamage(void* character, void* entry, int level, void* levelData) {
    if (!entry || !LocalCharacter(character) || level != MorphLevel(LocalUser())
        || !Matches(LocalUser(), Field<int>(entry, 0))) return -1;
    return readInt(static_cast<unsigned char*>(levelData) + 0xDC, Field<unsigned>(levelData, 0xE4));
}

__declspec(naked) void NormalInput() {
    __asm {
        pushfd
        pushad
        push 1066
        push esi
        call InputSkill
        add esp, 8
        test eax, eax
        jz original
        push 0
        push 0
        push eax
        mov ecx, esi
        call dword ptr [castSkill]
        popad
        popfd
        jmp dword ptr [normalReturn]
    original:
        popad
        popfd
        lea edi, [esi+88h]
        jmp dword ptr [normalResume]
    }
}

__declspec(naked) void MorphGate() {
    __asm {
        push ecx
        push edx
        push esi
        lea eax, [ecx-88h]
        push eax
        call Matches
        add esp, 8
        pop edx
        pop ecx
        test eax, eax
        jz original
        xor eax, eax
        ret
    original:
        jmp dword ptr [morphNative]
    }
}

__declspec(naked) void Dispatch() {
    static const DWORD shuttleDispatch = Native(0x009691AC);
    __asm {
        pushfd
        pushad
        push esi
        call VisitorsShuttle::IsSkill
        add esp, 4
        test al, al
        jnz shuttle
        push esi
        push ebx
        call Matches
        add esp, 8
        test eax, eax
        jz original
        popad
        popfd
        jmp dword ptr [meleeDispatch]
    original:
        popad
        popfd
        cmp esi, 407h
        jmp dword ptr [dispatchResume]
    shuttle:
        popad
        popfd
        jmp dword ptr [shuttleDispatch]
    }
}

__declspec(naked) void ActionPermission() {
    __asm {
        pushfd
        pushad
        push edi
        push dword ptr [ebp+14h]
        push dword ptr [ebp+10h]
        push esi
        call AcceptAction
        add esp, 10h
        test eax, eax
        jz original
        popad
        popfd
        jmp dword ptr [permissionAccepted]
    original:
        popad
        popfd
        mov ecx, [ebp+10h]
        test ecx, ecx
        jmp dword ptr [permissionResume]
    }
}

__declspec(naked) void Damage() {
    __asm {
        pushfd
        pushad
        push ebx
        push dword ptr [ebp+3ch]
        push dword ptr [ebp+38h]
        push dword ptr [ebp+8]
        call FixedDamage
        add esp, 10h
        test eax, eax
        js original
        mov [esp+1ch], eax
        popad
        popfd
        jmp dword ptr [damageStore]
    original:
        popad
        popfd
        push dword ptr [ebx+0e4h]
        jmp dword ptr [damageResume]
    }
}

using V83Patches::Patch;
const Patch patches[] = {
    {Native(0x0094E2B3), "\x8d\xbe\x88\x00\x00\x00", NormalInput, 0xE9},
    {Native(0x0094FA28), "\xe8\x4d\x75\x01\x00", SkillKey, 0xE8},
    {Native(0x0096754D), "\xe8\x52\xab\xae\xff", MorphGate, 0xE8},
    {Native(0x007616F6), "\x55\x8b\xec\x51\x89\x4d\xfc", QueryLevel, 0xE9},
    {Native(0x009675D5), "\xe8\x1c\xa1\xdf\xff", CastingLevel, 0xE8},
    {Native(0x009678F9), "\x81\xfe\x07\x04\x00\x00", Dispatch, 0xE9},
    {Native(0x00950F11), "\xe8\x1b\x51\xe1\xff", ChooseAction, 0xE8},
    {Native(0x0092EE27), "\x8b\x4d\x10\x85\xc9", ActionPermission, 0xE9},
    {Native(0x0078E6BC), "\xff\xb3\xe4\x00\x00\x00", Damage, 0xE9}
};

}

bool VisitorsMorph::Install(HMODULE module) {
    if (reinterpret_cast<DWORD>(module) != Native(0x00400000)) return false;
    if (installed) return true;
    const bool success = V83Patches::Install(module, "visitors_morph_install", patches);
    installed = success;
    return success;
}
