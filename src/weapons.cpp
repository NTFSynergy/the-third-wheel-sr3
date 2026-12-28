// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include "MinHook.h"
#include "cheats.h"
#include "weapons.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
static const unsigned FIRE_RVA    = 0x009CF970 - BASE; // one try to fire, see FireDetour
static const unsigned CURRENT_RVA = 0x00941300 - BASE; // current weapon of a human

static const unsigned NOW_RVA     = 0x04729004 - BASE; // int, milliseconds, for "not before" times

static const unsigned W_TYPE = 0x19C, W_HEAT = 0x2D4;  // weapon; heat from 0 to 1
static const unsigned W_NEXT = 0x1C4, W_NEXT_ALT = 0x1C8; // int, no shot before this time; -1 = any time
// Weapon type, as loaded from weapons.xtbl. Delays in milliseconds.
static const unsigned T_TRIGGER = 0x108, TRIGGER_BURST = 1; // int; 0 = one shot per press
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
    void* weapon;
    int   next, nextAlt;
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
    g_shot.weapon  = weapon;
    g_shot.next    = At<int>(weapon, W_NEXT);
    g_shot.nextAlt = At<int>(weapon, W_NEXT_ALT);
    g_shot.type = type;
    return true;
}

// For the log: how fast the weapon really fires, since animations can hold it up too.
static void Measure(bool alternate)
{
    static void* type = nullptr;
    static float rate = 0.0f;
    static bool  was = false;
    static ULONGLONG last = 0;
    static int shots = 0;
    static unsigned shortest = 0;
    const ULONGLONG now = GetTickCount64();
    if (type != g_shot.type || rate != g_rate || was != alternate) {
        type = g_shot.type; rate = g_rate; was = alternate;
        shots = 0; shortest = 0xFFFFFFFF;
    } else if (now - last < shortest) shortest = (unsigned)(now - last);
    last = now;
    if (++shots == 8)
        Log("fire rate x%.2f, weapon type %p%s: at best %u ms between shots", rate, type,
            alternate ? ", alternate" : "", shortest);
}

static void __cdecl AfterShot()
{
    void* type = g_shot.type;
    if (!type) return;
    if (At<int>(g_shot.weapon, W_NEXT) != g_shot.next) Measure(false);
    else if (At<int>(g_shot.weapon, W_NEXT_ALT) != g_shot.nextAlt) Measure(true);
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

// Letting go of the trigger makes the game wait up to 400 ms, whatever the weapon's own
// delay is. So bring the next shot forward to where the fire rate puts it.
static void Hurry(void* weapon, unsigned next, int delay)
{
    if (delay <= 0) return;
    int& at = At<int>(weapon, next);
    const int now = At<int>(g_base, NOW_RVA), wait = Faster(delay);
    if (at >= 0 && at - now > wait && at - now < 10000) at = now + wait;
}

void UpdateWeapon(bool coop)
{
    g_suspended = coop;
    if (coop || !g_base) return;
    if (g_rate > 1.0f) {
        void* weapon = CurrentWeapon(GetCurrentPlayer());
        void* type = weapon ? At<void*>(weapon, W_TYPE) : nullptr;
        if (type) {
            int delay = At<unsigned short>(type, T_DELAY);
            if (At<unsigned>(type, T_TRIGGER) == TRIGGER_BURST && At<int>(type, T_DELAY_BURST) > delay)
                delay = At<int>(type, T_DELAY_BURST);
            Hurry(weapon, W_NEXT, delay);
            Hurry(weapon, W_NEXT_ALT, At<unsigned short>(type, T_DELAY_ALT));
        }
    }
    if (!g_noOverheating) return;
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
