// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include "MinHook.h"
#include "cheats.h"
#include "weapons.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
static const unsigned FIRE_RVA    = 0x009CF970 - BASE; // one try to fire, see FireDetour
static const unsigned CURRENT_RVA = 0x00941300 - BASE; // current weapon of a human

static const unsigned W_TYPE = 0x19C, W_HEAT = 0x2D4;  // weapon; heat from 0 to 1
// Weapon type, as loaded from weapons.xtbl. Delays in milliseconds.
static const unsigned T_DELAY = 0x130, T_DELAY_ALT = 0x13E; // unsigned short
static const unsigned T_DELAY_BURST = 0x778;                // int, between bursts
static const unsigned T_HEAT_PER_SHOT = 0x798;              // float

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

typedef void* (__thiscall *CurrentFn)(void* human);

static unsigned char* g_base = nullptr;
static bool  g_noOverheating = false, g_suspended = false;
static float g_rate = 1.0f;

// What was changed for the shot being handled.
static struct {
    void* type; // null = none
    unsigned short delay, delayAlt;
    int   delayBurst;
    float heatPerShot;
} g_shot = {};

static void* CurrentWeapon(void* human)
{
    return human ? ((CurrentFn)(g_base + CURRENT_RVA))(human) : nullptr;
}

template <class T> static T Faster(T delay)
{
    if (delay <= 0) return delay; // 0 has a meaning of its own
    const float shorter = (float)delay / g_rate;
    return shorter < 1.0f ? (T)1 : (T)shorter;
}

// True if something was changed, then AfterShot() has to follow.
static bool __cdecl BeforeShot(void* human)
{
    if (g_suspended || (!g_noOverheating && g_rate == 1.0f) || g_shot.type) return false;
    if (!human || human != GetCurrentPlayer()) return false;
    void* weapon = CurrentWeapon(human);
    void* type = weapon ? At<void*>(weapon, W_TYPE) : nullptr;
    if (!type) return false;
    g_shot.delay       = At<unsigned short>(type, T_DELAY);
    g_shot.delayAlt    = At<unsigned short>(type, T_DELAY_ALT);
    g_shot.delayBurst  = At<int>(type, T_DELAY_BURST);
    g_shot.heatPerShot = At<float>(type, T_HEAT_PER_SHOT);
    static void* logged = nullptr;
    if (logged != type)
        Log("weapon type %p: %d ms between shots, alternate %d, bursts %d, heat per shot %.3f",
            type, g_shot.delay, g_shot.delayAlt, g_shot.delayBurst, g_shot.heatPerShot);
    logged = type;
    At<unsigned short>(type, T_DELAY)     = Faster(g_shot.delay);
    At<unsigned short>(type, T_DELAY_ALT) = Faster(g_shot.delayAlt);
    At<int>(type, T_DELAY_BURST)          = Faster(g_shot.delayBurst);
    if (g_noOverheating) At<float>(type, T_HEAT_PER_SHOT) = 0.0f;
    g_shot.type = type;
    return true;
}

static void __cdecl AfterShot()
{
    void* type = g_shot.type;
    if (!type) return;
    At<unsigned short>(type, T_DELAY)     = g_shot.delay;
    At<unsigned short>(type, T_DELAY_ALT) = g_shot.delayAlt;
    At<int>(type, T_DELAY_BURST)          = g_shot.delayBurst;
    At<float>(type, T_HEAT_PER_SHOT)      = g_shot.heatPerShot;
    g_shot.type = nullptr;
}

static void* g_originalFire = nullptr;
static void* g_return = nullptr;

// Non-standard convention: human in EDX, something else in ECX, more on the stack, and
// the caller cleans up. The original gets the same stack: only the return address is
// kept here meanwhile. g_shot.type makes sure that there is just one at a time.
__declspec(naked) static void FireDetour()
{
    __asm {
        push ecx
        push edx
        push edx                    // human
        call BeforeShot
        add  esp, 4
        test al, al
        pop  edx                    // pops do not change flags
        pop  ecx
        jz   plain
        pop  dword ptr [g_return]
        call dword ptr [g_originalFire]
        push dword ptr [g_return]
        push eax
        push edx
        call AfterShot
        pop  edx
        pop  eax
        ret
    plain:
        jmp  dword ptr [g_originalFire]
    }
}

void SetWeapon(WeaponSetting which, float value)
{
    if (which == WeaponSetting::NoOverheating) {
        g_noOverheating = value != 0.0f;
        Log("no overheating: %s", g_noOverheating ? "on" : "off");
    } else if (which == WeaponSetting::FireRate && value >= 0.1f && value <= 10.0f) {
        g_rate = value;
        Log("fire rate: x%.2f", value);
    }
}

void UpdateWeapon(bool coop)
{
    g_suspended = coop;
    if (!g_noOverheating || coop || !g_base) return;
    // Cools down what was hot already. Not to 0, so that the game itself notices the end
    // and lets it fire again.
    void* weapon = CurrentWeapon(GetCurrentPlayer());
    if (weapon && At<void*>(weapon, W_TYPE) && At<float>(weapon, W_HEAT) > 0.001f)
        At<float>(weapon, W_HEAT) = 0.001f;
}

void StartWeaponHook(unsigned char* exeBase)
{
    g_base = exeBase;
    void* target = exeBase + FIRE_RVA;
    MH_STATUS s = MH_CreateHook(target, (void*)&FireDetour, &g_originalFire);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("fire hook: %s", MH_StatusToString(s));
}
