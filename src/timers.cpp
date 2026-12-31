// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <intrin.h>
#include <string.h>
#include <atomic>
#include "MinHook.h"
#include "timers.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;

// The game has four on-screen timers. Activities, diversions and mission scripts share
// them, but there are three ways to notice that time is up:
//  1. Insurance Fraud, Heli Assault, streaking and missions watch the timer itself.
//  2. Trail Blazing, Mayhem and Snatch keep a deadline in a "game clock" and show the
//     time left on every tick.
//  3. Professor Genki keeps a deadline in a "stamp" and sets the screen once. The
//     warning timer of missions ("get back there or fail") is a stamp as well.
// Freezing means: skip the timer's update, and push the deadlines along with time.
static const unsigned TIMERS_RVA = 0x056BDBD8 - BASE;
static const unsigned NOW_RVA    = 0x05EFD630 - BASE; // game time in ms
static const unsigned NOW2_RVA   = 0x05EFD634 - BASE; // the same for clocks of kind 1
static const unsigned STAMP_NOW_RVA = 0x04729004 - BASE; // the same for stamps

static const unsigned SET_RVA             = 0x007EA000 - BASE; // hud_timer_start(ms, counts down)
static const unsigned UPDATE_RVA          = 0x007EC300 - BASE; // hud_timer_update
static const unsigned CLOCK_LEFT_RVA      = 0x0086AE40 - BASE; // game_clock_remaining
static const unsigned CLOCK_EXPIRED_RVA   = 0x0086AEE0 - BASE; // game_clock_expired
static const unsigned STAMP_LEFT_RVA      = 0x00DA23F0 - BASE; // stamp_remaining
static const unsigned STAMP_EXPIRED_RVA   = 0x00DA23C0 - BASE; // stamp_expired
static const unsigned SCRIPT_SET_RVA      = 0x00A4E830 - BASE; // hud_timer_set for mission scripts
static const unsigned WARNING_SET_RVA     = 0x00A4E720 - BASE; // hud_critical_timer_set, the same
static const unsigned WARNING_SHOWN_RVA   = 0x048CF8FC - BASE; // not 0 while there is a warning
static const unsigned WARNING_STAMP_RVA   = 0x012F6648 - BASE;
static const unsigned LUA_GETTOP_RVA      = 0x00E02050 - BASE;
static const unsigned LUA_TYPE_RVA        = 0x00E02240 - BASE;
static const unsigned LUA_TOLSTRING_RVA   = 0x00E02410 - BASE;

// Mission timers whose callback fails the mission, from the mission scripts. The
// warnings for leaving an area are left out on purpose. The escape in mission 17 is a
// normal countdown, only shown as a warning.
static const char* const FAILING_CALLBACKS[] = {
    "m05_fail_timer",
    "m06_failure_truck_destroyed_cb",
    "m11_fail_timer",
    "m13_time_is_up",
    "m14_timer_validation_fail_cb",
    "m17_fail_timer_expired",
    "m18_cb_escape_time_expired",
    "get_to_rimjobs_cb",                            // 19
    "m20_rc_car_timer_expired",
    "m22_statue_times_up_cb",
    "m23_cb_boss_battle_self_destruct_time_expired",
    "m23_cb_escape_time_expired",
    "m24_door_explosion_cb",
    "dlc2_m02_activate_security",                    // shown as a warning too
    "dlc3_m02_time_up_cb",
};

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

struct GameClock {
    unsigned      deadline;    // 0 = not started
    unsigned      pausedLeft;  // not 0 while paused
    unsigned char kind;        // which time it follows
};

static unsigned char*    g_base = nullptr;
static std::atomic<bool> g_freeze(false), g_suspended(false);

static bool Frozen() { return g_freeze && !g_suspended; }
static unsigned Time(unsigned rva) { return *(const unsigned*)(g_base + rva); }

static unsigned FileAddress(const void* p)
{
    return (unsigned)((const unsigned char*)p - g_base) + BASE;
}

// ---- Deadlines ----

