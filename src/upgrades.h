// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Upgrades, respect, city takeovers and collectibles. Unlike the other cheats these
// change the progress in the save.

enum class Bought { AsBought, Always, Never }; // for upgrades that have a switch
enum class UpgradeSetting { Nitrous, NoRagdoll, Count };

struct Progress {
    int level, levels;        // respect level from 1, and the highest. 0 = not known yet
    // Collectibles: 0 = all, then drug packages, money pallets, sex dolls, photo ops.
    int found[5], collectibles[5];
    bool near_[5];            // one that is missing can be teleported to
};
Progress ReadProgress(); // any thread

void StartUpgradeHook(unsigned char* exeBase); // after MH_Initialize()

// Tick thread.
void UpdateUpgrades(bool coop);                       // every tick
void SetUpgrade(UpgradeSetting which, Bought value);
void SetCollectibleFinder(bool on);
void SetNoRegeneration(bool on);
void IgnoreResistance(bool on); // the upgrades against damage
bool UpgradesStopDamage();      // any thread: some kind of damage does nothing because of them
void SetRespectGain(float factor);
void SetRespectLevel(int level);                      // from 1
void GetAllUpgrades();
void ResetAllUpgrades();                              // their effect ends with the next load
void TakeOverDistrict();                              // the game's map opens to choose one
void TakeOverCity();
void GoToCollectible(int kind);                       // the closest one that is missing, kinds as above
