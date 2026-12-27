// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <string>
#include <vector>

// What the mod remembers between game starts, in an .ini file next to the .asi.
// Deliberately left out: pratfalls, one-hit kills, vehicle smash, pedestrian
// types, low gravity, raining peds, player size, notoriety levels, time of day,
// freezing timers.
struct Settings {
    bool godMode = false, neverDie = false, sprint = false;
    bool ammo = false, noReload = false, bloodyMess = false;
    bool vehicleNoDamage = false, haltNotoriety = false;
    bool protectAllies = false;
    bool toGarage = false;
    int  distance = 8;                 // metres
    float damageTaken = 1.0f, damageDealt = 1.0f;
    std::vector<std::string> cheats;   // from the game's cheat table, by name
};

std::string FormatSettings(const Settings& s);
Settings    ParseSettings(const std::string& text); // unknown lines are ignored

Settings LoadSettings();               // defaults if there is no file
void     SaveSettings(const Settings& s);