typedef unsigned (__fastcall *ClockFn)(GameClock*);
static ClockFn g_originalClockLeft = nullptr, g_originalClockExpired = nullptr;

// Time since the last call for the same thing. Longer gaps mean it is not in use.
static const unsigned LONGEST_GAP = 1000;

// These activities have two objects, made for co-op: one decides, the other draws. Each
// has a clock, and now and then the game copies the first over the second. So the first
// has to be held, or time jumps and still runs out.
struct Activity { const char* name; unsigned expiredCheck; }; // return address of the check
static const Activity ACTIVITIES[] = {
    { "trail blazing", 0x00642D9B },
    { "mayhem",        0x00663B58 },
    { "snatch",        0x0065F02E },
};

static GameClock* g_decides = nullptr;  // last one checked
static unsigned   g_decidesSeen = 0;    // when, in its own time

// The clock that is drawn, recognised because the game shows exactly the time left
// that it just read from the clock.
static GameClock* g_drawn = nullptr;
static GameClock* g_lastClock = nullptr;
static unsigned   g_lastLeft = 0;

// The time a clock follows. While there is a network session, also in single player,
// that is the session's and not NOW_RVA, so ask the game with a clock that never ends.
static unsigned ClockNow(const GameClock* c)
{
    GameClock endless = { 0xFFFFFFFF, 0, c->kind };
    return endless.deadline - g_originalClockLeft(&endless);
}

// The time left is remembered and put back, however long ago the last look was and
// however the time jumped. Only a deadline that the game itself changed counts anew.
struct HeldClock {
    const char* name;
    GameClock*  clock;
    unsigned    deadline, left, seen;
};
static HeldClock g_heldDecides = { "deciding" }, g_heldDrawn = { "drawn" };

static void Hold(HeldClock& h, GameClock* c)
{
    if (!c->deadline || c->pausedLeft) { h.clock = nullptr; return; }
    const unsigned now = ClockNow(c);
    if (h.clock == c && h.deadline == c->deadline && h.left && Frozen()) {
        const int passed = (int)(now - h.seen); // negative if the time went back
        if (passed > (int)LONGEST_GAP || passed < -(int)LONGEST_GAP)
            Log("%s clock %p: %d ms since the last look, back to %u ms left", h.name, c, passed, h.left);
        c->deadline = now + h.left;
    } else {
        if (h.clock == c && h.deadline != c->deadline && Frozen())
            Log("%s clock %p: the game changed it, %u to %u ms left", h.name, c, h.left,
                c->deadline > now ? c->deadline - now : 0);
        h.clock = c;
        h.left = c->deadline > now ? c->deadline - now : 0;
    }
    h.deadline = c->deadline;
    h.seen = now;
}

static void HoldDecidingClock(GameClock* c, const void* from)
{
    const unsigned address = FileAddress(from);
    const Activity* activity = nullptr;
    for (const Activity& a : ACTIVITIES)
        if (a.expiredCheck == address) activity = &a;
    if (!activity) return;

    const unsigned now = ClockNow(c);
    if (g_decides != c)
        Log("%s clock %p, %u ms left, kind %d, its time %u, game time %u", activity->name, c,
            g_originalClockLeft(c), c->kind, now, Time(c->kind ? NOW2_RVA : NOW_RVA));
    Hold(g_heldDecides, c);
    g_decides = c;
    g_decidesSeen = now;
}

static unsigned __fastcall ClockLeftDetour(GameClock* c)
{
    if (c == g_drawn && c != g_decides) {
        static bool alone = false;
        const bool follows = g_decides && g_decides->kind == c->kind
            && ClockNow(c) - g_decidesSeen <= LONGEST_GAP;
        if (Frozen() && alone == follows) {
            alone = !follows;
            Log("drawn clock %p: %s", c, follows ? "follows the deciding one" : "held on its own");
        }
        if (Frozen() && follows) {
            // What the game itself does now and then, but with the time that is held.
            c->deadline = g_heldDecides.clock == g_decides && g_heldDecides.left
                ? ClockNow(c) + g_heldDecides.left : g_decides->deadline;
            c->pausedLeft = g_decides->pausedLeft;
            g_heldDrawn.clock = nullptr; // not a change by the game
        }
        Hold(g_heldDrawn, c);
    }
    g_lastClock = c;
    return g_lastLeft = g_originalClockLeft(c);
}

