// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Loose pieces that effects throw around. In one mission about a hundred of them never come to
// rest and the physics needs all the time there is.

// Tick thread, all of it.
void StartDebris(unsigned char* exeBase);
void StopDebris(bool on);      // pieces stand still after a few seconds
void UpdateDebris(bool coop);  // every tick
void TellDebris();             // for the log: what the pieces are doing
