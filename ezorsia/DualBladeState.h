#pragma once
#include "AvatarActionIds.h"
#include "SkillPointSyncState.h"
#include "DualBladeRules.h"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace DualBlade {
namespace detail {
inline std::atomic<bool>& RuntimeReady() {
    static std::atomic<bool> ready{false};
    return ready;
}
}
inline bool Installed() { return detail::RuntimeReady().load(std::memory_order_acquire); }

inline const char* TabPath(const char* text) {
    if (!text || std::strncmp(text, "UI/UIWindow.img/", 16) != 0) return nullptr;
    if (std::strcmp(text, "UI/UIWindow.img/Skill/Tab/enabled") == 0) return "UI/UIWindow.img/Skill/DualTab/enabled";
    if (std::strcmp(text, "UI/UIWindow.img/Skill/Tab/disabled") == 0) return "UI/UIWindow.img/Skill/DualTab/disabled";
    if (std::strcmp(text, "UI/UIWindow.img/Equip/backgrnd") == 0) return "UI/UIWindow.img/Equip/dual_backgrnd";
    if (std::strcmp(text, "UI/UIWindow.img/Equip/FullBackgrnd") == 0) return "UI/UIWindow.img/Equip/dual_FullBackgrnd";
    return nullptr;
}
// v92 uses type 34 in the weapon classifier, but shares body part 10
// with type 109. Four Wp samples in the 134 family are not equippable Si.
constexpr int KataraType = 34;
constexpr int OffhandSlot = 10;
constexpr bool KataraFamily(int id) { return id / 10000 == 100 + KataraType; }
constexpr bool Katara(int id) {
    return id >= 1342000 && id <= 1342033 && (id < 1342025 || id > 1342028);
}
constexpr bool Paired(int main, int off) { return main / 10000 == 133 && Katara(off); }
constexpr bool RequiresPair(int id) {
    switch (id) {
    case 4300000: case 4301001: case 4301002: case 4311002: case 4311003:
    case 4321000: case 4321001: case 4331000: case 4331004: case 4331005:
    case 4340001: case 4341002: case 4341003: case 4341005: return true;
    default: return false;
    }
}
constexpr bool Hidden(int id, bool branch) {
    return id == 4321001 || (branch && (id == 4000001 || id == 4001344));
}
constexpr bool Copyable(int id) {
    return id != 4321002 && id != 4331003 && id != 4341003 && id != 4341004
        && (id == 0 || id == 4001334 || Skill(id));
}
constexpr int Hits(int original, int skill, int mirror) {
    return mirror && Copyable(skill) ? (std::min)(15, original * 2) : original;
}
constexpr bool ReceivesDamageBonus(int skill) {
    return skill != 4341002 && skill != 4341003 && skill != 4341004;
}
constexpr int MeleeAction(int skill, int level) {
    using namespace AvatarActionIds;
    switch (skill) {
    case 4301001: return TripleStab;
    case 4311002: return FatalBlow;
    case 4311003: return level >= 11 ? SlashStorm2 : SlashStorm1;
    case 4321001: return TornadoRush;
    case 4321002: return FlashBang;
    case 4331000: return BloodyStorm;
    case 4331003: return OwlDead;
    case 4331004: return UpperStab;
    case 4331005: return FlyingAssaulter;
    case 4341002: return FinalCut;
    case 4341003: return MonsterBombThrow;
    case 4341004: return SuddenRaid;
    case 4341005: return ChainAttack;
    default: return -1;
    }
}
constexpr int BasicAction(unsigned random) { return AvatarActionIds::SwingD1 + random % 3; }
constexpr int Scaled(int n, int percent) {
    return n <= 0 ? n : int((std::min)(std::int64_t(2147483647), std::int64_t(n) * percent / 100));
}

