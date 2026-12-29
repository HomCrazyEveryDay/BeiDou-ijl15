#pragma once
#include <atomic>
#include "DualBladeState.h"

namespace EquipmentCritical {
// One atomic snapshot; probability and damage always come from the same packet.
inline std::atomic<unsigned>& Snapshot() {
    static std::atomic<unsigned> value{0};
    return value;
}
inline const DualBlade::State& TimedBuffs() {
    static const DualBlade::State inactive{};
    if (!DualBlade::Installed()) return inactive;
    auto& state = DualBlade::Current();
    if (state.thornsMs) state.ExpireTimed(GetTickCount());
    return state;
}
inline bool Active() { return Snapshot().load() != 0 || TimedBuffs().thornsRate != 0; }
inline void Reset() { Snapshot().store(0); }

inline bool HandlePacket(const unsigned char* data, unsigned long size) {
    if (!data || size < 6) return false;
    const unsigned opcode = data[4] | (data[5] << 8);
    if (opcode == 0) Reset(); // fresh login, including changing accounts
    if (opcode != 0x1010) return false;
    if (size != 10 || data[6] != 1 || data[7] > 100) { Reset(); return true; }
    const unsigned damage = data[8] | (data[9] << 8);
    Snapshot().store(damage <= 1000 ? data[7] | (damage << 8) : 0);
    return true;
}

inline unsigned Footer(int count, const int* critical, unsigned original) {
    // A dagger can crit from Sharp Eyes alone. The blade server needs that
    // native bit even without any equipment or Thorns, including on Bomb.
    if (count < 1 || count > 15) return original;
    if (!Active()) {
        const auto& blade = DualBlade::Current();
        if (!DualBlade::Installed() || !(DualBlade::Job(blade.identity.job) || blade.IsBladeRogue()))
            return original;
    }
    unsigned result = 0xcc010000;
    for (int i = 0; i < count; ++i) if (critical[i]) result |= 1u << i;
    return result;
}

// Native physical damage stores a total percentage; magic stores a legacy
// value that subtracts 100 (<=200) or 200 (>200) at the critical branch.
constexpr int MagicBonus(int encoded) { return encoded - (encoded > 200 ? 200 : 100); }
constexpr int MagicDamage(int bonus) { return bonus + (bonus <= 100 ? 100 : 200); }

// Report whether this calculation supplied a source of critical chance.
// The physical gate must use the same timed and equipment snapshot as Add.
inline bool Add(int& probability, int& damage, bool magic) {
    const auto& thorns = TimedBuffs();
    if (thorns.thornsRate > 0) {
        probability = (std::max)(probability, thorns.thornsRate);
        if (magic) {
            // Compare actual bonuses, then put the chosen one back in the
            // native magic representation. 250 encodes +50, not +150.
            damage = MagicDamage((std::max)(MagicBonus(damage), thorns.thornsDamage - 100));
        } else {
            damage = (std::max)(damage, thorns.thornsDamage);
        }
    }
    const unsigned bonus = Snapshot().load();
    if (!bonus) return thorns.thornsRate > 0;
    const int addedProbability = bonus & 0xff;
    const int addedDamage = bonus >> 8;
    probability = probability > 100 - addedProbability ? 100 : probability + addedProbability;
    if (probability <= 0) return false; // damage-only equipment cannot grant critical chance
    if (!magic) {
        if (damage <= 100) damage = 150;
        damage += addedDamage;
    } else {
        const int extra = damage <= 100 ? 50 : MagicBonus(damage);
        damage = MagicDamage(extra + addedDamage);
    }
    return addedProbability > 0 || thorns.thornsRate > 0;
}

bool Install();
}
