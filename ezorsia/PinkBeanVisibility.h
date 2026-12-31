#pragma once

#include <windows.h>
#include <climits>
#include <string>
#include "Client.h"

namespace PinkBeanVisibility {
// Ordinary effects use 14A4, Combo Tempest uses 14A5 (00935744).
// Leave the next field overlay group at 1508 above the body.
constexpr LONG BodyZ = static_cast<LONG>(0xC00614A6u);

inline bool IsBody(const void* mob) {
    if (!mob) return false;
    __try {
        // Same CMob template and accessor as the Zakum / Horntail checks
        // in CMob's native layer update. Never retain the mob or template.
        auto* info = *reinterpret_cast<const BYTE* const*>(static_cast<const BYTE*>(mob) + 0x188);
        if (!info) return false;
        using ReadId = unsigned(__cdecl*)(const void*, unsigned);
        return reinterpret_cast<ReadId>(0x004E8152)(info + 0x0c,
            *reinterpret_cast<const unsigned*>(info + 0x14)) == 8820001;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline void RaiseBody(void* mob) {
    if (!IsBody(mob)) return;
    __try {
        // CMob+4C0 owns the animated body, including the reflect wind-up.
        // Leave the head vector, hit boxes and independent effects alone.
        void* layer = *reinterpret_cast<void**>(static_cast<BYTE*>(mob) + 0x4C0);
        if (!layer) return;
        using PutZ = HRESULT(__stdcall*)(void*, LONG);
        auto putZ = (*reinterpret_cast<PutZ**>(layer))[0xB4 / sizeof(void*)];
        if (putZ) putZ(layer, BodyZ);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // Native ordering has already been applied.
    }
}

inline bool IsReflectWindup(const void* mob) {
    // PB's only skill2 is 145/2. The loader (006813BA) subtracts one
    // from WZ action=2 and the client (0066E854) adds the skill base 21.
    constexpr int skill2 = 21 + (2 - 1);
    __try {
        // Only the one-time action overrides movement (00664D0D).
        // Read it without resolving movement frames or timing the buff.
        const auto* bytes = static_cast<const BYTE*>(mob);
        using ReadAction = int(__cdecl*)(const void*, unsigned);
        return reinterpret_cast<ReadAction>(0x00416563)(bytes + 0x3C0,
            *reinterpret_cast<const unsigned*>(bytes + 0x3C8)) == skill2;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct DamageLayout {
    int liftRows;
    int compact;
    int wideSteps;

    // At 00669216 the renderer uses the row only for vertical spacing.
    // Keep the original row for all hit matching and damage reconciliation.
    int Step() const { return compact ? 15 : 30; }
    int DisplayLine(int row) const {
        const int extra = row > 0 && wideSteps ? (row < wideSteps ? row : wideSteps) : 0;
        return row + extra + liftRows;
    }
    int DrawY(int headY, int row) const { return headY - 15 - DisplayLine(row) * Step(); }
};

inline DamageLayout LayoutFor(const void* mob, int compact) {
    if (!IsBody(mob)) return {0, compact, 0};
    // Use the native 15 px grid for both lifts: 105 px while the skull
    // is animating, 30 px otherwise (including the persistent shield).
    const int liftRows = IsReflectWindup(mob) ? 7 : 2;
    // Double the row increment for normal 30 px gaps. Keep compact
    // spacing at 600p and after the first four gaps at 720p.
    if (compact || Client::m_nGameHeight == 600) return {liftRows, 1, 0};
    return {liftRows, 1, Client::m_nGameHeight == 720 ? 4 : INT_MAX};
}
}
