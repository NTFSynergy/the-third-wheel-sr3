// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <math.h>
#include <atomic>
#include <algorithm>
#include <mutex>
#include <string>
#include <vector>
#include "MinHook.h"
#include "armory.h"
#include "cheats.h"
#include "protect.h"
#include "tables.h"
#include "teleport.h"
#include "upgrades.h"
#include "vehicles.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
// Upgrades and everything else that can be unlocked, from unlockables.xtbl. Other mods move
// the table and the queue, so their addresses are read from the game's code.
static const unsigned TABLE_IN_CODE_RVA = 0x0071A4F2 - BASE;
static const unsigned COUNT_RVA         = 0x04929C9C - BASE;
static const unsigned QUEUE_IN_CODE_RVA = 0x0071BB59 - BASE; // what the game gives next, one at a time
static const unsigned QUEUED_RVA        = 0x04929690 - BASE;
static const unsigned QUEUE_SIZE = 0x180, MAX_ENTRIES = 4096;
static const unsigned ENTRY_SIZE = 0x100;
static const unsigned E_HASH = 0x00, E_TYPE = 0x04;
static const unsigned E_OWNED = 0xE0, E_AVAILABLE = 0xE1, E_NEW = 0xE2, E_PRICE = 0xF0;
static const unsigned E_AUTO = 0xF4; // the game gives it by itself
static const unsigned E_IS_DLC = 0xF8, E_DLC = 0xFC;
static const unsigned OWNS_DLC_RVA = 0x004821F0 - BASE;
enum { DISTRICT = 0x30, CITY = 0x31, NO_RAGDOLL = 0x32, FINDER = 0x39 };
// Types with an effect that stays in the save.
enum { SPRINT = 0x08, RESISTANCE = 0x09, NOTORIETY = 0x0A, REGENERATION = 0x0B, MELEE = 0x13, AMMO = 0x15,
       INSTANT_RELOAD = 0x16, DUAL = 0x1E, INCOME = 0x1F, GANG_HEALTH = 0x2A, HOMIE_HEALTH = 0x2B, HEALTH = 0x2C, MUSCLES = 0x2D, TYRES = 0x38 };
// Types that only make the player, his weapons, homies or income better. Not in here:
// takeovers, cash for respect, vehicles, clothes, cribs and what missions give.
static const unsigned char BETTER[] = {
    0x01, 0x04, 0x05, 0x08, 0x09, 0x0A, 0x0B, 0x0E, 0x10, 0x13, 0x14, 0x15, 0x16, 0x17, 0x1D, 0x1E, 0x1F,
    0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x32, 0x33, 0x36, 0x37, 0x38, 0x39,
};

static const unsigned NITROUS_RVA      = 0x04929CD4 - BASE; // its entry
static const unsigned SET_NITROUS_RVA  = 0x00AB5DC0 - BASE; // cdecl(vehicle, on)
static const unsigned RAGDOLL_RVA      = 0x05A423BB - BASE; // 1 = explosions do not throw the player around
static const unsigned NO_REGEN_RVA = 0x0094C240 - BASE; // thiscall(human, byte), as Lua character_dont_regenerate
static const unsigned P_FORCE_FLAGS = 0x1C98, BIT_NO_REGEN = 0x02; // in the player
// In the player, float, 1 = no upgrade: five kinds of damage, and how fast the health comes back.
static const unsigned P_RESIST = 0x2758, P_REGEN_GAIN = 0x2770;
static const int KINDS = 5;
static const unsigned P_FINDER = 0x1D99, BIT_FINDER = 0x04; // in the player

static const unsigned ADD_RESPECT_RVA  = 0x009E1960 - BASE; // cdecl(player, points, why)
static const unsigned RESPECT_SUM_RVA  = 0x0060DC40 - BASE; // points for all levels below this one
static const unsigned LEVELS_RVA       = 0x0060DC30 - BASE; // number of levels
static const unsigned UNLOCKED_AT_RVA  = 0x0060DD30 - BASE; // level that offers this entry (hash), 0 = none
static const unsigned P_RESPECT = 0x1ED0, P_IN_LEVEL = 0x1ED4, P_LEVEL = 0x1ED8;

