#pragma once
namespace DailyAdventure {
struct Callbacks {
    void (*enter)(void*,int)=nullptr;
    void (*loaded)()=nullptr;
    void (*leave)(void*)=nullptr;
    void (*update)()=nullptr;
};
inline Callbacks& Hooks(){static Callbacks hooks;return hooks;}
inline void Enter(void* field,int map){if(Hooks().enter)Hooks().enter(field,map);}
inline void Loaded(){if(Hooks().loaded)Hooks().loaded();}
inline void Leave(void* field){if(Hooks().leave)Hooks().leave(field);}
inline void Update(){if(Hooks().update)Hooks().update();}
bool Initialize(bool fieldReady);
bool HandlePacket(const unsigned char* bytes,unsigned long length);
}