static unsigned __fastcall ClockExpiredDetour(GameClock* c)
{
    HoldDecidingClock(c, _ReturnAddress());
    return g_originalClockExpired(c);
}

// Stamps are used all over the game, so only these two count.
static const unsigned GENKI_UPDATE = 0x00650790, GENKI_UPDATE_END = 0x00650D00;
static const int STAMP_WRAP = 1800000000;

static bool g_warningFails = false; // the warning shown is a countdown to freeze

static void HoldStamp(int* stamp, const void* from)
{
    static struct { int* held; int last; } seen[2] = {}; // Genki, warning
    const bool warning = (unsigned char*)stamp == g_base + WARNING_STAMP_RVA;
    if (warning) {
        if (!g_warningFails || *stamp < 0) return; // -1 = off
    } else {
        const unsigned address = FileAddress(from);
        if (address < GENKI_UPDATE || address >= GENKI_UPDATE_END || *stamp < 0) return;
    }
    int*& held = seen[warning].held;
    int&  last = seen[warning].last;
    const int now = (int)Time(STAMP_NOW_RVA), passed = now - last;
    const bool same = held == stamp && passed >= 0 && passed <= (int)LONGEST_GAP;
    if (held != stamp) Log("%s deadline %p, %d ms left", warning ? "warning" : "genki", stamp, *stamp - now);
    held = stamp;
    last = now;
    if (!same || !Frozen() || *stamp <= now - passed) return;
    *stamp += passed;
    if (*stamp > STAMP_WRAP) *stamp -= STAMP_WRAP;
}

typedef int (__fastcall *StampFn)(int*);
static StampFn g_originalStampLeft = nullptr, g_originalStampExpired = nullptr;

static int __fastcall StampLeftDetour(int* stamp)
{
    HoldStamp(stamp, _ReturnAddress());
    return g_originalStampLeft(stamp);
}

static int __fastcall StampExpiredDetour(int* stamp)
{
    HoldStamp(stamp, _ReturnAddress());
    return g_originalStampExpired(stamp);
}

// ---- On-screen timers ----

// What it means when a timer runs out.
enum class Zero { Unknown, Fail, Survived };
static Zero     g_zero[4] = {};
static unsigned g_setFrom[4] = {};
static bool     g_scriptFails = false; // the script function below is running

static Zero MeaningOf(unsigned from)
{
    if (from >= 0x007ECA40 && from < 0x007ECBF0) return g_scriptFails ? Zero::Fail : Zero::Unknown;
    if (from >= 0x00935000 && from < 0x0093A000) return Zero::Survived; // survival diversion
    return Zero::Fail;
}

static int IndexOf(const HudTimer* t)
{
    const size_t offset = (const unsigned char*)t - (g_base + TIMERS_RVA);
    return offset < 4 * sizeof(HudTimer) ? (int)(offset / sizeof(HudTimer)) : -1;
}

typedef void (__fastcall *SetFn)(HudTimer*, void*, unsigned ms, unsigned countsDown);
typedef void (__fastcall *UpdateFn)(HudTimer*);
typedef int  (__cdecl *ScriptFn)(void* lua);
static SetFn    g_originalSet = nullptr;
static UpdateFn g_originalUpdate = nullptr;
static ScriptFn g_originalScriptSet = nullptr, g_originalWarningSet = nullptr;

