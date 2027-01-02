// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <string>

// For the detailed log: when the game's tick or its picture stands still, what it is busy with.

void StartStall(unsigned char* exeBase); // does nothing without the detailed log

void StallTick();                  // tick thread, every tick
void StallPicture();               // render thread, every picture
void WatchStalls(const char* why); // any thread, for the next 30 s

// Any crash, also in the game's own code. Only writes it down, the game goes on as without it.
void StartCrashLog(unsigned char* exeBase);

// How long our part of the tick took, in microseconds. For the detailed log: while the game is
// slow, it says every five seconds how much of that is ours.
void TickTook(unsigned us);

// Addresses behind calls in the game's code, at most 10, between two places on a stack.
std::string CallsOnStack(void* const* stack, void* const* end, int most = 10);
