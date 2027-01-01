// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <stddef.h>
#include <string.h>
#include "MinHook.h"
#include "cheats.h"
#include "city.h"
#include "protect.h"
#include "suits.h"
#include "vehicles.h"
#include "tables.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

// Names of game functions in comments are ours, not the developers'.
static const unsigned BASE = 0x00400000;
static const unsigned FLAGS_RVA       = 0x048FE788 - BASE;
static const unsigned PED_TYPE_RVA    = 0x048FE7B0 - BASE;
static const unsigned CHEAT_COUNT_RVA = 0x048FE778 - BASE;
static const unsigned CHEAT_STRIDE    = 0x84;
static const unsigned SAVE_FLAG_RVA   = 0x048FE774 - BASE; // set only by cheat_mark_session
static const unsigned RESET_RVA       = 0x006F8800 - BASE;
static const unsigned OWNS_DLC_RVA    = 0x004821F0 - BASE;
static const unsigned GET_PLAYER_RVA  = 0x009D99C0 - BASE;
static const unsigned CLOCK_RVA       = 0x049068DC - BASE; // bytes: hour, minute
static const unsigned STAGE_RVA       = 0x0480A8E8 - BASE; // int, current lighting stage
static const unsigned STAGE_LOCK_RVA  = 0x0480A8EE - BASE; // two bytes, no stage changes if set
static const unsigned SET_STAGE_RVA   = 0x005A0D00 - BASE;
static const unsigned SKY_SETTINGS_RVA = 0x00B9DD00 - BASE; // function, returns the settings
static const unsigned STAGE_COUNT     = 0x5754;            // int in the settings
static const unsigned LOCALIZE_RVA    = 0x008491C0 - BASE; // text tag to text in the game's language
// The game's own cheat functions: set the flag and apply it to the current vehicle.
static const unsigned NO_DAMAGE_ON_RVA  = 0x006F9BE0 - BASE;
static const unsigned NO_DAMAGE_OFF_RVA = 0x006F9E60 - BASE;
static const unsigned SMASH_ON_RVA      = 0x006F9C70 - BASE;
static const unsigned SMASH_OFF_RVA     = 0x006F9EF0 - BASE; // also clears the no-damage flag

// Player fields, from the damage function human_apply_damage and cash code human_add_cash.
static const unsigned P_VEHICLE    = 0x16C0; // current vehicle
static const unsigned P_VEHICLE_2  = 0x16D8; // the game checks this one first
static const unsigned P_BITS       = 0x1C98; // bit 5 ignore damage, bit 6 survive lethal hits
static const unsigned P_BITS_2     = 0x1C9C;
static const unsigned SUPER_POWERED = 0x80000; // as Lua player_super_powered
static const unsigned P_CASH       = 0x1CA0; // int, cents
static const unsigned P_MAX_HEALTH = 0x1CAC; // int
static const unsigned P_HEALTH     = 0x1CB8; // float
static const unsigned P_DMG_TAKEN  = 0x1CBC; // float multiplier
static const unsigned P_DMG_DEALT  = 0x1CC0; // float multiplier

static const int CASH_LIMIT = 2000000000; // the game's own cap (cash_set_dollars)

template <class T> static T& At(unsigned char* p, unsigned offset) { return *(T*)(p + offset); }

// The game's get_local_player: no arguments, may return null.
static unsigned char* GetPlayer(unsigned char* exeBase)
{
    return ((unsigned char* (__cdecl*)())(exeBase + GET_PLAYER_RVA))();
}

static std::atomic<bool>  g_present(false);
static std::atomic<float> g_health(0.0f);
static std::atomic<int>   g_maxHealth(0);
static std::atomic<int>   g_cash(0);

PlayerStatus ReadPlayerStatus()
{
    PlayerStatus s = { g_present, g_health, g_maxHealth, g_cash };
    return s;
}

static unsigned g_wantFlags = 0;
static unsigned g_ownFlags = 0;  // bits that were off before we set them
static int      g_pedType = 0;

