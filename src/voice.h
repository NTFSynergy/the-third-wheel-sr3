// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// The player's voice: what he shouts and says while playing. Talking in missions is recorded
// separately and does not change.

// Any thread. 0 is the player's own.
int         VoiceCount();
const char* VoiceName(int index); // as shown
int         CurrentVoice();

void StartVoice(unsigned char* exeBase);

// Tick thread.
void SetVoice(int index);
void UpdateVoice(bool coop); // every tick
