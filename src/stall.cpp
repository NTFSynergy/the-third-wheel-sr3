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

// ---- Is it us? ----

static std::atomic<unsigned> g_ours(0), g_oursWorst(0), g_ticks(0); // microseconds

void TickTook(unsigned us)
{
    g_ours += us;
    ++g_ticks;
    if (us > g_oursWorst) g_oursWorst = us;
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
        e.NumberParameters > 1 ? (unsigned)e.ExceptionInformation[1] : 0, (unsigned)GetCurrentThreadId(), CallsOnStack(stack, end).c_str());
    return EXCEPTION_CONTINUE_SEARCH;
}

void StartCrashLog(unsigned char* exeBase)
{
    g_base = exeBase;
    AddVectoredExceptionHandler(1, &CrashHandler);
}

void StallTick() { Beat(g_tick); }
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
