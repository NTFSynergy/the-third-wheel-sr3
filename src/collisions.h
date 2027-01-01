// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Measures how long the physics needs for each pair of things that may touch. One bad pair
// can take all the time there is.

void StartCollisions(unsigned char* exeBase);

// Tick thread, all of these.
void StopCostly(bool on);          // what needs far too long stands still
void UpdateCollisions(bool coop);  // every tick
void TellCollisions();             // for the log: the most expensive pairs
