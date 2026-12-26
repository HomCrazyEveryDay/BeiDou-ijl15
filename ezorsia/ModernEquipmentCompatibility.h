#pragma once
#include <windows.h>
#include <oleauto.h>
#include <cstring>
#include <cwchar>
#include "Memory.h"
#include "ResourceVariant.h"
#include "CrashReporter.h"
#include "ModernCapeEffects.h"
#include "ModernSetEffects.h"
#include "ModernWeaponParticles.h"
#include "ModernStandingActions.h"
#include "EquipmentGenderTooltip.h"

namespace ModernEquipmentCompatibility {
// v83 CItemInfo::GetItemIconCanvas returns an owning IWzCanvas pointer in out.
// Modern cash weapons can provide only iconRaw. NPC #i requests icon, then
// throws E_POINTER at 0099E5EB if the result is null. Retry the same native
// lookup with its raw selector; native conversion, errors and ownership stay
// intact. In particular, do not replace a valid icon or enable disabled items.
using GetIcon = void**(__thiscall*)(void*, void**, int, int, int);
static auto getIcon = reinterpret_cast<GetIcon>(0x005D3BD8);
static LONG iconReports = 0;
static LONG faceReports = 0;
static LONG capeReports = 0;

// GetEquipItem enumerates cash-weapon root names to build the v83 type mask.
// Newer IMGs also contain numeric categories for jobs absent from v83. The
// native zero-index branch throws E_FAIL for these, aborting NPC shop creation.
// Skip only additional two-digit categories in that mask; keep their original
// resources/UOL targets and all validation of supported categories untouched.
static int __stdcall AdditionalWeaponType(const wchar_t* name) {
    if (!name || name[0] < L'2' || name[0] > L'9'
        || name[1] < L'0' || name[1] > L'9' || name[2]) return false;
    const int type = (name[0] - L'0') * 10 + name[1] - L'0';
    for (int legacy : {30,31,32,33,37,38,40,41,42,43,44,45,46,47,48,49,39})
        if (type == legacy) return false;
    return true;
}
static DWORD supportedWeaponType = 0x005CD072;
static DWORD nextWeaponType = 0x005CD097;
static DWORD invalidWeaponType = 0x005CD0A9;
__declspec(naked) static void EnumerateWeaponType() {
    __asm {
        // Replay the overwritten instructions, including both cdecl arguments.
        mov ebx, eax
        test ebx, ebx
        pop ecx
        pop ecx
        jnz supported
        push eax
        push ecx
        push edx
        push esi
        call AdditionalWeaponType
        test eax, eax
        pop edx
        pop ecx
        pop eax
        jnz additional
        jmp dword ptr [invalidWeaponType]
    supported:
        jmp dword ptr [supportedWeaponType]
    additional:
        jmp dword ptr [nextWeaponType]
    }
}
static bool InstallWeaponTypeEnumeration() {
    const BYTE expected[] = {0x8b,0xd8,0x85,0xdb,0x59,0x59,0x74,0x37};
    auto site = reinterpret_cast<BYTE*>(0x005CD06A);
    if (std::memcmp(site, expected, sizeof(expected))) return false;
    BYTE patch[] = {0xe9,0,0,0,0,0x90,0x90,0x90};
    const DWORD displacement = reinterpret_cast<DWORD>(EnumerateWeaponType) - 0x005CD06F;
    std::memcpy(patch + 1, &displacement, sizeof(displacement));
    DWORD protection = 0, ignored = 0;
    if (!VirtualProtect(site, sizeof(patch), PAGE_EXECUTE_READWRITE, &protection)) return false;
    std::memcpy(site, patch, sizeof(patch));
    const bool flushed = FlushInstructionCache(GetCurrentProcess(), site, sizeof(patch)) != FALSE;
    if (!flushed) {
        std::memcpy(site, expected, sizeof(expected));
        FlushInstructionCache(GetCurrentProcess(), site, sizeof(expected));
    }
    const bool restored = VirtualProtect(site, sizeof(patch), protection, &ignored) != FALSE;
    return flushed && restored;
}

template<class F> static F Method(void* object, unsigned offset) {
    return reinterpret_cast<F>((*reinterpret_cast<void***>(object))[offset / 4]);
}

static bool Dimensions(void* canvas, int& width, int& height) {
    using GetDimension = HRESULT(__stdcall*)(void*, int*);
    return canvas && SUCCEEDED(Method<GetDimension>(canvas, 0x40)(canvas, &width))
        && SUCCEEDED(Method<GetDimension>(canvas, 0x48)(canvas, &height));
}

static void* LoadInterface(const wchar_t* name, const GUID& iid) {
    void* rm = *reinterpret_cast<void**>(0x00BF14E8);
    if (!rm) return nullptr;
    BSTR path = SysAllocString(name);
    if (!path) return nullptr;
    VARIANT missing{}, value{};
    missing.vt = VT_ERROR;
    missing.scode = DISP_E_PARAMNOTFOUND;
    using GetObject = HRESULT(__stdcall*)(void*, BSTR, VARIANT, VARIANT, VARIANT*);
    const HRESULT hr = Method<GetObject>(rm, 0x1c)(rm, path, missing, missing, &value);
    SysFreeString(path);
    IUnknown* object = value.vt == VT_UNKNOWN ? value.punkVal
        : value.vt == VT_DISPATCH ? value.pdispVal : nullptr;
    void* canvas = nullptr;
    if (SUCCEEDED(hr) && object) object->QueryInterface(iid, &canvas);
    ResourceVariant::Clear(&value);
    return canvas;
}

static void* LoadCanvas(const wchar_t* name) {
    static const GUID iid = {0x7600dc6c,0x9328,0x4bff,{0x96,0x24,0x5b,0x0f,0x5c,0x01,0x17,0x9e}};
    return LoadInterface(name, iid);
}

// v83 only builds the 128-bit pet mask for the first 100 pet outfits.
// Its membership check also indexes a 16-byte stack mask by petId % 1000,
// so modern pet IDs can write past that mask. Use the actual full-ID WZ
// mapping for newer outfits/pets; unrelated equipment keeps native behavior.
using PetMatch = int(__thiscall*)(void*, int);
using ReadSecureId = int(__cdecl*)(void*, int);
static auto petMatch = reinterpret_cast<PetMatch>(0x0046D408);
static auto readSecureId = reinterpret_cast<ReadSecureId>(0x00416563);
static LONG petReports = 0;

static int MatchPetResource(int equipmentId, int petId) {
    if (equipmentId / 10000 != 180 || petId / 10000 != 500) return 0;
    wchar_t path[96];
    swprintf_s(path, L"Character/PetEquip/%08d.img/%d", equipmentId, petId);
    static const GUID iid = {0x986515d9,0x0a0b,0x4929,{0x8b,0x4f,0x71,0x86,0x82,0x17,0x7b,0x92}};
    void* property = LoadInterface(path, iid);
    if (!property) return 0;
    static_cast<IUnknown*>(property)->Release();
    return 1;
}

static int __fastcall PetEquipment(void* self, void*, int petId) {
    const int equipmentId = readSecureId(self, *reinterpret_cast<int*>(static_cast<BYTE*>(self) + 8));
    if (equipmentId / 10000 != 180 ||
        (equipmentId >= 1802000 && equipmentId < 1802100 && petId >= 5000000 && petId < 5000128))
        return petMatch(self, petId);
    const DWORD error = GetLastError();
    const int allowed = MatchPetResource(equipmentId, petId);
    if (InterlockedIncrement(&petReports) <= 24)
        CrashReporter::RecordEvent("equipment.pet", "equipmentId=%d petId=%d allowed=%d", equipmentId, petId, allowed);
    SetLastError(error);
    return allowed;
}

static const BYTE petMaskOriginal[] = {0x99,0x8b,0xcf,0xf7,0xf9,0x83,0xfa,0x64,0x0f,0x8d,0xed,0x01,0x00,0x00};
static bool WritePetMaskBound(bool install) {
    BYTE patch[sizeof(petMaskOriginal)] = {0x2d,0,0,0,0,0x83,0xf8,0x64,0x0f,0x83,0xed,0x01,0x00,0x00};
    const int firstOutfit = 1802000;
    std::memcpy(patch + 1, &firstOutfit, sizeof(firstOutfit));
    auto site = reinterpret_cast<BYTE*>(0x005CD155);
    const BYTE* expected = install ? petMaskOriginal : patch;
    const BYTE* replacement = install ? patch : petMaskOriginal;
    if (std::memcmp(site, expected, sizeof(patch))) return false;
    DWORD protection = 0, ignored = 0;
    if (!VirtualProtect(site, sizeof(patch), PAGE_EXECUTE_READWRITE, &protection)) return false;
    std::memcpy(site, replacement, sizeof(patch));
    const bool flushed = FlushInstructionCache(GetCurrentProcess(), site, sizeof(patch)) != FALSE;
    if (!flushed) {
        std::memcpy(site, expected, sizeof(patch));
        FlushInstructionCache(GetCurrentProcess(), site, sizeof(patch));
    }
    const bool restored = VirtualProtect(site, sizeof(patch), protection, &ignored) != FALSE;
    return flushed && restored;
}

static bool InstallPetEquipment() {
    const BYTE expected[] = {0x55,0x8b,0xec,0x83,0xec,0x20,0x56,0x8b,0xf1};
    if (std::memcmp(reinterpret_cast<void*>(petMatch), expected, sizeof(expected))) return false;
    // Preserve the original 1802000..1802099 outfits. Later IDs ending in
    // 000..099 must not enter the old parser merely through modulo collision.
    if (!WritePetMaskBound(true)) return false;
    if (Memory::SetHook(true, reinterpret_cast<void**>(&petMatch), PetEquipment)) return true;
    WritePetMaskBound(false);
    return false;
}

// LoadPetAction reads the action with IWzProperty::get_item and then directly
// queries IWzProperty at 0040E2FD. Unlike ResMan::GetObject, get_item leaves an
// action-level UOL unresolved (CMS pets use fly -> jump). The empty frame list
// makes CPet throw CTerminateException(0x22000006) in swimming maps.
// Resolve only UOL results at this call site, through the same full resource
// path. Keep the original action/cache key, equipment compositor and all frames.
using AssignProperty = HRESULT(__thiscall*)(void**, void**);
static auto assignPetProperty = reinterpret_cast<AssignProperty>(0x004052AD);
static LONG petActionUolReports = 0;
static HRESULT __stdcall ResolvePetActionProperty(void** out, void** source,
    int petId, const wchar_t* action) {
    const HRESULT original = assignPetProperty(out, source);
    if (original != E_NOINTERFACE || !source || !*source
        || petId / 10000 != 500 || !action || !*action) return original;
    const DWORD error = GetLastError();
    static const GUID uolId = {0xf945bf59,0xd1ec,0x45e8,{0x8b,0xd9,0x3d,0xd1,0x1a,0xc1,0xa4,0x8a}};
    void* uol = nullptr;
    const HRESULT queried = static_cast<IUnknown*>(*source)->QueryInterface(uolId, &uol);
    void* resolved = nullptr;
    if (SUCCEEDED(queried) && uol) {
        static_cast<IUnknown*>(uol)->Release();
        wchar_t path[256];
        if (_snwprintf_s(path, _countof(path), _TRUNCATE, L"Item/Pet/%d.img/%s", petId, action) >= 0) {
            static const GUID propertyId = {0x986515d9,0x0a0b,0x4929,{0x8b,0x4f,0x71,0x86,0x82,0x17,0x7b,0x92}};
            resolved = LoadInterface(path, propertyId);
        }
        if (InterlockedIncrement(&petActionUolReports) <= 24)
            CrashReporter::RecordEvent("equipment.pet-action-uol", "petId=%d resolved=%d", petId, resolved != nullptr);
    }
    // The original assignment already released/cleared the old destination.
    // LoadInterface supplies exactly one owning reference on success.
    if (resolved) *out = resolved;
    SetLastError(error);
    return resolved ? S_OK : original;
}

__declspec(naked) static void AssignPetActionProperty() {
    __asm {
        // Caller is the verified LoadPetAction frame. -38h is a native
        // _bstr_t Data_t pointer (its first word is the action BSTR), -2Ch the
        // full pet ID. Preserve the thiscall's single stack argument cleanup.
        mov eax, dword ptr [ebp - 38h]
        test eax, eax
        jz action_ready
        mov eax, dword ptr [eax]
    action_ready:
        push eax
        push dword ptr [ebp - 2Ch]
        push dword ptr [esp + 12]
        push ecx
        call ResolvePetActionProperty
        ret 4
    }
}

static bool InstallPetActionUols() {
    const BYTE expected[] = {0xe8,0xab,0x6f,0xff,0xff};
    auto site = reinterpret_cast<BYTE*>(0x0040E2FD);
    if (std::memcmp(site, expected, sizeof(expected))) return false;
    DWORD protection = 0, ignored = 0;
    if (!VirtualProtect(site, sizeof(expected), PAGE_EXECUTE_READWRITE, &protection)) return false;
    const DWORD displacement = reinterpret_cast<DWORD>(AssignPetActionProperty) - 0x0040E302;
    std::memcpy(site + 1, &displacement, sizeof(displacement));
    const bool flushed = FlushInstructionCache(GetCurrentProcess(), site, sizeof(expected)) != FALSE;
    if (!flushed) {
        std::memcpy(site, expected, sizeof(expected));
        FlushInstructionCache(GetCurrentProcess(), site, sizeof(expected));
    }
    const bool restored = VirtualProtect(site, sizeof(expected), protection, &ignored) != FALSE;
    return flushed && restored;
}

// Observe the original compositor without changing its arguments or result.
// Its output is ZList<ZRef<PetActionFrame>>: count +8, head +12,
// ZRef value +4, and the frame's owning canvas pointer +12.
using LoadPetAction = void(__thiscall*)(void*, void*, int, int, void*);
static auto loadPetAction = reinterpret_cast<LoadPetAction>(0x0040E1A5);
static LONG petRenderReports = 0;
static bool PetFrameSummary(void* output, int& frames, void*& canvas) {
    __try {
        auto list = static_cast<BYTE*>(output);
        frames = *reinterpret_cast<int*>(list + 8);
        if (frames <= 0 || frames > 1000) return false;
        auto head = *reinterpret_cast<BYTE**>(list + 12);
        if (!head) return false;
        auto frame = *reinterpret_cast<BYTE**>(head + 4);
        if (!frame) return false;
        canvas = *reinterpret_cast<void**>(frame + 12);
        return canvas != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static void __fastcall PetAction(void* self, void*, void* pet, int action, int equipmentId, void* output) {
    const int petId = pet ? *static_cast<int*>(pet) : 0;
    const bool trace = petId >= 5000128 && petId < 5010000
        && InterlockedIncrement(&petRenderReports) <= 24;
    if (trace) {
        const DWORD error = GetLastError();
        CrashReporter::RecordEvent("equipment.pet-render", "stage=begin petId=%d action=%d equipmentId=%d", petId, action, equipmentId);
        SetLastError(error);
    }
    loadPetAction(self, pet, action, equipmentId, output);
    if (trace) {
        const DWORD error = GetLastError();
        int frames = -1, width = 0, height = 0;
        void* canvas = nullptr;
        const bool valid = PetFrameSummary(output, frames, canvas);
        if (valid) Dimensions(canvas, width, height);
        static const wchar_t* actions[] = {L"move",L"stand0",L"stand1",L"jump",L"fly",L"hungry",L"rest0",L"rest1",L"hang"};
        void* base = nullptr;
        if (action >= 0 && action < 9) {
            wchar_t path[96];
            swprintf_s(path, L"Item/Pet/%d.img/%s/0", petId, actions[action]);
            base = LoadCanvas(path);
        }
        // Native fallback copies the base frame list; composition creates a
        // distinct canvas. Compare COM identity, not arbitrary interface addresses.
        IUnknown* actualIdentity = nullptr;
        IUnknown* baseIdentity = nullptr;
        static const GUID unknown = {0,0,0,{0xc0,0,0,0,0,0,0,0x46}};
        if (canvas) static_cast<IUnknown*>(canvas)->QueryInterface(unknown, reinterpret_cast<void**>(&actualIdentity));
        if (base) static_cast<IUnknown*>(base)->QueryInterface(unknown, reinterpret_cast<void**>(&baseIdentity));
        const int sameBase = actualIdentity && baseIdentity ? actualIdentity == baseIdentity : -1;
        CrashReporter::RecordEvent("equipment.pet-render", "stage=end petId=%d action=%d equipmentId=%d frames=%d canvas=%d size=%dx%d sameBase=%d", petId, action, equipmentId, frames, valid, width, height, sameBase);
        if (actualIdentity) actualIdentity->Release();
        if (baseIdentity) baseIdentity->Release();
        if (base) static_cast<IUnknown*>(base)->Release();
        SetLastError(error);
    }
}
static bool InstallPetRenderingTrace() {
    const BYTE expected[] = {0xb8,0x5f,0x6c,0xa7,0x00,0xe8,0xe9,0x29,0x65,0x00};
    return !std::memcmp(reinterpret_cast<void*>(loadPetAction), expected, sizeof(expected))
        && Memory::SetHook(true, reinterpret_cast<void**>(&loadPetAction), PetAction);
}

// Called only at the two default-canvas assignments inside LoadFaceAction.
// Preserve real expression artwork; replace a missing/1x1 legacy placeholder
// only when the same accessory has a real info/image canvas. The full canvas
// carries the original origin, brow anchor and z. No IMG or WZ object is edited.
static void __stdcall FaceImage(void** canvas, int itemId, int faceId) {
    if (itemId < 1010000 || itemId >= 1020000) return;
    const DWORD error = GetLastError();
    int width = 0, height = 0;
    const bool valid = Dimensions(*canvas, width, height);
    bool recovered = false;
    if (!*canvas || (valid && width == 1 && height == 1)) {
        wchar_t path[96];
        swprintf_s(path, L"Character/Accessory/%08d.img/info/image", itemId);
        void* image = LoadCanvas(path);
        int imageWidth = 0, imageHeight = 0;
        if (Dimensions(image, imageWidth, imageHeight) && imageWidth > 0 && imageHeight > 0
            && (imageWidth > 1 || imageHeight > 1)) {
            if (*canvas) static_cast<IUnknown*>(*canvas)->Release();
            *canvas = image;
            recovered = true;
        } else if (image) {
            static_cast<IUnknown*>(image)->Release();
        }
    }
    if ((recovered || itemId == 1012823 || itemId == 1012634)
        && InterlockedIncrement(&faceReports) <= 24) {
        CrashReporter::RecordEvent("equipment.face",
            "itemId=%d faceId=%d legacy=%dx%d infoImage=%d", itemId, faceId, width, height,
            recovered ? 1 : 0);
    }
    SetLastError(error);
}

static DWORD assignCanvas = 0x0041E42B;
static HRESULT __stdcall FinishFaceCanvas(void** canvas, BYTE* frame,
    DWORD caller, HRESULT original) {
    const DWORD error = GetLastError();
    const int itemId = *reinterpret_cast<int*>(frame - 0x130);
    const int faceId = *reinterpret_cast<int*>(frame - 0x138);
    // The native VARIANT/UOL conversion can yield no canvas. Canvas QI then
    // returns E_NOINTERFACE; the old bridge skipped recovery on that HRESULT.
    // Retry the SAME accessory/expression/frame through ResMan before the
    // native numbered-child fallback. Do not invent artwork or swallow errors.
    if (original == E_NOINTERFACE && !*canvas
        && itemId >= 1010000 && itemId < 1020000
        && (caller == 0x004081B7 || caller == 0x0040911E)) {
        // Order verified against EXE 0045E8C0, table 00BEC284. Invalid
        // expression indexes use blink, matching LoadFaceAction 00407B8C.
        static const wchar_t* expressions[] = {L"blink",L"hit",L"smile",L"troubled",L"cry",
            L"angry",L"bewildered",L"stunned",L"vomit",L"oops",L"cheers",L"chu",L"wink",
            L"pain",L"glitter",L"blaze",L"shine",L"love",L"despair",L"hum",L"bowing",L"hot",L"dam"};
        int expression = *reinterpret_cast<int*>(frame - 0x134);
        if (expression < 0 || expression >= static_cast<int>(_countof(expressions))) expression = 0;
        // Exact _bstr_t keys used for the accessory parent query at
        // 004080AF / 00409019. The face's modulo key is not interchangeable.
        auto holder = *reinterpret_cast<const wchar_t***>(frame - (caller == 0x004081B7 ? 0x40 : 0x30));
        const wchar_t* key = holder ? *holder : nullptr;
        wchar_t path[192];
        if (key && *key && _snwprintf_s(path, _countof(path), _TRUNCATE,
            L"Character/Accessory/%08d.img/%s/%s/default", itemId, expressions[expression], key) >= 0) {
            void* resolved = LoadCanvas(path);
            int width = 0, height = 0;
            if (Dimensions(resolved, width, height) && width > 0 && height > 0) {
                *canvas = resolved; // LoadCanvas transfers one owning reference.
                original = S_OK;
                if (InterlockedIncrement(&faceReports) <= 24)
                    CrashReporter::RecordEvent("equipment.face-recovery", "itemId=%d faceId=%d expression=%d resolved=1",
                        itemId, faceId, expression);
            } else if (resolved) static_cast<IUnknown*>(resolved)->Release();
        }
    }
    if (SUCCEEDED(original)) FaceImage(canvas, itemId, faceId);
    SetLastError(error);
    return original;
}
__declspec(naked) static void AssignFaceCanvas() {
    __asm {
        // Preserve the original thiscall stack. EBP is the
        // caller's LoadFaceAction frame, with the IDs saved before iteration.
        push dword ptr [esp + 4]
        call dword ptr [assignCanvas]
        cmp eax, 80004002h
        je finish_canvas
        test eax, eax
        js done
    finish_canvas:
        pushfd
        pushad
        mov ebx, esp
        sub esp, 528
        and esp, -16
        fxsave [esp]
        push eax
        push dword ptr [ebx + 36]
        push ebp
        lea eax, [ebp - 14h]
        push eax
        call FinishFaceCanvas
        mov dword ptr [ebx + 28], eax
        fxrstor [esp]
        mov esp, ebx
        popad
        popfd
    done:
        ret 4
    }
}

static bool InstallFaceImages() {
    const BYTE first[] = {0xe8,0x74,0x62,0x01,0x00};
    const BYTE second[] = {0xe8,0x0d,0x53,0x01,0x00};
    if (std::memcmp(reinterpret_cast<void*>(0x004081B2), first, sizeof(first))
        || std::memcmp(reinterpret_cast<void*>(0x00409119), second, sizeof(second))) return false;
    auto a = reinterpret_cast<BYTE*>(0x004081B2);
    auto b = reinterpret_cast<BYTE*>(0x00409119);
    DWORD protectionA = 0, protectionB = 0, ignored = 0;
    // This runs during startup, before either avatar call site executes.
    // Acquire both pages before writing either call; a denied protection
    // change must leave the original instructions intact.
    if (!VirtualProtect(a, 5, PAGE_EXECUTE_READWRITE, &protectionA)) return false;
    if (!VirtualProtect(b, 5, PAGE_EXECUTE_READWRITE, &protectionB)) {
        VirtualProtect(a, 5, protectionA, &ignored);
        return false;
    }
    const DWORD displacementA = reinterpret_cast<DWORD>(AssignFaceCanvas) - 0x004081B7;
    const DWORD displacementB = reinterpret_cast<DWORD>(AssignFaceCanvas) - 0x0040911E;
    std::memcpy(a + 1, &displacementA, 4);
    std::memcpy(b + 1, &displacementB, 4);
    const bool flushedA = FlushInstructionCache(GetCurrentProcess(), a, 5) != FALSE;
    const bool flushedB = FlushInstructionCache(GetCurrentProcess(), b, 5) != FALSE;
    if (!flushedA || !flushedB) {
        std::memcpy(a, first, 5);
        std::memcpy(b, second, 5);
        FlushInstructionCache(GetCurrentProcess(), a, 5);
        FlushInstructionCache(GetCurrentProcess(), b, 5);
    }
    const bool restoredA = VirtualProtect(a, 5, protectionA, &ignored) != FALSE;
    const bool restoredB = VirtualProtect(b, 5, protectionB, &ignored) != FALSE;
    return flushedA && flushedB && restoredA && restoredB;
}

static void** __fastcall ItemIcon(void* self, void*, void** out,
    int itemId, int useIcon, int disabled) {
    const bool traceCape = itemId == 1103568 && InterlockedIncrement(&capeReports) <= 8;
    if (traceCape) {
        const DWORD error = GetLastError();
        CrashReporter::RecordEvent("equipment.icon", "itemId=%d stage=begin useIcon=%d disabled=%d",
            itemId, useIcon, disabled);
        SetLastError(error);
    }
    void** result = getIcon(self, out, itemId, useIcon, disabled);
    if (out && !*out && useIcon) {
        result = getIcon(self, out, itemId, 0, disabled);
        if (InterlockedIncrement(&iconReports) <= 24) {
            const DWORD error = GetLastError();
            CrashReporter::RecordEvent("equipment.icon",
                "itemId=%d disabled=%d iconRaw=%d", itemId, disabled, *out ? 1 : 0);
            SetLastError(error);
        }
    }
    if (traceCape) {
        const DWORD error = GetLastError();
        CrashReporter::RecordEvent("equipment.icon", "itemId=%d stage=end canvas=%d",
            itemId, out && *out ? 1 : 0);
        SetLastError(error);
    }
    return result;
}

// CUIItem::OnMouseButton creates a drag layer before checking its icon. The
// 2026-11-03 dump has a null canvas at 0081D5CC -> Gr2D_DX8+7998 for ETC slot 39.
// Stop at the existing empty-slot exit, before any layer/VARIANT is allocated.
// Do not change GetItemIconCanvas's null contract for its other callers.
static DWORD inventoryDragReady = 0x0081D4BC;
static DWORD inventoryDragEmpty = 0x0081D894;
using DecodeItemId = int(__thiscall*)(void*);
static auto decodeDragItemId = reinterpret_cast<DecodeItemId>(0x0042873D);
static LONG missingDragReports = 0;

static int __stdcall CanDragInventoryItem(void* item) {
    const int id = decodeDragItemId(static_cast<unsigned char*>(item) + 0x0C);
    void* canvas = nullptr;
    // Same raw selector as the native drag path; the native cache owns its own
    // reference. Release our extra lookup result before letting native code run.
    ItemIcon(*reinterpret_cast<void**>(0x00BE78D8), nullptr, &canvas, id, 0, 0);
    if (canvas) {
        static_cast<IUnknown*>(canvas)->Release();
        return true;
    }
    if (InterlockedIncrement(&missingDragReports) <= 16) {
        const DWORD error = GetLastError();
        CrashReporter::RecordEvent("inventory.icon", "skip drag with missing icon itemId=%d", id);
        SetLastError(error);
    }
    return false;
}

__declspec(naked) static void InventoryDragIconGuard() {
    __asm {
        cmp esi, edi
        je empty
        pushad
        push esi
        call CanDragInventoryItem
        test eax, eax
        popad
        jz empty
        jmp dword ptr [inventoryDragReady]
    empty:
        jmp dword ptr [inventoryDragEmpty]
    }
}

static bool InstallInventoryDragIconGuard() {
    const BYTE expected[] = {0x3B,0xF7,0x0F,0x84,0xD8,0x03,0x00,0x00};
    auto site = reinterpret_cast<BYTE*>(0x0081D4B4);
    if (std::memcmp(site, expected, sizeof(expected))) return false;
    BYTE patch[] = {0xE9,0,0,0,0,0x90,0x90,0x90};
    const DWORD displacement = reinterpret_cast<DWORD>(InventoryDragIconGuard) - 0x0081D4B9;
    std::memcpy(patch + 1, &displacement, sizeof(displacement));
    DWORD protection = 0, ignored = 0;
    if (!VirtualProtect(site, sizeof(patch), PAGE_EXECUTE_READWRITE, &protection)) return false;
    std::memcpy(site, patch, sizeof(patch));
    const bool flushed = FlushInstructionCache(GetCurrentProcess(), site, sizeof(patch)) != FALSE;
    if (!flushed) {
        std::memcpy(site, expected, sizeof(expected));
        FlushInstructionCache(GetCurrentProcess(), site, sizeof(expected));
    }
    const bool restored = VirtualProtect(site, sizeof(patch), protection, &ignored) != FALSE;
    return flushed && restored;
}

static bool Install() {
    const auto base = reinterpret_cast<const BYTE*>(GetModuleHandleW(nullptr));
    if (reinterpret_cast<DWORD>(base) != 0x00400000) return false;
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.TimeDateStamp != 0x4B7C15C9
        || nt->OptionalHeader.SizeOfImage != 0xA94000) return false;
    const BYTE expected[] = {0xb8,0x47,0x47,0xa9,0x00,0xe8,0xb6,0xcf,0x48,0x00};
    if (std::memcmp(reinterpret_cast<void*>(getIcon), expected, sizeof(expected))) return false;
    const bool icon = Memory::SetHook(true, reinterpret_cast<void**>(&getIcon), ItemIcon);
    const bool inventoryDrag = InstallInventoryDragIconGuard();
    CrashReporter::RecordEvent("inventory.icon", "drag guard installed=%d", inventoryDrag);
    const bool weaponTypes = InstallWeaponTypeEnumeration();
    const bool face = InstallFaceImages();
    const bool pet = InstallPetEquipment();
    const bool petActionUol = InstallPetActionUols();
    const bool petTrace = InstallPetRenderingTrace();
    const bool capeEffects = ModernCapeEffects::Install();
    const bool standingActions = ModernStandingActions::Install();
    CrashReporter::RecordEvent("equipment.standing-actions","installed=%d",standingActions);
    ModernSetEffects::Install(capeEffects);
    ModernWeaponParticles::Install(capeEffects);
    const bool genderTitle = EquipmentGenderTooltip::Install();
    CrashReporter::RecordEvent("equipment.compat", "install icon=%d faceImage=%d petEquipment=%d petRenderTrace=%d petActionUol=%d", icon, face, pet, petTrace, petActionUol);
    CrashReporter::RecordEvent("equipment.cape-effect", "install=%d", capeEffects);
    CrashReporter::RecordEvent("equipment.set-effect", "install=%d", capeEffects);
    CrashReporter::RecordEvent("equipment.weapon-types", "install=%d", weaponTypes);
    CrashReporter::RecordEvent("equipment.gender-title", "install=%d", genderTitle);
    return icon && inventoryDrag && weaponTypes && face && pet && petActionUol && capeEffects && genderTitle;
}
}
