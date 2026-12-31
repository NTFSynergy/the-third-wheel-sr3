// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <intrin.h>
#include "MinHook.h"
#include "bridge.h"
#include "crime_hook.h"
#include "throttle.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

// Names of game functions in comments are ours, not the developers'.
// crime_to_notoriety. Non-standard convention: slot pointer in EAX; on the stack
// row, float points, flag, crime entry; caller cleans up; result in EAX.
static const unsigned CRIME_RVA = 0x00605F40 - 0x00400000;

static void* g_originalCrime = nullptr;

// notoriety_set_level(slot, level): sets a notoriety level directly, without points.
static const unsigned SET_LEVEL_RVA = 0x006069C0 - 0x00400000;
// notoriety_force_level_1(slot): raises a slot below level 1 to 1 and gives it a level-1
// floor. Both are plain cdecl; the slot number is the low byte.
static const unsigned FORCE_ONE_RVA = 0x00607740 - 0x00400000;

typedef void (__cdecl *SetLevelFn)(unsigned slot, float level);
typedef void (__cdecl *ForceOneFn)(unsigned slot);

static SetLevelFn     g_originalSetLevel = nullptr;
static ForceOneFn     g_originalForceOne = nullptr;
static unsigned char* g_exeBase = nullptr;

static void __cdecl SetLevelDetour(unsigned slot, float level)
{
    if (ShouldBlockRaise(slot & 0xFF, (int)level, g_exeBase)) {
        static LogThrottle throttle;
        if (unsigned n = throttle.Hit())
            Log("blocked level raise: slot %u to %d, caller %p (%u since last line)",
                slot & 0xFF, (int)level, _ReturnAddress(), n);
        return;
    }
    g_originalSetLevel(slot, level);
}

void SetNotorietyLevel(unsigned slot, float level)
{
    if (!g_originalSetLevel || slot >= 4 || !(level >= 0.0f && level <= 5.0f)) return;
    g_originalSetLevel(slot, level);
    Log("set notoriety: slot %u to %.0f", slot, level);
}

// Skipped as a whole, so the level-1 floor is not left behind either.
static void __cdecl ForceOneDetour(unsigned slot)
{
    if (ShouldBlockRaise(slot & 0xFF, 1, g_exeBase)) {
        static LogThrottle throttle; // nearby police call this many times a second
        if (unsigned n = throttle.Hit())
            Log("blocked forced level 1: slot %u, caller %p (%u since last line)",
                slot & 0xFF, _ReturnAddress(), n);
        return;
    }
    g_originalForceOne(slot);
}

static void Hook(const char* name, unsigned rva, void* detour, void** original)
{
    void* target = g_exeBase + rva;
    MH_STATUS s = MH_CreateHook(target, detour, original);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("%s hook: %s", name, MH_StatusToString(s));
    if (s != MH_OK) TurnOff(Feature::Notoriety, "A hook failed");
}

static bool __cdecl CheckCrime(const unsigned char* slot, float points, const int* entry)
{
    return ShouldBlockCrime(slot, points, entry);
}

// Returning 0 matches what the original returns when the halt byte stops it.
__declspec(naked) static void CrimeDetour()
{
    __asm {
        push eax                    // slot; keep it for the original
        mov  ecx, [esp + 14h]       // crime entry
        push ecx
        mov  ecx, [esp + 10h]       // points (raw float bits)
        push ecx
        push eax                    // slot
        call CheckCrime
        add  esp, 0Ch
        test al, al
        pop  eax                    // does not change flags
        jnz  block
        jmp  dword ptr [g_originalCrime]
    block:
        xor  eax, eax
        ret
    }
}

void StartCrimeHook(unsigned char* exeBase)
{
    g_exeBase = exeBase;
    if (!Works(Feature::Notoriety)) return;
    Hook("crime", CRIME_RVA, (void*)&CrimeDetour, &g_originalCrime);
    Hook("set level", SET_LEVEL_RVA, (void*)&SetLevelDetour, (void**)&g_originalSetLevel);
    Hook("force level 1", FORCE_ONE_RVA, (void*)&ForceOneDetour, (void**)&g_originalForceOne);
}
