#include "stdafx.h"
#include "MageSynergy.h"
#include "AbsoluteDefenseSync.h"
#include "DreamCanvas.h"
#include "MobStatusCanvas.h"
#include "PinkBeanVisibility.h"
#include "EvanPursuit.h"
#include "IceFreezeDiagnostics.h"

#include <climits>
#include <oaidl.h>
#include <vector>

namespace {
constexpr unsigned short kOpcodeKillMonster = 0x00ED;
constexpr unsigned short kOpcodeMageSynergy = 0x101A;
constexpr unsigned char kProtocolVersion = 1;
constexpr unsigned char kSubFrostMark = 1;
constexpr unsigned char kSubDetonation = 2;
constexpr unsigned char kSubChainImpact = 3;
constexpr unsigned char kSubDebuffRow = 4;
constexpr unsigned char kSubOwnPoison = 5;
constexpr int kChainLightningSkillId = 2221006;
constexpr int kChainLines = 3;
constexpr int kPendingCount = 128;
constexpr DWORD kPendingMs = 2500;
constexpr DWORD kMaxReplyWaitMs = 750;
constexpr DWORD kLineIntervalMs = 120;
constexpr int kEffectZ = static_cast<int>(0xC00614A4);
constexpr size_t kMaxRows = 256;
constexpr size_t kMaxDetonations = 32;
constexpr int kMaxDetonationLines = 4;

const wchar_t* const kDetonationEffectPath = L"Skill/211.img/skill/2111002/effect";

struct DamageNumber {
    int damage = 0;
    bool critical = false;
};

struct ImpactLine {
    DamageNumber original, settled;
    int x, y;
    PinkBeanVisibility::DamageLayout layout;
    bool hit;
};

struct ChainTarget {
    void* mob; // Identity only. Delayed lines always use the native impact snapshot.
    unsigned int actor, oid;
    DWORD recordedAt, lastShownAt, waitingSince;
    unsigned long long serial;
    int count, next, extra;
    bool confirmed, delayed, waitingOnMark;
    ImpactLine lines[kChainLines];
};

struct TimedStatus {
    DWORD since = 0, duration = 0;
    bool active(DWORD now) const { return now - since < duration; }
};

struct StatusEntry {
    unsigned oid = 0;
    unsigned flags = 0;
    int skills[MobStatusCanvas::MaxSkills]{};
    int count = 0;
    TimedStatus frost, ownPoison;
    DWORD retryAt = 0;
    IUnknown* layer = nullptr;
    void* origin = nullptr; // Identity only. The layer owns its attached vector.
    MobStatusCanvas::Layout shown;
};

struct PendingDetonation {
    unsigned int oid = 0;
    int x = 0;
    int y = 0;
    PinkBeanVisibility::DamageLayout layout{};
    int lineCount = 0;
    int nextLine = 0;
    unsigned long nextAt = 0;
    DamageNumber lines[kMaxDetonationLines] = {};
};

ChainTarget g_pending[kPendingCount] = {};
int g_nextPending = 0;
unsigned long long g_serial = 0;
SRWLOCK g_pendingLock = SRWLOCK_INIT;
thread_local int g_incomingDepth = 0;
thread_local unsigned int g_incomingActor = 0;

struct ChainLock {
    ChainLock() { AcquireSRWLockExclusive(&g_pendingLock); }
    ~ChainLock() { ReleaseSRWLockExclusive(&g_pendingLock); }
};

std::vector<StatusEntry> g_rows;
MobStatusCanvas::ArtCache g_art;
std::vector<PendingDetonation> g_detonations;

unsigned short ReadU16(const unsigned char* data) {
    return static_cast<unsigned short>(data[0] | (static_cast<unsigned short>(data[1]) << 8));
}

int ReadI32(const unsigned char* data) {
    return static_cast<int>(static_cast<unsigned int>(data[0])
        | (static_cast<unsigned int>(data[1]) << 8)
        | (static_cast<unsigned int>(data[2]) << 16)
        | (static_cast<unsigned int>(data[3]) << 24));
}

unsigned int ReadU32(const unsigned char* data) {
    return static_cast<unsigned int>(ReadI32(data));
}

void* FindMob(unsigned int objectId) {
    if (!objectId) return nullptr;
    using FindMobFunc = void* (__thiscall*)(void*, unsigned int);
    void* pool = *reinterpret_cast<void**>(0x00BEBFA4);
    return pool ? reinterpret_cast<FindMobFunc>(0x00441AE8)(pool, objectId) : nullptr;
}

VARIANT MissingVar() {
    VARIANT v{};
    v.vt = VT_ERROR;
    v.scode = DISP_E_PARAMNOTFOUND;
    return v;
}

using MoveFunc = HRESULT(__stdcall*)(void*, int, int, VARIANT, VARIANT);

void ReleaseCom(IUnknown*& obj) {
    IUnknown* old = obj;
    obj = nullptr;
    if (old) DreamCanvas::Release(old);
}

void ReleaseRow(StatusEntry& entry) {
    ReleaseCom(entry.layer);
    entry.origin = nullptr;
    entry.shown = {};
}

struct Anchor {
    int x = 0, y = 0;
    void* origin = nullptr;
};

IUnknown* MakeStatusLayer(const Anchor& at, const MobStatusCanvas::Layout& layout) {
    using namespace MixedDyeResources;
    try {
        auto graphics = *reinterpret_cast<void**>(0x00BF14EC);
        if (!graphics) return nullptr;
        auto factory = reinterpret_cast<Factory>(GetProcAddress(GetModuleHandleW(L"PCOM.dll"), "PcCreateObject"));
        auto canvas = MobStatusCanvas::Compose(factory, layout, g_art);
        VARIANT source{};
        source.vt = VT_UNKNOWN;
        source.punkVal = static_cast<IUnknown*>(canvas.p);
        Object layer;
        using CreateLayer = HRESULT(__stdcall*)(void*, int, int, unsigned, unsigned, int, VARIANT, VARIANT, void**);
        Check(Method<CreateLayer>(graphics, 0x64)(graphics, at.x, at.y, layout.width(),
            MobStatusCanvas::Size, kEffectZ, source, MissingVar(), &layer.p));
        if (!layer.p) return nullptr;
        if (at.origin) {
            VARIANT origin{};
            origin.vt = VT_UNKNOWN;
            origin.punkVal = static_cast<IUnknown*>(at.origin);
            Check(Method<HRESULT(__stdcall*)(void*,VARIANT)>(layer.p,0x64)(layer.p,origin));
            Check(Method<MoveFunc>(layer.p,0x90)(layer.p,at.x,at.y,MissingVar(),MissingVar()));
        }
        Check(Method<HRESULT(__stdcall*)(void*, int)>(layer.p, 0x11c)(layer.p, 1));
        Check(Method<HRESULT(__stdcall*)(void*, unsigned)>(layer.p, 0xe0)(layer.p, 0xffffffff));
        return static_cast<IUnknown*>(layer.detach());
    } catch (...) {
        return nullptr;
    }
}

void UpdateStatusLayer(StatusEntry& entry, const Anchor& at, const MobStatusCanvas::Layout& layout, DWORD now) {
    if (entry.retryAt && static_cast<long>(now - entry.retryAt) < 0) return;
    if (entry.layer && entry.origin == at.origin && entry.shown == layout) {
        if (at.origin || SUCCEEDED(DreamCanvas::Method<MoveFunc>(entry.layer, 0x90)(
                entry.layer, at.x, at.y, MissingVar(), MissingVar()))) return;
    }
    auto* layer = MakeStatusLayer(at, layout);
    ReleaseRow(entry);
    entry.layer = layer;
    entry.origin = at.origin;
    entry.shown = layout;
    entry.retryAt = layer ? 0 : now + 200;
}

bool ReadMobCenter(void* mob, int& x, int& y) {
    __try {
        void* pos = *reinterpret_cast<void**>(static_cast<unsigned char*>(mob) + 0x120);
        if (!pos) return false;
        using GetCoord = int (__thiscall*)(void*);
        x = reinterpret_cast<GetCoord>(0x00403CB7)(pos);
        y = reinterpret_cast<GetCoord>(0x00403CDE)(pos);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadStatusAnchor(void* mob, int width, Anchor& at) {
    // Native monster buffs sit below the HP bar. The bar itself can reach
    // 30 game pixels above the body, so leave a separate lane above both.
    constexpr int clearance = 34;
    __try {
        auto* bytes = static_cast<unsigned char*>(mob);
        auto* info = *reinterpret_cast<unsigned char**>(bytes + 0x188);
        if (info) {
            using TemplateId = unsigned (__cdecl*)(const void*, unsigned);
            const unsigned id = reinterpret_cast<TemplateId>(0x004E8152)(info + 0x0c, *reinterpret_cast<unsigned*>(info + 0x14));
            if ((id >= 8800003 && id <= 8800010) || (id >= 8800103 && id <= 8800110)) {
                // CMob updates this vector from the current frame's head (00665B06).
                // Zakum's head point is on the palm, while the top of the body
                // rectangle can be inside the next arm. Follow the actual vector.
                at.origin = *reinterpret_cast<void**>(bytes + 0x120);
                at.x = -width / 2;
                at.y = -MobStatusCanvas::Size / 2;
                return at.origin != nullptr;
            }
        }
        RECT bounds{};
        using GetMobRect = int (__thiscall*)(void*, RECT*, int);
        reinterpret_cast<GetMobRect>(0x00664559)(mob, &bounds, 1);
        if (bounds.left < bounds.right && bounds.top < bounds.bottom) {
            at.x = (bounds.left + bounds.right - width) / 2;
            at.y = bounds.top - clearance - MobStatusCanvas::Size;
            return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (!ReadMobCenter(mob, at.x, at.y)) return false;
    at.x -= width / 2;
    at.y -= 35 + clearance + MobStatusCanvas::Size;
    return true;
}

void RefreshMobHpBarTimer(void* mob) {
    if (!mob) return;
    __try {
        DWORD clockPtr = *reinterpret_cast<DWORD*>(0x00BF060C);
        const DWORD now = clockPtr ? reinterpret_cast<DWORD(WINAPI*)()>(clockPtr)() : GetTickCount();
        *reinterpret_cast<DWORD*>(static_cast<unsigned char*>(mob) + 0x4DC) = now;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void PlayMobEffect(void* mob, const wchar_t* path) {
    __try {
        void* display = *reinterpret_cast<void**>(0x00BEBF6C);
        if (!display || !mob) return;
        IUnknown* center = *reinterpret_cast<IUnknown**>(static_cast<unsigned char*>(mob) + 0x120);
        if (!center) return;
        using ShowEffect = void (__thiscall*)(void*, const wchar_t*, int, IUnknown*, int, int, void*, int);
        center->AddRef();
        reinterpret_cast<ShowEffect>(0x00439750)(display, path, 0, center, 0, 0, nullptr, kEffectZ);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool RenderDamageLine(int x, int y, const DamageNumber& line, int lineIndex, PinkBeanVisibility::DamageLayout layout) {
    __try {
        auto* displayer = *reinterpret_cast<unsigned char**>(0x00BEBF6C);
        if (!displayer) return false;
        const int drawY = layout.DrawY(y, lineIndex);
        if (line.damage <= 0) {
            using ShowMiss = void (__thiscall*)(void*, int, int, int);
            reinterpret_cast<ShowMiss>(0x00438A21)(displayer, x, drawY, 0);
            return true;
        }
        bool critical = line.critical;
        auto ready = [displayer](int off1, int off2) {
            return *reinterpret_cast<void**>(displayer + off1) && *reinterpret_cast<void**>(displayer + off2);
        };
        if (critical && !ready(0x188, 0x18C)) critical = false;
        if (!critical && !ready(0x170, 0x174)) return false;
        using ShowNumber = void (__thiscall*)(void*, int, int, int, int, int);
        reinterpret_cast<ShowNumber>(0x00437D0F)(displayer, x, drawY, line.damage, 0, critical ? 1 : 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool Live(ChainTarget& t, DWORD now) {
    if (t.mob && now - t.recordedAt > kPendingMs) t = {};
    return t.mob != nullptr;
}

bool Marked(unsigned int oid, DWORD now) {
    for (const auto& row : g_rows) {
        if (row.oid == oid && row.frost.active(now)) return true;
    }
    return false;
}

// Outgoing MAGIC_ATTACK has a 25-byte header and 14 bytes between OID and hits.
// Incoming MAGIC_ATTACK has the transport prefix and a single byte after each nonzero OID.
unsigned int TrackChain(const unsigned char* data, unsigned long size, bool remote) {
    if (!data || size < (remote ? 26u : 25u)) return 0;
    if (remote ? (ReadU16(data + 4) != 0xBC || !data[12]) : ReadU16(data) != 0x2E) return 0;
    if (ReadI32(data + (remote ? 13 : 4)) != kChainLightningSkillId) return 0;
    const unsigned int actor = remote ? ReadU32(data + 6) : 0;
    const int packed = data[remote ? 10 : 3];
    const int count = packed & 15;
    const int targets = packed >> 4;
    if ((remote && !actor) || !targets || !count || count > kChainLines) return 0;
    unsigned long offset = remote ? 26 : 25;
    const unsigned long stride = (remote ? 5 : 22) + count * 4;
    const unsigned char* entries[15]{};
    for (int i = 0; i < targets; ++i) {
        if (size < offset + 4) return 0;
        entries[i] = data + offset;
        offset += remote && !ReadU32(entries[i]) ? 4 : stride;
        if (offset > size) return 0;
    }
    for (int i = 0; i < targets; ++i) {
        ChainTarget t{};
        t.oid = ReadU32(entries[i]);
        t.mob = FindMob(t.oid);
        if (!t.mob) continue;
        t.count = count;
        t.actor = actor;
        t.recordedAt = GetTickCount();
        for (int j = 0; j < count; ++j) {
            const int value = ReadI32(entries[i] + (remote ? 5 : 18) + j * 4);
            t.lines[j].original = {value & INT_MAX, value < 0};
        }
        ChainLock lock;
        t.serial = ++g_serial;
        g_pending[g_nextPending] = t;
        g_nextPending = (g_nextPending + 1) % kPendingCount;
    }
    return actor;
}

void ConfirmChain(const unsigned char* data, unsigned long size, DWORD now) {
    if (size < 21) return;
    const unsigned int actor = ReadU32(data + 8), oid = ReadU32(data + 12);
    const int count = data[16];
    if (!oid || count < 1 || count > kChainLines || size != 21u + 8u * count) return;
    const int extra = ReadI32(data + 17 + 8 * count);
    if (extra < 0) return;
    ChainLock lock;
    for (int i = 0; i < kPendingCount; ++i) {
        // The observer's broadcast immediately precedes settlement. On the caster,
        // identical casts can already be in flight and are answered in send order.
        const int index = actor ? kPendingCount - 1 - i : i;
        auto& t = g_pending[(g_nextPending + index) % kPendingCount];
        if (!Live(t, now) || t.actor != actor || t.oid != oid || t.count != count || t.confirmed) continue;
        bool matches = true;
        for (int j = 0; j < count; ++j) {
            if (ReadI32(data + 17 + 8 * j) != t.lines[j].original.damage) matches = false;
        }
        if (!matches) continue;
        for (int j = 0; j < count; ++j) {
            const int value = ReadI32(data + 21 + 8 * j);
            t.lines[j].settled = {value & INT_MAX, value < 0};
        }
        t.confirmed = true;
        t.extra = extra;
        if (t.next == count && !extra) t = {};
        return;
    }
}

ChainTarget* FindChain(void* mob, int damage, int line, DWORD now) {
    ChainTarget* remote = nullptr;
    for (int i = 0; i < kPendingCount; ++i) {
        auto& t = g_pending[(g_nextPending + i) % kPendingCount];
        if (!Live(t, now) || t.mob != mob || line >= t.count || t.lines[line].hit
                || t.lines[line].original.damage != damage) continue;
        if (g_incomingDepth) {
            if (t.actor && t.actor == g_incomingActor) remote = &t;
        } else {
            if (!t.actor) return &t;
            if (!remote) remote = &t; // Scheduled observer callbacks can follow packet dispatch.
        }
    }
    return remote;
}

void Advance(ChainTarget& t, DWORD now) {
    ++t.next;
    t.lastShownAt = now;
    if (t.next > t.count || (t.next == t.count && t.confirmed && !t.extra)) t = {};
}

void UpdateChain(DWORD now) {
    // Only draw deferred native impacts and the single tail hit here. Never burst
    // overdue rows after a slow frame, or dereference a monster that has died.
    int i = 0;
    while (i < kPendingCount) {
        ImpactLine line{};
        int row = 0;
        unsigned long long serial = 0;
        {
            ChainLock lock;
            // One lock for idle frames. Release before invoking the game renderer.
            for (; i < kPendingCount; ++i) {
                auto& t = g_pending[i];
                if (!Live(t, now)) continue;
                row = t.next;
                const bool tail = row == t.count;
                if (tail && !t.extra) continue;
                if (row && now - t.lastShownAt < kLineIntervalMs) continue;
                auto& hit = t.lines[tail ? row - 1 : row];
                if (!hit.hit) continue;
                if (!t.confirmed) {
                    // A mark may expire in transit. Never lose native numbers
                    // when the server required no correction.
                    if (!t.delayed) continue;
                    if (now - t.waitingSince < kMaxReplyWaitMs
                            && (!t.waitingOnMark || Marked(t.oid, now))) continue;
                    for (int j = 0; j < t.count; ++j) t.lines[j].settled = t.lines[j].original;
                    t.confirmed = true;
                }
                line = hit;
                if (tail) line.settled = {t.extra, false};
                serial = t.serial;
                break;
            }
        }
        if (!serial) break;
        auto& t = g_pending[i++];
        if (!RenderDamageLine(line.x, line.y, line.settled, row, line.layout)) continue;
        ChainLock lock;
        if (t.serial == serial && t.next == row) Advance(t, now);
    }
}

StatusEntry* FindRow(unsigned oid, bool create) {
    for (auto& entry : g_rows) if (entry.oid == oid) return &entry;
    if (!create || !oid || g_rows.size() >= kMaxRows) return nullptr;
    g_rows.emplace_back();
    g_rows.back().oid = oid;
    return &g_rows.back();
}

void RemoveRow(unsigned oid) {
    for (auto it = g_rows.begin(); it != g_rows.end(); ++it) {
        if (it->oid != oid) continue;
        ReleaseRow(*it);
        g_rows.erase(it);
        return;
    }
}

void UpsertFrostMark(unsigned oid, DWORD duration, DWORD now) {
    if (!oid) {
        if (!duration) for (auto& row : g_rows) row.frost = {};
        return;
    }
    if (duration > 60000) return;
    if (auto* row = FindRow(oid, duration != 0)) row->frost = {now,duration};
}

void ReadRowPacket(const unsigned char* data, DWORD size) {
    if (size < 14) return;
    const unsigned oid = ReadU32(data + 8), flags = data[12];
    const int count = data[13];
    if (!oid || (flags & ~7u) || ((flags & MobStatusCanvas::ParalyzeFlag) && !(flags & MobStatusCanvas::PoisonFlag))
            || count > MobStatusCanvas::MaxSkills || size != 14u + 4u*count) return;
    int ids[MobStatusCanvas::MaxSkills]{};
    for (int i=0; i<count; ++i) {
        ids[i] = ReadI32(data + 14 + 4*i);
        if (ids[i] <= 0 || (i && ids[i] <= ids[i-1])) return;
    }
    IceFreezeDiagnostics::Row(oid, ids, count);
    if (auto* row = FindRow(oid, flags || count)) {
        row->flags = flags;
        row->count = count;
        std::copy_n(ids, count, row->skills);
        if (!(flags & MobStatusCanvas::ParalyzeFlag)) row->ownPoison = {};
    }
}

MobStatusCanvas::Layout VisibleRow(const StatusEntry& row, DWORD now, unsigned pursuit) {
    return MobStatusCanvas::Arrange(row.flags, row.skills, row.count, row.frost.active(now),
        row.ownPoison.active(now), pursuit == row.oid);
}

void EnqueueDetonation(const unsigned char* data, unsigned long size, unsigned long now) {
    if (size < 13) return;
    const unsigned int oid = ReadU32(data + 8);
    const int lineCount = data[12];
    if (!oid || lineCount < 1 || lineCount > kMaxDetonationLines) return;
    if (size < static_cast<unsigned long>(13 + lineCount * 5)) return;

    void* mob = FindMob(oid);
    if (!mob) return;
    int x = 0;
    int y = 0;
    if (!ReadMobCenter(mob, x, y)) return;

    PlayMobEffect(mob, kDetonationEffectPath);
    RefreshMobHpBarTimer(mob);

    PendingDetonation det{};
    det.oid = oid;
    det.x = x;
    det.y = y;
    det.layout = PinkBeanVisibility::LayoutFor(mob, 0);
    det.lineCount = lineCount;
    det.nextLine = 0;
    det.nextAt = now;
    for (int i = 0; i < lineCount; ++i) {
        const size_t off = static_cast<size_t>(13 + i * 5);
        det.lines[i].damage = ReadI32(data + off);
        det.lines[i].critical = data[off + 4] != 0;
    }

    if (RenderDamageLine(det.x, det.y, det.lines[0], 1, det.layout)) {
        det.nextLine = 1;
        det.nextAt = now + kLineIntervalMs;
    }
    if (det.nextLine < det.lineCount) {
        if (g_detonations.size() >= kMaxDetonations) {
            g_detonations.erase(g_detonations.begin());
        }
        g_detonations.push_back(det);
    }
}
}

namespace MageSynergy {
bool HandlePacket(const unsigned char* data, unsigned long size) {
    __try {
        if (!data || size < 6) return false;
        const unsigned short opcode = ReadU16(data + 4);
        IceFreezeDiagnostics::Incoming(opcode, data, size);
        if (opcode == kOpcodeKillMonster && size >= 10) {
            RemoveRow(ReadU32(data + 6));
            return false; // Native monster removal must continue.
        }
        if (opcode != kOpcodeMageSynergy) return false;
        if (size < 8 || data[6] != kProtocolVersion) return true;
        const unsigned char sub = data[7];
        const unsigned long now = GetTickCount();
        if (sub == kSubFrostMark) {
            if (size == 16) {
                UpsertFrostMark(ReadU32(data + 8), ReadU32(data + 12), now);
            }
            return true;
        }
        if (sub == kSubDetonation) {
            EnqueueDetonation(data, size, now);
            return true;
        }
        if (sub == kSubChainImpact) ConfirmChain(data, size, now);
        if (sub == kSubDebuffRow) ReadRowPacket(data, size);
        if (sub == kSubOwnPoison && size == 16) {
            if (auto* row = FindRow(ReadU32(data + 8), false)) {
                const int duration = ReadI32(data + 12);
                if (duration >= 0 && (row->flags & MobStatusCanvas::ParalyzeFlag))
                    row->ownPoison = {now, static_cast<DWORD>(duration)};
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void TrackOutgoingAttackPacket(const unsigned char* data, unsigned long size) {
    __try {
        if (data && size >= 10 && ReadU16(data) == 0xbc)
            IceFreezeDiagnostics::Move(ReadU32(data + 2), data[9], true);
        TrackChain(data, size, false);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

Impact ResolveAtNativeImpact(void* mob, int damage, int row, int compact, int& value, bool& critical) {
    if (!mob || damage < 0 || row < 0 || row >= kChainLines || (g_incomingDepth && !g_incomingActor))
        return Impact::Native;
    const DWORD now = GetTickCount();
    ChainLock lock;
    auto* target = FindChain(mob, damage, row, now);
    if (!target) return Impact::Native;
    auto& t = *target;
    const bool weakened = !t.confirmed && AbsoluteDefenseSync::ShouldSuppressLocalDamage(mob);
    const bool waiting = !t.confirmed && (t.delayed || weakened || (!t.actor && Marked(t.oid, now)));
    if (!t.actor && !t.confirmed && !waiting) {
        t = {};
        return Impact::Native;
    }
    auto& line = t.lines[row];
    if (!ReadMobCenter(mob, line.x, line.y)) {
        t = {};
        return Impact::Native;
    }
    line.layout = PinkBeanVisibility::LayoutFor(mob, compact);
    line.hit = true;
    if (t.actor && !t.confirmed && !waiting) {
        // Observers already have the amplified native numbers, even if the
        // message with the fourth line has not arrived yet.
        while (t.next < t.count && t.lines[t.next].hit) ++t.next;
        t.lastShownAt = now;
        return Impact::Native;
    }
    if (waiting || row != t.next || (t.delayed && row && now - t.lastShownAt < kLineIntervalMs)) {
        if (!t.delayed) {
            t.waitingSince = now;
            t.waitingOnMark = !t.actor && !weakened;
        }
        t.delayed = true;
        return Impact::Deferred;
    }
    value = line.settled.damage;
    critical = line.settled.critical;
    Advance(t, now);
    return Impact::Replace;
}

void Update(unsigned long now) {
    UpdateChain(now);
    IceFreezeDiagnostics::Sample(now, FindMob);
    const unsigned pursuit = g_rows.empty() ? 0 : EvanPursuit::ActiveTarget(now);
    for (size_t i = 0; i < g_rows.size();) {
        auto& row = g_rows[i];
        auto layout = VisibleRow(row, now, pursuit);
        void* mob = layout.cells ? FindMob(row.oid) : nullptr;
        if (!mob) {
            ReleaseRow(row);
            g_rows.erase(g_rows.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        Anchor at{};
        if (ReadStatusAnchor(mob, layout.width(), at)) UpdateStatusLayer(row, at, layout, now);
        else ReleaseRow(row);
        ++i;
    }

    for (size_t i = 0; i < g_detonations.size();) {
        PendingDetonation& det = g_detonations[i];
        while (det.nextLine < det.lineCount && static_cast<long>(now - det.nextAt) >= 0) {
            if (!RenderDamageLine(det.x, det.y, det.lines[det.nextLine], 1 + det.nextLine, det.layout)) {
                det.nextAt = now + 16;
                break;
            }
            ++det.nextLine;
            det.nextAt = now + kLineIntervalMs;
        }
        if (det.nextLine >= det.lineCount) {
            g_detonations.erase(g_detonations.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        ++i;
    }
}

void BeginIncomingPacket(const unsigned char* data, unsigned long size) {
    ++g_incomingDepth;
    __try {
        g_incomingActor = TrackChain(data, size, true);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_incomingActor = 0;
    }
}

void EndIncomingPacket() {
    if (g_incomingDepth > 0) --g_incomingDepth;
    g_incomingActor = 0;
}

void Reset() {
    IceFreezeDiagnostics::Reset();
    {
        ChainLock lock;
        for (auto& pending : g_pending) pending = {};
        g_nextPending = 0;
    }

    for (auto& row : g_rows) ReleaseRow(row);
    g_rows.clear();
    g_art.clear();
    g_detonations.clear();
}
}
