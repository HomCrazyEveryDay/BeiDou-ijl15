#include "stdafx.h"
#include "EvanSpReset.h"
#include "DualBladeState.h"
#include "MixedDyeResources.h"
#include "ClientLog.h"
#include <cstring>

namespace {
#ifdef EVAN_SP_RESET_TEST
constexpr DWORD Native(DWORD address) { return address + 0x10000000; }
#else
constexpr DWORD Native(DWORD address) { return address; }
#endif
bool installed = false;
bool IsEvan(int job) { return job == 2001 || job == 2200 || (job >= 2210 && job <= 2218); }

// GMS 084 A56BA9: ordinary scrolls are not Evan scrolls. Dedicated
// suffixes 5..9 select pairs 0..4, each with two separate growth books.
int SelectGroup(int job, int suffixMinusOne, int stage) {
    if (DualBlade::Job(job)) {
        if (!DualBlade::Installed()) return -1;
        stage = DualBlade::BudgetStage(job);
    }
    if (IsEvan(job)) {
        if (suffixMinusOne < 4 || suffixMinusOne > 8) return -1;
        const int pair = suffixMinusOne - 4;
        return stage >= pair * 2 + 1 ? 0x100 + pair : -1;
    }
    return suffixMinusOne >= 0 && suffixMinusOne < 4 && stage >= suffixMinusOne + 1 ? suffixMinusOne : -1;
}

using FormatString = void*(__cdecl*)(char**, const char*, ...);
const auto nativeFormat = reinterpret_cast<FormatString>(Native(0x00445B4B));
void Notice() {
    char message[256]{};
    WideCharToMultiByte(936, 0,
        L"\u8fd9\u5f20\u5377\u8f74\u4e0d\u9002\u7528\u4e8e\u5f53\u524d\u804c\u4e1a\u6216\u8f6c\u6570\u3002\u9f99\u795e\u8bf7\u4f7f\u7528\u5bf9\u5e94\u6210\u957f\u9636\u6bb5\u7684\u4e13\u7528\u6280\u80fd\u91cd\u7f6e\u5377\u8f74\u3002\u9053\u5177\u672a\u6d88\u8017\u3002",
        -1, message, sizeof(message), nullptr, nullptr);
    // Native formatter allocates a ZXString; Notice owns and releases its
    // by-value argument (083 992AD5). Do not free it again in the DLL.
    char* text = nullptr;
    nativeFormat(&text, "%s", message);
    using Show = int(__cdecl*)(char*, int, int, int, int);
    reinterpret_cast<Show>(Native(0x009929DD))(text, 0, 0, 0, 0);
}
int __stdcall Route(int job, int group, int stage) {
    const int result = SelectGroup(job, group, stage);
    if (result < 0) Notice();
    return result;
}
const DWORD getJob = Native(0x008D8298);
const DWORD rejected = Native(0x00A0C73D);
const DWORD evanAllocation = Native(0x00A0C7EB);
const DWORD ordinaryAllocation = Native(0x00A0C892);
__declspec(naked) void Gate() {
    __asm {
        push eax
        push esi
        mov ecx, [ebp+0ch]
        call dword ptr [getJob]
        movsx eax, ax
        push eax
        call Route
        cmp eax, -1
        je invalid
        test eax, 100h
        jz ordinary
        sub eax, 100h
        mov esi, eax
        push 0d4h
        jmp dword ptr [evanAllocation]
    ordinary:
        mov esi, eax
        push 0d4h
        jmp dword ptr [ordinaryAllocation]
    invalid:
        jmp dword ptr [rejected]
    }
}

// 084 8E8019 uses SkillEx tabs 1..10; 083 incorrectly uses the four
// ordinary Reset/SP tabs. Keep the list index (pair * 2) zero based.
const DWORD tabResume = Native(0x008B3E1E);
__declspec(naked) void TabNumber() {
    __asm {
        inc esi
        mov eax, esp
        push edi
        push edi
        push eax
        push esi
        jmp dword ptr [tabResume]
    }
}

// v83 builds the same ZArray<int> of job IDs in the source and target
// dialogs. Use the actual array length, including on a fresh advancement.
template <class T> T& At(void* object, int offset) {
    return *reinterpret_cast<T*>(static_cast<BYTE*>(object) + offset);
}
int BladePages(void* dialog) {
    if (!DualBlade::Installed()) return 0;
    auto* jobs = At<int*>(dialog, 0x7c);
    if (!jobs || jobs[-1] < 1 || jobs[-1] > 6 || jobs[0] != 400) return 0;
    if (jobs[-1] == 1 && !DualBlade::Current().IsBlade()) return 0;
    for (int page = 1; page < jobs[-1]; ++page)
        if (jobs[page] != DualBlade::ResetJob(page)) return 0;
    return jobs[-1];
}
int __cdecl ResetStage(int job) {
    if (DualBlade::Installed() && DualBlade::Job(job)) return DualBlade::BudgetStage(job);
    return reinterpret_cast<int(__cdecl*)(int)>(Native(0x004E8F66))(job);
}
// Only comparisons and cross-stage calculations use a scroll group. Native
// list retrieval at 8B2C7E / 8B5843 continues indexing by the real job page.
int __stdcall SourceGroup(void* dialog) {
    const int page = At<int>(At<void*>(dialog, 0x84), 0x3c);
    return BladePages(dialog) ? DualBlade::ResetGroup(page) : page;
}
__declspec(naked) void DrawSourceGroup() {
    __asm {
        push dword ptr [ebp-10h]
        call SourceGroup
        mov ecx, [ebp-10h]
        ret
    }
}
__declspec(naked) void CheckSourceGroup() {
    __asm {
        push esi
        call SourceGroup
        mov edi, [ebp+8]
        ret
    }
}

using MixedDyeResources::Object;
Object ResetLabel(int page, bool selected, bool skillWindow = false) {
    wchar_t path[80]{};
    // The matching 092 Skill canvas includes a novice tab and uses the
    // opposite state names. All twelve corresponding pixel planes match.
    if (skillWindow)
        swprintf_s(path, L"UI/UIWindow.img/Skill/DualTab/%ls/%d", selected ? L"disabled" : L"enabled", page + 1);
    else
        swprintf_s(path, L"UI/UIWindow.img/Reset/SP/DualTab/%ls/%d", selected ? L"enabled" : L"disabled", page);
    return MixedDyeResources::ReadCanvas(Native(0x00BF14E8), path);
}
Object TabLabel(int page, bool selected) {
    auto label = ResetLabel(page, selected);
    if (label.p) return label;
    return ResetLabel(page, selected, true);
}

using Refresh = void(__thiscall*)(void*);
using Select = void(__thiscall*)(void*, int);
using Add = void(__thiscall*)(void*, void*, void*, int);
bool PopulateTabs(void* tab, int pages, int group, bool target, int selected) {
    // Match 8B13F7..8B1423: the original control distributes the available
    // 170 pixels. Its mouse handler rejects disabled entries before selection.
    At<int>(tab, 0x34) = 1;
    At<int>(tab, 0x38) = 0;
    auto clear = reinterpret_cast<Refresh>(Native(0x004DE491));
    clear(tab);
    for (int page = 0; page < 6; ++page) {
        auto on = TabLabel(page, true);
        auto off = TabLabel(page, false);
        if (!on.p || !off.p) {
            clear(tab);
            ClientLog::Append(ClientLog::Component::Lifecycle, "event=dual_reset_missing_tab page=%d", page);
            return false;
        }
        // AddItem owns both references. Draw reads +14 for other entries
        // and +18 (second argument) for the selected one at 4DDC81.
        reinterpret_cast<Add>(Native(0x004DE0E2))(tab, off.detach(), on.detach(),
            DualBlade::ResetAllowed(page, pages, group, target));
    }
    reinterpret_cast<Select>(Native(0x004DE4A1))(tab, selected);
    return true;
}

void __fastcall SourceTabs(void* dialog, void*) {
    const int pages = BladePages(dialog);
    if (!pages) {
        reinterpret_cast<Refresh>(Native(0x008B24B1))(dialog);
        return;
    }
    auto* tab = At<void*>(dialog, 0x84);
    // v83 also calls this on every scroll. Keep the existing control, selected
    // page and references until the dialog closes.
    if (At<int>(tab, 0x48) == 6) return;
    At<int>(dialog, 0xc8) = 0;
    PopulateTabs(tab, pages, At<int>(dialog, 0xd0), false, 0);
}

void __fastcall SourceSelect(void* dialog, void*, int page) {
    const int pages = BladePages(dialog);
    if (pages) {
        int& previous = At<int>(dialog, 0xc8);
        if (!DualBlade::ResetAllowed(page, pages, At<int>(dialog, 0xd0), false)) {
            At<int>(At<void*>(dialog, 0x84), 0x3c) = previous;
            return;
        }
        if (page != previous) {
            At<int>(dialog, 0xcc) = 0;
            At<int>(At<void*>(dialog, 0x8c), 0x38) = 0;
        }
    }
    reinterpret_cast<Select>(Native(0x008B23ED))(dialog, page);
}

constexpr int BladeTabId = 2000;
bool CreateTargetTabs(void* dialog, int pages, int group, int selected) {
    // Same constructor and ZRef lifetime as the source CCtrlTab. CreateCtrl
    // registers a second owning ZRef in CWnd's child list (4DFD9E..4DFE09).
    using Alloc = void*(__thiscall*)(void*, int);
    using Init = void*(__thiscall*)(void*);
    using Assign = void*(__thiscall*)(void*, void*);
    using Create = void(__thiscall*)(void*, void*, int, int, int, int, int, int);
    void* mem = reinterpret_cast<Alloc>(Native(0x00403065))(reinterpret_cast<void*>(Native(0x00BF0B00)), 0x68);
    if (!mem) return false;
    auto* tab = reinterpret_cast<Init>(Native(0x004DD4FF))(mem);
    struct TabRef {
        void* unused = nullptr;
        void* object = nullptr;
        ~TabRef() { reinterpret_cast<Refresh>(Native(0x0042893B))(this); }
    } owner;
    reinterpret_cast<Assign>(Native(0x0042854D))(&owner, tab);
    reinterpret_cast<Create>(Native(0x004DD790))(tab, dialog, BladeTabId, 1, 5, 63, 170, 0);
    return PopulateTabs(tab, pages, group, true, selected);
}
void __fastcall TargetTabs(void* dialog, void*) {
    reinterpret_cast<Refresh>(Native(0x008B56EE))(dialog);
    const int pages = BladePages(dialog);
    if (!pages) return;
    const int group = At<int>(dialog, 0xc8);
    const int sourceJob = At<int>(dialog, 0xc4) / 10000;
    int selected = -1;
    for (int page = 0; page < pages; ++page) {
        if (!DualBlade::ResetAllowed(page, pages, group, true)) continue;
        if (selected == -1 || sourceJob == DualBlade::ResetJob(page)) selected = page;
    }
    // +C8 is used only as a page by this dialog. +D0 in the source and the
    // scroll item sent to the server always retain their original group.
    At<int>(dialog, 0xc8) = selected >= 0 ? selected : 0;
    At<int>(dialog, 0xc0) = 0;
    if (selected >= 0) CreateTargetTabs(dialog, pages, group, selected);
}
void __fastcall TargetNotify(void* dialog, void*, int id, int message, int page) {
    const int pages = BladePages(dialog);
    if (!pages || id != BladeTabId || message != 500) {
        using Notify = void(__thiscall*)(void*, int, int, int);
        reinterpret_cast<Notify>(Native(0x008B42FD))(dialog, id, message, page);
        return;
    }
    int& current = At<int>(dialog, 0xc8);
    if (page == current || !DualBlade::ResetAllowed(page, pages, DualBlade::ResetGroup(current), true)) return;
    current = page;
    At<int>(dialog, 0xc0) = 0;
    At<int>(At<void*>(dialog, 0x84), 0x38) = 0;
    reinterpret_cast<Refresh>(Native(0x008B568C))(dialog);
}

thread_local bool evanHeading = false;
void __fastcall DrawHeading(void* dialog, void*, int stage) {
    if (BladePages(dialog)) return; // The native child control draws all six labels.
    struct Scope {
        bool previous;
        ~Scope() { evanHeading = previous; }
    } scope{evanHeading};
    // The existing target dialog stores the selected source skill at +C4.
    // Deriving the flag avoids changing its allocation size or object ABI.
    evanHeading = IsEvan(*reinterpret_cast<int*>(static_cast<char*>(dialog) + 0xC4) / 10000);
    using Draw = void(__thiscall*)(void*, int);
    reinterpret_cast<Draw>(Native(0x008B4E13))(dialog, stage);
}
void* __cdecl FormatHeading(char** output, const char* format, int stage) {
    return nativeFormat(output, evanHeading ? "UI/UIWindow.img/SkillEx/Tab/disabled/%d" : format,
        stage + (evanHeading ? 1 : 0));
}

struct Signature { DWORD address; const char* expected; size_t size; };
struct Patch { Signature signature; BYTE opcode; void* target; const char* bytes; DWORD protection; };
// Generated from the verified GMS 083 image, not searched for at runtime.
const auto targetNotify = &TargetNotify;
Patch patches[] = {
    {{Native(0x008B23CF), "\xe8\xdd\x00\x00\x00", 5}, 0xE8, SourceTabs, nullptr, 0},
    {{Native(0x008B1643), "\xe8\xa5\x0d\x00\x00", 5}, 0xE8, SourceSelect, nullptr, 0},
    {{Native(0x008B19ED), "\x8b\x40\x3c\x8b\x4d\xf0", 6}, 0xE8, DrawSourceGroup, nullptr, 0},
    {{Native(0x008B294A), "\x8b\x7d\x08\x8b\x40\x3c", 6}, 0xE8, CheckSourceGroup, nullptr, 0},
    {{Native(0x008B2B01), "\xe8\x60\x64\xc3\xff", 5}, 0xE8, ResetStage, nullptr, 0},
    {{Native(0x008B2B54), "\xe8\x0d\x64\xc3\xff", 5}, 0xE8, ResetStage, nullptr, 0},
    {{Native(0x008B42D4), "\xe8\x15\x14\x00\x00", 5}, 0xE8, TargetTabs, nullptr, 0},
    {{Native(0x00B3FB28), "\xfd\x42\x8b\x00", 4}, 0, nullptr, reinterpret_cast<const char*>(&targetNotify), 0},
    {{Native(0x00486582), "\x83\xfa\x04", 3}, 0, nullptr, "\x83\xfa\x09", 0},
    {{Native(0x00A0C7C1), "\x8d\x4e\x01\x3b\xc1\x0f\x8c\x71\xff\xff\xff\x8b\x4d\x0c\xe8\xc4\xba\xec\xff\x0f\xbf\xc0\x50\xe8\xa7\x24\x00\x00\x85\xc0\x59\x68\xd4\x00\x00\x00\x0f\x84\xa7\x00\x00\x00", 42}, 0xE9, Gate, nullptr, 0},
    {{Native(0x008B3C36), "\x68\x7d\x0b\x00\x00", 5}, 0, nullptr, "\x68\x6c\x0a\x00\x00", 0},
    {{Native(0x008B3D16), "\x68\x7e\x0b\x00\x00", 5}, 0, nullptr, "\x68\x6d\x0a\x00\x00", 0},
    {{Native(0x008B3E18), "\x8b\xc4\x57\x57\x50\x56", 6}, 0xE9, TabNumber, nullptr, 0},
    {{Native(0x008B3E9D), "\x0f\x9c\xc0", 3}, 0, nullptr, "\x0f\x9e\xc0", 0},
    {{Native(0x008B3F97), "\x0f\x9c\xc0", 3}, 0, nullptr, "\x0f\x9e\xc0", 0},
    {{Native(0x008B439B), "\xe8\x73\x0a\x00\x00", 5}, 0xE8, DrawHeading, nullptr, 0},
    {{Native(0x008B5491), "\xe8\xb5\x06\xb9\xff", 5}, 0xE8, FormatHeading, nullptr, 0}
};
const Signature dependencies[] = {
    {Native(0x008B2C70), "\x8b\x86\x84\x00\x00\x00\x8b\x40\x3c\x8b\x4e\x7c\x53\x57\x8b\x3c\x81", 17},
    {Native(0x008B5838), "\x8b\x86\xc8\x00\x00\x00\x8b\x4e\x7c\x53\x57\x8b\x3c\x81", 14},
    {Native(0x008B23ED), "\x8b\x44\x24\x04\x56\x8b\xf1\x6a\x01\x89", 10},
    {Native(0x008B42FD), "\x55\x8b\xec\x81\x7d\x08\xd1\x07\x00\x00", 10},
    {Native(0x008B568C), "\x56\x8b\xf1\x6a\x01\xe8\x94\x01\x00\x00", 10},
    {Native(0x004DDC81), "\x3b\x73\x3c\x75\x05\x83\xc0\x18\xeb\x03\x83\xc0\x14", 13},
    {Native(0x004DD4FF), "\xb8\xac\x65\xa8\x00", 5},
    {Native(0x004DD790), "\x55\x8b\xec\x56\x8b\xf1", 6},
    {Native(0x004DE0E2), "\xb8\xf8\x66\xa8\x00", 5},
    {Native(0x004DE491), "\x83\x61\x3c\x00\x83\x61\x5c\x00", 8},
    {Native(0x004DE4A1), "\x8b\x44\x24\x04\x85\xc0", 6},
    {Native(0x004DFD9E), "\x8b\x4b\x24\x6a\x00\x53\xe8\x11\x00\x00\x00", 11},
    {Native(0x0042854D), "\x55\x8b\xec\x51\x51", 5},
    {Native(0x0042893B), "\x56\x8b\xf1\x83\x7e\x04", 6},
    {Native(0x008B4393), "\xff\xb7\xc8\x00\x00\x00\x8b\xcf", 8},
    {Native(0x00A0C7B1), "\x4e\xe8\xe1\xba\xec\xff\x0f\xbf\xc0\x50\xe8\xa6\xc7\xad\xff\x59", 16}
};
bool Check(const Signature& signature) {
    if (std::memcmp(reinterpret_cast<void*>(signature.address), signature.expected, signature.size) == 0) return true;
    ClientLog::Append(ClientLog::Component::Lifecycle, "event=evan_sp_reset_install success=0 reason=signature address=%08lX", signature.address);
    return false;
}
void Restore(size_t count) {
    while (count) {
        auto& p = patches[--count];
        DWORD ignored;
        VirtualProtect(reinterpret_cast<void*>(p.signature.address), p.signature.size, p.protection, &ignored);
    }
}
}

