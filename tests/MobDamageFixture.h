#pragma once

#include <cstddef>
#include <cstdlib>

// Keep all four damage paths on the same x86 CMob layout. Only the
// removal harness uses the first two fields for its lookup stub.
struct Position { int x, y; };
struct TestMob {
    int objectId;
    bool alive;
    BYTE padding[0x118 - 5];
    void* movement;
    DWORD reserved;
    Position* position;
    BYTE gap[0x188 - 0x124];
    void* info;
    BYTE beforeAction[0x3C0 - 0x18C];
    int action = -1;
    DWORD unused;
    unsigned actionCheck = 456;
    BYTE tail[0x4C0 - 0x3CC];
    void* layer;
};
static_assert(offsetof(TestMob, movement) == 0x118 && offsetof(TestMob, position) == 0x120);
static_assert(offsetof(TestMob, info) == 0x188 && offsetof(TestMob, action) == 0x3C0);
static_assert(offsetof(TestMob, actionCheck) == 0x3C8 && offsetof(TestMob, layer) == 0x4C0);

static int g_actionReads = 0;
static int __cdecl ReadActionStub(const void* data, unsigned check) {
    if (check != 456) std::abort();
    ++g_actionReads;
    return *static_cast<const int*>(data);
}
