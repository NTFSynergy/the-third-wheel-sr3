// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <string>
#include <vector>

struct PersonRow {
    std::string name;  // from character.xtbl
    bool woman, listed;
    std::string label; // filled in: what the menu calls them
};
// Names people after what they are, with a number if there are several. Returns the listed
// ones in the order of the menu.
std::vector<int> LabelPeople(std::vector<PersonRow>& people);
