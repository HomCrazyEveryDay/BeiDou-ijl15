#include "stdafx.h"
#include "FieldCameraBoundsFix.h"
#include <cstring>

namespace {
BYTE* installedClient = nullptr;
DWORD boundsContinue = 0, releaseCamera = 0;

// The v83 displayer is a 0x1A8-byte allocation without HEAP_ZERO_MEMORY.
// Its constructor initializes the last number canvas at +18C, then skips the
// shake fields consumed by Update even before the first real tremble command.
// Extend only this constructor write. Active shakes still use the native code.
__declspec(naked) void InitializeCameraShake() {
    __asm {
        mov [esi+18ch], edi
        mov dword ptr [esi+190h], 0
        mov dword ptr [esi+194h], 0
        mov dword ptr [esi+198h], 0
        mov dword ptr [esi+19ch], 0
        mov dword ptr [esi+1a0h], 0
        mov dword ptr [esi+1a4h], 0
        ret
    }
}

// CAnimationDisplayer::Update asks for a CField after updating screen shake.
// During SET_CASH_SHOP the current stage is no longer a field. Skip ONLY the
// field rectangle/clamping block in that case, before constructing its VARIANT.
// The camera reference still follows native cleanup at 4378E6; shake decay,
// zero-offset reset and all subsequent animation updates remain native.
__declspec(naked) void GuardFieldBounds() {
    __asm {
        pushfd
        test eax, eax
        jz missingField
        popfd
        push 3
        mov esi, eax
        push 1
        jmp dword ptr [boundsContinue]
    missingField:
        popfd
        jmp dword ptr [releaseCamera]
    }
}

bool Read(const BYTE* address, void* output, SIZE_T size) {
    SIZE_T copied = 0;
    return ReadProcessMemory(GetCurrentProcess(), address, output, size, &copied)
        && copied == size;
}
template<SIZE_T N> bool Matches(const BYTE* address, const BYTE (&expected)[N]) {
    BYTE actual[N];
    return Read(address, actual, N) && !std::memcmp(actual, expected, N);
}

template<SIZE_T N> bool Replace(BYTE* site, const BYTE (&original)[N], const BYTE (&patch)[N]) {
    DWORD protection = 0, ignored = 0;
    if (!Matches(site, original) || !VirtualProtect(site, N, PAGE_EXECUTE_READWRITE, &protection)) return false;
    std::memcpy(site, patch, N);
    if (FlushInstructionCache(GetCurrentProcess(), site, N)
            && VirtualProtect(site, N, protection, &ignored)) return true;
    std::memcpy(site, original, N);
    FlushInstructionCache(GetCurrentProcess(), site, N);
    VirtualProtect(site, N, protection, &ignored);
    return false;
}
}

bool FieldCameraBoundsFix::Install(HMODULE client) {
    auto* base = reinterpret_cast<BYTE*>(client);
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS32 nt{};
    if (!base || !Read(base, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE
        || dos.e_lfanew < 0x40 || dos.e_lfanew > 0x1000
        || !Read(base + dos.e_lfanew, &nt, sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE
        || nt.FileHeader.Machine != IMAGE_FILE_MACHINE_I386
        || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC
        || nt.FileHeader.TimeDateStamp != 0x4B7C15C9 || nt.OptionalHeader.SizeOfImage != 0xA94000) return false;

    BYTE patch[] = {0xe9,0,0,0,0,0x90};
    const DWORD relative = reinterpret_cast<DWORD>(&GuardFieldBounds) - reinterpret_cast<DWORD>(base + 0x37846);
    std::memcpy(patch + 1, &relative, sizeof(relative));
    BYTE initialize[] = {0xe8,0,0,0,0,0x90};
    const DWORD initRelative = reinterpret_cast<DWORD>(&InitializeCameraShake) - reinterpret_cast<DWORD>(base + 0x355c0);
    std::memcpy(initialize + 1, &initRelative, sizeof(initRelative));
    auto* initSite = base + 0x355bb;
    auto* site = base + 0x37841;
    if (installedClient) return base == installedClient && Matches(site, patch) && Matches(initSite, initialize);

    const BYTE allocation[] = {0x68,0xa8,1,0,0,0xb9,0,0x0b,0xbf,0};
    const BYTE lastCanvas[] = {0x89,0xbe,0x8c,1,0,0};
    const BYTE loadAmplitude[] = {0xdd,0x83,0x90,1,0,0};
    const BYTE storeDecay[] = {0xdd,0x9e,0xa0,1,0,0};
    const BYTE original[] = {0x6a,3,0x8b,0xf0,0x6a,1};
    const BYTE lookup[] = {0xe8,0xcb,1,0,0};
    const BYTE bounds[] = {0x8d,0x4d,0xbc,0x81,0xc6,0xf0,0,0,0,0xe8,0x56,0xb7,0xfc,0xff};
    const BYTE cleanup[] = {0x83,0x4d,0xfc,0xff,0x8d,0x4d,0xf0,0xe8,0xac,0xdd,0xfd,0xff,0x8b,0x7d,0xec};
    const BYTE getField[] = {0x56,0x8b,0x35,0xd4,0xde,0xbe,0,0x85,0xf6,0x74,0x16,
        0x8b,0x46,4,0x8d,0x4e,4,0x68,0x58,0xd7,0xbe,0,0xff,0x50,0x48,0x85,0xc0,
        0x74,4,0x8b,0xc6,0x5e,0xc3,0x33,0xc0,0x5e,0xc3};
    if (!Matches(base + 0x5f9e10, allocation) || !Matches(initSite, lastCanvas)
        || !Matches(base + 0x375c8, loadAmplitude) || !Matches(base + 0x3da74, storeDecay)
        || !Matches(base + 0x3783c, lookup) || !Matches(site, original)
        || !Matches(base + 0x37847, bounds) || !Matches(base + 0x378e6, cleanup)
        || !Matches(base + 0x37a0c, getField)) return false;

    boundsContinue = reinterpret_cast<DWORD>(base + 0x37847);
    releaseCamera = reinterpret_cast<DWORD>(base + 0x378e6);
    if (!Replace(site, original, patch)) return false;
    if (!Replace(initSite, lastCanvas, initialize)) {
        Replace(site, patch, original);
        return false;
    }
    installedClient = base;
    return true;
}