// Four kinds of collectibles with up to 20 each.
static const unsigned O_FLAGS = 0x33, BIT_ACTIVE = 0x08, OP_FORWARD = 0x64; // object; direction of a photo op's fan
static const unsigned COLLECT_RVA = 0x048A7370 - BASE, KIND_SIZE = 0x148, KIND_COUNT = 0x140;
static const unsigned C_SIZE = 0x10, C_FOUND = 0x08; // at 0 the handle
static const unsigned O_POSITION = 0x40;

template <class T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

static unsigned char* g_base = nullptr;
static std::atomic<bool> g_suspended(false); // co-op
static std::mutex     g_lock; // guards g_progress
static Progress       g_progress = {};

Progress ReadProgress()
{
    std::lock_guard<std::mutex> guard(g_lock);
    return g_progress;
}

// ---- Upgrades ----

static unsigned Count()
{
    const unsigned count = At<unsigned>(g_base, COUNT_RVA);
    return count <= MAX_ENTRIES ? count : 0;
}

static unsigned char* EntryAt(unsigned index)
{
    return At<unsigned char*>(g_base, TABLE_IN_CODE_RVA) + index * ENTRY_SIZE;
}

static bool InstalledDlc(unsigned char* e)
{
    return At<int>(e, E_IS_DLC) != 1
        || ((bool (__cdecl*)(int))(g_base + OWNS_DLC_RVA))(At<signed char>(e, E_DLC));
}

static bool IsUpgrade(unsigned char* e)
{
    if (At<int>(e, E_PRICE) <= 0) return false;
    for (const unsigned type : BETTER)
        if (At<unsigned>(e, E_TYPE) == type) return true;
    return false;
}

static int LevelOf(unsigned char* e)
{
    return ((int (__cdecl*)(unsigned))(g_base + UNLOCKED_AT_RVA))(At<unsigned>(e, E_HASH));
}

// Some have a price, but no level ever offers them (Melee - Power).
static bool LeftOver(unsigned char* e)
{
    return !e[E_AVAILABLE] && At<int>(e, E_AUTO) == 0 && LevelOf(e) == 0;
}

static bool OwnsType(unsigned type)
{
    for (unsigned i = 0; i < Count(); ++i)
        if (At<unsigned>(EntryAt(i), E_TYPE) == type && EntryAt(i)[E_OWNED]) return true;
    return false;
}

// The game applies what is in the queue as if it had just been bought.
static bool Queue(unsigned char* e)
{
    unsigned& queued = At<unsigned>(g_base, QUEUED_RVA);
    if (queued >= QUEUE_SIZE) return false;
    At<unsigned char**>(g_base, QUEUE_IN_CODE_RVA)[queued] = e;
    ++queued;
    return true;
}

// Types of which only the last one given counts. Up to 0.13.0 that was the weakest, and the save
// keeps it, so these are given again to a player who has them.
static bool OnlyLastCounts(unsigned char* e)
{
    switch (At<unsigned>(e, E_TYPE)) {
    case SPRINT: case RESISTANCE: case NOTORIETY: case REGENERATION: case MELEE: case AMMO: case HEALTH: case MUSCLES:
    case GANG_HEALTH: case HOMIE_HEALTH: return true;
    default: return false;
    }
}

void GetAllUpgrades()
{
    if (!GetCurrentPlayer()) return;
    std::vector<unsigned char*> all;
    for (unsigned i = 0; i < Count(); ++i) {
        unsigned char* e = EntryAt(i);
        if (IsUpgrade(e) && InstalledDlc(e) && (e[E_OWNED] ? OnlyLastCounts(e) : !LeftOver(e))) all.push_back(e);
    }
    // Each level replaces the one before, so the best has to come last. A better one always costs
    // more. The game takes the first of its queue and puts the last in its place, so the rest
    // goes in backwards.
    std::stable_sort(all.begin(), all.end(), [](unsigned char* a, unsigned char* b) {
        return At<int>(a, E_PRICE) < At<int>(b, E_PRICE);
    });
    const size_t first = At<unsigned>(g_base, QUEUED_RVA) == 0 ? 1 : 0;
    if (all.size() > first) std::reverse(all.begin() + first, all.end());
    int given = 0, again = 0, left = 0;
    for (unsigned char* e : all) {
        const bool owned = e[E_OWNED] != 0;
        if (!Queue(e)) { ++left; continue; }
        e[E_AVAILABLE] = 1;
        e[E_NEW] = 0;
        ++(owned ? again : given);
    }
    Log("upgrades: %d given, %d applied again, %d did not fit", given, again, left);
}