static unsigned char* g_player = nullptr;

typedef void (__cdecl *PlainFn)();

// Setting the vehicle flags does nothing for the vehicle the player is already in.
static void ApplyToVehicle(unsigned char* exeBase, unsigned mask, bool on)
{
    if (!g_player) return; // these functions do not check for it
    if (mask & FLAG_VEHICLE_NO_DMG)
        ((PlainFn)(exeBase + (on ? NO_DAMAGE_ON_RVA : NO_DAMAGE_OFF_RVA)))();
    if (mask & FLAG_VEHICLE_SMASH)
        ((PlainFn)(exeBase + (on ? SMASH_ON_RVA : SMASH_OFF_RVA)))();
}

void SetCheatFlag(unsigned char* exeBase, unsigned mask, bool on)
{
    unsigned& flags = At<unsigned>(exeBase, FLAGS_RVA);
    if (on) {
        g_ownFlags |= mask & ~flags;
        g_wantFlags |= mask;
        flags |= mask;
    } else {
        flags &= ~(mask & g_ownFlags); // leave cheats the game turned on itself
        g_wantFlags &= ~mask;
        g_ownFlags &= ~mask;
    }
    const unsigned result = flags; // the calls below change the word themselves
    if (on || !(result & mask)) ApplyToVehicle(exeBase, mask, on);
    flags = result;
    Log("cheat flag 0x%X: %s, word now 0x%X", mask, on ? "on" : "off", flags);
}

// The game applies the vehicle flags when the player gets in, but in testing
// that was not enough. So apply them again on every vehicle change, and once
// more later in case the player was still getting in.
static void FollowVehicle(unsigned char* exeBase)
{
    static unsigned last[4] = {};
    static ULONGLONG again = 0;
    const unsigned wanted = g_wantFlags & (FLAG_VEHICLE_NO_DMG | FLAG_VEHICLE_SMASH);
    unsigned now[4] = {};
    if (g_player) {
        memcpy(now, g_player + P_VEHICLE, 8);
        memcpy(now + 2, g_player + P_VEHICLE_2, 8);
    }
    const bool inVehicle = now[0] || now[1] || now[2] || now[3];
    const bool changed = memcmp(now, last, sizeof(now)) != 0;
    memcpy(last, now, sizeof(now));
    if (!inVehicle) again = 0;
    else if (changed) again = GetTickCount64() + 3000;
    const bool due = again && GetTickCount64() >= again;
    if (due) again = 0;
    if (!wanted || !inVehicle || !(changed || due)) return;
    ApplyToVehicle(exeBase, wanted, true);
    if (due) Log("vehicle cheats 0x%X applied to the current vehicle", wanted);
}

static std::atomic<int> g_clock(-1);

int ReadClock() { return g_clock; }

static std::atomic<int> g_stage(0), g_stageCount(0);

TimeStage ReadTimeStage() { return { g_stage, g_stageCount }; }

static int StageCount(unsigned char* exeBase)
{
    unsigned char* settings = ((unsigned char* (__cdecl*)())(exeBase + SKY_SETTINGS_RVA))();
    const int count = settings ? At<int>(settings, STAGE_COUNT) : 0;
    return count > 0 && count <= 64 ? count : 0;
}

// As the game's TOD Cycle cheat, but in both directions. This changes the
// lighting and the clock together; moving only the clock leaves the lighting.
void StepTimeStage(unsigned char* exeBase, int step)
{
    const int count = StageCount(exeBase), from = At<int>(exeBase, STAGE_RVA);
    if (!count || from < 0 || from >= count) return;
    if (exeBase[STAGE_LOCK_RVA] || exeBase[STAGE_LOCK_RVA + 1]) { // the game checks these too
        Log("time: locked by the game");
        return;
    }
    const int to = (from + step + count) % count;
    ((void (__cdecl*)(int))(exeBase + SET_STAGE_RVA))(to);
    Log("time: stage %d -> %d of %d, clock %02d:%02d", from, to, count,
        exeBase[CLOCK_RVA], exeBase[CLOCK_RVA + 1]);
}

