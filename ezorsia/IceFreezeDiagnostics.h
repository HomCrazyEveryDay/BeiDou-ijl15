#pragma once

#include <windows.h>
#include <cstdio>
#include <cwchar>
#include "ClientLog.h"

// One local session, enabled only by logs\ice-freeze.once. Observe the native
// control flag independently of the server's row. Never retain a CMob pointer.
namespace IceFreezeDiagnostics {
namespace {
constexpr unsigned kMaxRecords = 512;
constexpr DWORD kSampleMs = 400;
struct Target {
    unsigned oid = 0, wire = 0, row = 0;
    DWORD applied = 0, sampled = 0;
    unsigned incoming = 0, outgoing = 0;
    int activity = -1;
    bool due = false;
};
Target targets[24]{};
bool checked = false;
volatile LONG owner = 0;
DWORD started = 0, lastWrite = 0;
unsigned records = 0, used = 0;
char lines[32768]{};

// Fire Demon also uses the native FREEZE flag, with its own red tint.
bool IsTrackedFreeze(unsigned id) { return id == 2121003 || id == 2211002 || id == 2221003; }

bool Active() {
    return owner && static_cast<DWORD>(owner) == GetCurrentThreadId();
}

bool EnableOnce() {
    if (checked) return Active();
    checked = true;
    wchar_t path[MAX_PATH]{};
    const auto* folder = ClientLog::Directory();
    if (!folder || !*folder || swprintf_s(path, L"%ls\\ice-freeze.once", folder) < 0
        || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES || !DeleteFileW(path)) return false;
    started = lastWrite = GetTickCount();
    InterlockedExchange(&owner, static_cast<LONG>(GetCurrentThreadId()));
    ClientLog::Append(ClientLog::Component::Trace, "ice_freeze_begin sampleMs=%lu limit=%u", kSampleMs, kMaxRecords);
    return true;
}

void Flush() {
    if (!used) return;
    HANDLE file = ClientLog::Open(ClientLog::Component::Trace);
    if (file != INVALID_HANDLE_VALUE) {
        ClientLog::Write(file, lines);
        CloseHandle(file);
    }
    used = 0;
}

Target* Find(unsigned oid, bool create = false) {
    Target* empty = nullptr;
    for (auto& t : targets) {
        if (t.oid == oid) return &t;
        if (!t.oid && !empty) empty = &t;
    }
    if (!create || !empty) return nullptr;
    empty->oid = oid;
    empty->applied = GetTickCount();
    return empty;
}

template<class T> T At(const void* p, int offset) {
    return *reinterpret_cast<const T*>(static_cast<const unsigned char*>(p) + offset);
}

struct State {
    unsigned id = 0, skill = 0;
    int flag = -1, pending = -1, local = -1, stance = -1, path = -1;
    int queued = -1, attackUp = -1, defenseUp = -1, rgb = -1;
    double x = 0, y = 0;
};
int LayerRgb(void* mob) {
    __try {
        // CMob's status renderer (0066EA26) reads this layer's color before
        // applying the tint. Query the same read-only property, never set it.
        void* layer = At<void*>(mob, 0x4c0);
        if (!layer) return -1;
        using GetColor = HRESULT(__stdcall*)(void*, DWORD*);
        auto getColor = At<GetColor>(At<void*>(layer, 0), 0xdc);
        DWORD color = 0;
        if (getColor && SUCCEEDED(getColor(layer, &color))) return static_cast<int>(color & 0xffffff);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return -1;
}
void Inspect(void* mob, State& s) {
    if (!mob) return;
    __try {
        // v83 CMob::SetTemporaryStat decodes MobStat bit 8 to +0x240,
        // followed by the source skill. +0x528 can defer control updates.
        s.flag = At<int>(mob, 0x240);
        s.skill = At<unsigned>(mob, 0x244);
        s.pending = At<int>(mob, 0x528);
        s.queued = At<int>(mob, 0x538);
        s.attackUp = At<int>(mob, 0x274);
        s.defenseUp = At<int>(mob, 0x280);
        s.rgb = LayerRgb(mob);
        auto* info = At<unsigned char*>(mob, 0x188);
        if (info) s.id = reinterpret_cast<unsigned(__cdecl*)(const void*,unsigned)>(0x004E8152)(
            info + 12, At<unsigned>(info, 20));
        // Same movement vectors as VisitorsMovementDiagnostics. Use feet,
        // not the animated head, to distinguish walking from idle animation.
        auto* local = At<unsigned char*>(mob, 0x11c);
        if (local) s.local = At<int>(local - 12, 0x18);
        auto* pos = At<unsigned char*>(mob, 0x118);
        if (!pos) return;
        pos -= 12;
        auto read = reinterpret_cast<double(__cdecl*)(const void*,unsigned)>(0x00539338);
        s.x = read(pos + 0x20, At<unsigned>(pos, 0x30));
        s.y = read(pos + 0x38, At<unsigned>(pos, 0x48));
        s.stance = At<int>(pos, 0x148);
        s.path = At<int>(pos, 0x1ac + 0x18);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void Record(const Target& t, const char* kind, DWORD now, const State* s = nullptr,
            const unsigned char* mask = nullptr) {
    if (records >= kMaxRecords) return;
    char detail[320]{};
    if (s) std::snprintf(detail, sizeof(detail),
        " mob=%u native=%d source=%u deferred=%d local=%d xy=%.1f,%.1f stance=%d path=%d in=%u out=%u action=%d"
        " rgb=%06X queued=%d attackUp=%d defenseUp=%d",
        s->id, s->flag, s->skill, s->pending, s->local, s->x, s->y, s->stance, s->path,
        t.incoming, t.outgoing, t.activity, static_cast<unsigned>(s->rgb), s->queued, s->attackUp, s->defenseUp);
    else if (mask) std::snprintf(detail, sizeof(detail), " mask=%08X", At<unsigned>(mask, 0));
    if (used + 512 >= sizeof(lines)) Flush();
    int n = std::snprintf(lines + used, sizeof(lines) - used,
        "ice_freeze ms=%lu event=%s oid=%u wire=%u row=%u age=%lu%s\r\n",
        now-started, kind, t.oid, t.wire, t.row, now-t.applied, detail);
    if (n > 0 && static_cast<size_t>(n) < sizeof(lines)-used) used += n;
    if (++records == kMaxRecords) {
        Flush();
        InterlockedExchange(&owner, 0);
    }
}
}

inline void Move(unsigned oid, unsigned char action, bool outgoing) {
    if (!Active() || !oid) return;
    if (auto* t = Find(oid)) {
        ++(outgoing ? t->outgoing : t->incoming);
        if (action != 0xff) t->activity = action & 0x7f;
    }
}

inline void Incoming(unsigned op, const unsigned char* p, unsigned long size) {
    // Incoming bytes include the four-byte transport prefix and opcode.
    if (size < 10) return;
    if (op == 0xf2 && size >= 34 && At<unsigned>(p,18) == 0 && At<unsigned>(p,22) == 0x100) {
        unsigned id = At<unsigned>(p,28), oid = At<unsigned>(p,6);
        if (oid && IsTrackedFreeze(id) && EnableOnce()) {
            if (auto* t = Find(oid, true)) {
                t->wire = id;
                t->applied = GetTickCount();
                t->due = true;
                Record(*t, "apply", t->applied);
            }
        }
        return;
    }
    if (!Active()) return;
    if (op == 0xef && size >= 13) { Move(At<unsigned>(p,6), p[12], false); return; }
    if (op != 0xed && op != 0xf3 && op != 0xee && op != 0xec) return;
    if (op == 0xee && size < 11) return;
    unsigned oid = At<unsigned>(p, op == 0xee ? 7 : 6);
    auto* t = oid ? Find(oid) : nullptr;
    if (!t) return;
    if (op == 0xee || op == 0xec) {
        // A full spawn/control packet replaces native statuses. A release has no mask.
        const unsigned offset = op == 0xec ? 27 : 28;
        const bool release = op == 0xee && !p[6];
        Record(*t, op == 0xec ? "spawn" : release ? "release" : "control", GetTickCount(),
            nullptr, !release && size >= offset + 4 ? p + offset : nullptr);
        t->due = true;
    } else if (op == 0xed || (size >= 26 && (At<unsigned>(p,22) & 0x100))) {
        Record(*t, op == 0xed ? "leave" : "cancel", GetTickCount());
        // Keep observing a stale row if a native cancel arrives without a row update.
        if (op == 0xed || !t->row) *t = {};
        else { t->wire = 0; t->due = true; }
    }
}

inline void Row(unsigned oid, const int* skills, int count) {
    unsigned skill = 0;
    for (int i = 0; i < count; ++i) if (IsTrackedFreeze(skills[i])) skill = skills[i];
    if (!oid || !(skill ? EnableOnce() : Active())) return;
    if (auto* t = Find(oid, skill != 0)) {
        t->row = skill;
        Record(*t, skill ? "row" : "clear", GetTickCount());
        if (!skill) *t = {};
        else t->due = true;
    }
}

inline void Sample(DWORD now, void* (*findMob)(unsigned)) {
    if (!Active()) return;
    for (auto& t : targets) {
        if (!t.oid || (!t.due && now-t.sampled < kSampleMs)) continue;
        State s;
        Inspect(findMob(t.oid), s);
        Record(t, "sample", now, &s);
        t.due = false;
        t.sampled = now;
        t.incoming = t.outgoing = 0;
        t.activity = -1;
        if (now-t.applied >= 20000) t = {};
    }
    if (used && now-lastWrite >= 750) { Flush(); lastWrite = now; }
}

inline void Reset() {
    if (!Active()) return;
    for (auto& t : targets) t = {};
    Flush();
}
}
