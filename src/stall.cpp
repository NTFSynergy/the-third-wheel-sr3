// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <atomic>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <vector>
#include "cheats.h"
#include "collisions.h"
#include "protect.h"
#include "settings.h"
#include "stall.h"
#include "version_check.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000, CODE_END_RVA = 0x01000000 - BASE;
static const unsigned STALL = 300, AGAIN = 200; // ms
static const int SAMPLES = 10, STACK_COPY = 16000;
static const unsigned HANGS = 15000, AGAIN_HANGING = 10000; // ms; a hang is looked at any time
// While the game is slow: samples in a row, and how often that goes into the log.
static const unsigned VERY_SLOW = 15, PROFILE_EVERY = 15; // pictures a second, ms
static const int PROFILES = 60, MOST_SAMPLES = 400;

// Every rigid body of the physics (Havok), with the object it belongs to.
static const unsigned BODIES_RVA = 0x04A195E0 - BASE, BODY_COUNT_RVA = 0x04A24918 - BASE;
static const int      MOST_BODIES = 5500;
static const unsigned B_WORLD = 0x08, B_PAIRS = 0x64, B_PROPERTIES = 0x7C, B_PROPERTY_COUNT = 0x80, B_ISLAND = 0xCC, B_MOTION = 0xE8, B_PLACE = 0x120;
static const unsigned I_STATE = 0x26; // of the island: & 0xC, 0 = asleep
static const int      NEVER_MOVES = 5, OBJECT_HANDLE = 1;
static const unsigned O_KIND = 0x34, O_PLACE = 0x40;
// Every object there is, by kind: pointer, size, number for each.
static const unsigned OBJECTS_RVA = 0x065382B4 - BASE, W_KINDS = 0x64;
static const int      KINDS = 64, PERSON = 0x22;
static const unsigned IS_DEAD_RVA = 0x0096E960 - BASE; // cdecl(human)

static unsigned char* g_base = nullptr;
static std::atomic<ULONGLONG> g_until(0);

namespace {
struct Watched {
    const char* what;
    std::atomic<ULONGLONG> last;
    std::atomic<HANDLE> thread;
    void* stackEnd;     // set before the thread
    ULONGLONG of, next; // for the watching thread
    int samples;
};
}
static Watched g_tick = { "tick" }, g_picture = { "picture" };

std::string CallsOnStack(void* const* stack, void* const* end, int most)
{
    std::string text;
    int found = 0;
    for (; g_base && stack < end && found < most; ++stack) {
        const unsigned char* to = (const unsigned char*)*stack;
        if (to < g_base + 0x1010 || to >= g_base + CODE_END_RVA) continue;
        if (to[-5] != 0xE8 && !(to[-2] == 0xFF && (to[-1] & 0xF8) == 0xD0)) continue; // not behind a call
        char one[12];
        snprintf(one, sizeof(one), " %08X", (unsigned)(to - g_base) + BASE);
        text += one;
        ++found;
    }
    return text;
}

static void* copy[STACK_COPY]; // only for the watching thread

// Stops the thread only for the copy. It may hold any lock then, so nothing in
// between may allocate or write to the log.
static bool CopyStack(const Watched& w, HANDLE thread, CONTEXT& context, size_t& count)
{
    context = {};
    context.ContextFlags = CONTEXT_CONTROL;
    count = 0;
    if (SuspendThread(thread) == (DWORD)-1) return false;
    if (GetThreadContext(thread, &context)) {
        void** from = (void**)context.Esp;
        if (from < (void**)w.stackEnd) {
            count = (void**)w.stackEnd - from;
            if (count > (size_t)STACK_COPY) count = STACK_COPY;
            memcpy(copy, from, count * sizeof(void*));
        }
    }
    ResumeThread(thread);
    return true;
}

static void Sample(const Watched& w, HANDLE thread, unsigned waited)
{
    CONTEXT context;
    size_t count;
    if (!CopyStack(w, thread, context, count)) return;
    const unsigned at = context.Eip - (unsigned)(uintptr_t)g_base;
    Log("stall: %s, %u ms so far, at %08X%s, called from%s", w.what, waited, at < CODE_END_RVA ? at + BASE : (unsigned)context.Eip,
        at < CODE_END_RVA ? "" : " outside the game", CallsOnStack(copy, copy + count).c_str());
}

