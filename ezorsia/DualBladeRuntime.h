#pragma once
namespace DualBlade {
namespace detail {
constexpr DWORD Native(DWORD address) {
#ifdef DUAL_BLADE_TEST
    return address + 0x10000000;
#else
    return address;
#endif
}
void PlayEffect(const unsigned char* data, unsigned long size);
bool OnRope(const unsigned char* physics);
int __fastcall StartMelee(void* user, void*, int action, int speed, const int* entry, int level);
void __fastcall ShowMelee(void* user, void*, const int* entry, int level, int speed, int left, int limit);
void TrackLanding(unsigned id, bool airborne, unsigned now);
void SetVisuals(unsigned actor, bool owl, unsigned slashMs, unsigned dashMs, unsigned now);
void RemoveVisuals(unsigned actor);
#ifdef DUAL_BLADE_TEST
extern HRESULT(__cdecl* vectorFactory)(const wchar_t*,const GUID*,void**,void*);
extern DWORD(WINAPI* effectTime)();
#endif
}
void UpdateEffects(unsigned now);
int TornadoPose(void* avatar, int action);
void ClearEffects();
bool Install(HMODULE module);
bool CreateEnabled();
bool HandlePacket(const unsigned char* data, unsigned long size);
void Reset();
}
