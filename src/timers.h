// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Freezes the on-screen countdowns where running out of time means failing.

void StartTimerHooks(unsigned char* exeBase);
void FreezeTimers(bool on);
void SuspendTimers(bool suspend); // co-op
