// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <atomic>
#include "MinHook.h"
#include "tables.h"
#include "version_check.h"
#include "world.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;

// One value of the game that is held at a multiple of what the game wants. Missions
// change these too, so the game's own value is picked up again whenever it writes one.
template <class T> struct Held {
    unsigned rva;
    float factor;
    bool  active;
    T     original, written;

    void Update(unsigned char* exeBase, bool allowed)
    {
        T& value = *(T*)(exeBase + rva);
        if (allowed && factor != 1.0f) {
            if (!active || value != written) original = value;
            active = true;
            value = written = (T)((float)original * factor);
        } else if (active) {
            if (value == written) value = original;
            active = false;
        }
    }
};

// How many cars and pedestrians the game wants around the player right now. It asks these
// all the time, and creates or removes some until the number fits. The densities for
// scripts are only upper limits, so more than normal is not possible with them.
static const unsigned WANTED_CARS_RVA = 0x0090F900 - BASE;
static const unsigned WANTED_PEDS_RVA = 0x0090F680 - BASE;
typedef unsigned (__cdecl *WantedCarsFn)(void* zone);
typedef unsigned (__cdecl *WantedPedsFn)(void* zone, int forTwo);
static WantedCarsFn g_originalWantedCars = nullptr;
static WantedPedsFn g_originalWantedPeds = nullptr;
static float g_traffic = 1.0f, g_peds = 1.0f;

// The cars and people far away are only drawn, and go when one comes closer. Only their own
// code asks these two whether it may.
static const unsigned FAR_CARS_RVA = 0x00904E30 - BASE, FAR_PEDS_RVA = 0x00904E00 - BASE; // cdecl(reason, -1 = all)
static const unsigned CHECK_FAR_CARS_RVA = 0x00B92560 - BASE, CHECK_FAR_PEDS_RVA = 0x00B8F280 - BASE; // cdecl(0): removes or brings back
typedef unsigned (__cdecl *FarFn)(int reason);
static FarFn g_originalFarCars = nullptr, g_originalFarPeds = nullptr;

// Real time is divided by this. Menus have their own clock.
static Held<float> g_divisor = { 0x0473232C - BASE, 1.0f, false, 0.0f, 0.0f };
static Held<unsigned char> g_patrols[] = {
    { 0x0130CACA - BASE, 1.0f, false, 0, 0 }, // police
    { 0x0130CADC - BASE, 1.0f, false, 0, 0 }, // the gangs
    { 0x0130CADD - BASE, 1.0f, false, 0, 0 },
    { 0x0130CADE - BASE, 1.0f, false, 0, 0 },
    { 0x0130CADF - BASE, 1.0f, false, 0, 0 },
};
static bool g_suspended = false;

// From one mission until the end of the story everybody hates the Saints, and some of the
// passers-by attack. Whoever wants to know asks this, so the story itself is not touched.
static const unsigned HATED_RVA = 0x00701830 - BASE;
typedef unsigned (__cdecl *HatedFn)();
static HatedFn g_originalHated = nullptr;
static bool g_neverHated = false;

static unsigned __cdecl HatedDetour() { return g_neverHated && !g_suspended ? 0 : g_originalHated(); }

void NeverHated(bool on)
{
    g_neverHated = on;
    Log("hated by passers-by: %s", on ? "never" : "as in the story");
}

static unsigned __cdecl WantedCarsDetour(void* zone)
{
    const unsigned n = g_originalWantedCars(zone);
    return g_suspended || g_traffic == 1.0f ? n : (unsigned)((float)n * g_traffic);
}

static unsigned __cdecl WantedPedsDetour(void* zone, int forTwo)
{
    const unsigned n = g_originalWantedPeds(zone, forTwo);
    return g_suspended || g_peds == 1.0f ? n : (unsigned)((float)n * g_peds);
}

static bool NoFarCars() { return g_traffic == 0.0f && !g_suspended; }
static bool NoFarPeds() { return g_peds == 0.0f && !g_suspended; }
static unsigned __cdecl FarCarsDetour(int reason) { return reason == -1 && NoFarCars() ? 0 : g_originalFarCars(reason); }
static unsigned __cdecl FarPedsDetour(int reason) { return reason == -1 && NoFarPeds() ? 0 : g_originalFarPeds(reason); }

