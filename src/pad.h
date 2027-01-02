// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include "keys.h"

// Controller support, through XInput 1.3 as the game itself uses.
// L3 + R3 opens the menu and B closes it. While it is open the game sees an
// idle controller.

// Call after MH_Initialize().
void StartPad();

// Once per frame, on the render thread. True = open or close the menu.
bool UpdatePad(bool focused, bool menuVisible);

// Whether the controller holds the button that stands for this menu key
// (not for opening, that is UpdatePad).
bool PadHolds(MenuKey key);

// Whether any button is held.
bool PadBusy();

// Keeps the controller from the game until its buttons are up. Call when the menu closes.
void HoldPad();
