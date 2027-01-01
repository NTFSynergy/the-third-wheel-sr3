// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Measures how long the physics needs for each pair of things that may touch. In the reactor
// mission one huge piece of scenery comes loose, rubs against the room and takes all the time
// there is. Such a piece is fixed in its place, by itself and without a switch.

void StartCollisions(unsigned char* exeBase);

// Tick thread, all of these.
void UpdateCollisions(bool coop);  // every tick
void TellCollisions();             // for the log: the most expensive pairs
