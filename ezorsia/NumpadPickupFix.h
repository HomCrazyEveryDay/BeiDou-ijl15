#pragma once
#include "V83Patches.h"

namespace NumpadPickupFix {
template<size_t N>
inline bool Matches(DWORD address, const char (&expected)[N]) {
    char bytes[N - 1];
    SIZE_T read = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
        bytes, sizeof(bytes), &read) && read == sizeof(bytes)
        && !std::memcmp(bytes, expected, sizeof(bytes));
}

inline bool Install(HMODULE client) {
    if (!client) return false;
    const DWORD base = reinterpret_cast<DWORD>(client);
    // 083 tests scan 52h without E0 before looking up bindings. Falling through
    // to the keymap would use the dedicated Insert key's item, skill or pickup.
    // Use the native empty-slot return instead. Its caller skips the companion
    // pickup check only on a zero return. Keep both paths intact for real binds.
    if (!Matches(base + 0x54F31A, "\x83\xe0\x01\x83\xff\x52\x89\x5d\xe4\x89\x4d\xf0\x75\x42\x85\xc0\x75\x3e\x8b\xcb")
        || !Matches(base + 0x54FA32, "\x33\xc0\x8b\x4d\xf4\x5f\x5e\x64\x89\x0d\x00\x00\x00\x00\x5b\xc9\xc2\x04\x00")
        || !Matches(base + 0x54CD0D, "\xe8\xdb\x25\x00\x00\x85\xc0\x0f\x84\xdb\x00\x00\x00\xff\x75\x0c\x8b\xcf\xe8\x93\x0a\x01\x00"))
        return false;

    const V83Patches::Patch patches[] = {
        {base + 0x54F32E, "\xe8\x12\x1a\xba\xff", reinterpret_cast<void*>(base + 0x54FA32), 0xE9}
    };
    return V83Patches::Install(client, "numpad_pickup_fix", patches);
}
}
