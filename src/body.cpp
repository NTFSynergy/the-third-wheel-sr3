// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <atomic>
#include "MinHook.h"
#include "body.h"
#include "bridge.h"
#include "cheats.h"
#include "homies.h"
#include "suits.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
static const unsigned NEW_PLAYER_RVA = 0x009DDB90 - BASE; // this = what he is made from, (person or null, local)
static const unsigned LOAD_RVA       = 0x00DB4150 - BASE; // cdecl(container), waits until it is loaded
static const unsigned FIND_MESH_RVA  = 0x00753330 - BASE; // cdecl(name, container)
static const unsigned PERSON_RVA     = 0x05A42388 - BASE, MESH_RVA = 0x05A4238C - BASE; // the player is made from these
static const unsigned C_DEFINITION = 0x08;                 // person
static const unsigned D_NAME = 0x08, D_CONTAINER = 0xD8;   // definition; the mesh is found by both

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

typedef void* (__fastcall* NewPlayerFn)(void* self, void* unused, void* person, int local);
static NewPlayerFn g_original = nullptr;
static unsigned char* g_base = nullptr;
static std::atomic<int> g_chosen(0), g_current(0);

// The player's entry as the game has it.
static void*    g_changed = nullptr; // his definition while it is changed
static void*    g_ownName = nullptr;
static unsigned g_ownContainer = 0;
static void*    g_ownMesh = nullptr;
static bool     g_undress = false;

int BodyCount() { return COUNT; }
const char* BodyName(int index) { return index >= 0 && index < COUNT ? BODIES[index].shown : ""; }
int ChosenBody() { return g_chosen; }
int CurrentBody() { return g_current; }

static void PutBack()
{
    if (!g_changed) return;
    At<void*>(g_changed, D_NAME) = g_ownName;
    At<unsigned>(g_changed, D_CONTAINER) = g_ownContainer;
    At<void*>(g_base, MESH_RVA) = g_ownMesh;
    g_changed = nullptr;
}

// Only the mesh comes from the other one. Health, movement and the rest stay the player's.
static bool Change(int index)
{
    void* person = At<void*>(g_base, PERSON_RVA);
    void* own = person ? At<void*>(person, C_DEFINITION) : nullptr;
    void* other = DefinitionOf(BODIES[index].name);
    if (!own || !other || own == other) { Log("body: %s is not in the game's list", BODIES[index].name); return false; }
    const unsigned container = At<unsigned>(other, D_CONTAINER);
    Log("body: %s, mesh \"%s\" instead of \"%s\", loading", BODIES[index].name, At<const char*>(other, D_NAME),
        At<const char*>(own, D_NAME)); // first, in case it crashes
    if (!container || !(((unsigned (__cdecl*)(unsigned))(g_base + LOAD_RVA))(container) & 0xFF)) {
        Log("body: the game could not load it");
        return false;
    }
    void* mesh = ((void* (__cdecl*)(void*, unsigned))(g_base + FIND_MESH_RVA))(At<void*>(other, D_NAME), container);
    if (!mesh) { Log("body: no mesh in it"); return false; }
    g_changed = own;
    g_ownName = At<void*>(own, D_NAME);
    g_ownContainer = At<unsigned>(own, D_CONTAINER);
    g_ownMesh = At<void*>(g_base, MESH_RVA);
    At<void*>(own, D_NAME) = At<void*>(other, D_NAME);
    At<unsigned>(own, D_CONTAINER) = container;
    At<void*>(g_base, MESH_RVA) = mesh;
    Log("body: mesh %p for the new player", mesh);
    return true;
}

static void* __fastcall NewPlayerDetour(void* self, void* unused, void* person, int local)
{
    if (!person) { // null = the usual player
        PutBack();
        SuitsNewPlayer();
        const int index = g_chosen;
        const bool changed = index && !IsCoop() && Change(index);
        g_current = changed ? index : 0;
        g_undress = changed;
    }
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
    Log("body: %s from the next load on", BODIES[index].shown);
}

void UpdateBody(bool coop)
{
    if (coop || !GetCurrentPlayer() || !g_undress) return;
    g_undress = false;
    Undress(); // his clothes are separate and would stay on top of the other body
}
