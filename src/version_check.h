// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// The mod uses fixed addresses, so check that the code there is the code they were
// taken from. Compares instructions in memory, because the exe file itself differs
// between copies of the same version. Logs the reason when it is another one.
bool IsKnownGame(unsigned char* exeBase);

// The game's cheat table. Ask every time, another mod may have moved it. Null if the
// game's code does not agree on where it is.
unsigned char* CheatTable(unsigned char* exeBase);
