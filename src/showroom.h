// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <string>
#include <vector>

// The vehicles in the game's own table that have no cheat, also those other mods add.
struct ExtraVehicle {
    std::string name;  // from vehicles.xtbl
    std::string label; // as the game shows it, or name
};

std::vector<ExtraVehicle> ReadShowroom(); // any thread

// Tick thread.
void UpdateShowroom(unsigned char* exeBase);
void GiveVehicle(unsigned char* exeBase, int index, float distance); // as SetGameCheat()
