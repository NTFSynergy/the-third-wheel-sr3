// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include "MinHook.h"
#include "cheats.h"
#include "tables.h"
#include "version_check.h"
#include "weapons.h"
#include "settings.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
static const unsigned FIRE_RVA    = 0x009CF970 - BASE; // one try to fire, see FireDetour
static const unsigned CURRENT_RVA = 0x00941300 - BASE; // current weapon of a human

static const unsigned NOW_RVA     = 0x04729004 - BASE; // int, milliseconds, for "not before" times

static const unsigned PLAYING_RVA = 0x004A0660 - BASE; // is a skeleton playing this action

static const unsigned AIMED_RVA   = 0x009BC540 - BASE; // last check before a shot, see AimedDetour
static const unsigned READY_RVA   = 0x00986F70 - BASE; // human has the weapon out
static const unsigned RAISED_RVA  = 0x009B9750 - BASE; // and is done raising it

static const unsigned W_TYPE = 0x19C, W_HEAT = 0x2D4;  // weapon; heat from 0 to 1
static const unsigned W_NEXT = 0x1C4, W_NEXT_ALT = 0x1C8; // int, no shot before this time; -1 = any time
static const unsigned W_BITS = 0x1A0, USED = 0x03;     // trigger pulled and not let go yet
static const unsigned W_CLIP = 0x1A4;                  // int
// The game does not fire during some animations, such as the one of the shot before,
// except when the animation itself sets this bit to say that it can be cut short.
static const unsigned H_BITS = 0x13C6, CAN_INTERRUPT = 0x01;
static const unsigned H_MELEE = 0x1358;                // short, melee move, -1 = none
static const unsigned H_BODY = 0xD24, BODY_SKELETON = 0x10, SKELETON_BLOCKS = 0x19C; // bits
static const unsigned RELOADING = 0x1D5B, SHOT = 0x1D56, FALLING = 0x1D65; // actions; SHOT is the kick of the last one
// Weapon type, as loaded from weapons.xtbl. Delays in milliseconds.
static const unsigned T_DELAY = 0x130, T_DELAY_ALT = 0x13E; // unsigned short
static const unsigned T_DELAY_BURST = 0x778;                // int, between bursts
static const unsigned T_HEAT_PER_SHOT = 0x798;              // float

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

typedef void* (__thiscall *CurrentFn)(void* human);
typedef char (__cdecl *PlayingFn)(void* skeleton, int action);
typedef char (__cdecl *HumanFn)(void* human);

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
    void* human;
    bool  interrupt; // the bit was set here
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

static void* Skeleton(void* human)
{
    void* body = At<void*>(human, H_BODY);
    return body ? At<void*>(body, BODY_SKELETON) : nullptr;
}

static bool IsPlaying(void* human, int action)
{
    void* skeleton = Skeleton(human);
    return skeleton && ((PlayingFn)(g_base + PLAYING_RVA))(skeleton, action) != 0;
}

// Not while hitting somebody or reloading, those have to be finished.
static bool MayInterrupt(void* human)
{
    return At<short>(human, H_MELEE) == -1 && !IsPlaying(human, RELOADING);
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
    if (logged != type && DetailedLog())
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
    g_shot.human = human;
    unsigned char& bits = At<unsigned char>(human, H_BITS);
    g_shot.interrupt = g_rate > 1.0f && !(bits & CAN_INTERRUPT) && MayInterrupt(human);
    if (g_shot.interrupt) bits |= CAN_INTERRUPT;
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
    if (++shots == 8 && rate != 1.0f)
        Log("fire rate x%.2f, weapon type %p%s: at best %u ms between shots", rate, type,
            alternate ? ", alternate" : "", shortest);
}

