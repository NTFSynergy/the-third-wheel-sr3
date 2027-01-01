// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <atomic>
#include "MinHook.h"
#include "body.h"
#include "cheats.h"
#include "homies.h"
#include "suits.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
static const unsigned NEW_PLAYER_RVA = 0x009DDB90 - BASE; // this = what he is made from, (person or null, local)
static const unsigned CHANGE_RVA     = 0x009E2AD0 - BASE; // cdecl(player, hash of the person, hash of the animations, tell co-op)
static const unsigned GIVE_BACK_RVA  = 0x009E2E00 - BASE; // cdecl(player, 1)
static const unsigned REQUEST_RVA    = 0x00BBA400 - BASE; // cdecl(out request, name, definition, priority)
static const unsigned RELEASE_RVA    = 0x00BBA530 - BASE; // cdecl(request)
static const unsigned IS_LOADED_RVA  = 0x00BB75D0 - BASE; // cdecl(definition)
static const unsigned HASH_RVA       = 0x00DA2A90 - BASE; // this = result, (text, 0, -1)
static const unsigned IN_VEHICLE_RVA = 0x009B85A0 - BASE; // cdecl(human)
static const unsigned IS_DEAD_RVA    = 0x0096E960 - BASE; // cdecl(human)
static const unsigned NO_HASH_RVA    = 0x05ED21E4 - BASE; // hash of nothing = the person's usual animations
static const unsigned P_FLAGS = 0x1D97, P_OWN_BODY = 0x1DA8; // own body: only while he has another one
static const unsigned char F_CHANGED = 0x40;
static const unsigned D_NAME = 0x08, D_HEADS = 0x60; // definition
static const unsigned NONE = 0xFFFFFFFF;

static const struct { const char* shown; const char* name; } BODIES[] = {
    { "Your own", nullptr },
    { "Shaundi", "npc_Shaundi" }, { "Pierce", "npc_Pierce" }, { "Kinzie", "npc_Kinzie" }, { "Gat", "npc_Gat" },
    { "Oleg", "npc_Oleg" }, { "Zimos", "npc_Zimos" }, { "Angel", "npc_Angel" }, { "Viola", "npc_Viola_saints" },
    { "Josh Birk", "npc_Josh" }, { "Killbane", "npc_Killbane" }, { "Matt Miller", "npc_Matt_Miller" },
    { "Phillipe", "npc_Phillipe_Loren" }, { "Cyrus", "npc_Cyrus_Temple" }, { "Kia", "npc_Kia" },
    { "Mayor Reynolds", "npc_Mayor_Reynolds" }, { "Jane", "npc_jane_valderrama" }, { "Professor Genki", "npc_ped_genki" },
    { "CheapyD", "npc_CheapyD" }, { "Tammy", "npc_tami" }, { "Zombie Gat", "npc_Gat_zombie" },
};
static const int COUNT = sizeof(BODIES) / sizeof(BODIES[0]);

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

static unsigned char* g_base = nullptr;

template <class R, class... A> static R Call(unsigned rva, A... args)
{
    return ((R (__cdecl*)(A...))(g_base + rva))(args...);
}

typedef void* (__fastcall* NewPlayerFn)(void* self, void* unused, void* person, int local);
static NewPlayerFn g_original = nullptr;
static std::atomic<int>  g_chosen(0), g_current(0);
static std::atomic<bool> g_newPlayer(false);

// The game keeps a model while somebody has a request for it.
static unsigned  g_request = NONE;  // for the body he has
static unsigned  g_next = NONE;     // for the chosen one
static int       g_nextBody = 0;
static ULONGLONG g_since = 0;

int BodyCount() { return COUNT; }
const char* BodyName(int index) { return index >= 0 && index < COUNT ? BODIES[index].shown : ""; }
int ChosenBody() { return g_chosen; }
int CurrentBody() { return g_current; }

static void Release(unsigned& request)
{
    if (request != NONE) Call<void>(RELEASE_RVA, &request);
    request = NONE;
}

static void* __fastcall NewPlayerDetour(void* self, void* unused, void* person, int local)
{
    SuitsNewPlayer();
    g_newPlayer = true;
    return g_original(self, unused, person, local);
}