// What the save keeps of the upgrades apart from who owns what. Without this it would all
// still be there after a reset. Types the player still has one of are left alone.
static const unsigned INSTANT_RELOAD_RVA = 0x009DAA90 - BASE; // cdecl(player, weapon category, on)
static const unsigned ENDLESS_AMMO_RVA   = 0x009DAB10 - BASE; // the same, for the last of each kind of ammo upgrades
static const unsigned SPRINT_LENGTH_RVA  = 0x009FEC10 - BASE; // cdecl(how much longer, 1 = here), 0 = no upgrade
static const unsigned SPRINT_ENDLESS_RVA = 0x009FEA10 - BASE; // cdecl(on, 1 = here, 3 = by the upgrade, 0)
static const unsigned NOTORIETY_GAIN_RVA = 0x048ABB24 - BASE; // float, police and three gangs, 1 = no upgrade
static const unsigned P_MELEE = 0x1B70;                       // float, 1 = no upgrade
static const unsigned HEALTH_BONUS_RVA = 0x0094C790 - BASE;   // thiscall(human, int* more health, 0), takes what is too much
static const unsigned P_HEALTH_STEP = 0x1CB4;                 // which of the health upgrades, for the display
static const unsigned AMMO_ROOM_RVA = 0x009DA840 - BASE;      // cdecl(player, weapon category, factor), 1 = no upgrade
static const unsigned P_INCOME = 0x27AC;                      // short, each upgrade adds its own
static const unsigned P_ALLOWED = 0x28AD;                     // bits, two of them for dual wield
static const unsigned char BIT_DUAL_SMG = 0x10, BIT_DUAL_PISTOL = 0x20, BIT_TYRES = 0x40;
static const int CATEGORIES = 11;
static const unsigned P_MAX_HEALTH = 0x1CAC;                  // int
static const unsigned E_VALUE = 0x08, E_CATEGORY = 0x0C;