// For the log: what the game waits for, when it is not the trigger or the delay. One line
// each time the reason changes.
static void Explain()
{
    static int lines = 0;
    static unsigned last = 0;
    void* weapon = g_shot.weapon;
    void* human = g_shot.human;
    const int now = At<int>(g_base, NOW_RVA), at = At<int>(weapon, W_NEXT);
    if (g_rate <= 1.0f || lines >= 150) return;
    // Normal: trigger still held, or the delay between shots.
    if ((At<unsigned char>(weapon, W_BITS) & USED) || (at >= 0 && at > now && at - now <= At<unsigned short>(g_shot.type, T_DELAY))) return;
    static const int ACTIONS[] = { 0x1D80, 0x25D, 0x25E, RELOADING, SHOT, 0x1D5C, 0x1D7E, 0x1D8D, 0x1D8E, 0x1DB1 };
    unsigned playing = 0;
    for (int i = 0; i < CountOf(ACTIONS); ++i) if (IsPlaying(human, ACTIONS[i])) playing |= 1u << i;
    const bool early = at >= 0 && at > now;
    const unsigned bits = At<unsigned short>(weapon, W_BITS), overheated = At<unsigned char>(weapon, 0x2D8);
    const unsigned pending = At<unsigned>(human, 0xDC) & 0x80000060, state = At<unsigned char>(human, 0xCCD);
    const unsigned why = playing | (unsigned)early << 10 | (bits & 0x23) << 11 | (overheated != 0) << 17
        | (pending & 0x60) << 13 | (pending >> 31) << 20 | (unsigned)g_shot.interrupt << 21 | state << 22;
    if (why == last) return;
    last = why;
    ++lines;
    void* skeleton = Skeleton(human);
    Log("no shot: clip %d, early %d ms, weapon %04X, overheated %u, human %08X, state %u, busy %u, melee %d, "
        "body %08X, actions %03X, cut short %d", At<int>(weapon, W_CLIP), early ? at - now : 0, bits, overheated,
        pending, state, At<unsigned char>(human, 0x1BD0), At<short>(human, H_MELEE),
        skeleton ? At<unsigned>(skeleton, SKELETON_BLOCKS) : 0, playing, g_shot.interrupt);
}

static void __cdecl AfterShot()
{
    void* type = g_shot.type;
    if (!type) return;
    if (At<int>(g_shot.weapon, W_NEXT) != g_shot.next) Measure(false);
    else if (At<int>(g_shot.weapon, W_NEXT_ALT) != g_shot.nextAlt) Measure(true);
    else Explain();
    if (g_shot.interrupt) At<unsigned char>(g_shot.human, H_BITS) &= (unsigned char)~CAN_INTERRUPT;
    At<unsigned short>(type, T_DELAY)     = g_shot.delay;
    At<unsigned short>(type, T_DELAY_ALT) = g_shot.delayAlt;
    At<int>(type, T_DELAY_BURST)          = g_shot.delayBurst;
    At<float>(type, T_HEAT_PER_SHOT)      = g_shot.heatPerShot;
    g_shot.type = nullptr;
}

// The game also waits until the barrel points at the target again after the kick, and for
// animations that hold shots back. With a higher fire rate it does not have to. It still
// waits for the weapon to be drawn and raised.
static bool __cdecl StillHeld()
{
    void* human = g_shot.human;
    if (!g_shot.type || g_rate <= 1.0f || !MayInterrupt(human) || IsPlaying(human, FALLING)
        || !((HumanFn)(g_base + READY_RVA))(human) || !((HumanFn)(g_base + RAISED_RVA))(human)) return true;
    static bool logged = false;
    if (!logged) Log("fire rate: not waiting for the barrel to settle");
    logged = true;
    return false;
}

static void* g_originalFire = nullptr;
static void* g_originalAimed = nullptr;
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

// Non-standard convention: human in EAX, two arguments on the stack, the caller cleans up.
// Returns in AL whether the shot is held back.
__declspec(naked) static void AimedDetour()
{
    __asm {
        push dword ptr [esp + 8]
        push dword ptr [esp + 8]
        call dword ptr [g_originalAimed]
        add  esp, 8
        test al, al
        jz   done
        call StillHeld
    done:
        ret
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
    if (coop || !g_base) return;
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
    if (!Works(Feature::FireRate)) return;
    void* target = exeBase + FIRE_RVA;
    MH_STATUS s = MH_CreateHook(target, (void*)&FireDetour, &g_originalFire);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("fire hook: %s", MH_StatusToString(s));
    if (s != MH_OK) TurnOff(Feature::FireRate, "A hook failed");
    target = exeBase + AIMED_RVA;
    s = MH_CreateHook(target, (void*)&AimedDetour, &g_originalAimed);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("aim hook: %s", MH_StatusToString(s));
    if (s != MH_OK) TurnOff(Feature::FireRate, "A hook failed");
}
