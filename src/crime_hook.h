// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Hooks the game's notoriety functions so the halt toggle also stops the paths
// that ignore the game's halt byte (minimum-level crimes, direct level raises).
// exeBase is the loaded base of the game exe.
void StartCrimeHook(unsigned char* exeBase);

// Tick thread. Sets a level (0-5) even while the halt is on.
void SetNotorietyLevel(unsigned slot, float level);
