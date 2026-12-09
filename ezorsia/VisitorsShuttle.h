#pragma once
#include <windows.h>

namespace VisitorsShuttle {
inline bool IsSkill(int skill) {
    switch (skill) {
    case 1065: case 10001065: case 20001065: case 20011065: // OS4
    case 1089: case 10001089: case 20001089: case 20011089: // Christmas sleigh
        return true;
    default:
        return false;
    }
}
int SkillForJob(int job, int vehicle);
bool Install(HMODULE module);
}