bool EvanSpReset::Install(HMODULE module) {
    if (reinterpret_cast<DWORD>(module) != Native(0x00400000)) return false;
    if (installed) return true;
    auto* base = reinterpret_cast<unsigned char*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0x40 || dos->e_lfanew > 0x1000) return false;
    const auto* pe = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (pe->Signature != IMAGE_NT_SIGNATURE || pe->FileHeader.Machine != IMAGE_FILE_MACHINE_I386
        || pe->FileHeader.TimeDateStamp != 0x4B7C15C9 || pe->OptionalHeader.SizeOfImage != 0xA94000) return false;
    for (const auto& p : patches) if (!Check(p.signature)) return false;
    for (const auto& s : dependencies) if (!Check(s)) return false;
    size_t count = 0;
    for (auto& p : patches) {
        if (!VirtualProtect(reinterpret_cast<void*>(p.signature.address), p.signature.size, PAGE_EXECUTE_READWRITE, &p.protection)) {
            Restore(count);
            return false;
        }
        ++count;
    }
    for (const auto& p : patches) {
        auto* site = reinterpret_cast<unsigned char*>(p.signature.address);
        if (p.opcode) {
            std::memset(site, 0x90, p.signature.size);
            site[0] = p.opcode;
            const DWORD relative = reinterpret_cast<DWORD>(p.target) - p.signature.address - 5;
            std::memcpy(site + 1, &relative, 4);
        } else std::memcpy(site, p.bytes, p.signature.size);
    }
    installed = FlushInstructionCache(GetCurrentProcess(), base, pe->OptionalHeader.SizeOfImage) != FALSE;
    if (!installed) {
        for (const auto& p : patches) std::memcpy(reinterpret_cast<void*>(p.signature.address), p.signature.expected, p.signature.size);
        FlushInstructionCache(GetCurrentProcess(), base, pe->OptionalHeader.SizeOfImage);
    }
    Restore(count);
    ClientLog::Append(ClientLog::Component::Lifecycle, "event=evan_sp_reset_install version=2 success=%d patches=%u", installed,
        unsigned(sizeof(patches) / sizeof(patches[0])));
    return installed;
}