void SetPedType(unsigned char* exeBase, int type)
{
    if (type < 0 || type > 3) return;
    g_pedType = type;
    At<int>(exeBase, PED_TYPE_RVA) = type;
    Log("ped type: %d", type);
}

// Changes to the player object, with the original values for undoing them.
static unsigned g_wantBits = 0;
static unsigned g_originalBits = 0;
static float    g_taken = 1.0f, g_originalTaken = 1.0f;
static float    g_dealt = 1.0f, g_originalDealt = 1.0f;

void SetPlayerBit(unsigned mask, bool on)
{
    if (on) {
        if (g_player && !(g_wantBits & mask))
            g_originalBits = (g_originalBits & ~mask) | (At<unsigned>(g_player, P_BITS) & mask);
        g_wantBits |= mask;
    } else if (g_wantBits & mask) {
        g_wantBits &= ~mask;
        if (g_player) At<unsigned>(g_player, P_BITS) &= ~(mask & ~g_originalBits);
    }
    Log("player bit 0x%X: %s", mask, on ? "on" : "off");
}

static bool g_super = false, g_superSet = false; // wanted; set by us in this player

void SetSuperPowered(bool on)
{
    g_super = on;
    Log("super powered: %s", on ? "on" : "off");
}

static void ApplySuperPowered(unsigned char* player, bool on)
{
    unsigned& bits = At<unsigned>(player, P_BITS_2);
    if (on && !(bits & SUPER_POWERED)) { bits |= SUPER_POWERED; g_superSet = true; }
    if (!on && g_superSet) { bits &= ~SUPER_POWERED; g_superSet = false; }
}

static void SetMultiplier(const char* name, unsigned offset, float value,
                          float& want, float& original)
{
    if (!(value >= 0.0f && value <= 100.0f)) return;
    if (g_player) {
        if (want == 1.0f && value != 1.0f) original = At<float>(g_player, offset);
        if (want != 1.0f && value == 1.0f) At<float>(g_player, offset) = original;
    }
    want = value;
    Log("damage %s: x%.2f (game's own value %.2f)", name, value, original);
}

void SetDamageTaken(float m) { SetMultiplier("taken", P_DMG_TAKEN, m, g_taken, g_originalTaken); }
void SetDamageDealt(float m) { SetMultiplier("dealt", P_DMG_DEALT, m, g_dealt, g_originalDealt); }

void RefillHealth()
{
    unsigned char* p = g_player;
    if (!p || At<float>(p, P_HEALTH) <= 0.0f) return; // not while dead
    const float before = At<float>(p, P_HEALTH);
    At<float>(p, P_HEALTH) = (float)At<int>(p, P_MAX_HEALTH);
    Log("health: %.0f -> %.0f", before, At<float>(p, P_HEALTH));
}

void AddCash(int dollars)
{
    unsigned char* p = g_player;
    if (!p || dollars <= 0 || dollars > CASH_LIMIT / 100) return;
    const int amount = dollars * 100;
    int& cash = At<int>(p, P_CASH);
    const int before = cash;
    if (before < 0 || before > CASH_LIMIT) {
        Log("cash: unexpected value %d, not changed", before);
        return;
    }
    cash = amount > CASH_LIMIT - before ? CASH_LIMIT : before + amount;
    Log("cash: $%d -> $%d", before / 100, cash / 100);
}

// Entries of the game's cheat table, stride 0x84. The game activates one with
// cheat_activate, which first marks the session as cheated and
// then calls the entry's "on" function. We make only that second call, and
// leave the entry's active byte alone so it does not look active to the game.
static const unsigned E_NAME = 0x05; // char[0x21]
static const unsigned E_DISPLAY = 0x2C; // char[0x20], text tag
static const unsigned E_DLC  = 0x6C; // char, -1 = not DLC
static const unsigned E_ON   = 0x70;
static const unsigned E_OFF  = 0x74; // null for one-shot cheats
static const unsigned E_DATA = 0x7C;
static const int      MAX_CHEATS = 4096; // 200 in the game, more with the Limit Adjuster

