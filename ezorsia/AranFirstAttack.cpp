#include "stdafx.h"
#include "AranFirstAttack.h"
#include <cstring>

namespace {
#ifdef ARAN_FIRST_ATTACK_TEST
constexpr DWORD Native(DWORD address) { return address + 0x10000000; }
#else
constexpr DWORD Native(DWORD address) { return address; }
#endif
constexpr DWORD kRangeSite = Native(0x00951417);
const DWORD kFacingRight = Native(0x0095141D);
const DWORD kFacingLeft = Native(0x00951433);
const DWORD kReactorCaller = Native(0x0073592A);
const DWORD kObjectDeadlineResume = Native(0x00957714);
const DWORD kObjectSendAttack = Native(0x00957738);
bool g_installed = false;

// CUserLocal's melee attack has already built the action/weapon rectangle.
// EAX = left, EDX = right; the rectangle still faces left at this point.
// Change only skill 0 for an advanced Aran using a polearm. The original
// facing code then mirrors the result before CMobPool selects the targets.
__declspec(naked) void ExtendFirstAttack() {
    __asm {
        pushad
        cmp dword ptr [ebp-10h], 0
        jne original
        cmp dword ptr [ebp-4Ch], 44
        jne original
        cmp dword ptr [ebp-6Ch], -180
        jle original
        mov eax, [ebx]
        mov ecx, ebx
        call dword ptr [eax+40h]
        cmp eax, 2100
        je extendRange
        cmp eax, 2110
        jl original
        cmp eax, 2112
        jg original
    extendRange:
        mov dword ptr [ebp-6Ch], -180
    original:
        popad
        mov eax, [ebp-6Ch]
        cmp dword ptr [ebp-18h], 0
        jne facingLeft
        jmp dword ptr [kFacingRight]
    facingLeft:
        jmp dword ptr [kFacingLeft]
    }
}

// This hit routine also serves three minigame callers. Only CReactorPool's
// normal hit should use the existing action gate at 95725A as its recovery.
__declspec(naked) void ReactorRecovery() {
    __asm {
        mov eax, [ebp+4]
        cmp eax, dword ptr [kReactorCaller]
        je reactor
        mov ecx, [ebp+10h]
        mov eax, [ebp+8]
        jmp dword ptr [kObjectDeadlineResume]
    reactor:
        jmp dword ptr [kObjectSendAttack]
    }
}
}

bool AranFirstAttack::Install() {
    if (g_installed) return true;
    struct Patch {
        DWORD address;
        size_t size;
        unsigned char expected[6], replacement[6];
        void (*jump)();
        DWORD protection;
    } patches[] = {
        {kRangeSite, 6, {0x83,0x7d,0xe8,0x00,0x75,0x16}, {0xe9,0,0,0,0,0x90}, ExtendFirstAttack},
        // Only skill 0 reaches this polearm branch. Skip its extra deadline
        // store; the native action check at 9510F8 still gates each new swing.
        {Native(0x00951958), 2, {0x75,0x24}, {0xeb,0x24}},
        {Native(0x0095770E), 6, {0x8b,0x4d,0x10,0x8b,0x45,0x08}, {0xe9,0,0,0,0,0x90}, ReactorRecovery}
    };
    const unsigned char reactorCall[] = {0xe8,0x71,0x18,0x22,0x00};
    if (std::memcmp(reinterpret_cast<void*>(kReactorCaller - 5), reactorCall, sizeof(reactorCall))) return false;
    for (auto& patch : patches) {
        if (std::memcmp(reinterpret_cast<void*>(patch.address), patch.expected, patch.size)) return false;
        if (patch.jump) {
            const DWORD relative = reinterpret_cast<DWORD>(patch.jump) - (patch.address + 5);
            std::memcpy(patch.replacement + 1, &relative, sizeof(relative));
        }
    }
    size_t writable = 0;
    for (auto& patch : patches) {
        if (!VirtualProtect(reinterpret_cast<void*>(patch.address), patch.size,
                            PAGE_EXECUTE_READWRITE, &patch.protection)) break;
        ++writable;
    }
    const bool ready = writable == ARRAYSIZE(patches);
    if (ready) {
        for (const auto& patch : patches) {
            auto* site = reinterpret_cast<void*>(patch.address);
            std::memcpy(site, patch.replacement, patch.size);
            FlushInstructionCache(GetCurrentProcess(), site, patch.size);
        }
    }
    // Range and melee recovery share a page. Restore permissions in reverse.
    while (writable) {
        auto& patch = patches[--writable];
        DWORD ignored;
        VirtualProtect(reinterpret_cast<void*>(patch.address), patch.size, patch.protection, &ignored);
    }
    if (!ready) return false;
    g_installed = true;
    return true;
}
