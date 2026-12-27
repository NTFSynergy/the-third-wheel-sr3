// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// The game's vehicle cheats build a vehicle, store it in the garage and delete
// it. This can put it in front of the player instead.

// Call after MH_Initialize().
void StartVehicleHook(unsigned char* exeBase);

// Tick thread. Call right before using a vehicle cheat. distance is in metres,
// 0 = garage as usual. False = the game is still building the previous one.
bool PrepareVehicleCheat(float distance);

// Tick thread, every tick.
void UpdateVehicleCheat();