// second argument: 1 = the local player used it
typedef void (__cdecl *CheatFn)(void* data, int local);

static std::mutex             g_listLock;  // guards g_list
static std::vector<GameCheat> g_list;      // index = table index
static std::atomic<int>       g_saveFlag(-1);

int ReadSaveFlag() { return g_saveFlag; }

std::vector<GameCheat> ReadGameCheats()
{
    std::lock_guard<std::mutex> guard(g_listLock);
    return g_list;
}

static std::vector<std::string> g_wanted;       // guarded by g_listLock
static bool      g_restore = true;              // switch the wanted ones on again
static ULONGLONG g_restoreAt = 0;               // 0 = no player yet
static const ULONGLONG RESTORE_DELAY = 3000;    // ms, lets the game settle after loading

void SetWantedCheats(const std::vector<std::string>& names)
{
    std::lock_guard<std::mutex> guard(g_listLock);
    g_wanted = names;
}

std::vector<std::string> ReadWantedCheats()
{
    std::lock_guard<std::mutex> guard(g_listLock);
    return g_wanted;
}

// By function, so that it also covers the same cheat under another name.
static bool IsRemembered(unsigned char* exeBase, int index)
{
    unsigned char* e = CheatTable(exeBase) + index * CHEAT_STRIDE;
    switch (At<unsigned>(e, E_ON) - (unsigned)(size_t)exeBase + BASE) {
    case 0x006F72F0: // low gravity
    case 0x006F6B50: // raining peds
    case 0x006F8320: case 0x006F8400: // giant and tiny player
    case 0x006F7820: // ped war: everybody attacks the player on sight
    case 0x006FA560: // evil cars
        return false;
    }
    return At<unsigned>(e, E_OFF) != 0 && g_list[index].kind != CheatKind::Duplicate;
}

static void Remember(const std::string& name, bool on)
{
    std::lock_guard<std::mutex> guard(g_listLock);
    g_wanted.erase(std::remove(g_wanted.begin(), g_wanted.end(), name), g_wanted.end());
    if (on) g_wanted.push_back(name);
}

// The game uses one "on" function per kind of cheat.
static CheatKind KindOf(unsigned char* exeBase, unsigned on)
{
    switch (on - (unsigned)(size_t)exeBase + BASE) {
    case 0x006F69C0: return CheatKind::Weapon;
    case 0x006F6AB0: return CheatKind::Weather;
    case 0x006F6B10: return CheatKind::Weather; // Wrath of God, a thunderstorm
    case 0x006F77C0: return CheatKind::Vehicle;
    case 0x006F68B0: // infinite sprint
    case 0x006F6AA0: // infinite ammo
    case 0x006F6B70: // no reload
    case 0x006F68F0: // golden gun, one-hit kills
    case 0x006F6BD0: // bloody mess
    case 0x006F6910: // pratfalls
    case 0x006F6B60: // never die
    case 0x006F68C0: // god mode
    case 0x006F9BE0: // vehicle no damage
    case 0x006F9C70: // vehicle smash
    case 0x006F84E0: case 0x006F8580: case 0x006F8620: // zombies, mascots, pimps and hos
    case 0x006F6990: // next part of the day
    case 0x006F7250: // cash
    case 0x006F6770: case 0x006F67A0: // clear police, gang notoriety
    case 0x006F6820: case 0x006F6870: // raise police, gang notoriety
        return CheatKind::Duplicate;
    }
    return CheatKind::Other;
}

