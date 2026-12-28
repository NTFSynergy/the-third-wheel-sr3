// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <string>
#include <vector>

// Every weapon in the game's own tables, also those without a cheat and those that
// other mods add.
struct ArmoryWeapon {
    std::string name;  // from weapons.xtbl
    std::string label; // as the game shows it, or name
    bool usual;        // the game has a cheat for it
};

// Any thread. Usual ones first. Empty until the game has loaded its tables.
std::vector<ArmoryWeapon> ReadArmory();

// Tick thread.
void UpdateArmory(unsigned char* exeBase);
void GiveWeapon(unsigned char* exeBase, int index); // index in ReadArmory()
void RefillAmmo(unsigned char* exeBase);            // every weapon and grenade carried