static void ForgetEffects(unsigned char* player)
{
    typedef void (__cdecl *PerCategoryFn)(void* player, int category, int on);
    if (!OwnsType(RESISTANCE)) for (int i = 0; i < KINDS; ++i) At<float>(player, P_RESIST + i * 4) = 1.0f;
    if (!OwnsType(REGENERATION)) At<float>(player, P_REGEN_GAIN) = 1.0f;
    if (!OwnsType(NOTORIETY)) for (int i = 0; i < 4; ++i) At<float>(g_base, NOTORIETY_GAIN_RVA + i * 4) = 1.0f;
    if (!OwnsType(MELEE) && !OwnsType(MUSCLES)) At<float>(player, P_MELEE) = 1.0f;
    if (!OwnsType(SPRINT)) {
        ((void (__cdecl*)(float, int))(g_base + SPRINT_LENGTH_RVA))(0.0f, 1);
        ((void (__cdecl*)(int, int, int, int))(g_base + SPRINT_ENDLESS_RVA))(0, 1, 3, 0);
    }
    if (!OwnsType(HEALTH)) {
        const int none = 0;
        ((void (__thiscall*)(void*, const int*, int))(g_base + HEALTH_BONUS_RVA))(player, &none, 0);
        At<int>(player, P_HEALTH_STEP) = 0;
    }
    if (!OwnsType(TYRES)) At<unsigned char>(player, P_ALLOWED) &= (unsigned char)~BIT_TYRES;
    int income = 0;
    bool room[CATEGORIES] = {};
    float most[CATEGORIES];
    for (float& one : most) one = 1.0f;
    for (unsigned i = 0; i < Count(); ++i) {
        unsigned char* e = EntryAt(i);
        const unsigned type = At<unsigned>(e, E_TYPE);
        const float factor = At<float>(e, E_VALUE);
        if (type == INCOME && e[E_OWNED]) income += At<short>(e, E_VALUE);
        if (type == AMMO && factor > 0.0f && e[E_CATEGORY] < CATEGORIES) {
            room[e[E_CATEGORY]] = true;
            if (e[E_OWNED] && factor > most[e[E_CATEGORY]]) most[e[E_CATEGORY]] = factor;
        }
        if (type == DUAL && !e[E_OWNED] && At<unsigned>(e, E_VALUE) < 2)
            At<unsigned char>(player, P_ALLOWED) &= (unsigned char)~(At<unsigned>(e, E_VALUE) ? BIT_DUAL_SMG : BIT_DUAL_PISTOL);
    }
    At<short>(player, P_INCOME) = (short)income;
    for (int i = 0; i < CATEGORIES; ++i)
        if (room[i]) ((void (__cdecl*)(void*, int, float))(g_base + AMMO_ROOM_RVA))(player, i, most[i]);
    DualWieldAgain();
    for (unsigned i = 0; i < Count(); ++i) {
        unsigned char* e = EntryAt(i);
        if (e[E_OWNED]) continue;
        if (At<unsigned>(e, E_TYPE) == INSTANT_RELOAD)
            ((PerCategoryFn)(g_base + INSTANT_RELOAD_RVA))(player, e[E_VALUE], 0);
        else if (At<unsigned>(e, E_TYPE) == AMMO && At<float>(e, E_VALUE) <= 0.0f)
            ((PerCategoryFn)(g_base + ENDLESS_AMMO_RVA))(player, e[E_CATEGORY], 0);
    }
}

void ResetAllUpgrades()
{
    if (!GetCurrentPlayer()) return;
    // While the game still gives some, they would come back.
    if (At<unsigned>(g_base, QUEUED_RVA) != 0) { Log("upgrades: not reset, the game is still giving some"); return; }
    int taken = 0;
    for (unsigned i = 0; i < Count(); ++i) {
        unsigned char* e = EntryAt(i);
        if (!IsUpgrade(e) || !e[E_OWNED] || At<int>(e, E_AUTO) != 0) continue;
        e[E_OWNED] = 0; // when a save is loaded, only the owned ones are applied
        ++taken;
    }
    ForgetEffects(GetCurrentPlayer());
    unsigned char* player = GetCurrentPlayer();
    Log("upgrades: %d taken away, at most %d health, income %d", taken, At<int>(player, P_MAX_HEALTH), At<short>(player, P_INCOME));
}

static void TakeOver(unsigned type, const char* what)
{
    if (!GetCurrentPlayer()) return;
    for (unsigned i = 0; i < Count(); ++i) {
        unsigned char* e = EntryAt(i);
        if (At<unsigned>(e, E_TYPE) != type) continue;
        Log("takeover: %s, %s", what, Queue(e) ? "started" : "the game is busy");
        return;
    }
    Log("takeover: %s not found", what);
}
void TakeOverDistrict() { TakeOver(DISTRICT, "district"); }
void TakeOverCity()     { TakeOver(CITY, "city"); }

static Bought g_set[(int)UpgradeSetting::Count] = {};
static bool   g_restore[(int)UpgradeSetting::Count] = {}; // back to as bought
static bool   g_noRegen = false, g_noRegenOurs = false;
static bool   g_finder = false, g_finderOff = false;

void SetUpgrade(UpgradeSetting which, Bought value)
{
    static const char* const NAMES[] = { "nitrous", "no ragdoll" };
    ONE_FOR_EACH(NAMES, UpgradeSetting::Count);
    static const char* const VALUES[] = { "as bought", "always", "never" };
    ONE_FOR_EACH(VALUES, (int)Bought::Never + 1);
    if (which >= UpgradeSetting::Count || value > Bought::Never) return;
    g_set[(int)which] = value;
    g_restore[(int)which] = value == Bought::AsBought;
    Log("%s: %s", NAMES[(int)which], VALUES[(int)value]);
}

