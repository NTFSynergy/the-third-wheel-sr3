// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include "menu.h"
struct ID3D11Device;

// The menu's pictures come from the player's own game files, so none are part of the
// mod: the main menu crest for the header and two marks for the pattern.

// Reads them into memory. Call once, before the overlay starts.
void ReadGameArt();

// Makes textures of them. What is missing stays 0 and the menu draws without it.
MenuArt CreateGameArt(ID3D11Device* device, unsigned screenHeight);
