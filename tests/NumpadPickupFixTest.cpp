#include "../ezorsia/NumpadPickupFix.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

void ClientLog::Append(Component, const char*, ...) {}

namespace {
void Require(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

BYTE* image;
BYTE* At(DWORD address) { return image + (address - 0x400000); }
void Jump(DWORD address, void* target) {
    auto* site = At(address);
    const DWORD relative = DWORD(target) - DWORD(site) - 5;
    site[0] = 0xE9;
    std::memcpy(site + 1, &relative, 4);
}

BYTE user[0x3200]{}, bindings[4 + 90 * 5]{}, input[0x938]{};
void* methods[5]{};
void* dispatch;
void* translate;
void* pack;
int lookups, pickups, checks;

// Run the native NumLock translation and scan/E0 packing on a private input buffer.
__declspec(naked) DWORD __cdecl Flags(DWORD scan, DWORD vk, DWORD locks) {
    __asm {
        push ebx
        push esi
        mov ebx, offset input
        mov ecx, [esp+12]
        mov eax, [esp+16]
        mov esi, 20000000h
        mov edx, [esp+20]
        mov [ebx+92Ch], edx
        call dword ptr [translate]
        movzx ecx, cl
        call dword ptr [pack]
        mov eax, esi
        pop esi
        pop ebx
        ret
    }
}

DWORD WINAPI Tick() { return 1000; }
DWORD Repeat(DWORD vk) {
    // The native repeat generator reads the saved scan from the translated VK.
    *reinterpret_cast<DWORD*>(input + 8) = 1;
    *reinterpret_cast<DWORD*>(input + 0x20) = 1;
    *reinterpret_cast<DWORD*>(input + 0x928) = 0u - vk;
    DWORD event[3]{};
    using Generate = int(__thiscall*)(void*, DWORD*);
    Require(reinterpret_cast<Generate>(At(0x59B2D2))(input, event)
        && event[0] == WM_KEYDOWN && event[1] == vk, "native repeat event");
    return event[2];
}

// Enter the two native calls at 94CD08 with the original frame layout.
__declspec(naked) void __cdecl Dispatch(void* player, DWORD flags) {
    __asm {
        push ebp
        mov ebp, esp
        push edi
        mov edi, [ebp+8]
        call dword ptr [dispatch]
        pop edi
        pop ebp
        ret
    }
}

int __fastcall Allowed(void*, void*) { return 0; }
int* __fastcall Character(void*, void*, int* ref) { ++lookups; ref[1] = 0; return ref; }
void* __fastcall Position(void*, void*) { return user + 0x3124; }
void __fastcall Pickup(void*, void*, void*) { ++pickups; }
void __fastcall Check(void*, void*, void*) { ++checks; }

void Prepare(const wchar_t* path) {
    // Only read the aligned header, code and data of the 083 file. No client startup.
    FILE* file = nullptr;
    Require(!_wfopen_s(&file, path, L"rb"), "open client");
    image = static_cast<BYTE*>(VirtualAlloc(nullptr, 0xA94000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    Require(image && fread(image, 1, 0x7E8000, file) == 0x7E8000, "private image");
    fclose(file);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(image + reinterpret_cast<IMAGE_DOS_HEADER*>(image)->e_lfanew);
    Require(nt->FileHeader.TimeDateStamp == 0x4B7C15C9 && nt->OptionalHeader.SizeOfImage == 0xA94000,
        "supported client");
    // Relocate just the absolute references used by these blocks.
    for (DWORD operand : {0x59B08D, 0x94F310, 0x94F36E, 0x94F3C7, 0x94F444, 0x94F64F, 0x95D7BA, 0x95D81A}) {
        auto& address = *reinterpret_cast<DWORD*>(At(operand));
        Require(address >= 0xBD7000 && address < 0xBF9000, "native data reference");
        address = DWORD(At(address));
    }
    *reinterpret_cast<void**>(At(0xBED5A0)) = bindings;
    *reinterpret_cast<void**>(At(0xBEC1F4)) = nullptr;
    *reinterpret_cast<void**>(At(0xBEC1F8)) = user;
    *reinterpret_cast<void**>(At(0x59B2F9)) = At(0xBF060C);
    *reinterpret_cast<void**>(At(0xBF060C)) = Tick;
    *reinterpret_cast<void**>(user + 4) = methods;
    methods[4] = Position;
    translate = At(0x59B078);
    pack = At(0x59B14E);
    dispatch = At(0x94CD08);
    for (DWORD end : {0x59B09D, 0x59B163, 0x94CDF5}) *At(end) = 0xC3;
    for (DWORD test : {0x4F0D45, 0x4F0D64, 0x57502E, 0x95F914, 0x94BE9C}) Jump(test, Allowed);
    Jump(0x425D0B, Character);
    Jump(0x50463C, Pickup);
    Jump(0xA32914, Check);
    // Stop at item and skill dispatch, before using anything.
    Jump(0x94F6A2, At(0x94FA2D));
    Jump(0x94F9E9, At(0x94FA2D));
    FlushInstructionCache(GetCurrentProcess(), image, 0xA94000);
}

void Bind(int scan, BYTE type, int action) {
    bindings[4 + scan * 5] = type;
    std::memcpy(bindings + 5 + scan * 5, &action, 4);
}
void Expect(DWORD flags, int mapped, int pickup, int check, const char* message) {
    lookups = pickups = checks = 0;
    Dispatch(user, flags);
    Require(lookups == mapped && pickups == pickup && checks == check, message);
}
}

int wmain(int argc, wchar_t** argv) {
    Require(argc == 2, "client path");
    Prepare(argv[1]);
    const DWORD on = Flags(0x52, VK_NUMPAD0, 0x20000000);
    Require(input[0x824 + VK_NUMPAD0] == 0x52, "NumLock on: numpad key");
    const DWORD heldOn = Repeat(VK_NUMPAD0);
    const DWORD off = Flags(0x52, VK_NUMPAD0, 0);
    Require(input[0x824 + VK_INSERT] == 0x52, "NumLock off: virtual Insert");
    const DWORD heldOff = Repeat(VK_INSERT);
    const DWORD insert = Flags(0xD2, VK_INSERT, 0);
    Require(on == 0x520000 && off == on && insert == 0x1520000, "physical key distinction");
    Require(heldOn == on && heldOff == off && Repeat(VK_INSERT) == insert, "repeat preserves E0");
    Bind(0x2C, 5, 50);
    Expect(on, 0, 1, 1, "reproduce hidden pickup before fix");
    Expect(heldOff, 0, 1, 1, "reproduce repeat with NumLock off");
    Expect(insert, 0, 0, 0, "unbound Insert before fix");

    auto client = reinterpret_cast<HMODULE>(image);
    auto* site = At(0x94F32E);
    const std::vector<BYTE> before(image, image + 0x6F0000);
    for (DWORD address : {0x94F31F, 0x94F32A, 0x94F32E, 0x94FA32, 0x94CD14}) {
        *At(address) ^= 1;
        Require(!NumpadPickupFix::Install(client), "reject mismatched code");
        *At(address) ^= 1;
        Require(!std::memcmp(before.data(), image, before.size()), "no partial write");
    }
    DWORD previous;
    Require(VirtualProtect(site, 5, PAGE_EXECUTE_READ, &previous), "protect code");
    Require(NumpadPickupFix::Install(client), "install production fix");
    MEMORY_BASIC_INFORMATION page{};
    Require(VirtualQuery(site, &page, sizeof(page)) && page.Protect == PAGE_EXECUTE_READ, "restore protection");
    const size_t offset = site - image;
    Require(!std::memcmp(before.data(), image, offset)
        && !std::memcmp(before.data() + offset + 5, site + 5, before.size() - offset - 5), "only five bytes touched");
    Expect(on, 0, 0, 0, "NumLock on");
    Expect(off, 0, 0, 0, "NumLock off");
    Expect(0x2C0000, 1, 1, 1, "default Z including follow-up");
    Expect(0x0B0000, 0, 0, 0, "unbound top-row zero");
    Bind(0x2C, 0, 0);
    Bind(0x0B, 5, 50);
    Expect(0x2C0000, 0, 0, 0, "unbound Z");
    Expect(0x0B0000, 1, 1, 1, "rebound top-row zero");
    for (int type : {1, 2, 5}) {
        Bind(0x52, BYTE(type), type == 5 ? 50 : type == 2 ? 2000000 : 1001004);
        Expect(insert, 1, type == 5, type == 5, "Insert skill, item or pickup still mapped");
        Expect(on, 0, 0, 0, "no alias to Insert");
        for (DWORD repeat : {heldOn, heldOff, off | 0x40000000UL})
            Expect(repeat, 0, 0, 0, "held zero");
    }
    user[0x2AE8] = 1;
    Expect(insert, 1, 0, 0, "ordinary pickup restrictions retained");
    std::puts("PASS: original reproduced, NumLock on/off, repeat, Insert, rebind, pickup checks, signatures and bounds");
}
