#pragma once
#include <windows.h>

namespace VisitorsShuttle {
inline bool IsOs4Skill(int skill) {
    return skill == 1065 || skill == 10001065 || skill == 20001065 || skill == 20011065;
}
inline bool IsSkill(int skill) {
    switch (skill) {
    case 1089: case 10001089: case 20001089: case 20011089: // Christmas sleigh
        return true;
    default:
        return IsOs4Skill(skill);
    }
}
int SkillForJob(int job, int vehicle);
bool Install(HMODULE module);
}