// The name the game shows, for example in its cheat menu. Empty if there is none
// or if the menu's font (plain ASCII) cannot show it.
std::string PlainText(const wchar_t* text)
{
    std::string name;
    for (; text && *text; ++text) {
        const wchar_t c = *text == 0x2019 ? L'\'' : *text == 0x2013 ? L'-' : *text == 0xA0 ? L' ' : *text;
        if (c < 32 || c > 126 || name.size() == 64) return "";
        name += (char)c;
    }
    return name;
}

static std::string DisplayName(unsigned char* exeBase, unsigned char* entry)
{
    char tag[0x21] = {};
    memcpy(tag, entry + E_DISPLAY, 0x20);
    if (!tag[0]) return "";
    typedef const wchar_t* (__cdecl *LocalizeFn)(const char* tag, int);
    std::string name = PlainText(((LocalizeFn)(exeBase + LOCALIZE_RVA))(tag, 0));
    // "!!" marks names the developers never finished. The menu's button says "give".
    if (name.compare(0, 2, "!!") == 0) name.erase(0, 2);
    if (_strnicmp(name.c_str(), "give ", 5) == 0) name.erase(0, 5);
    return name;
}

static void LoadCheatList(unsigned char* exeBase)
{
    const int count = At<int>(exeBase, CHEAT_COUNT_RVA);
    if (!g_list.empty() || count <= 0 || count > MAX_CHEATS || !CheatTable(exeBase)) return;
    std::vector<GameCheat> list;
    for (int i = 0; i < count; ++i) {
        unsigned char* e = CheatTable(exeBase) + i * CHEAT_STRIDE;
        const char* name = (const char*)e + E_NAME;
        const void* end = memchr(name, 0, 0x21);
        GameCheat c;
        c.name.assign(name, end ? (size_t)((const char*)end - name) : 0x21);
        c.kind = KindOf(exeBase, At<unsigned>(e, E_ON));
        if (c.kind == CheatKind::Weapon || c.kind == CheatKind::Vehicle) {
            c.label = DisplayName(exeBase, e);
            for (const GameCheat& other : list)
                if (!c.label.empty() && other.label == c.label) { c.label += " (" + c.name + ")"; break; }
        }
        if (c.label.empty()) c.label = c.name;
        c.usable = At<unsigned>(e, E_ON) != 0;
        c.toggle = At<unsigned>(e, E_OFF) != 0;
        c.on = false;
        list.push_back(c);
    }
    int weapons = 0, vehicles = 0;
    for (const GameCheat& c : list) {
        weapons += c.kind == CheatKind::Weapon;
        vehicles += c.kind == CheatKind::Vehicle;
    }
    Log("%d game cheats loaded: %d weapons, %d vehicles", count, weapons, vehicles);
    std::lock_guard<std::mutex> guard(g_listLock);
    g_list.swap(list);
}

bool HasWeaponCheat(unsigned char* exeBase, const char* weapon)
{
    for (int i = 0; i < (int)g_list.size(); ++i) {
        if (g_list[i].kind != CheatKind::Weapon) continue;
        if (!weapon) return true;
        const char* given = At<const char*>(CheatTable(exeBase) + i * CHEAT_STRIDE, E_DATA);
        if (given && _stricmp(given, weapon) == 0) return true;
    }
    return false;
}

bool HasVehicleCheat(unsigned char* exeBase, int slot)
{
    for (int i = 0; i < (int)g_list.size(); ++i)
        if (g_list[i].kind == CheatKind::Vehicle
            && (slot < 0 || At<unsigned short>(CheatTable(exeBase) + i * CHEAT_STRIDE, E_DATA) == slot)) return true;
    return false;
}

static void SetListed(int index, bool on)
{
    std::lock_guard<std::mutex> guard(g_listLock);
    g_list[index].on = on;
}

unsigned char* GetCurrentPlayer() { return g_player; }

// ---- Ped War ----