static void Look(Watched& w)
{
    const HANDLE thread = w.thread;
    const ULONGLONG last = w.last, now = GetTickCount64();
    const bool hangs = last && now >= last + HANGS;
    if (!thread || (last >= g_until && !hangs) || now < last + STALL) return;
    if (w.of != last) { w.of = last; w.samples = 0; w.next = now; }
    if (w.samples >= (hangs ? 2 : 1) * SAMPLES || now < w.next) return;
    ++w.samples;
    w.next = now + (hangs ? AGAIN_HANGING : AGAIN);
    Sample(w, thread, (unsigned)(now - last));
}

// ---- Where the time goes while the game is very slow ----

static std::atomic<bool> g_verySlow(false);
static int g_samples = 0;
namespace {
struct Seen { int samples = 0, last = 0; long long depth = 0; };
}
static std::map<unsigned, Seen> g_calls; // by the address behind the call
static std::map<unsigned, int>  g_places; // where it was, in steps of 0x100
static std::atomic<unsigned> g_waiting(0);

static void Profile()
{
    const HANDLE thread = g_tick.thread;
    CONTEXT context;
    size_t count;
    if (!thread || g_samples >= MOST_SAMPLES || !CopyStack(g_tick, thread, context, count)) return;
    ++g_samples;
    const unsigned at = context.Eip - (unsigned)(uintptr_t)g_base;
    if (at < CODE_END_RVA) ++g_places[(at + BASE) & ~0xFFu];
    for (size_t i = 0; i < count; ++i) {
        const unsigned char* to = (const unsigned char*)copy[i];
        if (to < g_base + 0x1010 || to >= g_base + CODE_END_RVA) continue;
        if (to[-5] != 0xE8 && !(to[-2] == 0xFF && (to[-1] & 0xF8) == 0xD0) && !(to[-3] == 0xFF && (to[-2] & 0xF8) == 0x50)) continue;
        Seen& seen = g_calls[(unsigned)(to - g_base) + BASE];
        if (seen.last == g_samples) continue; // once for each sample
        seen.last = g_samples;
        ++seen.samples;
        seen.depth += count - i;
    }
}

// The calls in most samples, the outermost first: that is the way to the slow part.
static void TellProfile()
{
    static int told = 0;
    const int samples = g_samples;
    std::vector<std::pair<unsigned, Seen>> calls(g_calls.begin(), g_calls.end());
    std::vector<std::pair<unsigned, int>> places(g_places.begin(), g_places.end());
    g_calls.clear();
    g_places.clear();
    g_samples = 0;
    if (samples < 20 || told >= PROFILES) return;
    ++told;
    std::sort(calls.begin(), calls.end(), [](auto& a, auto& b) { return a.second.samples > b.second.samples; });
    if (calls.size() > 40) calls.resize(40);
    std::sort(calls.begin(), calls.end(), [](auto& a, auto& b) { return a.second.depth / a.second.samples < b.second.depth / b.second.samples; });
    std::sort(places.begin(), places.end(), [](auto& a, auto& b) { return a.second > b.second; });
    if (places.size() > 16) places.resize(16);
    std::string text;
    char one[24];
    for (size_t i = 0; i < calls.size(); ++i) {
        snprintf(one, sizeof(one), " %08X:%d", calls[i].first, calls[i].second.samples * 100 / samples);
        text += one;
        if (i % 20 == 19 || i + 1 == calls.size()) { Log("slow: %d samples, percent of them below%s", samples, text.c_str()); text.clear(); }
    }
    for (const auto& place : places) {
        snprintf(one, sizeof(one), " %08X:%d", place.first, place.second * 100 / samples);
        text += one;
    }
    Log("slow: percent of them at%s", text.c_str());
}

static DWORD WINAPI Watch(void*)
{
    for (;;) {
        Sleep(g_verySlow ? PROFILE_EVERY : 50);
        if (g_verySlow) Profile();
        if (g_waiting.exchange(0)) TellProfile();
        Look(g_tick);
        Look(g_picture);
    }
}

void StartStall(unsigned char* exeBase)
{
    g_base = exeBase;
    if (!DetailedLog()) return;
    if (HANDLE thread = CreateThread(nullptr, 0, &Watch, nullptr, 0, nullptr)) CloseHandle(thread);
}

static void Beat(Watched& w)
{
    if (!DetailedLog()) return;
    const ULONGLONG now = GetTickCount64(), last = w.last.exchange(now);
    if (last && last < g_until && now - last >= STALL) Log("stall: %s, over after %u ms", w.what, (unsigned)(now - last));
    if (w.thread.load()) return;
    HANDLE own = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &own, 0, FALSE, DUPLICATE_SAME_ACCESS)) return;
    w.stackEnd = ((NT_TIB*)NtCurrentTeb())->StackBase;
    w.thread = own;
}

