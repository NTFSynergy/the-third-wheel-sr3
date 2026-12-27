// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Keeps the people and cars alive that an activity asks the player to protect.

void StartProtectHooks(unsigned char* exeBase);
void ProtectAllies(bool on);
void SuspendProtection(bool suspend); // co-op
void UpdateProtection();              // tick thread
