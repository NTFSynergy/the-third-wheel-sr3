// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// The game saves some values that a cheat of ours changes only for now. Without this they
// would still be there after loading, with every cheat off. The city has its own in city.cpp.
void StartSaveGuard(unsigned char* exeBase);
bool SaveGuarded(); // the hook is in place // after MH_Initialize()