static void CheckFar(unsigned char* exeBase, unsigned rva, bool none, bool& was, const char* what)
{
    if (none == was) return;
    was = none;
    ((void (__cdecl*)(int))(exeBase + rva))(0);
    Log("distant %s: %s", what, none ? "none" : "as in the game");
}

// Each screen of the game's interface has its own clock in real time, whatever the game speed.
// This moves one of them on, and with it every animation on that screen.
static const unsigned SCREEN_CLOCK_RVA = 0x00E8D290 - BASE; // thiscall(screen, seconds)
typedef void (__thiscall *ScreenClockFn)(void* screen, float seconds);
static ScreenClockFn g_originalScreenClock = nullptr;
static std::atomic<float> g_screens(1.0f);

static void __fastcall ScreenClockDetour(void* screen, void*, float seconds)
{
    const float factor = g_suspended ? 1.0f : g_screens.load();
    // The game itself never moves them on by more than a tenth of a second at once.
    if (factor != 1.0f && seconds > 0.0f && seconds < 0.1f) {
        seconds *= factor;
        if (seconds > 0.1f) seconds = 0.1f;
    }
    g_originalScreenClock(screen, seconds);
}

static void Hook(const char* name, void* target, void* detour, void** original)
{
    MH_STATUS s = MH_CreateHook(target, detour, original);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("%s hook: %s", name, MH_StatusToString(s));
    if (s != MH_OK) TurnOff(Feature::World, "A hook failed");
}

void StartWorldHooks(unsigned char* exeBase)
{
    if (!Works(Feature::World)) return;
    Hook("hated", exeBase + HATED_RVA, (void*)&HatedDetour, (void**)&g_originalHated);
    Hook("traffic", exeBase + WANTED_CARS_RVA, (void*)&WantedCarsDetour, (void**)&g_originalWantedCars);
    Hook("pedestrians", exeBase + WANTED_PEDS_RVA, (void*)&WantedPedsDetour, (void**)&g_originalWantedPeds);
    Hook("distant cars", exeBase + FAR_CARS_RVA, (void*)&FarCarsDetour, (void**)&g_originalFarCars);
    Hook("distant people", exeBase + FAR_PEDS_RVA, (void*)&FarPedsDetour, (void**)&g_originalFarPeds);
    // It has to take one number from the stack, or the hook would crash the game.
    const unsigned char* code = exeBase + SCREEN_CLOCK_RVA;
    bool takesOne = false;
    for (int i = 0; i < 0x70 && !takesOne; ++i) takesOne = code[i] == 0xC2 && code[i + 1] == 4 && code[i + 2] == 0;
    if (!takesOne) Log("interface clock hook: left out, the code is not as expected");
    else Hook("interface clock", exeBase + SCREEN_CLOCK_RVA, (void*)&ScreenClockDetour, (void**)&g_originalScreenClock);
}

void SetWorld(WorldSetting which, float factor)
{
    static const char* const NAMES[] = { "traffic", "pedestrians", "police patrols", "gang patrols", "game speed",
                                         "interface speed" };
    ONE_FOR_EACH(NAMES, WorldSetting::Count);
    if (which >= WorldSetting::Count || !(factor >= 0.0f && factor <= 4.0f)) return;
    switch (which) {
    case WorldSetting::Traffic:     g_traffic = factor; break;
    case WorldSetting::Pedestrians: g_peds = factor; break;
    case WorldSetting::Police:      g_patrols[0].factor = factor; break;
    case WorldSetting::Gangs:
        for (int i = 1; i < 5; ++i) g_patrols[i].factor = factor;
        break;
    case WorldSetting::GameSpeed:
        if (factor < 0.1f) return;
        g_divisor.factor = 1.0f / factor;
        break;
    case WorldSetting::Interface:
        if (factor < 0.5f) return;
        g_screens = factor;
        break;
    default: return;
    }
    Log("%s: x%.2f", NAMES[(int)which], factor);
}

void SuspendWorld(bool suspend) { g_suspended = suspend; }

void UpdateWorld(unsigned char* exeBase)
{
    g_divisor.Update(exeBase, !g_suspended);
    for (auto& p : g_patrols) p.Update(exeBase, !g_suspended);
    static bool noCars = false, noPeds = false;
    CheckFar(exeBase, CHECK_FAR_CARS_RVA, NoFarCars(), noCars, "cars");
    CheckFar(exeBase, CHECK_FAR_PEDS_RVA, NoFarPeds(), noPeds, "people");
}
