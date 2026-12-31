// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

struct Position { float x, y, z; };

// Any thread. Position of the player, false while there is none.
bool ReadPosition(Position& p);
// Any thread. Where the player was before the last teleport, false if none yet.
bool ReadLastPosition(Position& p);
// Any thread. The current vehicle comes along.
void RequestTeleport(const Position& to);
// Any thread. True while the game shows a route to a waypoint on the map.
bool HasWaypoint();
// Any thread. To the road where that route ends.
void RequestWaypointTeleport();

// Any thread. True while one is on its way: a second one would be ignored.
bool TeleportBusy();
// Any thread. True for a while after one of our teleports arrived.
bool JustTeleported();

// Tick thread, every tick.
void UpdateTeleport(unsigned char* exeBase, bool coop);
