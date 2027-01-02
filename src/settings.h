// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <string>
#include <vector>
#include "keys.h"

// What the mod remembers between game starts, in an .ini file next to the .asi.
// Deliberately left out: pratfalls, one-hit kills, vehicle smash, pedestrian
// types, low gravity, raining peds, player size, notoriety levels, time of day,
// freezing timers, counting as naked, super powered, engine power, fire rate, traffic, patrols, game speed.
static const int MAX_PLACES = 50;
struct Settings {
    bool godMode = false, neverDie = false, sprint = false;
    bool ammo = false, noReload = false, bloodyMess = false;
    bool vehicleNoDamage = false, haltNotoriety = false;
    bool protectAllies = false;
    bool noOverheating = false;
    int  dualWield = 0;                // 0 as bought, 1 always, 2 never, also the next two
    int  nitrous = 0, noRagdoll = 0;
    bool finder = false;
    bool noRegen = false;
    bool neverHated = false;
    float respectGain = 1.0f;
    float interfaceSpeed = 1.0f;
    bool bulletproofGlass = false, noFlipping = false, strongTyres = false;
    bool toGarage = false;
    bool coordinates = false;          // shown on screen
    std::string keys[MENU_KEYS];       // as written in the file, empty = the usual one
    int  distance = 8;                 // metres
    float damageTaken = 1.0f, damageDealt = 1.0f;
    struct Place { std::string name; float x, y, z; };
    std::vector<Place> places;         // for teleporting
    std::vector<std::string> cheats;   // from the game's cheat table, by name
    bool detailedLog = false;          // only in the file, not in the menu
};

std::string FormatSettings(const Settings& s);
Settings    ParseSettings(const std::string& text); // unknown lines are ignored

Settings LoadSettings();               // defaults if there is no file
void     SaveSettings(const Settings& s);

// For finding out what goes wrong: whole lists, bones, who deletes what. As the file said
// when the game started. Any thread.
bool DetailedLog();
bool SettingsPath(char (&path)[260], const char* extension); // next to the mod, with its name