// It gives everybody around flags such as "attack the player on sight". Off, the game only
// replaces the passers-by; followers and people of a mission kept the flags. So remember them.
static const unsigned PED_WAR_ON = 0x006F7820;
static const unsigned WORLD_RVA = 0x065382B4 - BASE; // pointer
static const unsigned W_OBJECTS = 0x58, W_PEOPLE = 0x1FC, W_PEOPLE_COUNT = 0x204;
static const unsigned H_HANDLE = 0x08, H_AI_FLAGS = 0x2B8, H_BITS = 0x1DA5, H_READY = 0x80;
namespace { struct Calm { unsigned handle[2], before, changed; }; }
static std::vector<Calm> g_calm;

static std::vector<unsigned char*> PeopleAround(unsigned char* exeBase)
{
    std::vector<unsigned char*> people;
    unsigned char* world = At<unsigned char*>(exeBase, WORLD_RVA);
    if (!world) return people;
    unsigned char** objects = At<unsigned char**>(world, W_OBJECTS);
    const unsigned short* which = At<const unsigned short*>(world, W_PEOPLE);
    for (int i = 0; objects && which && i < At<int>(world, W_PEOPLE_COUNT); ++i)
        if (unsigned char* human = objects[which[i]])
            if (human[H_BITS] & H_READY) people.push_back(human);
    return people;
}

static void BeforePedWar(unsigned char* exeBase)
{
    g_calm.clear();
    for (unsigned char* h : PeopleAround(exeBase))
        g_calm.push_back({ { At<unsigned>(h, H_HANDLE), At<unsigned>(h, H_HANDLE + 4) }, At<unsigned>(h, H_AI_FLAGS), 0 });
}

static void AfterPedWar(bool on)
{
    int restored = 0;
    for (Calm& c : g_calm) {
        unsigned char* h = (unsigned char*)ObjectFromHandle(c.handle);
        if (!h) continue;
        unsigned& flags = At<unsigned>(h, H_AI_FLAGS);
        if (on) { c.changed = flags ^ c.before; continue; }
        flags = (flags & ~c.changed) | (c.before & c.changed);
        if (c.changed) ++restored;
    }
    if (on) return;
    Log("ped war: %d people calmed down again", restored);
    g_calm.clear();
}

// Something else than this mod may change these, and then people act strangely.
static void WatchGame(unsigned char* exeBase)
{
    static const struct { unsigned rva; int size; const char* name; } WATCHED[] = {
        { FLAGS_RVA, 4, "cheat flags" }, { 0x04906C5A - BASE, 1, "everybody hates the Saints" },
        { 0x04906C59 - BASE, 1, "STAG in the city" }, { PED_TYPE_RVA, 4, "pedestrian type" },
    };
    static unsigned last[CountOf(WATCHED)] = {};
    static int logged = 0;
    for (int i = 0; i < CountOf(WATCHED); ++i) {
        const unsigned now = WATCHED[i].size == 4 ? At<unsigned>(exeBase, WATCHED[i].rva) : exeBase[WATCHED[i].rva];
        if (now == last[i]) continue;
        if (logged++ < 200) Log("game: %s %X -> %X", WATCHED[i].name, last[i], now);
        last[i] = now;
    }
}

