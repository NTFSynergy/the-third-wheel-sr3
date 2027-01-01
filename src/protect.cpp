// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <intrin.h>
#include <atomic>
#include <string>
#include <string.h>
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

// Missions say what has to be protected: they put the icon "defend" on it, and name a
// function of theirs that is called when it is lost.
static const unsigned ICON_ADD_RVA      = 0x008F8730 - BASE; // cdecl(handle, handle, icon, distance, flags, ?)
static const unsigned ICON_NAMES_RVA    = 0x01171278 - BASE; // five numbers per icon, the name first
static const unsigned ON_DEATH_RVA      = 0x00A56D80 - BASE; // these three are script functions(callback, name)
static const unsigned ON_DOWN_RVA       = 0x00A57170 - BASE;
static const unsigned ON_DESTROYED_RVA  = 0x00A57940 - BASE;
static const unsigned SCRIPTS_RVA       = 0x00A3E000 - BASE, SCRIPTS_END_RVA = 0x00A67000 - BASE; // all script functions
static const unsigned FIND_HUMAN_RVA    = 0x00A272C0 - BASE; // cdecl(name, 0)
static const unsigned FIND_VEHICLE_RVA  = 0x00A273E0 - BASE; // cdecl(name)
static const unsigned LUA_GETTOP_RVA = 0x00E02050 - BASE, LUA_TYPE_RVA = 0x00E02240 - BASE, LUA_TOLSTRING_RVA = 0x00E02410 - BASE;
// What an object is: bits in the entry of its type (byte at +0x34) in this table.
static const unsigned TYPES_RVA = 0x061EE7E0 - BASE, O_TYPE = 0x34;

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

// ---- Missions ----

namespace {
struct Marked { unsigned handle[2]; };
struct Needed { std::string name; DWORD seen; };
}
static std::vector<Marked> g_marked;
static std::vector<Needed> g_needed;
static std::vector<std::string> g_logged;
static std::atomic<bool> g_forget(false);

typedef unsigned (__cdecl* IconFn)(unsigned, unsigned, int, float, unsigned, unsigned);
typedef int (__cdecl* ScriptFn)(void* lua);
static IconFn   g_originalIcon = nullptr;
static ScriptFn g_originalDeath = nullptr, g_originalDown = nullptr, g_originalDestroyed = nullptr;

static void LogOnce(const std::string& line)
{
    for (const std::string& old : g_logged) if (old == line) return;
    if (g_logged.size() >= 300) return;
    g_logged.push_back(line);
    Log("%s", line.c_str());
}

static const char* IconName(int icon)
{
    const char* name = icon >= 0 && icon < 8 ? At<const char*>(g_base, ICON_NAMES_RVA + icon * 20) : nullptr;
    return name ? name : "";
}

static unsigned __cdecl IconDetour(unsigned low, unsigned high, int icon, float distance, unsigned flags, unsigned last)
{
    const size_t from = (size_t)_ReturnAddress() - (size_t)g_base;
    if (from >= SCRIPTS_RVA && from < SCRIPTS_END_RVA) { // activities have hooks of their own above
        const char* name = IconName(icon);
        const bool defend = strcmp(name, "ui_target_icon_defend") == 0, kill = strcmp(name, "ui_target_icon_kill") == 0;
        size_t at = 0;
        while (at < g_marked.size() && (g_marked[at].handle[0] != low || g_marked[at].handle[1] != high)) ++at;
        if (defend && at == g_marked.size()) {
            g_marked.push_back({ { low, high } });
            Log("mission: %08X %08X has to be defended", low, high);
        }
        if (kill && at < g_marked.size()) g_marked.erase(g_marked.begin() + at);
    }
    return g_originalIcon(low, high, icon, distance, flags, last);
}

static std::string ScriptText(void* lua, int argument)
{
    const int count = ((int (__cdecl*)(void*))(g_base + LUA_GETTOP_RVA))(lua), at = argument - count;
    if (argument >= count || ((int (__cdecl*)(void*, int))(g_base + LUA_TYPE_RVA))(lua, at) != 4) return ""; // 4 = text
    const char* text = ((const char* (__cdecl*)(void*, int, size_t*))(g_base + LUA_TOLSTRING_RVA))(lua, at, nullptr);
    return text ? std::string(text, strnlen(text, 80)) : "";
}

