#pragma once
#include <windows.h>

namespace WorldEnvironment {
// Existing signature-checked field hooks own the lifecycle. Default no-ops
// keep independent native harnesses from depending on this module.
struct Callbacks {
    void (*enter)(void*,int)=nullptr;
    void (*loaded)()=nullptr;
    void (*leave)(void*)=nullptr;
    void (*update)(unsigned fieldTime)=nullptr;
};
inline Callbacks& Hooks(){static Callbacks value;return value;}
inline void Enter(void* field,int map){if(Hooks().enter)Hooks().enter(field,map);}
inline void Loaded(){if(Hooks().loaded)Hooks().loaded();}
inline void Leave(void* field){if(Hooks().leave)Hooks().leave(field);}
inline void Update(unsigned fieldTime){if(Hooks().update)Hooks().update(fieldTime);}
bool Initialize(bool fieldReady,bool userReady);
bool HandlePacket(const unsigned char* bytes,unsigned long length);
}
