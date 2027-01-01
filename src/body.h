// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Play with the body of somebody else. The game makes the player anew on every load, from
// one entry in its list of characters, so a change comes with the next load.

// Any thread. 0 is the player's own body.
int         BodyCount();
const char* BodyName(int index);
int         ChosenBody(); // for the next load
int         CurrentBody();

void StartBody(unsigned char* exeBase);

// Tick thread.
void ChooseBody(int index);
void UpdateBody(bool coop); // every tick, before UpdateSuits()
