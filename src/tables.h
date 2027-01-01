// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once

// Lists that are read by a number: let the compiler count them, never write the number of
// entries by hand. A list with a size and too few names ends in null and crashes later.
template <class T, int N> constexpr int CountOf(const T (&)[N]) { return N; }
#define ONE_FOR_EACH(list, count) static_assert(CountOf(list) == (int)(count), "one entry for each")
