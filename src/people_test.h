// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Only with detailed_log=1: creates everybody of character.xtbl, a few at a time, and notes who
// follows the player and who has a weapon. Goes on where it stopped, also after a crash.

struct PeopleTest { bool running; int done, total, stay, unarmed; };
PeopleTest ReadPeopleTest(); // any thread

// Tick thread.
void RunPeopleTest(bool on);
void UpdatePeopleTest(bool coop); // every tick, after UpdateHomies()
