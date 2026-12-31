#pragma once
#include <windows.h>

namespace MobInitializationFix {
bool Install(HMODULE client);
bool InstallStatusQueueInit(HMODULE client);
}
