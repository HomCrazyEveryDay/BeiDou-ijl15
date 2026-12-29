#pragma once

namespace ComboTempestDamage {
bool HandlePacket(const unsigned char* data, unsigned long size, void (*refreshHpBar)(void*));
void Update();
void Reset();
}
