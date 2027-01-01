// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// The giant of the fight with Matt Miller (Bahamut). The game turns the player into it with
// one function and back with the same; the model has to be loaded before, which only that
// mission does.

// Any thread.
bool AvatarWanted(); // chosen in the menu
bool AvatarOn();     // he is it right now

// Tick thread.
void WantAvatar(bool on);
void StartAvatar(unsigned char* exeBase);
void UpdateAvatar(bool coop);         // every tick, before UpdateSuits()
void SwordOutOfSave(bool out);        // before and after the game fills in a save
void AvatarOffNow(const char* why);   // before the game unloads the model
