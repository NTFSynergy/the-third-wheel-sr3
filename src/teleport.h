// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

struct Position { float x, y, z; };

// Any thread. Position of the player, false while there is none.
bool ReadPosition(Position& p);
// Any thread. Where the player was before the last teleport, false if none yet.
bool ReadLastPosition(Position& p);
// Any thread. The current vehicle comes along.
void RequestTeleport(const Position& to);

// Tick thread, every tick.
void UpdateTeleport(unsigned char* exeBase, bool coop);
