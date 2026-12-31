#pragma once

namespace MageSynergy {
bool HandlePacket(const unsigned char* data, unsigned long size);
void TrackOutgoingAttackPacket(const unsigned char* data, unsigned long size);
enum class Impact { Native, Replace, Deferred };
Impact ResolveAtNativeImpact(void* mob, int damage, int line, int compact, int& value, bool& critical);
void Update(unsigned long now);
void BeginIncomingPacket(const unsigned char* data, unsigned long size);
void EndIncomingPacket();
void Reset();
}
