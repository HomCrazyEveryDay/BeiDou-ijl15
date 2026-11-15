#pragma once
#include <windows.h>

namespace VisitorsPhase {
// Bridges reuse the existing, signature-checked user/field/avatar hooks. Their
// default no-op state also keeps standalone native harnesses independent.
struct Callbacks {
    unsigned (*userAlpha)(void*) = nullptr;
    void (*beforeUser)(void*) = nullptr;
    void (*afterUser)(void*) = nullptr;
    void (*forgetAvatar)(void*) = nullptr;
    unsigned (*color)(void*, unsigned) = nullptr;
    void (*enter)(void*, int) = nullptr;
    void (*loaded)() = nullptr;
    void (*leave)(void*) = nullptr;
};
inline Callbacks& Hooks() {static Callbacks value;return value;}
struct UserUpdateScope {
    void* user;
    explicit UserUpdateScope(void* value):user(value) { if(Hooks().beforeUser)Hooks().beforeUser(user); }
    ~UserUpdateScope() { if(Hooks().afterUser)Hooks().afterUser(user); }
};
inline unsigned UserAlpha(void* user) {return Hooks().userAlpha?Hooks().userAlpha(user):255;}
inline unsigned LimitColor(void* avatar,unsigned color) {return Hooks().color?Hooks().color(avatar,color):color;}
inline void ForgetAvatar(void* avatar) {if(Hooks().forgetAvatar)Hooks().forgetAvatar(avatar);}
inline void Enter(void* field,int map) {if(Hooks().enter)Hooks().enter(field,map);}
inline void Loaded() {if(Hooks().loaded)Hooks().loaded();}
inline void Leave(void* field) {if(Hooks().leave)Hooks().leave(field);}
bool Initialize(bool userHookReady, bool fieldHookReady);
bool HandlePacket(const unsigned char* data,unsigned long size);
}
