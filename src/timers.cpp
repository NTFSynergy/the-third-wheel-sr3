// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <intrin.h>
#include <atomic>
#include "MinHook.h"
#include "timers.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;

// The game has four on-screen timers. Activities, diversions and mission scripts share
// them: they set the time, and most of them watch it reach zero.
static const unsigned TIMERS_RVA = 0x056BDBD8 - BASE;
static const unsigned NOW_RVA    = 0x05EFD630 - BASE; // game time in ms
static const unsigned SET_RVA    = 0x007EA000 - BASE; // hud_timer_start(ms, counts down)
static const unsigned UPDATE_RVA = 0x007EC300 - BASE; // hud_timer_update

struct HudTimer {
    unsigned char unknown0[0x24];
    unsigned char countsDown;  // +0x24, otherwise it counts up
    unsigned char unknown1[3];
    unsigned      ms;          // +0x28
    unsigned      last;        // +0x2C, game time of the last update
    unsigned char paused;      // +0x30
    unsigned char unknown2[0xF];
};
static_assert(sizeof(HudTimer) == 0x40, "timer size");

static unsigned char*    g_base = nullptr;
static std::atomic<bool> g_freeze(false), g_suspended(false);

// Who set each timer, by the code that did. That tells what running out means.
enum class Owner { Nobody, Activity, Survival, Script };
static Owner    g_owner[4] = {};
static unsigned g_setFrom[4] = {};

static Owner OwnerOf(unsigned from)
{
    if (from >= 0x007ECA40 && from < 0x007ECBF0) return Owner::Script;   // hud_timer_set in Lua
    if (from >= 0x00935000 && from < 0x0093A000) return Owner::Survival; // zero = wave survived
    return Owner::Activity;
}

static int IndexOf(const HudTimer* t)
{
    const size_t offset = (const unsigned char*)t - (g_base + TIMERS_RVA);
    return offset < 4 * sizeof(HudTimer) ? (int)(offset / sizeof(HudTimer)) : -1;
}

typedef void (__fastcall *SetFn)(HudTimer*, void*, unsigned ms, unsigned countsDown);
typedef void (__fastcall *UpdateFn)(HudTimer*);
static SetFn    g_originalSet = nullptr;
static UpdateFn g_originalUpdate = nullptr;

// Both are thiscall; fastcall with an unused second argument matches that.
static void __fastcall SetDetour(HudTimer* t, void* unused, unsigned ms, unsigned countsDown)
{
    const unsigned from = (unsigned)((unsigned char*)_ReturnAddress() - g_base) + BASE;
    const int i = IndexOf(t);
    if (i >= 0) {
        g_owner[i] = OwnerOf(from);
        if (g_setFrom[i] != from) { // some set it again on every tick
            g_setFrom[i] = from;
            Log("timer %d: %u ms, counts %s, set from 0x%08X (%s)", i, ms,
                (countsDown & 0xFF) ? "down" : "up", from,
                g_owner[i] == Owner::Script ? "script" : g_owner[i] == Owner::Survival ? "survival" : "activity");
        }
    }
    g_originalSet(t, unused, ms, countsDown);
}

static void __fastcall UpdateDetour(HudTimer* t)
{
    const int i = IndexOf(t);
    if (g_freeze && !g_suspended && i >= 0 && g_owner[i] == Owner::Activity
        && t->countsDown && t->ms && !t->paused) {
        t->last = *(const unsigned*)(g_base + NOW_RVA); // no jump when it goes on
        return;
    }
    g_originalUpdate(t);
}

void FreezeTimers(bool on)
{
    g_freeze = on;
    Log("freeze timers: %s", on ? "on" : "off");
}

void SuspendTimers(bool suspend) { g_suspended = suspend; }

static void Hook(const char* name, unsigned rva, void* detour, void** original)
{
    void* target = g_base + rva;
    MH_STATUS s = MH_CreateHook(target, detour, original);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("%s hook: %s", name, MH_StatusToString(s));
}

void StartTimerHooks(unsigned char* exeBase)
{
    g_base = exeBase;
    Hook("timer set", SET_RVA, (void*)&SetDetour, (void**)&g_originalSet);
    Hook("timer update", UPDATE_RVA, (void*)&UpdateDetour, (void**)&g_originalUpdate);
}
