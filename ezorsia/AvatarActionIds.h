#pragma once

// Stable wire indices. Do not renumber the five Evan or two outfit actions.
namespace AvatarActionIds {
constexpr int NativeCount = 162;
constexpr int EvanCount = 5;
constexpr int FloatingStand1 = 167, FloatingStand2 = 168;
enum : int {
    SwingD1 = 169, SwingD2, StabD1, TripleStab, FlyingAssaulter,
    TornadoDash, TornadoRush, TornadoDashStop, FatalBlow, SlashStorm1, SlashStorm2,
    BloodyStorm, FlashBang, OwlDead, UpperStab, ChainPull, ChainAttack,
    MonsterBombPrepare, MonsterBombThrow, SuddenRaid, FinalCutPrepare, FinalCut, Count
};
static_assert(Count == 191, "v92 Dual Blade action map");
}
