// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Numbers and switches of the game itself: how full the streets are, who patrols
// them, and how fast time and the game's own screens run.

enum class WorldSetting { Traffic, Pedestrians, Police, Gangs, GameSpeed, Interface, Count };

// Tick thread. factor is relative to the game's own value, 1 = leave it alone.
void StartWorldHooks(unsigned char* exeBase); // after MH_Initialize()
void SetWorld(WorldSetting which, float factor);
void NeverHated(bool on); // passers-by who hate the Saints in part of the story
void SuspendWorld(bool suspend);          // co-op
void UpdateWorld(unsigned char* exeBase); // every tick
