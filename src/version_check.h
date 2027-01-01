// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// The mod uses fixed addresses, so check that the code there is the code they were
// taken from. Compares instructions in memory, because the exe file itself differs
// between copies of the same version. Logs the reason when it is another one.
bool IsKnownGame(unsigned char* exeBase);

// Parts of the mod that work without each other. When another mod changed what one of
// them needs, only that one is switched off.
enum class Feature {
    Core, Notoriety, Timers, Allies, World, Spawning, Driving, FireRate, Armory, DualWield,
    ExtraVehicles, Upgrades, Teleport, Homies, Voice, Suits, Body, City, Count
};
bool Works(Feature f); // any thread
void TurnOff(Feature f, const char* why);

// Mods that start after this one can still change the code. Tick thread, once in the game.
void CheckForLateClashes(unsigned char* exeBase);

// The game's cheat table. Ask every time, another mod may have moved it. Null if the
// game's code does not agree on where it is.
unsigned char* CheatTable(unsigned char* exeBase);