// Thiscall; fastcall with an unused second argument matches that.
static void __fastcall SetDetour(HudTimer* t, void* unused, unsigned ms, unsigned countsDown)
{
    const unsigned from = FileAddress(_ReturnAddress());
    const int i = IndexOf(t);
    if (i >= 0) {
        g_zero[i] = MeaningOf(from);
        if (g_setFrom[i] != from) { // some set it again on every tick
            g_setFrom[i] = from;
            Log("timer %d: %u ms, counts %s, set from 0x%08X, zero means %s", i, ms,
                (countsDown & 0xFF) ? "down" : "up", from, g_zero[i] == Zero::Fail ? "failed"
                : g_zero[i] == Zero::Survived ? "survived" : "unknown");
        }
        const bool drawn = g_zero[i] == Zero::Fail && ms && g_lastClock && ms == g_lastLeft;
        if (drawn && g_drawn != g_lastClock) Log("timer %d draws clock %p", i, g_lastClock);
        if (drawn) g_drawn = g_lastClock;
        g_lastClock = nullptr;
    }
    g_originalSet(t, unused, ms, countsDown);
}

static void __fastcall UpdateDetour(HudTimer* t)
{
    const int i = IndexOf(t);
    if (Frozen() && i >= 0 && g_zero[i] == Zero::Fail && t->countsDown && t->ms && !t->paused) {
        t->last = Time(NOW_RVA); // no jump when it goes on
        return;
    }
    g_originalUpdate(t);
}

// Whether the third argument names a callback that fails the mission. Mission 12 gives
// none at all and checks the time itself; that one fails too.
static bool CallbackFails(void* lua, const char* what)
{
    typedef int (__cdecl *TopFn)(void*);
    typedef int (__cdecl *TypeFn)(void*, int);
    typedef const char* (__cdecl *StringFn)(void*, int, size_t*);
    const int count = ((TopFn)(g_base + LUA_GETTOP_RVA))(lua), callback = 2 - count;
    const char* name = count < 3 ? "(none)" : "";
    if (count >= 3 && ((TypeFn)(g_base + LUA_TYPE_RVA))(lua, callback) == 4) // a string
        name = ((StringFn)(g_base + LUA_TOLSTRING_RVA))(lua, callback, nullptr);
    if (!name) name = "";
    bool fails = false;
    for (const char* known : FAILING_CALLBACKS)
        if (strcmp(name, known) == 0) fails = true;
    Log("mission %s, callback \"%.60s\"", what, name);
    return fails || (count < 3 && strcmp(what, "timer") == 0);
}

// hud_timer_set(index, ms, callback, sync) in a mission script.
static int __cdecl ScriptSetDetour(void* lua)
{
    g_scriptFails = CallbackFails(lua, "timer");
    const int results = g_originalScriptSet(lua);
    g_scriptFails = false;
    return results;
}

// hud_critical_timer_set(ms, text, callback, sync). Ignored while there is one already.
static int __cdecl WarningSetDetour(void* lua)
{
    if (!Time(WARNING_SHOWN_RVA)) g_warningFails = CallbackFails(lua, "warning");
    return g_originalWarningSet(lua);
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
    if (s != MH_OK) TurnOff(Feature::Timers, "A hook failed");
}

void StartTimerHooks(unsigned char* exeBase)
{
    g_base = exeBase;
    if (!Works(Feature::Timers)) return;
    Hook("timer set", SET_RVA, (void*)&SetDetour, (void**)&g_originalSet);
    Hook("timer update", UPDATE_RVA, (void*)&UpdateDetour, (void**)&g_originalUpdate);
    Hook("clock left", CLOCK_LEFT_RVA, (void*)&ClockLeftDetour, (void**)&g_originalClockLeft);
    Hook("clock expired", CLOCK_EXPIRED_RVA, (void*)&ClockExpiredDetour, (void**)&g_originalClockExpired);
    Hook("stamp left", STAMP_LEFT_RVA, (void*)&StampLeftDetour, (void**)&g_originalStampLeft);
    Hook("stamp expired", STAMP_EXPIRED_RVA, (void*)&StampExpiredDetour, (void**)&g_originalStampExpired);
    Hook("mission timer", SCRIPT_SET_RVA, (void*)&ScriptSetDetour, (void**)&g_originalScriptSet);
    Hook("mission warning", WARNING_SET_RVA, (void*)&WarningSetDetour, (void**)&g_originalWarningSet);
}
