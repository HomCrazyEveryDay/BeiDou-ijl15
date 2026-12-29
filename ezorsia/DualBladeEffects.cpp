#include "stdafx.h"
#include "DualBladeRuntime.h"
#include "SkillPointSyncState.h"
#include "DualBladeState.h"
#include "MixedDyeResources.h"
#include "ClientLog.h"
#include <oaidl.h>
#include <cmath>

namespace DualBlade {
namespace detail {
#ifdef DUAL_BLADE_TEST
DreamCanvas::Factory vectorFactory = nullptr;
DWORD(WINAPI* effectTime)() = GetTickCount;
#else
constexpr auto effectTime = GetTickCount;
#endif
namespace {
using SkillPointSync::Read16;
using SkillPointSync::Read32;
constexpr int EffectZ = static_cast<int>(0xc00614a4); // v83 field / mob effects
int Coord(const unsigned char* p) { return static_cast<short>(Read16(p)); }

// CAnimationDisplayer::Effect takes the vector by value. The callee consumes
// one reference even on a missing WZ layer. Never keep a CMob across packets.
void Once(void* display, const wchar_t* path, int x, int y, IUnknown* origin = nullptr, int flip = 0) {
    using Show = void(__thiscall*)(void*,const wchar_t*,int,IUnknown*,int,int,void*,int);
    if (origin) origin->AddRef();
    reinterpret_cast<Show>(Native(0x00439750))(display, path, flip, origin, x, y, nullptr, EffectZ);
}

void OnMob(void* display, unsigned oid, const wchar_t* path, int flip = 0) {
    void* pool = *reinterpret_cast<void**>(Native(0x00BEBFA4));
    if (!pool || !oid) return;
    using Find = unsigned char*(__thiscall*)(void*,unsigned);
    auto* mob = reinterpret_cast<Find>(Native(0x00441AE8))(pool, oid);
    if (!mob) return;
    auto* center = *reinterpret_cast<IUnknown**>(mob + 0x120);
    if (center) Once(display, path, 0, 0, center, flip);
}

VARIANT Missing() {
    VARIANT v{};
    v.vt = VT_ERROR;
    v.scode = DISP_E_PARAMNOTFOUND;
    return v;
}

using Load = void*(__cdecl*)(IUnknown**,const wchar_t*,int,IUnknown*,int,int,IUnknown*,int,int,int);
using VectorTime = HRESULT(__stdcall*)(void*,unsigned*);
using Move = HRESULT(__stdcall*)(void*,int,int,VARIANT,VARIANT);
using Animate = HRESULT(__stdcall*)(void*,int,VARIANT,VARIANT);
using Flip = HRESULT(__stdcall*)(void*,int);

DreamCanvas::Factory VectorFactory() {
#ifdef DUAL_BLADE_TEST
    return vectorFactory;
#else
    auto module = GetModuleHandleW(L"PCOM.dll");
    if (!module) return nullptr;
    static const auto factory = reinterpret_cast<DreamCanvas::Factory>(GetProcAddress(module, "PcCreateObject"));
    return factory;
#endif
}

// Animate resets its layer to each frame's origin. Move a separate parent
// vector so the WZ origin stays intact on every frame, including a flip.
void Projectile(void* display, const wchar_t* path, int x, int y, int tx, int ty,
                int duration, int rise, int flip = 0) {
    auto factory = VectorFactory();
    if (!factory) return;
    MixedDyeResources::Object parent;
    if (FAILED(factory(L"Shape2D#Vector2D", &MixedDyeResources::VectorIID(), &parent.p, nullptr)) || !parent.p) return;
    auto move = DreamCanvas::Method<Move>(parent.p,0x90);
    if (FAILED(move(parent.p,x,y,Missing(),Missing()))) return;
    unsigned now;
    if (FAILED(DreamCanvas::Method<VectorTime>(parent.p,0x58)(parent.p,&now))) return;
    // Shape2D starts all timed moves together. Each adds a linear offset
    // from (x,y) until its own deadline. Split the arc into changes of
    // vertical slope and cancel their sum at impact. Horizontal motion is linear.
    int lift = 0;
    for (int i = 1; rise && i < 6; ++i) {
        const int step = 2 * rise * i / 9;
        lift += step;
        if (FAILED(move(parent.p,x,y-step,MixedDyeResources::Integer(now + i * duration / 6),Missing()))) return;
    }
    if (FAILED(move(parent.p,tx,ty+lift,MixedDyeResources::Integer(now+duration),Missing()))) return;
    Once(display, path, 0, 0, static_cast<IUnknown*>(parent.p), flip);
}

void Throw(void* display, int x, int y, int tx, int ty, int held) {
    const bool left = tx < x;
    const wchar_t* path = left ? L"Skill/434.img/skill/4341003/ball" : L"Skill/434.img/skill/4341003/flipBall";
    const int offset = left ? 0 : -137;
    // v92's release velocity uses at least 500 ms of the 1200 ms gauge.
    const int vx = 900 * (held < 500 ? 500 : held) / 1200;
    const double vy = std::sqrt(832500.0 - vx * vx);
    Projectile(display, path, x + offset, y - 68, tx + offset, ty - 68, 240, int(vy * 0.06));
}

struct PendingEffect {
    const wchar_t* path;
    unsigned due;
    int x, y, flip;
};
// One game thread owns these field-local entries. Never hold a user or
// monster pointer between ticks. Looping layers are explicitly owned.
struct Appearance {
    unsigned id, slashEnd, dashEnd, landingEnd, retry;
    unsigned stopEnd;
    DWORD poseKey; // Compare only. Reacquire the user from the pool before refreshing.
    int pose;
    bool owl, slash, dash, stopDash, airborne, landing;
    int flip;
    IUnknown* layers[3];
};
struct ActiveChain {
    unsigned actor, targetOid, started;
    int originX, originY, targetX, targetY, flip;
    bool contacted;
    IUnknown* headLayer;
    IUnknown* headVector;
    IUnknown* linkLayers[40];
    IUnknown* linkVectors[40];
    unsigned linkCount, retryHeadMs, retryLinkMs;
};
Appearance actors[128]{};
PendingEffect pending[64]{};
ActiveChain activeChains[16]{};
unsigned actorCount = 0, pendingCount = 0, chainCount = 0;

// Keep only scalar cast data. A user, skill or layer may be destroyed while
// the server is checking the pull. An interrupted cast must never start a new action.
using Attack = int(__thiscall*)(void*,int,int,const int*,int);
using ShowSkill = void(__thiscall*)(void*,const int*,int,int,int,int);
using SetAction = void(__thiscall*)(void*,int);
struct LocalChain {
    unsigned id, started;
    int level, speed, left, limit;
} chain{};
int OneTimeAction(const unsigned char* user) {
    return *reinterpret_cast<const int*>(user+0x574);
}
unsigned char* PullingUser(unsigned now) {
    auto* user = *reinterpret_cast<unsigned char**>(Native(0x00BEBF98));
    if (user && chain.id && chain.id == Current().identity.character && Current().IsBlade() &&
            *reinterpret_cast<unsigned*>(user+0x11a8)==chain.id && now-chain.started < 1320) {
        const int action = OneTimeAction(user);
        // The 660 ms pull may already have finished when the reply arrives.
        if (action == AvatarActionIds::ChainPull || (action == -1 && now-chain.started >= 480)) return user;
    }
    chain = {};
    return nullptr;
}
void StartRemotePull(unsigned actor) {
    if (!actor || actor == Current().identity.character) return;
    auto* pool = *reinterpret_cast<void**>(Native(0x00BEBFA8));
    if (!pool) return;
    using FindUser = unsigned char*(__thiscall*)(void*,unsigned);
    auto* user = reinterpret_cast<FindUser>(Native(0x009716ED))(pool,actor);
    if (user && *reinterpret_cast<unsigned*>(user+0x11a8)==actor && OneTimeAction(user)==-1)
        reinterpret_cast<SetAction>(Native(0x004571AB))(user+0x88,AvatarActionIds::ChainPull);
}
void FinishChain(unsigned actor, unsigned now) {
    if (!actor || chain.id!=actor || now-chain.started < 480) return;
    auto* user = PullingUser(now);
    if (!user) return;
    auto cast = chain;
    chain = {};
    using FindSkill = const int*(__thiscall*)(void*,int);
    auto* db = *reinterpret_cast<void**>(Native(0x00BE78DC));
    auto* entry = db ? reinterpret_cast<FindSkill>(Native(0x0075C755))(db,4341005) : nullptr;
    if (!entry || *entry!=4341005) return;
    if (OneTimeAction(user)==AvatarActionIds::ChainPull) {
        // Only replace our own unfinished pull, never a subsequent action.
        reinterpret_cast<SetAction>(Native(0x004571AB))(user+0x88,AvatarActionIds::ChainAttack);
    } else if (!reinterpret_cast<Attack>(Native(0x0092EDB2))(user,AvatarActionIds::ChainAttack,cast.speed,entry,cast.level)) {
        return;
    }
    reinterpret_cast<ShowSkill>(Native(0x00933990))(user,entry,cast.level,cast.speed,cast.left,cast.limit);
}

void Later(const wchar_t* path, int x, int y, unsigned delay, int flip = 0) {
    if (pendingCount < _countof(pending))
        pending[pendingCount++] = {path,effectTime()+delay,x,y,flip};
}

void Chain(void* display, int x, int y, int tx, int ty) {
    const int dx = tx-x, dy = ty-y;
    if (std::abs(dx) > 600 || std::abs(dy) > 250) return;
    const int flip = dx > 0;
    y -= 40;
    ty -= 40;
    Projectile(display, L"Skill/434.img/skill/4341005/ball/0", x,y,tx,ty,300,0,flip);
    const int links = std::abs(dx) / 15;
    for (int i = 1; i < links; ++i)
        Once(display,L"Skill/434.img/skill/4341005/ball/1",x+dx*i/links,y+dy*i/links,nullptr,flip);
    Later(L"Skill/434.img/skill/4341005/ball/2",tx,ty,300,flip);
}

Appearance* Find(unsigned id, bool create) {
    if (!id) return nullptr;
    for (unsigned i = 0; i < actorCount; ++i) if (actors[i].id == id) return &actors[i];
    if (!create || actorCount == _countof(actors)) return nullptr;
    auto* result = &actors[actorCount++];
    *result = {};
    result->id = id;
    return result;
}

void ReleaseLayer(IUnknown*& layer) {
    auto* old = layer;
    layer = nullptr;
    if (old) DreamCanvas::Release(old);
}

void Erase(unsigned index) {
    for (auto& layer : actors[index].layers) ReleaseLayer(layer);
    actors[index] = actors[--actorCount];
    actors[actorCount] = {};
}

IUnknown* CreateVector(int x, int y) {
    auto factory = VectorFactory();
    if (!factory) return nullptr;
    MixedDyeResources::Object vec;
    if (FAILED(factory(L"Shape2D#Vector2D", &MixedDyeResources::VectorIID(), &vec.p, nullptr)) || !vec.p)
        return nullptr;
    if (FAILED(DreamCanvas::Method<Move>(vec.p, 0x90)(vec.p, x, y, Missing(), Missing()))) return nullptr;
    auto* result = static_cast<IUnknown*>(vec.p);
    vec.p = nullptr;
    return result;
}

bool MoveVector(IUnknown* vec, int x, int y) {
    return vec && SUCCEEDED(DreamCanvas::Method<Move>(vec, 0x90)(vec, x, y, Missing(), Missing()));
}

bool ReadVector(IUnknown* vec, int& x, int& y) {
    if (!vec) return false;
    using Coord = int(__thiscall*)(void*);
    x = reinterpret_cast<Coord>(Native(0x00403CB7))(vec);
    y = reinterpret_cast<Coord>(Native(0x00403CDE))(vec);
    return true;
}

bool LoadAttachedLayer(IUnknown*& layer, IUnknown*& vec, const wchar_t* path, int x, int y, int flip) {
    IUnknown* pendingVector = CreateVector(x, y);
    if (!pendingVector) return false;
    IUnknown* pendingLayer = nullptr;
    // The native loader consumes its own vector reference and unwinds its hidden
    // return slot (*out) if an exception escapes (0x0043E86F -> 0x00A7A8AC).
    // Calling ReleaseLayer(pendingLayer) on unwind would double-release it.
    __try {
        pendingVector->AddRef();
        reinterpret_cast<Load>(Native(0x0043E86F))(&pendingLayer, path, flip, pendingVector, 0, 0, nullptr, EffectZ, 255, 0);
        if (!pendingLayer) return false;
        layer = pendingLayer;
        vec = pendingVector;
        pendingLayer = pendingVector = nullptr;
        return true;
    } __finally {
        ReleaseLayer(pendingVector);
    }
}

void ReleaseChain(ActiveChain& c) {
    ReleaseLayer(c.headLayer);
    ReleaseLayer(c.headVector);
    for (unsigned i = 0; i < c.linkCount; ++i) {
        ReleaseLayer(c.linkLayers[i]);
        ReleaseLayer(c.linkVectors[i]);
    }
    c.linkCount = 0;
}

void EraseChain(unsigned index) {
    ReleaseChain(activeChains[index]);
    activeChains[index] = activeChains[--chainCount];
    activeChains[chainCount] = {};
}

bool UpdateLiveChain(ActiveChain& c, void* userPool, void* mobPool, void* display, unsigned now) {
    const unsigned elapsed = now - c.started;
    if (elapsed >= 660) return false;
    if (userPool && c.actor) {
        using FindUser = unsigned char*(__thiscall*)(void*, unsigned);
        auto* user = reinterpret_cast<FindUser>(Native(0x009716ED))(userPool, c.actor);
        if (user && *reinterpret_cast<unsigned*>(user + 0x11a8) == c.actor) {
            if (auto* foot = *reinterpret_cast<IUnknown**>(user + 0x11a4)) {
                int ux = 0, uy = 0;
                if (ReadVector(foot, ux, uy)) {
                    c.originX = ux;
                    c.originY = uy - 40;
                }
            }
        }
    }
    bool mobFound = false;
    if (mobPool && c.targetOid) {
        using FindMob = unsigned char*(__thiscall*)(void*, unsigned);
        auto* mob = reinterpret_cast<FindMob>(Native(0x00441AE8))(mobPool, c.targetOid);
        if (mob) {
            if (auto* center = *reinterpret_cast<IUnknown**>(mob + 0x120)) {
                mobFound = ReadVector(center, c.targetX, c.targetY);
            }
        }
    }
    if (c.contacted && !mobFound) return false;
    const int sx = c.originX, sy = c.originY;
    int ex = c.targetX, ey = c.targetY;
    if (elapsed < 300) {
        ex = sx + static_cast<int>((ex - sx) * static_cast<int>(elapsed) / 300);
        ey = sy + static_cast<int>((ey - sy) * static_cast<int>(elapsed) / 300);
        if (!c.headLayer) {
            if (elapsed >= c.retryHeadMs &&
                    !LoadAttachedLayer(c.headLayer, c.headVector, L"Skill/434.img/skill/4341005/ball/0", ex, ey, c.flip))
                c.retryHeadMs = elapsed + 80;
        } else {
            MoveVector(c.headVector, ex, ey);
        }
    } else if (!c.contacted) {
        c.contacted = true;
        ReleaseLayer(c.headLayer);
        ReleaseLayer(c.headVector);
        if (mobFound) OnMob(display, c.targetOid, L"Skill/434.img/skill/4341005/ball/2", c.flip);
        else Once(display, L"Skill/434.img/skill/4341005/ball/2", c.targetX, c.targetY, nullptr, c.flip);
    }
    const double dist = std::hypot(double(ex - sx), double(ey - sy));
    unsigned needed = dist > 15.0 ? static_cast<unsigned>(dist / 15.0) : 0u;
    if (needed > _countof(c.linkLayers)) needed = _countof(c.linkLayers);
    while (c.linkCount > needed) {
        --c.linkCount;
        ReleaseLayer(c.linkLayers[c.linkCount]);
        ReleaseLayer(c.linkVectors[c.linkCount]);
    }
    for (unsigned i = 0; i < needed; ++i) {
        const int lx = sx + static_cast<int>((ex - sx) * static_cast<int>(i + 1) / static_cast<int>(needed + 1));
        const int ly = sy + static_cast<int>((ey - sy) * static_cast<int>(i + 1) / static_cast<int>(needed + 1));
        if (i < c.linkCount) {
            MoveVector(c.linkVectors[i], lx, ly);
        } else if (elapsed < c.retryLinkMs) {
            break;
        } else if (LoadAttachedLayer(c.linkLayers[i], c.linkVectors[i],
                L"Skill/434.img/skill/4341005/ball/1", lx, ly, c.flip)) {
            c.linkCount = i + 1;
        } else {
            c.retryLinkMs = elapsed + 80;
            break;
        }
    }
    return true;
}

void StartLiveChain(void* display, unsigned actor, unsigned targetOid, int x, int y, int tx, int ty, unsigned now) {
    const int dx = tx - x, dy = ty - y;
    if (std::abs(dx) > 600 || std::abs(dy) > 250) return;
    if (chainCount == _countof(activeChains)) EraseChain(0);
    ActiveChain& c = activeChains[chainCount++];
    c = {};
    c.actor = actor;
    c.targetOid = targetOid;
    c.started = now;
    c.originX = x;
    c.originY = y - 40;
    c.targetX = tx;
    c.targetY = ty - 40;
    c.flip = dx > 0;
    void* userPool = *reinterpret_cast<void**>(Native(0x00BEBFA8));
    void* mobPool = *reinterpret_cast<void**>(Native(0x00BEBFA4));
    if (!UpdateLiveChain(c, userPool, mobPool, display, now)) EraseChain(chainCount - 1);
}

void Loop(IUnknown*& layer, const wchar_t* path, IUnknown* foot, IUnknown* overlay, int flip, int z) {
    foot->AddRef();
    if (overlay) overlay->AddRef();
    reinterpret_cast<Load>(Native(0x0043E86F))(&layer,path,flip,foot,0,0,overlay,overlay ? z : EffectZ,255,0);
    if (layer && FAILED(DreamCanvas::Method<Animate>(layer,0x110)(layer,0x20,Missing(),Missing()))) ReleaseLayer(layer);
}

bool NormalAvatar(const unsigned char* avatar) {
    return *reinterpret_cast<const int*>(avatar+0x4ec)==-1 &&
        !*reinterpret_cast<const int*>(avatar+0x4a0) && !*reinterpret_cast<const int*>(avatar+0x4b4);
}

// v92 uses a special movement state, then a 400 ms brake. Keep v83 physics
// and one-time actions intact. Both render callers must use the same bank.
void UpdatePose(Appearance& actor, unsigned char* user, unsigned now) {
    if (!actor.dash && !actor.stopDash && !actor.pose) return;
    auto* avatar = user+0x88;
    const auto key = reinterpret_cast<DWORD>(avatar);
    const int previous = actor.poseKey==key ? actor.pose : 0;
    const unsigned movement = *reinterpret_cast<unsigned*>(user+0x570) >> 1;
    const auto* controller = Controller(user);
    const bool ordinary = (movement==1 || movement==2) && NormalAvatar(avatar);
    int pose = 0;
    if (ordinary && Grounded(controller) && !OnRope(controller)) {
        if (actor.dash) {
            if (movement==1) pose = AvatarActionIds::TornadoDash;
        } else {
            if (actor.stopDash) actor.stopEnd = actor.dashEnd + 400;
            if ((actor.stopDash || previous==AvatarActionIds::TornadoDashStop) && int(actor.stopEnd-now)>0)
                pose = AvatarActionIds::TornadoDashStop;
        }
    }
    actor.pose = pose;
    actor.poseKey = pose ? key : 0;
    if (pose!=previous && ordinary) {
        using Prepare = void(__thiscall*)(void*,int,int,int);
        (*reinterpret_cast<Prepare**>(avatar))[0x14/4](avatar,6,100,0);
    }
}

bool UpdateActor(Appearance& actor, void* pool, void* display, unsigned now) {
    using GetUser = unsigned char*(__thiscall*)(void*,unsigned);
    auto* user = reinterpret_cast<GetUser>(Native(0x009716ED))(pool,actor.id);
    if (!user || *reinterpret_cast<unsigned*>(user+0x11a8) != actor.id) return false;
    auto* foot = *reinterpret_cast<IUnknown**>(user+0x11a4);
    if (!foot) return false;
    auto* overlay = *reinterpret_cast<IUnknown**>(user+0x1150);
    const int flip = !(*reinterpret_cast<int*>(user+0x570) & 1);
    if (actor.landing) {
        if (int(now-actor.landingEnd) >= 0) actor.landing = false;
        else if (!Grounded(Controller(user))) actor.airborne = true;
        else if (actor.airborne) {
            actor.landing = false;
            Once(display,L"Skill/433.img/skill/4331005/special",0,0,foot,flip);
        }
    }
    if (actor.dash && int(now-actor.dashEnd) >= 0) {
        actor.dash = false;
        actor.stopDash = true;
    }
    UpdatePose(actor,user,now);
    if (actor.stopDash) {
        actor.stopDash = false;
        Once(display,L"Skill/432.img/skill/4321000/stopEffect",0,0,foot,flip);
    }
    if (actor.slash && int(now-actor.slashEnd) >= 0) actor.slash = false;
    const bool enabled[] = {actor.owl,actor.slash,actor.dash};
    const wchar_t* paths[] = {L"Skill/433.img/skill/4331003/repeat", L"Skill/434.img/skill/4341002/repeat",
                              L"Skill/432.img/skill/4321000/special"};
    for (int i = 0; i < 3; ++i) {
        auto& layer = actor.layers[i];
        if (!enabled[i]) ReleaseLayer(layer);
        else if (!layer && (!actor.retry || int(now-actor.retry)>=0)) {
            Loop(layer,paths[i],foot,overlay,flip,i==2 ? 1 : -1);
            if (!layer) actor.retry = now+500;
        } else if (layer && flip != actor.flip) {
            DreamCanvas::Method<Flip>(layer,0xd8)(layer,flip);
        }
    }
    actor.flip = flip;
    return actor.landing || actor.owl || actor.slash || actor.dash || actor.pose;
}

void Tick(unsigned now) {
    if (chain.id) PullingUser(now);
    void* display = *reinterpret_cast<void**>(Native(0x00BEBF6C));
    if (!display) return;
    for (unsigned i = pendingCount; i-- > 0;) {
        if (int(now-pending[i].due)<0) continue;
        const auto event = pending[i];
        pending[i] = pending[--pendingCount];
        if (now-event.due < 500) Once(display,event.path,event.x,event.y,nullptr,event.flip);
    }
    void* userPool = *reinterpret_cast<void**>(Native(0x00BEBFA8));
    void* mobPool = *reinterpret_cast<void**>(Native(0x00BEBFA4));
    for (unsigned i = chainCount; i-- > 0;)
        if (!UpdateLiveChain(activeChains[i], userPool, mobPool, display, now)) EraseChain(i);
    if (!actorCount || !userPool) return;
    for (unsigned i = actorCount; i-- > 0;)
        if (!UpdateActor(actors[i],userPool,display,now)) Erase(i);
}

void Render(const unsigned char* p, unsigned long size) {
    void* display = *reinterpret_cast<void**>(Native(0x00BEBF6C));
    if (!display) return;
    switch (p[7]) {
    case 3: {
        if (size != 16) return;
        RECT box{Coord(p+8), Coord(p+10), Coord(p+12), Coord(p+14)};
        const int height = box.bottom - box.top;
        if (box.right - box.left != 800 || (height != 500 && height != 600)) return;
        // The native area renderer reads tile/effectDistance and all four
        // numbered groups. v92 uses a 1400 ms delay and 1500 ms duration.
        using Tile = void(__thiscall*)(void*,const wchar_t*,const RECT*,int,int,int,int,int);
        reinterpret_cast<Tile>(Native(0x00436CE9))(display, L"Skill/434.img/skill/4341004/tile",
            &box, 1400, 1500, 128, 255, 0);
        break;
    }
    case 4:
        if (size == 18 && Read16(p+16) <= 1200)
            Throw(display, Coord(p+8), Coord(p+10), Coord(p+12), Coord(p+14), Read16(p+16));
        break;
    case 5:
        if (size == 12) OnMob(display, Read32(p+8), L"Skill/434.img/skill/4341003/mob");
        break;
    case 6:
        if (size < 13 || !p[12] || p[12] > 15 || size != 13u + p[12] * 4u) return;
        Once(display, L"Skill/434.img/skill/4341003/special", Coord(p+8), Coord(p+10));
        for (unsigned i = 0; i < p[12]; ++i)
            OnMob(display, Read32(p+13+i*4), L"Skill/434.img/skill/4341003/hit/0");
        break;
    case 7:
        if (size == 17 && p[12] <= 1 && Read16(p+13) <= 60000 && Read16(p+15) <= 2000 &&
                Read32(p+8) != Current().identity.character)
            SetVisuals(Read32(p+8), p[12] != 0, Read16(p+13), Read16(p+15), effectTime());
        break;
    case 8: {
        if (size != 17 || p[16] < 1 || p[16] > 20) return;
        int tx = Coord(p+12), ty = Coord(p+14);
        Projectile(display,L"Skill/432.img/skill/4321002/ball",Coord(p+8),Coord(p+10)-50,tx,ty-32,90,15);
        Later(p[16] >= 11 ? L"Skill/432.img/skill/4321002/CharLevel/11/special"
                           : L"Skill/432.img/skill/4321002/special", tx,ty,90);
        break;
    }
    case 9:
        if (size == 20) {
            StartRemotePull(Read32(p+16));
            Chain(display,Coord(p+8),Coord(p+10),Coord(p+12),Coord(p+14));
        } else if (size == 24) {
            StartRemotePull(Read32(p+16));
            StartLiveChain(display,Read32(p+16),Read32(p+20),Coord(p+8),Coord(p+10),Coord(p+12),Coord(p+14),effectTime());
        }
        break;
    case 10:
        if (size == 12 && Read32(p+8) != Current().identity.character)
            TrackLanding(Read32(p+8),false,effectTime());
        break;
    case 11:
        if (size == 12 && Current().IsBlade())
            OnMob(display, Read32(p+8), L"Skill/434.img/skill/4341002/hit/0");
        break;
    case 12:
        if (size == 12) FinishChain(Read32(p+8), effectTime());
        break;
    }
}
}

int __fastcall StartMelee(void* user, void*, int action, int speed, const int* entry, int level) {
    // Only the local avatar changes. The attack sent over the wire still
    // carries chainAttack and is replayed normally by observers at impact.
    const bool pull = action == AvatarActionIds::ChainAttack && entry && *entry == 4341005;
    int ok = reinterpret_cast<Attack>(Native(0x0092EDB2))(user,pull ? AvatarActionIds::ChainPull : action,
        pull ? 6 : speed,entry,level);
    if (ok) chain = {};
    return ok;
}

void __fastcall ShowMelee(void* user, void*, const int* entry, int level, int speed, int left, int limit) {
    if (entry && *entry==4341005 && OneTimeAction(static_cast<unsigned char*>(user))==AvatarActionIds::ChainPull) {
        chain = {Current().identity.character,effectTime(),level,speed,left,limit};
        return;
    }
    reinterpret_cast<ShowSkill>(Native(0x00933990))(user,entry,level,speed,left,limit);
}

void TrackLanding(unsigned id, bool airborne, unsigned now) {
    if (auto* actor = Find(id,true)) {
        actor->landing = true;
        actor->airborne = airborne;
        actor->landingEnd = now + 1380;
    }
}

void SetVisuals(unsigned actor, bool owl, unsigned slashMs, unsigned dashMs, unsigned now) {
    auto* a = Find(actor, owl || slashMs || dashMs);
    if (!a) return;
    a->owl = owl;
    a->slash = slashMs > 0;
    a->slashEnd = now + slashMs;
    a->stopDash = !dashMs && (a->dash || a->stopDash);
    a->dash = dashMs > 0;
    a->dashEnd = now + dashMs;
}

void RemoveVisuals(unsigned actor) {
    if (auto* a = Find(actor,false)) Erase(static_cast<unsigned>(a-actors));
    for (unsigned i = chainCount; i-- > 0;)
        if (activeChains[i].actor == actor) EraseChain(i);
}

void PlayEffect(const unsigned char* p, unsigned long size) {
    // Native packets run on the game thread. A missing canvas during a field
    // transition must not prevent the following damage or death packets.
    __try {
        Render(p, size);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        static LONG warned = 0;
        if (!InterlockedExchange(&warned, 1))
            ClientLog::Append(ClientLog::Component::Lifecycle, "event=dual_blade_effect_failed kind=%u code=%08lx",
                unsigned(p[7]), GetExceptionCode());
    }
}
}

int TornadoPose(void* avatar, int action) {
    if (!avatar || unsigned(action)>3u) return action;
    const auto key = reinterpret_cast<DWORD>(avatar);
    for (unsigned i=0; i<detail::actorCount; ++i) {
        const auto& actor = detail::actors[i];
        if (actor.poseKey!=key) continue;
        if (actor.pose==AvatarActionIds::TornadoDash && action>=2) return action;
        return detail::NormalAvatar(static_cast<unsigned char*>(avatar)) ? actor.pose : action;
    }
    return action;
}

void UpdateEffects(unsigned now) {
    if (!detail::actorCount && !detail::pendingCount && !detail::chainCount && !detail::chain.id) return;
    __try {
        detail::Tick(now);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ClearEffects();
        static LONG warned = 0;
        if (!InterlockedExchange(&warned, 1))
            ClientLog::Append(ClientLog::Component::Lifecycle, "event=dual_blade_visual_update_failed code=%08lx",GetExceptionCode());
    }
}

void ClearEffects() {
    detail::chain = {};
    detail::pendingCount = 0;
    while (detail::chainCount) detail::EraseChain(detail::chainCount-1);
    while (detail::actorCount) detail::Erase(detail::actorCount-1);
}
}
