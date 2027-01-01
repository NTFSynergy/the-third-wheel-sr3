// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <string>
#include <vector>

// Full suits: clothes that cover the whole player, such as the one the game puts on him for
// the fight with Matt Miller. His own clothes are remembered, given back, and what goes
// into the save.

struct Suit {
    std::string label; // as the game shows it, or its internal name
    bool usable;       // false: DLC not installed, or needs more than clothes
};

// Any thread. Number 0 is the player's own clothes.
std::vector<Suit> ReadSuits(); // empty until the game has loaded
int CurrentSuit();

// Whether he counts as naked, for Streaking and for how people react.
enum class Naked { AsHeIs, Never, Always };
void CountAsNaked(Naked n);

void StartSuits(unsigned char* exeBase);
void SuitsAfterLoad(); // the game is loading, his clothes come from the save

// Tick thread.
void WearSuit(int index);
bool ClothesLoading(unsigned char* player);
// For a change that the game does itself, with one of its suits: remembers his own clothes
// before it, so the save gets them, and gives them back after it.
bool KeepClothes(const char* item); // its internal name; false: not possible now
bool ClothesKept();                 // that suit is still on
void GiveClothesBack();
void UpdateSuits(bool coop); // every tick
