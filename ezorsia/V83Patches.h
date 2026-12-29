#pragma once
#include "ClientLog.h"
#include <cstring>

// One installation pass for the supported 083 image. The caller owns the
// feature flag, and only publishes it after the entire table is active.
namespace V83Patches {
struct Patch {
    DWORD address;
    const char* expected;
    size_t size;
    void* target;
    unsigned char opcode;

    template<size_t N>
    Patch(DWORD at, const char (&bytes)[N], void* destination, unsigned char op)
        : address(at), expected(bytes), size(N - 1), target(destination), opcode(op) {
        static_assert(N > 1 && N <= 4097, "a patch spans at most two x86 pages");
    }
};

struct Signature {
    char text[3 * 16 + 1]{};
    Signature(const void* bytes, size_t length) {
        const char hex[] = "0123456789ABCDEF";
        const auto* data = static_cast<const unsigned char*>(bytes);
        for (size_t i = 0; i < length && i < 16; ++i) {
            text[i * 3] = hex[data[i] >> 4];
            text[i * 3 + 1] = hex[data[i] & 15];
            text[i * 3 + 2] = ' ';
        }
    }
};

struct Page {
    DWORD start;
    DWORD original;
};
struct System {
    decltype(&VirtualProtect) protect = VirtualProtect;
    decltype(&FlushInstructionCache) flush = FlushInstructionCache;
};

template<size_t N>
bool Install(HMODULE module, const char* event, const Patch (&patches)[N], const System& api = {}) {
    const DWORD base = reinterpret_cast<DWORD>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0x40 || dos->e_lfanew > 0x1000) return false;
    const auto* image = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (image->Signature != IMAGE_NT_SIGNATURE || image->FileHeader.Machine != IMAGE_FILE_MACHINE_I386
        || image->FileHeader.TimeDateStamp != 0x4B7C15C9 || image->OptionalHeader.SizeOfImage != 0xA94000) return false;
    const DWORD length = image->OptionalHeader.SizeOfImage;
    constexpr DWORD pageSize = 4096;
    Page pages[2 * N]{};
    size_t count = 0;
    for (const auto& patch : patches) {
        if (patch.address - base > length - patch.size || (patch.target && patch.size < 5)) return false;
        const auto* site = reinterpret_cast<const unsigned char*>(patch.address);
        if (std::memcmp(site, patch.expected, patch.size)) {
            ClientLog::Append(ClientLog::Component::Lifecycle,
                "event=%s success=0 reason=signature address=%08lX expected=%s actual=%s size=%u",
                event, patch.address, Signature(patch.expected, patch.size).text,
                Signature(site, patch.size).text, unsigned(patch.size));
            return false;
        }
        // Split a straddling write into pages. Never save a previous write
        // permission as the original protection for a second site on that page.
        for (DWORD page = patch.address & ~(pageSize - 1); page < patch.address + patch.size; page += pageSize) {
            size_t index = 0;
            while (index < count && pages[index].start != page) ++index;
            if (index == count) pages[count++].start = page;
        }
    }
    auto restore = [&](size_t acquired) {
        bool ok = true;
        while (acquired) {
            const auto& page = pages[--acquired];
            DWORD ignored;
            if (!api.protect(reinterpret_cast<void*>(page.start), pageSize, page.original, &ignored)) ok = false;
        }
        return ok;
    };
    for (size_t i = 0; i < count; ++i) {
        auto& page = pages[i];
        if (!api.protect(reinterpret_cast<void*>(page.start), pageSize, PAGE_EXECUTE_READWRITE, &page.original)) {
            const DWORD error = GetLastError();
            const bool restored = restore(i);
            ClientLog::Append(ClientLog::Component::Lifecycle,
                "event=%s success=0 reason=protect address=%08lX error=%lu protectionRestored=%d",
                event, page.start, error, restored);
            return false;
        }
    }
    for (const auto& patch : patches) {
        auto* site = reinterpret_cast<unsigned char*>(patch.address);
        if (!patch.target) {
            site[patch.size - 1] = patch.opcode;
            continue;
        }
        const DWORD displacement = reinterpret_cast<DWORD>(patch.target) - patch.address - 5;
        std::memset(site, 0x90, patch.size);
        site[0] = patch.opcode;
        std::memcpy(site + 1, &displacement, sizeof(displacement));
    }
    const bool flushed = api.flush(GetCurrentProcess(), module, length) != FALSE;
    if (!flushed) {
        for (const auto& patch : patches)
            std::memcpy(reinterpret_cast<void*>(patch.address), patch.expected, patch.size);
        const bool rollbackFlushed = api.flush(GetCurrentProcess(), module, length) != FALSE;
        ClientLog::Append(ClientLog::Component::Lifecycle,
            "event=%s success=0 reason=flush rollbackFlushed=%d", event, rollbackFlushed);
    }
    const bool restored = restore(count);
    ClientLog::Append(ClientLog::Component::Lifecycle,
        "event=%s version=1 success=%d patches=%u protectionRestored=%d", event, flushed, unsigned(N), restored);
    return flushed;
}
}
