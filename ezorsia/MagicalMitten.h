#pragma once
#include "V83Patches.h"

namespace MagicalMitten {
inline bool Install(HMODULE module) {
    // The projectile check at 008C7F3C redirects weapon 1472063 to the bow
    // case. A zero JE displacement lets the normal claw check run instead.
    const V83Patches::Patch patches[] = {
        {reinterpret_cast<DWORD>(module) + 0x4C7F4D, "\x81\x7D\x08\x3F\x76\x16\x00\x74\x49", nullptr, 0x00}
    };
    return V83Patches::Install(module, "magical_mitten_install", patches);
}
}