void SetGameCheat(unsigned char* exeBase, int index, bool on, float spawnDistance)
{
    if (!g_player || index < 0 || index >= (int)g_list.size()) return;
    const GameCheat c = g_list[index];
    if (c.toggle ? c.on == on : !on) return;
    unsigned char* e = CheatTable(exeBase) + index * CHEAT_STRIDE;
    const CheatFn fn = (CheatFn)(size_t)At<unsigned>(e, on ? E_ON : E_OFF);
    if (!fn) return;
    if (on && !((bool (__cdecl*)(int))(exeBase + OWNS_DLC_RVA))(e[E_DLC])) {
        Log("game cheat %s: needs DLC that is not installed", c.name.c_str());
        return;
    }
    // The table names a vehicle that is not there, for example from a removed mod.
    if (c.kind == CheatKind::Vehicle && At<unsigned short>(e, E_DATA) == 0xFFFF) {
        Log("game cheat %s: the game has no such vehicle", c.name.c_str());
        return;
    }
    if (c.kind == CheatKind::Vehicle && !PrepareVehicleCheat(spawnDistance)) {
        Log("game cheat %s: still busy with the previous vehicle", c.name.c_str());
        return;
    }
    // Two at once would fight over the sky, and either one's off function
    // clears the weather for both.
    if (on && c.kind == CheatKind::Weather)
        for (int i = 0; i < (int)g_list.size(); ++i)
            if (i != index && g_list[i].on && g_list[i].kind == CheatKind::Weather)
                SetGameCheat(exeBase, i, false);
    // Logged first, so a crash shows which cheat did it.
    Log("game cheat %s: %s", c.name.c_str(), c.toggle ? (on ? "on" : "off") : "used");
    const bool pedWar = At<unsigned>(e, E_ON) == (unsigned)(size_t)exeBase + PED_WAR_ON - BASE;
    if (pedWar && on) BeforePedWar(exeBase);
    fn(e + E_DATA, 1);
    if (pedWar) AfterPedWar(on);
    if (c.toggle) SetListed(index, on);
    if (IsRemembered(exeBase, index)) Remember(c.name, on);
}

static void RestoreCheats(unsigned char* exeBase)
{
    if (!g_restore || g_list.empty()) return;
    if (!g_restoreAt) g_restoreAt = GetTickCount64() + RESTORE_DELAY;
    if (GetTickCount64() < g_restoreAt) return;
    g_restore = false;
    for (const std::string& name : ReadWantedCheats())
        for (int i = 0; i < (int)g_list.size(); ++i) {
            if (g_list[i].name != name) continue;
            // Older versions remembered more. Taken out of the settings too.
            if (!IsRemembered(exeBase, i)) Remember(name, false);
            else if (!g_list[i].on) SetGameCheat(exeBase, i, true);
            break;
        }
}

static void (__cdecl *g_originalReset)() = nullptr;
static unsigned char* g_hookBase = nullptr;

// The game does not know about ours, so switch them off when it resets its own.
static void TableCheatsOff(unsigned char* exeBase)
{
    g_restore = true; // the wanted ones come back once the player is there
    g_restoreAt = 0;
    for (int i = 0; i < (int)g_list.size(); ++i) {
        if (!g_list[i].on) continue;
        unsigned char* e = CheatTable(exeBase) + i * CHEAT_STRIDE;
        Log("game cheat %s: off", g_list[i].name.c_str());
        ((CheatFn)(size_t)At<unsigned>(e, E_OFF))(e + E_DATA, 1);
        SetListed(i, false);
    }
}

static void __cdecl ResetDetour()
{
    Log("cheat reset by the game");
    SuitsAfterLoad();
    ForgetMission();
    CityAfterLoad();
    TableCheatsOff(g_hookBase);
    g_originalReset();
}

static bool g_suspended = false;

void SuspendCheats(unsigned char* exeBase, bool suspend)
{
    if (suspend == g_suspended) return;
    g_suspended = suspend;
    Log("co-op: cheats %s", suspend ? "switched off" : "allowed again");
    unsigned& flags = At<unsigned>(exeBase, FLAGS_RVA);
    const unsigned vehicle = g_ownFlags & (FLAG_VEHICLE_NO_DMG | FLAG_VEHICLE_SMASH);
    if (!suspend) {
        g_ownFlags = g_wantFlags & ~flags; // ApplyCheats sets them again
        if (vehicle) ApplyToVehicle(exeBase, vehicle, true);
        return;
    }
    TableCheatsOff(exeBase);
    const unsigned result = flags & ~g_ownFlags; // the calls below change the word themselves
    if (vehicle) ApplyToVehicle(exeBase, vehicle, false);
    flags = result;
    if (g_pedType) At<int>(exeBase, PED_TYPE_RVA) = 0;
    if (!g_player) return;
    At<unsigned>(g_player, P_BITS) &= ~(g_wantBits & ~g_originalBits);
    if (g_taken != 1.0f) At<float>(g_player, P_DMG_TAKEN) = g_originalTaken;
    if (g_dealt != 1.0f) At<float>(g_player, P_DMG_DEALT) = g_originalDealt;
}

