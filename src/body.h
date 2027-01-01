// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Play with the body of somebody else. The game can change the player's body while he
// plays: it keeps the own one and has a function to give it back.

// Any thread. 0 is the player's own body.
int         BodyCount();
const char* BodyName(int index);
int         ChosenBody();
int         CurrentBody(); // differs from the chosen one while the model loads
bool        BodyWaitsForShop(); // he is himself while a shop shows him

void StartBody(unsigned char* exeBase);

// Tick thread.
void ChooseBody(int index);
bool ShopOrScene(); // a shop that changes him is open, or the game has unloaded all people
void UpdateBody(bool coop); // every tick, before UpdateSuits()
void WatchDeleted(const char* why); // logs which people and vehicles go in the next seconds
