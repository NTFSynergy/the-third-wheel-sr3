// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <atomic>
#include <vector>
#include "MinHook.h"
#include "cheats.h"
#include "protect.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;

// Each of these activities has one function that looks every tick whether somebody
// was lost, and that knows who they are.
static const unsigned HELI_CAR_RVA    = 0x00634E20 - BASE; // heli assault, escort the car
static const unsigned HELI_HOMIES_RVA = 0x00638510 - BASE; // heli assault, cover the homies
static const unsigned ANGEL_RVA       = 0x0062BD30 - BASE; // guardian angel
static const unsigned TRAFFIC_RVA     = 0x00670CD0 - BASE; // trafficking

static const unsigned OBJECT_FROM_HANDLE_RVA = 0x0047EE60 - BASE; // this = object table
static const unsigned BEING_DELETED_RVA      = 0x00852A40 - BASE;
static const unsigned OBJECT_TABLE_RVA       = 0x0584A928 - BASE;
static const unsigned OBJECT_FILTER_RVA      = 0x06634924 - BASE;

// Those who follow the player: homies, and whoever else the game lets join.
static const unsigned PARTY_OF_RVA    = 0x00507100 - BASE; // null without one
static const unsigned NEXT_MEMBER_RVA = 0x00507040 - BASE; // this = party; not the player

// Offsets in the objects of the activities
static const unsigned HELI_CAR = 0x48, HELI_HOMIES = 0x1C0, HELI_HOMIES_COUNT = 0x300;
static const unsigned ANGEL_PERSON = 0x590;
static const unsigned TRAFFIC_DEALER = 0x0C, TRAFFIC_STATE = 0x18, TRAFFIC_BUYER = 0x90;
static const int      TRAFFIC_DEALING = 4;
// Game objects
static const unsigned O_HANDLE = 0x08, O_FLAGS = 0x33, O_FLAG_GONE = 0x10;
static const unsigned V_IS_LOADED = 0x68, V_GET_BODY = 0x70; // methods of a spawned thing
static const unsigned HUMAN_BITS = 0x1C98, HUMAN_INVULNERABLE = 0x20;
static const unsigned VEHICLE_BITS = 0x1D7A, VEHICLE_INVULNERABLE = 0x01;

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

static unsigned char*    g_base = nullptr;
static std::atomic<bool> g_on(false), g_suspended(false);

// Those made invulnerable here. What the game protects itself is left alone.
struct Protected {
    void*    body;
    unsigned handle[2];
    bool     vehicle;
    DWORD    seen;
};
static std::vector<Protected> g_protected;

void* ObjectFromHandle(const unsigned* handle)
{
    typedef void* (__thiscall *FindFn)(void* table, const unsigned* handle, void* filter);
    typedef char (__cdecl *DeletedFn)(void*);
    if (!handle[0] && !handle[1]) return nullptr;
    void* o = ((FindFn)(g_base + OBJECT_FROM_HANDLE_RVA))(g_base + OBJECT_TABLE_RVA, handle,
                                                          g_base + OBJECT_FILTER_RVA);
    if (!o || (At<unsigned char>(o, O_FLAGS) & O_FLAG_GONE)
        || ((DeletedFn)(g_base + BEING_DELETED_RVA))(o)) return nullptr;
    return o;
}

// The human or vehicle of a spawned thing, null while it is not loaded.
static void* BodyOf(void* thing)
{
    typedef char (__thiscall *LoadedFn)(void*);
    typedef void* (__thiscall *BodyFn)(void*);
    if (!thing) return nullptr;
    unsigned char* methods = At<unsigned char*>(thing, 0);
    if (!At<LoadedFn>(methods, V_IS_LOADED)(thing)) return nullptr;
    return At<BodyFn>(methods, V_GET_BODY)(thing);
}

static bool Invulnerable(void* body, bool vehicle)
{
    return vehicle ? (At<unsigned char>(body, VEHICLE_BITS) & VEHICLE_INVULNERABLE) != 0
                   : (At<unsigned>(body, HUMAN_BITS) & HUMAN_INVULNERABLE) != 0;
}

static void SetInvulnerable(void* body, bool vehicle, bool on)
{
    if (vehicle) {
        unsigned char& bits = At<unsigned char>(body, VEHICLE_BITS);
        bits = (unsigned char)(on ? bits | VEHICLE_INVULNERABLE : bits & ~VEHICLE_INVULNERABLE);
    } else {
        unsigned& bits = At<unsigned>(body, HUMAN_BITS);
        bits = on ? bits | HUMAN_INVULNERABLE : bits & ~HUMAN_INVULNERABLE;
    }
}

static bool Active() { return g_on && !g_suspended; }

