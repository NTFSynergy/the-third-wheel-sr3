// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <intrin.h>
#include <atomic>
#include "MinHook.h"
#include "input.h"

void Log(const char* fmt, ...); // main.cpp
bool MenuVisible();             // overlay.cpp

// The game moves the camera from raw input, which the overlay blocks (WM_INPUT).
// DirectInput was never seen in use; these hooks only cover it just in case.
typedef HRESULT (STDMETHODCALLTYPE *GetStateFn)(void*, DWORD, void*);
typedef HRESULT (STDMETHODCALLTYPE *GetDataFn)(void*, DWORD, DIDEVICEOBJECTDATA*, DWORD*, DWORD);
typedef BOOL (WINAPI *SetCursorPosFn)(int, int);

typedef BOOL (WINAPI *GetCursorPosFn)(POINT*);

// Index: 0 = A keyboard, 1 = A mouse, 2 = W keyboard, 3 = W mouse.
static GetStateFn     g_getState[4];
static GetDataFn      g_getData[4];
static SetCursorPosFn g_setCursorPos = NULL;
static GetCursorPosFn g_getCursorPos = NULL;
static std::atomic<long> g_lastX(0), g_lastY(0);   // where the game last put the cursor
static std::atomic<bool> g_haveLast(false);

static DWORD DeviceType(void* device, bool wide)
{
    DIDEVCAPS caps = {};
    caps.dwSize = sizeof(caps);
    HRESULT hr = wide ? ((IDirectInputDevice8W*)device)->GetCapabilities(&caps)
                      : ((IDirectInputDevice8A*)device)->GetCapabilities(&caps);
    return SUCCEEDED(hr) ? GET_DIDEVICE_TYPE(caps.dwDevType) : 0;
}

static bool IsMouseOrKeyboard(DWORD type)
{
    return type == DI8DEVTYPE_MOUSE || type == DI8DEVTYPE_KEYBOARD;
}

template <int I> static HRESULT STDMETHODCALLTYPE HookGetState(void* self, DWORD size, void* data)
{
    HRESULT hr = g_getState[I](self, size, data);
    if (SUCCEEDED(hr) && data && MenuVisible()) {
        if (IsMouseOrKeyboard(DeviceType(self, I >= 2))) ZeroMemory(data, size);
    }
    return hr;
}

// Buffered input: drop presses and movement, keep releases so nothing sticks.
template <int I> static HRESULT STDMETHODCALLTYPE HookGetData(void* self, DWORD size,
    DIDEVICEOBJECTDATA* data, DWORD* count, DWORD flags)
{
    HRESULT hr = g_getData[I](self, size, data, count, flags);
    if (FAILED(hr) || !data || !count || !MenuVisible()) return hr;
    DWORD type = DeviceType(self, I >= 2);
    if (!IsMouseOrKeyboard(type)) return hr;

    DWORD kept = 0;
    for (DWORD i = 0; i < *count; ++i) {
        DIDEVICEOBJECTDATA* e = (DIDEVICEOBJECTDATA*)((char*)data + i * size);
        bool isButton = type == DI8DEVTYPE_KEYBOARD || e->dwOfs >= DIMOFS_BUTTON0;
        if (isButton && !(e->dwData & 0x80))
            memmove((char*)data + size * kept++, e, size);
    }
    *count = kept;
    return hr;
}

static BOOL WINAPI HookSetCursorPos(int x, int y)
{
    g_lastX = x;
    g_lastY = y;
    g_haveLast = true;
    if (MenuVisible()) return TRUE; // stop the game re-centring
    return g_setCursorPos(x, y);
}

// While the menu is open the game sees the cursor where it last put it, so it
// measures no movement. The overlay and Windows still get the real position.
static BOOL WINAPI HookGetCursorPos(POINT* p)
{
    HMODULE caller = NULL;
    if (p && MenuVisible()
        && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
               | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
               (LPCSTR)_ReturnAddress(), &caller)
        && caller == GetModuleHandleA(NULL)) {
        if (g_haveLast) {
            p->x = g_lastX;
            p->y = g_lastY;
            return TRUE;
        }
    }
    return g_getCursorPos(p);
}

static void Hook(void* target, void* detour, void** original, const char* name)
{
    MH_STATUS s = MH_CreateHook(target, detour, original);
    if (s == MH_OK) s = MH_EnableHook(target);
    // The A and W interfaces may share one function; the first hook covers both.
    if (s != MH_ERROR_ALREADY_CREATED) Log("%s hook: %s", name, MH_StatusToString(s));
}

// Reads the device vtable from a temporary device.
template <int I, class DI, class Device> static void HookDevice(REFIID iid, REFGUID guid)
{
    DI* di = NULL;
    Device* device = NULL;
    HRESULT hr = DirectInput8Create(GetModuleHandleA(NULL), DIRECTINPUT_VERSION, iid,
                                    (void**)&di, NULL);
    if (SUCCEEDED(hr)) hr = di->CreateDevice(guid, &device, NULL);
    if (SUCCEEDED(hr)) {
        void** vtable = *(void***)device;
        Hook(vtable[9], (void*)&HookGetState<I>, (void**)&g_getState[I], "GetDeviceState");
        Hook(vtable[10], (void*)&HookGetData<I>, (void**)&g_getData[I], "GetDeviceData");
    } else {
        Log("dummy DirectInput device failed 0x%08lX", hr);
    }
    if (device) device->Release();
    if (di) di->Release();
}

void StartInputBlock()
{
    HookDevice<0, IDirectInput8A, IDirectInputDevice8A>(IID_IDirectInput8A, GUID_SysKeyboard);
    HookDevice<1, IDirectInput8A, IDirectInputDevice8A>(IID_IDirectInput8A, GUID_SysMouse);
    HookDevice<2, IDirectInput8W, IDirectInputDevice8W>(IID_IDirectInput8W, GUID_SysKeyboard);
    HookDevice<3, IDirectInput8W, IDirectInputDevice8W>(IID_IDirectInput8W, GUID_SysMouse);
    Hook((void*)&SetCursorPos, (void*)&HookSetCursorPos, (void**)&g_setCursorPos, "SetCursorPos");
    Hook((void*)&GetCursorPos, (void*)&HookGetCursorPos, (void**)&g_getCursorPos, "GetCursorPos");
}
