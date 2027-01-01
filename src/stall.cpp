// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <atomic>
#include <stdio.h>
#include <string.h>
#include "settings.h"
#include "stall.h"

void Log(const char* fmt, ...); // main.cpp

static const unsigned BASE = 0x00400000, CODE_END_RVA = 0x01000000 - BASE;
static const unsigned STALL = 300, AGAIN = 200; // ms
static const int SAMPLES = 10, STACK_COPY = 2000;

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

std::string CallsOnStack(void* const* stack, void* const* end)
{
    std::string text;
    int found = 0;
    for (; g_base && stack < end && found < 10; ++stack) {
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

// Stops the thread only for the copy. It may hold any lock then, so nothing in
// between may allocate or write to the log.
static void Sample(const Watched& w, HANDLE thread, unsigned waited)
{
    static void* copy[STACK_COPY];
    CONTEXT context = {};
    context.ContextFlags = CONTEXT_CONTROL;
    size_t count = 0;
    if (SuspendThread(thread) == (DWORD)-1) return;
    if (GetThreadContext(thread, &context)) {
        void** from = (void**)context.Esp;
        if (from < (void**)w.stackEnd) {
            count = (void**)w.stackEnd - from;
            if (count > (size_t)STACK_COPY) count = STACK_COPY;
            memcpy(copy, from, count * sizeof(void*));
        }
    }
    ResumeThread(thread);
    const unsigned at = context.Eip - (unsigned)(uintptr_t)g_base;
    Log("stall: %s, %u ms so far, at %08X%s, called from%s", w.what, waited, at < CODE_END_RVA ? at + BASE : (unsigned)context.Eip,
        at < CODE_END_RVA ? "" : " outside the game", CallsOnStack(copy, copy + count).c_str());
}

static void Look(Watched& w)
{
    const HANDLE thread = w.thread;
    const ULONGLONG last = w.last, now = GetTickCount64();
    if (!thread || last >= g_until || now < last + STALL) return;
    if (w.of != last) { w.of = last; w.samples = 0; w.next = now; }
    if (w.samples >= SAMPLES || now < w.next) return;
    ++w.samples;
    w.next = now + AGAIN;
    Sample(w, thread, (unsigned)(now - last));
}

static DWORD WINAPI Watch(void*)
{
    for (;;) {
        Sleep(50);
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

void StallTick() { Beat(g_tick); }
void StallPicture() { Beat(g_picture); }

void WatchStalls(const char* why)
{
    if (!DetailedLog()) return;
    Log("stall: watching for 30 s, %s", why);
    g_until = GetTickCount64() + 30000;
}