static void Protect(void* body, bool vehicle, const char* who)
{
    if (!body) return;
    for (Protected& p : g_protected)
        if (p.body == body && p.handle[0] == At<unsigned>(body, O_HANDLE)
            && p.handle[1] == At<unsigned>(body, O_HANDLE + 4)) {
            p.seen = GetTickCount();
            SetInvulnerable(body, vehicle, true); // the game may have taken it away
            return;
        }
    if (Invulnerable(body, vehicle)) return;
    Protected p = { body, { At<unsigned>(body, O_HANDLE), At<unsigned>(body, O_HANDLE + 4) },
                    vehicle, GetTickCount() };
    g_protected.push_back(p);
    SetInvulnerable(body, vehicle, true);
    Log("protecting %s %p", who, body);
}

static void Release(const Protected& p)
{
    if (ObjectFromHandle(p.handle) == p.body) SetInvulnerable(p.body, p.vehicle, false);
    Log("no longer protecting %p", p.body);
}

// ---- The four activities. All thiscall; fastcall matches that. ----

typedef unsigned (__fastcall *CheckFn)(void*);
typedef unsigned (__fastcall *CheckTextFn)(void*, void*, void** text);
static CheckTextFn g_originalHeliCar = nullptr, g_originalHeliHomies = nullptr;
static CheckFn     g_originalAngel = nullptr, g_originalTraffic = nullptr;

static unsigned __fastcall HeliCarDetour(void* self, void* unused, void** text)
{
    // The game already protects the driver itself.
    if (Active()) Protect(BodyOf(ObjectFromHandle(&At<unsigned>(self, HELI_CAR))), true, "car");
    return g_originalHeliCar(self, unused, text);
}

static unsigned __fastcall HeliHomiesDetour(void* self, void* unused, void** text)
{
    const unsigned count = At<unsigned>(self, HELI_HOMIES_COUNT);
    for (unsigned i = 0; Active() && i < count && i < (HELI_HOMIES_COUNT - HELI_HOMIES) / 16; ++i)
        Protect(BodyOf(ObjectFromHandle(&At<unsigned>(self, HELI_HOMIES + i * 16))), false, "homie");
    return g_originalHeliHomies(self, unused, text);
}

static unsigned __fastcall AngelDetour(void* self)
{
    if (Active()) Protect(BodyOf(ObjectFromHandle(&At<unsigned>(self, ANGEL_PERSON))), false, "person");
    return g_originalAngel(self);
}

static unsigned __fastcall TrafficDetour(void* self)
{
    if (Active()) {
        void* dealer = At<void*>(self, TRAFFIC_DEALER);
        if (dealer) Protect(BodyOf(At<void*>(dealer, 0x40)), false, "dealer");
        // Only during the deal: a buyer who runs off without paying has to be killed.
        if (At<int>(self, TRAFFIC_STATE) == TRAFFIC_DEALING)
            Protect(BodyOf(At<void*>(self, TRAFFIC_BUYER)), false, "buyer");
    }
    return g_originalTraffic(self);
}

static void ProtectFollowers()
{
    typedef void* (__cdecl *PartyFn)(void* human);
    typedef void* (__thiscall *NextFn)(void* party, int* at);
    unsigned char* player = GetCurrentPlayer();
    void* party = player ? ((PartyFn)(g_base + PARTY_OF_RVA))(player) : nullptr;
    if (!party) return;
    int at = -1, count = 0;
    while (void* follower = ((NextFn)(g_base + NEXT_MEMBER_RVA))(party, &at)) {
        if (follower != player) Protect(follower, false, "follower");
        if (++count >= 40) break;
    }
}

void UpdateProtection()
{
    if (Active()) ProtectFollowers();
    // Not asked for any more: the activity is over, or the deal is done.
    static const DWORD GRACE = 500;
    const DWORD now = GetTickCount();
    for (size_t i = 0; i < g_protected.size();) {
        if (Active() && now - g_protected[i].seen < GRACE) { ++i; continue; }
        Release(g_protected[i]);
        g_protected.erase(g_protected.begin() + i);
    }
}

void ProtectAllies(bool on)
{
    g_on = on;
    Log("protect allies: %s", on ? "on" : "off");
}

void SuspendProtection(bool suspend) { g_suspended = suspend; }

static void Hook(const char* name, unsigned rva, void* detour, void** original)
{
    void* target = g_base + rva;
    MH_STATUS s = MH_CreateHook(target, detour, original);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("%s hook: %s", name, MH_StatusToString(s));
    if (s != MH_OK) TurnOff(Feature::Allies, "A hook failed");
}

void StartProtectHooks(unsigned char* exeBase)
{
    g_base = exeBase; // also for ObjectFromHandle()
    if (!Works(Feature::Allies)) return;
    Hook("heli car", HELI_CAR_RVA, (void*)&HeliCarDetour, (void**)&g_originalHeliCar);
    Hook("heli homies", HELI_HOMIES_RVA, (void*)&HeliHomiesDetour, (void**)&g_originalHeliHomies);
    Hook("guardian angel", ANGEL_RVA, (void*)&AngelDetour, (void**)&g_originalAngel);
    Hook("trafficking", TRAFFIC_RVA, (void*)&TrafficDetour, (void**)&g_originalTraffic);
}