// ---- Is it us? ----

static std::atomic<unsigned> g_ours(0), g_oursWorst(0), g_ticks(0); // microseconds

void TickTook(unsigned us)
{
    g_ours += us;
    ++g_ticks;
    if (us > g_oursWorst) g_oursWorst = us;
}

template <typename T> static T At(const void* p, unsigned offset) { return *(const T*)((const char*)p + offset); }

static std::atomic<bool> g_tellWorld(false);

// What there is, and whose bodies keep the physics busy. Tick thread.
static void TellWorld()
{
    std::string text;
    char one[120];
    int dead = 0;
    if (const void* world = At<void*>(g_base, OBJECTS_RVA)) {
        for (int kind = 0; kind < KINDS; ++kind) {
            const int count = At<int>(world, W_KINDS + kind * 12 + 8);
            if (count <= 0 || count > 20000) continue;
            snprintf(one, sizeof(one), " %02X:%d", kind, count);
            text += one;
        }
        Log("slow: objects by kind (07 vehicles, 1E items, 22 people)%s", text.c_str());
    }

    struct Group { int bodies = 0, awake = 0, pairs = 0, most = 0; const void* busiest = nullptr; };
    std::map<int, Group> groups;
    std::map<const void*, Group> owners;
    for (int i = 0; i < MOST_BODIES; ++i) {
        const void* body = At<void*>(g_base, BODIES_RVA + i * 4);
        if (!body || !At<void*>(body, B_WORLD)) continue;
        const int* property = At<int*>(body, B_PROPERTIES);
        const int properties = At<int>(body, B_PROPERTY_COUNT);
        const void* owner = nullptr;
        for (int p = 0; property && p < properties && p < 32; ++p, property += 4)
            if (*property == OBJECT_HANDLE) { owner = ObjectFromHandle((const unsigned*)property + 2); break; }
        const int pairs = At<int>(body, B_PAIRS);
        const void* island = At<void*>(body, B_ISLAND);
        const bool awake = At<unsigned char>(body, B_MOTION) != NEVER_MOVES && island && (At<unsigned char>(island, I_STATE) & 0xC);
        for (Group* g : { &groups[owner ? At<unsigned char>(owner, O_KIND) : -1], &owners[owner] }) {
            ++g->bodies;
            g->awake += awake;
            if (pairs <= 0 || pairs > 5000) continue;
            g->pairs += pairs;
            if (pairs > g->most) { g->most = pairs; g->busiest = body; }
        }
    }
    text.clear();
    int seen = 0;
    for (const auto& g : groups) {
        snprintf(one, sizeof(one), "%s %02X %d/%d/%d", seen++ ? "," : "", g.first & 0xFF, g.second.bodies, g.second.awake, g.second.pairs);
        text += one;
    }
    Log("slow: %d physics bodies, by kind of object bodies/awake/pairs (FF none):%s", At<int>(g_base, BODY_COUNT_RVA), text.c_str());

    std::vector<std::pair<const void*, Group>> most(owners.begin(), owners.end());
    std::sort(most.begin(), most.end(), [](auto& a, auto& b) { return a.second.pairs > b.second.pairs; });
    const unsigned char* player = GetCurrentPlayer();
    text.clear();
    for (size_t i = 0; i < most.size() && i < 8; ++i) {
        const Group& g = most[i].second;
        if (!g.busiest) break;
        const float* at = (const float*)((const char*)g.busiest + B_PLACE);
        const bool person = most[i].first && At<unsigned char>(most[i].first, O_KIND) == PERSON;
        snprintf(one, sizeof(one), "; %02X %p%s %d/%d/%d at %.1f %.1f %.1f", most[i].first ? At<unsigned char>(most[i].first, O_KIND) : 0xFF, most[i].first,
                 most[i].first == player ? " you" : person && ((char (__cdecl*)(const void*))(g_base + IS_DEAD_RVA))(most[i].first) ? " dead" : "",
                 g.bodies, g.awake, g.pairs, at[0], at[1], at[2]);
        text += one;
    }
    for (const auto& o : owners)
        if (o.first && At<unsigned char>(o.first, O_KIND) == PERSON) dead += ((char (__cdecl*)(const void*))(g_base + IS_DEAD_RVA))(o.first) != 0;
    if (player) Log("slow: %d dead people with bodies, you at %.1f %.1f %.1f; most pairs%s", dead, At<float>(player, O_PLACE), At<float>(player, O_PLACE + 4), At<float>(player, O_PLACE + 8), text.c_str());
}