void StartBody(unsigned char* exeBase)
{
    g_base = exeBase;
    if (!Works(Feature::Body)) return;
    void* target = exeBase + NEW_PLAYER_RVA;
    MH_STATUS s = MH_CreateHook(target, (void*)&NewPlayerDetour, (void**)&g_original);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("new player hook: %s", MH_StatusToString(s));
    if (s != MH_OK) TurnOff(Feature::Body, "A hook failed");
}

void ChooseBody(int index)
{
    if (index < 0 || index >= COUNT) return;
    g_chosen = index;
    g_since = GetTickCount64();
}

// He has his own body again, or keeps the one he has.
static void Stop(const char* why)
{
    Log("body: %s", why);
    Release(g_next);
    g_nextBody = 0;
    g_chosen = g_current.load();
    if (!g_current) { Release(g_request); Dress(); }
}

static void GiveBack(unsigned char* player)
{
    Log("body: giving the own one back"); // first, in case it crashes
    Call<void>(GIVE_BACK_RVA, (void*)player, 1);
    At<unsigned char>(player, P_FLAGS) &= ~F_CHANGED; // as the game does after it
    g_current = g_chosen = 0;
    Stop("own one");
}

static void Change(unsigned char* player, void* definition)
{
    const char* name = BODIES[g_chosen].name;
    unsigned hash = 0;
    ((unsigned* (__thiscall*)(unsigned*, const char*, int, int))(g_base + HASH_RVA))(&hash, name, 0, -1);
    Log("body: %s, mesh \"%s\", %d heads, changing", name, At<const char*>(definition, D_NAME), At<int>(definition, D_HEADS));
    if (!(Call<unsigned>(CHANGE_RVA, (void*)player, hash, At<unsigned>(g_base, NO_HASH_RVA), 0) & 0xFF)) {
        Stop("the game did not change it");
        return;
    }
    Release(g_request); // of the body before, now gone
    g_request = g_next;
    g_next = NONE;
    g_nextBody = 0;
    g_current = g_chosen.load();
    Log("body: %s, own one kept at %p", name, At<void*>(player, P_OWN_BODY));
}

void UpdateBody(bool coop)
{
    unsigned char* player = GetCurrentPlayer();
    if (!g_base || !player) return;
    if (g_newPlayer.exchange(false) && (g_current || g_chosen)) { // he was made again, with his own body
        g_current = g_chosen = 0;
        Stop("own one after a load");
        return;
    }
    if (g_current && !At<void*>(player, P_OWN_BODY)) {
        g_current = g_chosen = 0;
        Stop("the game gave the own one back");
        return;
    }
    if (coop) g_chosen = 0;
    const int chosen = g_chosen;
    if (chosen == g_current) {
        if (g_nextBody) Stop("as before");
        return;
    }
    const ULONGLONG waited = GetTickCount64() - g_since;
    if (!coop && waited < 600) return; // until the choice stands still
    if (Call<char>(IN_VEHICLE_RVA, (void*)player) || Call<char>(IS_DEAD_RVA, (void*)player)) { g_since = GetTickCount64(); return; }
    if (!chosen) { GiveBack(player); return; }
    if (!g_current && At<void*>(player, P_OWN_BODY)) { Stop("not now, the game has changed him itself"); return; }

    void* definition = DefinitionOf(BODIES[chosen].name);
    if (!definition) { Stop("not in the game's list"); return; }
    if (g_nextBody != chosen) {
        Release(g_next);
        g_nextBody = chosen;
        Log("body: loading %s", BODIES[chosen].name);
        Call<void>(REQUEST_RVA, &g_next, "player1", definition, 5); // as the game's own command "character"
        if (!g_current) Undress(); // his clothes are separate and would stay on top of the other body
        return;
    }
    if (g_next == NONE) { Stop("the game did not take the request"); return; }
    const bool loaded = (Call<unsigned>(IS_LOADED_RVA, definition) & 0xFF) != 0;
    if (loaded && (g_current || IsBare())) { Change(player, definition); return; }
    if (waited > 20000) Stop(loaded ? "his clothes do not come off" : "the model does not load");
}
