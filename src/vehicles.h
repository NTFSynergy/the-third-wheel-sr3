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

// Tick thread. Handle of the vehicle the player is in or getting into.
bool GetCurrentVehicle(unsigned (&handle)[2]);
// Tick thread. Puts a vehicle in front of the player. False = it no longer exists.
bool MoveVehicleHere(const unsigned (&handle)[2], float distance);

// Changes to the vehicle the player is in. They end when the player gets out.
enum class VehicleSetting { BulletproofGlass, NoFlipping, StrongTyres, EnginePower, TopSpeed, Count };
void SetVehicle(VehicleSetting which, float value); // switches: 0 or 1, the last two: 1 = normal
void FlipVehicle();                                 // tick thread
void UpdateVehicle(bool coop);                      // every tick