static void Listen(void* lua, const char* what)
{
    const std::string callback = ScriptText(lua, 0), name = ScriptText(lua, 1);
    if (callback.empty() || name.empty()) return;
    const bool fails = callback.find("fail") != std::string::npos;
    LogOnce(std::string("mission: ") + what + " of " + name + " calls " + callback + (fails ? ", to be protected" : ""));
    if (!fails) return;
    for (Needed& n : g_needed) if (n.name == name) { n.seen = GetTickCount(); return; }
    if (g_needed.size() < 64) g_needed.push_back({ name, GetTickCount() });
}

static int __cdecl DeathDetour(void* lua)     { Listen(lua, "death");       return g_originalDeath(lua); }
static int __cdecl DownDetour(void* lua)      { Listen(lua, "knockdown");   return g_originalDown(lua); }
static int __cdecl DestroyedDetour(void* lua) { Listen(lua, "destruction"); return g_originalDestroyed(lua); }

// A human, a vehicle, or what the game keeps of one that a mission has placed.
static void ProtectObject(void* object, const char* who)
{
    for (int depth = 0; object && depth < 2; ++depth) {
        const unsigned char* type = At<const unsigned char*>(g_base, TYPES_RVA + At<unsigned char>(object, O_TYPE) * 4);
        if (!type || object == GetCurrentPlayer()) return;
        if (type[10] & 0x01) { Protect(object, false, who); return; }
        if (type[6] & 0x80) { Protect(object, true, who); return; }
        if (!(type[11] & (0x04 | 0x08))) return; // neither a placed human nor a placed vehicle
        object = BodyOf(object);
    }
}

static void ProtectMission()
{
    static const DWORD GIVE_UP = 300000; // a name nobody has any more
    for (size_t i = 0; i < g_marked.size();) {
        void* object = ObjectFromHandle(g_marked[i].handle);
        if (!object) { g_marked.erase(g_marked.begin() + i); continue; }
        ProtectObject(object, "somebody or something the mission needs");
        ++i;
    }
    for (size_t i = 0; i < g_needed.size();) {
        Needed& n = g_needed[i];
        void* object = ((void* (__cdecl*)(const char*, void*))(g_base + FIND_HUMAN_RVA))(n.name.c_str(), nullptr);
        if (!object) object = ((void* (__cdecl*)(const char*))(g_base + FIND_VEHICLE_RVA))(n.name.c_str());
        if (object) { n.seen = GetTickCount(); ProtectObject(object, n.name.c_str()); }
        else if (GetTickCount() - n.seen > GIVE_UP) { g_needed.erase(g_needed.begin() + i); continue; }
        ++i;
    }
}

void ForgetMission() { g_forget = true; }

void UpdateProtection()
{
    if (g_forget.exchange(false)) { g_marked.clear(); g_needed.clear(); }
    if (Active()) { ProtectFollowers(); ProtectMission(); }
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

// Without one of these only missions are not covered.
static void MissionHook(const char* name, unsigned rva, void* detour, void** original)
{
    MH_STATUS s = MH_CreateHook(g_base + rva, detour, original);
    if (s == MH_OK) s = MH_EnableHook(g_base + rva);
    Log("%s hook: %s", name, MH_StatusToString(s));
}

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
    MissionHook("mission icon", ICON_ADD_RVA, (void*)&IconDetour, (void**)&g_originalIcon);
    MissionHook("mission death", ON_DEATH_RVA, (void*)&DeathDetour, (void**)&g_originalDeath);
    MissionHook("mission knockdown", ON_DOWN_RVA, (void*)&DownDetour, (void**)&g_originalDown);
    MissionHook("mission vehicle", ON_DESTROYED_RVA, (void*)&DestroyedDetour, (void**)&g_originalDestroyed);
}
