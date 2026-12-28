// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Changes to the weapon the player fires, also those of vehicles. Weapons of the same
// type share their values, so they are only changed while the player's own shot is
// handled. Everybody else keeps firing as usual.

enum class WeaponSetting { NoOverheating, FireRate, Count };

void StartWeaponHook(unsigned char* exeBase);       // after MH_Initialize()
void SetWeapon(WeaponSetting which, float value);   // 0 or 1; shots compared to normal
void UpdateWeapon(bool coop);                       // tick thread, every tick
