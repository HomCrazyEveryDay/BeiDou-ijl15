#pragma once
#include <windows.h>
namespace HardChannelUI {
bool Initialize();
// Observes the ordinary server list without consuming or changing its bytes.
void ObservePacket(const unsigned char* bytes, unsigned long length);
}
