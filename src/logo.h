// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include "menu.h"
struct ID3D11Device;

// Loads the pictures built into the .asi, if there were any in assets/: a header
// logo and two marks for the pattern. Without them the menu draws diamonds.
MenuArt LoadMenuArt(ID3D11Device* device);
