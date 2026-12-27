// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <d3d11.h>
#include <atomic>
#include <mutex>
#include "MinHook.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "input.h"
#include "game_art.h"
#include "menu.h"
#include "pad.h"

void Log(const char* fmt, ...); // main.cpp
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

typedef HRESULT (STDMETHODCALLTYPE *PresentFn)(IDXGISwapChain*, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *ResizeFn)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

static PresentFn               g_present = NULL;
static ResizeFn                g_resize = NULL;
static IDXGISwapChain*         g_swap = NULL;
static ID3D11Device*           g_device = NULL;
static ID3D11DeviceContext*    g_context = NULL;
static ID3D11RenderTargetView* g_rtv = NULL;
static MenuArt                 g_art = {};
static HWND                    g_window = NULL;
static WNDPROC                 g_oldProc = NULL;
static std::atomic<bool>       g_ready(false);
static std::atomic<bool>       g_visible(false); // Insert opens the menu
static std::recursive_mutex    g_lock; // WndProc and Present may differ in thread

static LRESULT CALLBACK HookWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (g_ready && g_visible) {
        {
            std::lock_guard<std::recursive_mutex> guard(g_lock);
            ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp);
        }
        // Keep presses from the game; let releases through so keys don't stick.
        // Raw input: keep it from the game but let Windows clean it up.
        if (msg == WM_INPUT) return DefWindowProcW(hwnd, msg, wp, lp);
        switch (msg) {
        case WM_MOUSEMOVE: case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK:
        case WM_KEYDOWN: case WM_CHAR:
            return 0;
        }
    }
    return CallWindowProcW(g_oldProc, hwnd, msg, wp, lp);
}

static bool InitImGui(IDXGISwapChain* sc)
{
    DXGI_SWAP_CHAIN_DESC desc;
    if (FAILED(sc->GetDesc(&desc))) return false;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&g_device))) return false;
    g_device->GetImmediateContext(&g_context);
    g_window = desc.OutputWindow;
    g_swap = sc;

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = NULL;
    ImGui::GetIO().MouseDrawCursor = true;
    ImGui_ImplWin32_Init(g_window);
    ImGui_ImplDX11_Init(g_device, g_context);

    g_art = CreateGameArt(g_device, desc.BufferDesc.Height);
    StartMenu();

    g_oldProc = (WNDPROC)GetWindowLongPtrW(g_window, GWLP_WNDPROC);
    SetWindowLongPtrW(g_window, GWLP_WNDPROC, (LONG_PTR)HookWndProc);
    g_ready = true;
    Log("overlay ready, present thread=%lu window thread=%lu",
        GetCurrentThreadId(), GetWindowThreadProcessId(g_window, NULL));
    return true;
}

static void Draw(IDXGISwapChain* sc)
{
    std::lock_guard<std::recursive_mutex> guard(g_lock);
    if (!g_ready && !InitImGui(sc)) return;
    if (sc != g_swap) return;

    static bool wasDown = false;
    const bool focused = GetForegroundWindow() == g_window;
    bool down = focused && (GetAsyncKeyState(VK_INSERT) & 0x8000);
    const bool pad = UpdatePad(focused, g_visible);
    if ((down && !wasDown) || pad) g_visible = !g_visible;
    wasDown = down;
    static ULONGLONG nextSave = 0;
    if (GetTickCount64() >= nextSave) {
        nextSave = GetTickCount64() + 500;
        SaveMenuIfChanged();
    }
    if (!g_visible) return;

    if (!g_rtv) {
        ID3D11Texture2D* back = NULL;
        if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back))) return;
        g_device->CreateRenderTargetView(back, NULL, &g_rtv);
        back->Release();
        if (!g_rtv) return;
    }

    RECT client = {};
    GetClientRect(g_window, &client);
    static LONG fontHeight = 0;
    if (client.bottom < 1) return; // minimised
    if (client.bottom != fontHeight) {
        fontHeight = client.bottom;
        LoadMenuFonts((float)fontHeight);
        ImGui_ImplDX11_InvalidateDeviceObjects(); // uploads the new font texture
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    DrawMenu(focused, g_art);
    ImGui::Render();

    ID3D11RenderTargetView* oldRtv = NULL;
    ID3D11DepthStencilView* oldDsv = NULL;
    g_context->OMGetRenderTargets(1, &oldRtv, &oldDsv);
    g_context->OMSetRenderTargets(1, &g_rtv, NULL);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_context->OMSetRenderTargets(1, &oldRtv, oldDsv);
    if (oldRtv) oldRtv->Release();
    if (oldDsv) oldDsv->Release();
}

static HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain* sc, UINT sync, UINT flags)
{
    if (!(flags & DXGI_PRESENT_TEST)) Draw(sc);
    return g_present(sc, sync, flags);
}

static HRESULT STDMETHODCALLTYPE HookResize(IDXGISwapChain* sc, UINT count, UINT w, UINT h,
                                            DXGI_FORMAT format, UINT flags)
{
    {
        std::lock_guard<std::recursive_mutex> guard(g_lock);
        if (sc == g_swap && g_rtv) { g_rtv->Release(); g_rtv = NULL; }
    }
    Log("ResizeBuffers %ux%u", w, h);
    return g_resize(sc, count, w, h, format, flags);
}

bool MenuVisible() { return g_visible; }

// Call after MH_Initialize().
void StartOverlay()
{
    HWND hwnd = CreateWindowA("STATIC", "third_wheel_dummy", WS_OVERLAPPED,
                              0, 0, 16, 16, NULL, NULL, NULL, NULL);
    DXGI_SWAP_CHAIN_DESC desc = {};
    desc.BufferCount = 1;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = hwnd;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;

    IDXGISwapChain* sc = NULL;
    ID3D11Device* device = NULL;
    ID3D11DeviceContext* context = NULL;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0,
        NULL, 0, D3D11_SDK_VERSION, &desc, &sc, &device, NULL, &context);
    if (FAILED(hr)) {
        Log("dummy swapchain failed 0x%08lX", hr);
        DestroyWindow(hwnd);
        return;
    }

    void** vtable = *(void***)sc;
    void* present = vtable[8];
    void* resize = vtable[13];
    sc->Release();
    context->Release();
    device->Release();
    DestroyWindow(hwnd);

    MH_STATUS a = MH_CreateHook(present, (LPVOID)&HookPresent, (LPVOID*)&g_present);
    MH_STATUS b = MH_CreateHook(resize, (LPVOID)&HookResize, (LPVOID*)&g_resize);
    if (b == MH_OK) b = MH_EnableHook(resize);
    if (a == MH_OK && b == MH_OK) a = MH_EnableHook(present);
    Log("Present hook: %s, ResizeBuffers hook: %s",
        MH_StatusToString(a), MH_StatusToString(b));
}