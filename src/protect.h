// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Keeps the people and vehicles alive that an activity or a mission asks the player to protect.

void StartProtectHooks(unsigned char* exeBase);
void ProtectAllies(bool on);
void SuspendProtection(bool suspend); // co-op
void UpdateProtection();              // tick thread
void ForgetMission();                 // the game is loading

// The game's object with this handle (two numbers), null if it is not loaded or on its way out.
void* ObjectFromHandle(const unsigned* handle); // tick thread, after StartProtectHooks()