void SetNoRegeneration(bool on)
{
    g_noRegen = on;
    Log("no health regeneration: %s", on ? "on" : "off");
}

// Missions use the same switch, so only what we set is undone.
static void HoldRegeneration(unsigned char* player, bool coop)
{
    const bool want = g_noRegen && !coop;
    const bool is = (At<unsigned>(player, P_FORCE_FLAGS) & BIT_NO_REGEN) != 0;
    if (want == is || (!want && !g_noRegenOurs)) { if (!is) g_noRegenOurs = false; return; }
    ((void (__thiscall*)(void*, unsigned char))(g_base + NO_REGEN_RVA))(player, want);
    g_noRegenOurs = want;
}

// What is left of each kind of damage after the upgrades: 1 = all, 0 = nothing. Bullets,
// explosions, vehicles, fire and falling. The save keeps these numbers apart from what he owns,
// so they are never changed for "Ignored". The game asks one function for them.
static const unsigned RESIST_RVA = 0x009DCDD0 - BASE; // cdecl(player, kind), returns what is left
static const unsigned CHEATS_RVA = 0x048FE788 - BASE, CHEAT_GOD_MODE = 0x00010000; // 0 for that one too
typedef float (__cdecl *ResistFn)(void* player, int kind);
static ResistFn g_originalResist = nullptr;
static std::atomic<bool> g_ignore(false), g_stops(false);

bool UpgradesStopDamage() { return g_stops; }

void IgnoreResistance(bool on)
{
    g_ignore = on;
    Log("damage upgrades: %s", on ? "ignored" : "as bought");
}

static float __cdecl ResistDetour(void* player, int kind)
{
    const float left = g_originalResist(player, kind);
    if (!g_ignore || g_suspended || !player || player != GetCurrentPlayer()
        || (At<unsigned>(g_base, CHEATS_RVA) & CHEAT_GOD_MODE)) return left;
    return 1.0f;
}

static void LookAtResistance(unsigned char* player)
{
    static float known[KINDS] = { -1.0f };
    const float* left = &At<float>(player, P_RESIST);
    if (memcmp(known, left, sizeof(known)) != 0)
        Log("left by the damage upgrades: bullets %.2f, explosions %.2f, vehicles %.2f, fire %.2f, falling %.2f",
            left[0], left[1], left[2], left[3], left[4]);
    memcpy(known, left, sizeof(known));
    bool stops = false;
    for (int i = 0; i < KINDS; ++i) stops = stops || left[i] == 0.0f;
    g_stops = stops && !g_ignore;
}

void SetCollectibleFinder(bool on)
{
    g_finder = on;
    g_finderOff = !on;
    Log("collectible finder: %s", on ? "on" : "off");
}

static void ApplySwitches(unsigned char* player, bool coop)
{
    static bool wasCoop = false;
    if (coop && !wasCoop) {
        for (int i = 0; i < (int)UpgradeSetting::Count; ++i) g_restore[i] = g_set[i] != Bought::AsBought;
        g_finderOff = g_finder;
    }
    wasCoop = coop;

    const auto wanted = [&](UpgradeSetting which, auto bought, auto apply) {
        const Bought value = g_set[(int)which];
        if (!coop && value != Bought::AsBought) apply(value == Bought::Always);
        else if (g_restore[(int)which]) {
            g_restore[(int)which] = false;
            apply(bought());
        }
    };
    wanted(UpgradeSetting::NoRagdoll, [] { return OwnsType(NO_RAGDOLL); },
           [](bool on) { g_base[RAGDOLL_RVA] = on; });
    wanted(UpgradeSetting::Nitrous, [] {
        unsigned char* e = At<unsigned char*>(g_base, NITROUS_RVA);
        return e && e[E_OWNED];
    }, [](bool on) {
        unsigned handle[2];
        void* vehicle = GetCurrentVehicle(handle) ? ObjectFromHandle(handle) : nullptr;
        if (vehicle) ((void (__cdecl*)(void*, int))(g_base + SET_NITROUS_RVA))(vehicle, on);
    });

    unsigned char& bits = player[P_FINDER];
    if (g_finder && !coop) bits |= BIT_FINDER;
    else if (g_finderOff) {
        g_finderOff = false;
        if (!OwnsType(FINDER)) bits &= (unsigned char)~BIT_FINDER;
    }
}

