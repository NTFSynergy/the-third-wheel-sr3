// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <string>
#include <vector>

// Game-side cheats. Everything here except ReadPlayerStatus() runs on the tick
// thread; the menu goes through PostCommand() in bridge.h.

struct PlayerStatus {
    bool  present;
    float health;
    int   maxHealth;
    int   cash;      // in cents
};

// Any thread.
PlayerStatus ReadPlayerStatus();

// 1 = the game has marked this session as cheated (0x048FE774), 0 = clean,
// -1 = not read yet. Nothing here may set it: never call the game's cheat_activate
// (0x006F7BD0) or cheat_mark_session (0x006F86C0).
int ReadSaveFlag();

// The game clock in minutes since midnight, -1 = not read yet.
int ReadClock();

// The game's lighting stages (dawn, day and so on). count 0 = not read yet.
struct TimeStage { int index, count; };
TimeStage ReadTimeStage();

// The cheats the game loaded from cheats.xtbl, with their current state.
// Duplicate: the menu has its own switch for the same thing.
enum class CheatKind { Other, Weapon, Weather, Vehicle, Duplicate };
struct GameCheat {
    std::string name;  // from cheats.xtbl
    std::string label; // as the game shows it, or name
    CheatKind   kind;
    bool usable; // false: the entry has no function
    bool toggle; // false: a one-shot action
    bool on;
};
std::vector<GameCheat> ReadGameCheats();

// Names of the table cheats to remember. They are switched on by themselves a
// moment after the player appears, also after loading a save. Any thread.
void SetWantedCheats(const std::vector<std::string>& names);
std::vector<std::string> ReadWantedCheats();

// Bits of the game's own cheat word (0x048FE788). The game polls these, so
// setting a bit is enough. Names from the game's cheats_parse_* functions.
enum CheatFlag : unsigned {
    FLAG_PRATFALLS       = 0x00000001,
    FLAG_VEHICLE_NO_DMG  = 0x00000008,
    FLAG_VEHICLE_SMASH   = 0x00000010,
    FLAG_AMMO            = 0x00000100, // "Infinite_Ammo"
    FLAG_SPRINT          = 0x00000200,
    FLAG_UNLIMITED_CLIP  = 0x00004000, // "Unlimited Clip"
    FLAG_BLOODY_MESS     = 0x00040000,
    FLAG_GOLDEN_GUN      = 0x00080000, // one-hit kills
};

void SetCheatFlag(unsigned char* exeBase, unsigned mask, bool on);
void SetPedType(unsigned char* exeBase, int type); // 0 normal, 1 zombies, 2 mascots, 3 pimps and hos
void StepTimeStage(unsigned char* exeBase, int step); // 1 or -1
void SetPlayerBit(unsigned mask, bool on);
void SetDamageTaken(float multiplier);             // 1 = leave it to the game
void SetDamageDealt(float multiplier);
void RefillHealth();
void AddCash(int dollars);
// Weather cheats are exclusive: switching one on switches the others off.
// spawnDistance is for vehicle cheats: metres in front of the player, 0 = garage.
// Whether the game has a cheat for this weapon. Null: whether it has any at all.
bool HasWeaponCheat(unsigned char* exeBase, const char* weapon);
// The same for a vehicle, by its slot in the game's table. -1: whether it has any at all.
bool HasVehicleCheat(unsigned char* exeBase, int slot);
// For the menu's font: plain ASCII, or empty if the text has anything else.
std::string PlainText(const wchar_t* text);
void SetGameCheat(unsigned char* exeBase, int index, bool on, float spawnDistance = 0.0f);
unsigned char* GetCurrentPlayer(); // looked up this tick, may be null

void SetSuperPowered(bool on); // the game's own mode for scripts

static const unsigned PLAYER_INVULNERABLE = 0x20;
static const unsigned PLAYER_NEVER_DIE    = 0x40;

// Every tick: look up the player before running commands, then reapply what is on.
void RefreshPlayer(unsigned char* exeBase);
void ApplyCheats(unsigned char* exeBase);

// Co-op: puts everything back to the game's own values, or lifts that again. What
// the player switched on is kept for later.
void SuspendCheats(unsigned char* exeBase, bool suspend);

// Hooks the game's cheat reset (new game or load). Call after MH_Initialize().
void FixFallDamage(float& left, const char* where); // what the game's Low Gravity leaves behind
void StartCheatHook(unsigned char* exeBase);
