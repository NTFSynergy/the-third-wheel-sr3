// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

// Reads pictures from the game's archives (.vpp_pc, version 6). Works on a copy of
// the file in memory and treats it as untrusted: on anything odd it returns false.

typedef std::vector<unsigned char> Bytes;

struct Picture {
    unsigned width = 0, height = 0;
    Bytes    pixels; // BGRA
};

// sheet: a texture container in the archive, without its extension.
// picture: a texture in it. Only uncompressed 32-bit pictures are supported.
bool ReadPicture(const Bytes& archive, const std::string& sheet, const std::string& picture,
                 Picture& out);

// Unpacks at most size bytes of a zlib stream. False if there are fewer.
bool Inflate(const unsigned char* data, size_t length, size_t size, Bytes& out);