// ---- Respect ----

typedef void (__cdecl *AddRespectFn)(void* player, int points, int why);
static AddRespectFn g_originalAdd = nullptr;
static float g_gain = 1.0f;

static void __cdecl AddRespectDetour(void* player, int points, int why)
{
    if (points > 0 && g_gain != 1.0f && !g_suspended && player == GetCurrentPlayer()) {
        points = (int)(points * g_gain + 0.5f);
        if (points < 1) points = 1;
    }
    g_originalAdd(player, points, why);
}

// ---- Photo ops ----

// Should the game create the fan of this photo op, or keep him? It creates him only when the
// player is between two distances, so that nobody sees him appear. A teleport ends closer than
// that. The place of the shortest distance (squared) comes from the code that reads it.
static const unsigned FAN_RVA = 0x0091CB90 - BASE; // thiscall
static const unsigned FAN_READ_RVA = 0x0091CD4E - BASE; // movss xmm0, shortest
static const unsigned FAN_SHORTEST_RVA = 0x05A116CC - BASE;
typedef unsigned char (__fastcall *FanFn)(unsigned char* op);
static FanFn g_originalFan = nullptr;

static unsigned char __fastcall FanDetour(unsigned char* op)
{
    if (!JustTeleported()) return g_originalFan(op);
    float& shortest = At<float>(g_base, FAN_SHORTEST_RVA);
    const float normal = shortest;
    shortest = 0.0f;
    const unsigned char yes = g_originalFan(op);
    shortest = normal;
    static int logged = 0;
    if (yes && !(op[O_FLAGS] & BIT_ACTIVE) && logged < 20) {
        ++logged;
        Log("photo op: creating the fan after a teleport, normally from %.1f m away", sqrtf(normal));
    }
    return yes;
}

static void StartFanHook()
{
    static const unsigned char ENTRY[] = { 0x83, 0xEC, 0x08, 0x56, 0x8B, 0xF1 }, READ[] = { 0xF3, 0x0F, 0x10, 0x05 };
    unsigned char* target = g_base + FAN_RVA;
    // Checked here and not with the others: without it only the fan is missing.
    if (memcmp(target, ENTRY, sizeof(ENTRY)) != 0 || memcmp(g_base + FAN_READ_RVA, READ, sizeof(READ)) != 0
        || At<unsigned char*>(g_base, FAN_READ_RVA + 4) != g_base + FAN_SHORTEST_RVA) {
        Log("photo op hook: left out, another mod changed the code");
        return;
    }
    MH_STATUS s = MH_CreateHook(target, (void*)&FanDetour, (void**)&g_originalFan);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("photo op hook: %s", MH_StatusToString(s));
}

void StartUpgradeHook(unsigned char* exeBase)
{
    g_base = exeBase;
    if (!Works(Feature::Upgrades)) return;
    StartFanHook();
    void* target = exeBase + ADD_RESPECT_RVA;
    MH_STATUS s = MH_CreateHook(target, (void*)&AddRespectDetour, (void**)&g_originalAdd);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("respect hook: %s", MH_StatusToString(s));
    if (s == MH_OK) s = MH_CreateHook(exeBase + RESIST_RVA, (void*)&ResistDetour, (void**)&g_originalResist);
    if (s == MH_OK) s = MH_EnableHook(exeBase + RESIST_RVA);
    Log("damage upgrades hook: %s", MH_StatusToString(s));
    if (s != MH_OK) TurnOff(Feature::Upgrades, "A hook failed");
}

void SetRespectGain(float factor)
{
    if (!(factor >= 0.1f && factor <= 10.0f)) return;
    g_gain = factor;
    Log("respect gain: x%.2f", factor);
}

static int Levels() { return ((int (__cdecl*)())(g_base + LEVELS_RVA))(); }
static int SumBelow(int level) { return ((int (__cdecl*)(int))(g_base + RESPECT_SUM_RVA))(level); }

