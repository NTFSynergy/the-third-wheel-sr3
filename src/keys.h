// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <string>

// The keys of the menu. They can be changed in the .ini file.
enum class MenuKey { Open, Up, Down, Left, Right, Use, NextSection, PreviousSection, First, Last, Count };
static const int MENU_KEYS = (int)MenuKey::Count;

const char* KeySetting(int key); // its name in the file
const char* KeyDefault(int key); // what the file says for it at first

// Call once, before the menu opens. What cannot be used goes into the log.
void SetKeys(const std::string (&texts)[MENU_KEYS]);

bool KeyHeld(MenuKey key);             // on the keyboard, in any window
const std::string& KeyName(MenuKey key); // the first one, for the screen