void StartCheatHook(unsigned char* exeBase)
{
    g_hookBase = exeBase;
    void* target = exeBase + RESET_RVA;
    MH_STATUS s = MH_CreateHook(target, (void*)&ResetDetour, (void**)&g_originalReset);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("cheat reset hook: %s", MH_StatusToString(s));
}

// The game's Low Gravity also takes away three quarters of the damage from falling. It writes
// that into the player, the save keeps it, and nobody puts it back after loading.
static const unsigned P_FALL = 0x27A4, LOW_GRAVITY_RVA = 0x048FE7A0 - BASE; // float; float, 0 while it is off

void FixFallDamage(float& left, const char* where)
{
    if (left != 0.25f) return;
    left = 1.0f;
    Log("damage from falling back to normal (%s)", where);
}

void RefreshPlayer(unsigned char* exeBase)
{
    unsigned char* p = GetPlayer(exeBase);
    if (p == g_player) return;
    g_player = p;
    g_superSet = false;
    g_restoreAt = 0;
    if (!p) return;
    g_originalBits  = At<unsigned>(p, P_BITS);
    g_originalTaken = At<float>(p, P_DMG_TAKEN);
    g_originalDealt = At<float>(p, P_DMG_DEALT);
    Log("player %p: health %.0f/%d, cash $%d, bits 0x%X, damage taken x%.2f dealt x%.2f",
        p, At<float>(p, P_HEALTH), At<int>(p, P_MAX_HEALTH), At<int>(p, P_CASH) / 100,
        g_originalBits, g_originalTaken, g_originalDealt);
}

void ApplyCheats(unsigned char* exeBase)
{
    LoadCheatList(exeBase);
    if (!g_stageCount && !g_list.empty()) g_stageCount = StageCount(exeBase);

    const int saveFlag = At<unsigned char>(exeBase, SAVE_FLAG_RVA) != 0;
    if (saveFlag != g_saveFlag)
        Log("game's cheated flag: %s", saveFlag ? "SET, saves will be marked" : "clear");
    g_saveFlag = saveFlag;

    // The game clears its whole cheat block on resets, so reapply every tick.
    if (g_wantFlags && !g_suspended) At<unsigned>(exeBase, FLAGS_RVA) |= g_wantFlags;
    if (g_pedType && !g_suspended) At<int>(exeBase, PED_TYPE_RVA) = g_pedType;
    WatchGame(exeBase);
    if (!g_suspended) FollowVehicle(exeBase);
    g_clock = exeBase[CLOCK_RVA] * 60 + exeBase[CLOCK_RVA + 1];
    g_stage = At<int>(exeBase, STAGE_RVA);

    unsigned char* p = g_player;
    g_present = p != nullptr;
    if (!p) return;
    ApplySuperPowered(p, g_super && !g_suspended);
    if (At<float>(exeBase, LOW_GRAVITY_RVA) == 0.0f) FixFallDamage(At<float>(p, P_FALL), "player");
    if (!g_suspended) {
        RestoreCheats(exeBase);
        if (g_wantBits) At<unsigned>(p, P_BITS) |= g_wantBits;
        if (g_taken != 1.0f) At<float>(p, P_DMG_TAKEN) = g_taken;
        if (g_dealt != 1.0f) At<float>(p, P_DMG_DEALT) = g_dealt;
    }

    g_health    = At<float>(p, P_HEALTH);
    g_maxHealth = At<int>(p, P_MAX_HEALTH);
    g_cash      = At<int>(p, P_CASH);
}