struct State {
    struct Target {
        unsigned oid = 0, expires = 0, bonus = 0;
    };
    Target launched[16]{};
    unsigned cursor = 0;
    int Chase(unsigned oid, unsigned now) const {
        for (const auto& target : launched)
            if (oid && target.oid == oid && int(target.expires - now) > 0) return int(target.bonus);
        return 0;
    }
    void Mark(unsigned oid, unsigned bonus, unsigned now) {
        for (auto& target : launched) {
            if (target.oid == oid) { target = {oid, now + 1200, bonus}; return; }
        }
        launched[cursor++ % 16] = {oid, now + 1200, bonus};
    }
    void ClearField() {
        for (auto& target : launched) target = {};
        flightAt = tornadoEnd = tornadoLevel = cursor = 0;
    }
    SkillPointSync::State identity;
    bool create = false, branch = false;
    int mirror = 0, owlHits = 0, owlPercent = 100, finalPercent = 100;
    int thornsRate = 0, thornsDamage = 0, darkSight = 0, tornadoLevel = 0;
    unsigned tornadoEnd = 0, flightAt = 0;
    unsigned snapshotAt = 0, finalMs = 0, thornsMs = 0;
    // Unsigned elapsed time also works across the 32-bit GetTickCount rollover.
    void ExpireTimed(unsigned now) {
        const unsigned elapsed = now - snapshotAt;
        if (finalMs && elapsed >= finalMs) { finalMs = 0; finalPercent = 100; }
        if (thornsMs && elapsed >= thornsMs) { thornsMs = 0; thornsRate = thornsDamage = 0; }
    }
    bool CanFollow(int id, int level, unsigned now) const {
        if (!IsBlade() || !flightAt || now - flightAt >= 800) return false;
        return (id == 4321001 && level == 20) || (id == 4331000 && level == 10);
    }
    void SentAttack(int id, int level, unsigned now) {
        flightAt = (id == 4331005 && level >= 10) ? now : 0;
        if (id == 4321001) tornadoEnd = tornadoLevel = 0;
    }
    bool IsBlade() const { return branch || Job(identity.job); }
    bool IsBladeRogue() const { return branch && identity.job == 400 && identity.character != 0; }
    bool CanSpin(unsigned now) const {
        return IsBlade() && tornadoLevel > 0 && int(tornadoEnd - now) > 0;
    }
    void ClearCombat() {
        mirror = owlHits = thornsRate = thornsDamage = darkSight = tornadoLevel = 0;
        owlPercent = finalPercent = 100;
        snapshotAt = finalMs = thornsMs = 0;
        ClearField();
    }
    bool Receive(const unsigned char* p, unsigned size, unsigned now, bool* snapshotApplied = nullptr) {
        if (snapshotApplied) *snapshotApplied = false;
        using SkillPointSync::Read16;
        using SkillPointSync::Read32;
        if (!p || size < 6) return false;
        unsigned op = Read16(p + 4);
        if (!op) *this = {};
        if (op == 0x7d) ClearField();
        if (op == 0x7d && size >= 12 && p[11] == 1) {
            ClearCombat();
            branch = false;
        }
        if (op != 0x1019) {
            if (op == 0x7d || op == 0x1f) identity.Observe(p, size);
            return false;
        }
        if (size < 8 || p[6] != 1) return true;
        if (p[7] == 0) {
            create = size == 9 && p[8] == 1;
            return true;
        }
        if (p[7] == 2) {
            if (size == 17 && identity.character && identity.character == Read32(p + 8) &&
                    IsBlade() && Read32(p + 12) && p[16] > 0 && p[16] <= 70)
                Mark(Read32(p + 12), p[16], now);
            return true;
        }
        // Local character snapshot. A delayed channel packet may not bind to a new character.
        if (p[7] != 1 || (size != 30 && size != 38) || !identity.character ||
            Read32(p + 8) != identity.character || Read16(p + 12) != identity.job) return true;
        if (p[14] > 1 || p[15] > 60 || p[16] > 9 || p[17] > 150 ||
            Read16(p + 18) > 200 || p[20] > 35 || Read16(p + 21) > 250 ||
            p[23] > 2 || p[24] > 20 || Read32(p + 25) > 2000 || p[29] != (size == 38)) return true;
        const unsigned slash = size == 38 ? Read32(p + 30) : 0;
        const unsigned thorns = size == 38 ? Read32(p + 34) : 0;
        if (slash > 60000 || thorns > 120000 || (!slash && Read16(p + 18) != 100)
                || (!thorns && (p[20] || Read16(p + 21)))) return true;
        if (snapshotApplied) *snapshotApplied = true;
        snapshotAt = now;
        finalMs = slash;
        thornsMs = thorns;
        branch = p[14] != 0 && (identity.job == 0 || identity.job == 400 || Job(identity.job));
        mirror = p[15];
        owlHits = p[16];
        owlPercent = owlHits ? p[17] : 100;
        finalPercent = Read16(p + 18);
        thornsRate = p[20];
        thornsDamage = Read16(p + 21);
        darkSight = p[23];
        tornadoLevel = p[24];
        tornadoEnd = now + Read32(p + 25);
        return true;
    }
};
// v83 CUser stores the vector interface, 12 bytes into CVecCtrl.
// Movement and the shared normal-attack hook must agree on landing.
inline unsigned char* Controller(const void* user) {
    if (!user) return nullptr;
    unsigned char* vector;
    std::memcpy(&vector, static_cast<const unsigned char*>(user)+0x11a4, sizeof(vector));
    return vector ? vector - 12 : nullptr;
}
inline bool Grounded(const unsigned char* controller) {
    return controller && *reinterpret_cast<void* const*>(controller+0x110) != nullptr;
}
// Only the native main thread updates character state and runs attack calculation.
inline State& Current() { static State state; return state; }
inline bool ActiveBranch() { return Installed() && Current().IsBlade(); }
inline bool UsesBladePages(int job, unsigned character) {
    if (!Installed()) return false;
    if (Job(job)) return true;
    const auto& local=Current();
    return job==400 && local.identity.character==character && local.IsBladeRogue();
}
}
