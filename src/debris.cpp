// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <map>
#include <string>
#include "debris.h"
#include "protect.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000;
// Every rigid body of the physics (Havok), null where there is none.
static const unsigned BODIES_RVA = 0x04A195E0 - BASE;
static const int      MOST_BODIES = 5500;
static const unsigned B_WORLD = 0x08, B_QUALITY = 0x2A, B_LAYERS = 0x2C, B_PROPERTIES = 0x7C, B_PROPERTY_COUNT = 0x80,
                      B_ISLAND = 0xCC, B_MOTION = 0xE8, B_PLACE = 0x120, B_SPEED = 0x1B0;
static const unsigned I_STATE = 0x26;            // of the island: & 0xC, 0 = asleep
static const int      DRIVEN = 4, NEVER_MOVES = 5; // motion; below 4 the physics moves it
static const int      OBJECT_HANDLE = 1, OWN_HANDLE = 8; // properties
static const unsigned O_KIND = 0x34;
static const int      EFFECT = 0x08, NOBODY = -1;
static const unsigned SET_MOTION_RVA = 0x00C23210 - BASE; // this = body, (motion, 1, 0)
static const ULONGLONG AGE = 3000, LOOK_EVERY = 200; // ms

static unsigned char* g_base = nullptr;
static bool g_on = false;
static std::map<unsigned, ULONGLONG> g_since; // pieces by their own handle, when first seen
static int g_stopped = 0;

template <typename T> static T& At(void* p, unsigned offset) { return *(T*)((char*)p + offset); }

namespace {
struct Piece { void* body; unsigned handle; int kind; };
}

// A loose piece that moves: of an effect, or left behind by one that is over.
static bool ReadPiece(int index, Piece& piece)
{
    void* body = At<void*>(g_base, BODIES_RVA + index * 4);
    if (!body || !At<void*>(body, B_WORLD) || At<unsigned char>(body, B_MOTION) >= DRIVEN) return false;
    void* island = At<void*>(body, B_ISLAND);
    if (!island || !(At<unsigned char>(island, I_STATE) & 0xC)) return false;
    piece = { body, 0, NOBODY };
    const int* property = At<int*>(body, B_PROPERTIES);
    const int count = At<int>(body, B_PROPERTY_COUNT);
    for (int p = 0; property && p < count && p < 32; ++p, property += 4) {
        if (*property == OWN_HANDLE) piece.handle = (unsigned)property[2];
        if (*property != OBJECT_HANDLE) continue;
        if (void* owner = ObjectFromHandle((const unsigned*)property + 2)) piece.kind = At<unsigned char>(owner, O_KIND);
    }
    return piece.handle && (piece.kind == EFFECT || piece.kind == NOBODY);
}

void StartDebris(unsigned char* exeBase) { g_base = exeBase; }

void StopDebris(bool on)
{
    g_on = on;
    g_since.clear();
    Log("debris: %s", on ? "pieces stop after 3 s" : "as in the game");
    TellDebris();
}

void UpdateDebris(bool coop)
{
    static ULONGLONG next = 0, told = 0;
    const ULONGLONG now = GetTickCount64();
    if (!g_base || !g_on || coop || now < next) return;
    next = now + LOOK_EVERY;
    std::map<unsigned, ULONGLONG> seen;
    for (int i = 0; i < MOST_BODIES; ++i) {
        Piece piece;
        if (!ReadPiece(i, piece)) continue;
        const auto known = g_since.find(piece.handle);
        const ULONGLONG since = known == g_since.end() ? now : known->second;
        if (now - since < AGE) { seen[piece.handle] = since; continue; }
        ((void (__thiscall*)(void*, int, int, int))(g_base + SET_MOTION_RVA))(piece.body, NEVER_MOVES, 1, 0);
        ++g_stopped;
    }
    g_since.swap(seen);
    if (g_stopped && now - told > 5000) {
        Log("debris: %d pieces stopped, %d are younger", g_stopped, (int)g_since.size());
        g_stopped = 0;
        told = now;
    }
}

void TellDebris()
{
    if (!g_base) return;
    std::map<std::string, int> sorts;
    std::string some;
    int count = 0;
    float fastest = 0.0f;
    for (int i = 0; i < MOST_BODIES; ++i) {
        Piece piece;
        if (!ReadPiece(i, piece)) continue;
        const float* v = &At<float>(piece.body, B_SPEED);
        const float* at = &At<float>(piece.body, B_PLACE);
        const float speed = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (speed > fastest) fastest = speed;
        char one[100];
        snprintf(one, sizeof(one), " %s/%d/%08X", piece.kind == EFFECT ? "effect" : "nobody", At<signed char>(piece.body, B_QUALITY), At<unsigned>(piece.body, B_LAYERS));
        ++sorts[one];
        if (count++ % 12 == 0 && some.size() < 500) { // one in twelve
            snprintf(one, sizeof(one), "; %.1f %.1f %.1f, %.1f m/s", at[0], at[1], at[2], speed);
            some += one;
        }
    }
    std::string text;
    for (const auto& sort : sorts) {
        if (text.size() > 500) break;
        text += sort.first + ":" + std::to_string(sort.second);
    }
    if (count) Log("debris: %d loose pieces move, fastest %.1f m/s, by owner/quality/layers%s%s", count, fastest, text.c_str(), some.c_str());
}