static void CountPicture() // render thread
{
    static const unsigned SPAN = 5000, SLOW = 40; // ms, pictures a second
    static ULONGLONG start = 0, last = 0;
    static unsigned pictures = 0, longest = 0;
    const ULONGLONG now = GetTickCount64();
    if (last && now - last > longest) longest = (unsigned)(now - last);
    last = now;
    ++pictures;
    if (now - start < SPAN) return;
    const unsigned span = (unsigned)(now - start), ticks = g_ticks.exchange(0), ours = g_ours.exchange(0), worst = g_oursWorst.exchange(0);
    const unsigned rate = (unsigned)(pictures * 1000ull / span);
    if (start && span < SPAN * 2 && rate < SLOW)
        Log("slow: %u pictures a second, longest %u ms; our part of a tick %.2f ms, longest %.2f ms, %u ticks", rate, longest,
            ticks ? ours / 1000.0 / ticks : 0.0, worst / 1000.0, ticks);
    // The same once a minute while all is well, to compare.
    static ULONGLONG compared = 0;
    static int worlds = 0;
    const bool very = start && span < SPAN * 3 && rate < VERY_SLOW && GetCurrentPlayer();
    if (very ? worlds < PROFILES : GetCurrentPlayer() && ticks && now - compared > 60000) {
        if (very) ++worlds;
        compared = now;
        g_tellWorld = true;
    }
    if (g_verySlow.exchange(very)) g_waiting = 1;
    start = now;
    pictures = longest = 0;
}

// ---- Crashes anywhere ----

// Comes before the handlers of everybody else, so the game may still deal with it.
static LONG CALLBACK CrashHandler(EXCEPTION_POINTERS* info)
{
    static const int MOST = 20;
    static std::atomic<void*> seen[MOST];
    const EXCEPTION_RECORD& e = *info->ExceptionRecord;
    if (e.ExceptionCode != EXCEPTION_ACCESS_VIOLATION && e.ExceptionCode != EXCEPTION_ILLEGAL_INSTRUCTION
        && e.ExceptionCode != EXCEPTION_INT_DIVIDE_BY_ZERO && e.ExceptionCode != 0xC0000374) return EXCEPTION_CONTINUE_SEARCH; // the last: heap
    for (int i = 0; ; ++i) { // each place once
        if (i == MOST) return EXCEPTION_CONTINUE_SEARCH;
        void* none = nullptr;
        if (seen[i].compare_exchange_strong(none, e.ExceptionAddress)) break;
        if (none == e.ExceptionAddress) return EXCEPTION_CONTINUE_SEARCH;
    }
    const size_t at = (size_t)e.ExceptionAddress;
    HMODULE module = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &module))
        GetModuleFileNameA(module, name, MAX_PATH);
    const char* file = strrchr(name, '\\');
    void* const* stack = (void* const*)info->ContextRecord->Esp;
    void* const* end = (void* const*)((NT_TIB*)NtCurrentTeb())->StackBase;
    if (end - stack > 20000) end = stack + 20000;
    Log("exception %08X in %s at %08X, data %08X, thread %u, called from%s", (unsigned)e.ExceptionCode, file ? file + 1 : name,
        (unsigned)(at - (size_t)module + ((size_t)module == (size_t)g_base ? BASE : 0)),
        e.NumberParameters > 1 ? (unsigned)e.ExceptionInformation[1] : 0, (unsigned)GetCurrentThreadId(), CallsOnStack(stack, end, 30).c_str());
    const CONTEXT& c = *info->ContextRecord;
    Log("exception: eax %08X ebx %08X ecx %08X edx %08X esi %08X edi %08X ebp %08X esp %08X", (unsigned)c.Eax, (unsigned)c.Ebx,
        (unsigned)c.Ecx, (unsigned)c.Edx, (unsigned)c.Esi, (unsigned)c.Edi, (unsigned)c.Ebp, (unsigned)c.Esp);
    return EXCEPTION_CONTINUE_SEARCH;
}

void StartCrashLog(unsigned char* exeBase)
{
    g_base = exeBase;
    AddVectoredExceptionHandler(1, &CrashHandler);
}

void StallTick()
{
    Beat(g_tick);
    if (g_tellWorld.exchange(false) && GetCurrentPlayer() && Works(Feature::Core)) { TellWorld(); TellCollisions(); }
}
void StallPicture()
{
    Beat(g_picture);
    if (DetailedLog()) CountPicture();
}

void WatchStalls(const char* why)
{
    if (!DetailedLog()) return;
    Log("stall: watching for 30 s, %s", why);
    g_until = GetTickCount64() + 30000;
}
