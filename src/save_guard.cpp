// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include "MinHook.h"
#include "armory.h"
#include "avatar.h"
#include "cheats.h"
#include "save_guard.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
static const unsigned FILL_RVA = 0x00B97B10 - BASE; // cdecl(save, ?), fills in everything, the checksum comes later
static const unsigned S_FALL = 0x4A64;              // float, see FixFallDamage
static const unsigned S_WEAPON_COUNT = 0x4A74, S_WEAPONS = 0x4A78;

static unsigned char* g_base = nullptr;
typedef int (__cdecl *FillFn)(unsigned char* save, int);
static FillFn g_originalFill = nullptr;
static bool   g_guarded = false;

static int __cdecl FillDetour(unsigned char* save, int second)
{
    SwordOutOfSave(true);
    const int done = g_originalFill(save, second);
    SwordOutOfSave(false);
    if (!(done & 0xFF) || !save) return done;
    FixFallDamage(*(float*)(save + S_FALL), "save");
    SaveDualAsBought(g_base, save + S_WEAPONS, *(int*)(save + S_WEAPON_COUNT));
    return done;
}

bool SaveGuarded() { return g_guarded; }

void StartSaveGuard(unsigned char* exeBase)
{
    g_base = exeBase;
    if (!Works(Feature::DualWield)) return;
    MH_STATUS s = MH_CreateHook(exeBase + FILL_RVA, (void*)&FillDetour, (void**)&g_originalFill);
    if (s == MH_OK) s = MH_EnableHook(exeBase + FILL_RVA);
    g_guarded = s == MH_OK;
    Log("save hook: %s", MH_StatusToString(s));
}