void SetRespectLevel(int shown)
{
    unsigned char* player = GetCurrentPlayer();
    const int level = shown - 1;
    if (!player || !g_originalAdd || level < 0 || level >= Levels()) return;
    int& points = At<int>(player, P_RESPECT);
    int& inside = At<int>(player, P_IN_LEVEL);
    int& now = At<int>(player, P_LEVEL);
    Log("respect: level %d to %d, points %d, %d in the level", now + 1, shown, points, inside);
    if (level > now) {
        // As earned, so the game offers the upgrades of every level on the way.
        const int missing = SumBelow(level) - SumBelow(now) - inside;
        if (missing > 0) g_originalAdd(player, missing, 1);
    } else {
        now = level;
        inside = 0;
        points = SumBelow(level);
        // What a higher level offers is only for sale again up there. Bought ones stay.
        for (unsigned i = 0; i < Count(); ++i) {
            unsigned char* e = EntryAt(i);
            if (IsUpgrade(e) && !e[E_OWNED] && At<int>(e, E_AUTO) == 0 && LevelOf(e) > level)
                e[E_AVAILABLE] = e[E_NEW] = 0;
        }
    }
    Log("respect: now level %d, points %d, %d in the level", now + 1, points, inside);
}

// ---- Collectibles ----

template <class F> static void EachCollectible(F f)
{
    for (int kind = 0; kind < 4; ++kind) {
        unsigned char* list = g_base + COLLECT_RVA + kind * KIND_SIZE;
        const int count = At<int>(list, KIND_COUNT);
        for (int i = 0; i < count && i < 20; ++i) f(kind, i, list + i * C_SIZE);
    }
}

static const int PHOTO_OP = 3; // kind

static bool Closest(const Position& here, int wanted, Position& to)
{
    float best = 1e30f;
    EachCollectible([&](int kind, int, unsigned char* c) {
        if (wanted && kind + 1 != wanted) return;
        void* object = c[C_FOUND] ? nullptr : ObjectFromHandle((unsigned*)c);
        if (!object) return;
        const Position p = At<Position>(object, O_POSITION);
        const float x = p.x - here.x, y = p.y - here.y, z = p.z - here.z, far_ = x * x + y * y + z * z;
        if (!(far_ < best)) return;
        best = far_;
        to = p;
        if (kind != PHOTO_OP) return;
        // The fan appears right there, so go in front of him.
        const Position ahead = At<Position>(object, OP_FORWARD);
        const float length = sqrtf(ahead.x * ahead.x + ahead.z * ahead.z);
        if (!(length > 0.5f && length < 1.5f)) return;
        to.x += ahead.x / length * 2.0f;
        to.z += ahead.z / length * 2.0f;
    });
    return best < 1e30f;
}

void GoToCollectible(int kind)
{
    unsigned char* player = GetCurrentPlayer();
    if (!player) return;
    Position to = {};
    if (!Closest(At<Position>(player, O_POSITION), kind, to)) return;
    Log("collectible of kind %d", kind);
    to.y += 1.0f;
    RequestTeleport(to);
}

void UpdateUpgrades(bool coop)
{
    unsigned char* player = GetCurrentPlayer();
    g_suspended = coop;
    if (!g_base || !player) return;
    ApplySwitches(player, coop);
    HoldRegeneration(player, coop);
    LookAtResistance(player);
    static ULONGLONG last = 0;
    if (GetTickCount64() - last < 500) return;
    last = GetTickCount64();
    Progress p = {};
    p.levels = Levels();
    p.level = At<int>(player, P_LEVEL) + 1;
    EachCollectible([&](int kind, int, unsigned char* c) {
        const int found = c[C_FOUND] != 0;
        ++p.collectibles[0], p.found[0] += found;
        ++p.collectibles[kind + 1], p.found[kind + 1] += found;
    });
    Position to;
    for (int kind = 0; kind < 5; ++kind) p.near_[kind] = Closest(At<Position>(player, O_POSITION), kind, to);
    std::lock_guard<std::mutex> guard(g_lock);
    g_progress = p;
}
