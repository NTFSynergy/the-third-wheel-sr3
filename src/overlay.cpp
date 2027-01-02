// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <d3d11.h>
#include <string.h>
#include <atomic>
#include <mutex>
#include "MinHook.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "input.h"
#include "game_art.h"
#include "keys.h"
#include "menu.h"
#include "pad.h"
#include "stall.h"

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
static std::atomic<bool>       g_visible(false); // the menu is open
static std::recursive_mutex    g_lock; // WndProc and Present may differ in thread
static std::atomic<DWORD>      g_drawn(0);          // when the menu was last on screen
static std::atomic<bool>       g_awaitInput(false); // back from another window, nothing pressed yet
static float                   g_width = 0, g_height = 0; // of the picture we draw into

// A menu that cannot be drawn must not keep the input from the game.
bool MenuVisible()
{
    const DWORD drawn = g_drawn; // first, the other thread may move it on
    return g_visible && GetTickCount() - drawn < 1000;
}

void CloseMenu()
{
    HoldPad(); // the button that chose the row must not reach the game
    g_visible = false;
}

static LRESULT CALLBACK HookWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (g_awaitInput && (msg == WM_INPUT || msg == WM_KEYDOWN || msg == WM_LBUTTONDOWN)) {
        g_awaitInput = false;
        Log("window: input again (message 0x%X), menu %s", msg, MenuVisible() ? "open" : "closed");
    }
    if (g_ready && MenuVisible()) {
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

static void ReleaseView()
{
    if (g_rtv) g_rtv->Release();
    g_rtv = NULL;
}

// The game may make a new swap chain for its window, for example around fullscreen.
static bool FollowSwapChain(IDXGISwapChain* sc)
{
    DXGI_SWAP_CHAIN_DESC desc;
    if (FAILED(sc->GetDesc(&desc)) || desc.OutputWindow != g_window) return false;
    ID3D11Device* device = NULL;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&device))) return false;
    ReleaseView();
    g_swap = sc;
    const bool other = device != g_device;
    Log("overlay: new swap chain, %s device", other ? "new" : "same");
    if (!other) {
        device->Release();
        return true;
    }
    ImGui_ImplDX11_Shutdown();
    g_context->Release();
    g_device->Release();
    g_device = device;
    g_device->GetImmediateContext(&g_context);
    ImGui_ImplDX11_Init(g_device, g_context);
    g_art = CreateGameArt(g_device, desc.BufferDesc.Height);
    return true;
}

// The picture can have another size than the window, Windows stretches it then. The
// menu is laid out for the window, so stretch it the other way to fill the picture.
static void FitToPicture(ImDrawData* data)
{
    if (data->DisplaySize.x < 1 || data->DisplaySize.y < 1) return;
    const ImVec2 k(g_width / data->DisplaySize.x, g_height / data->DisplaySize.y);
    if (k.x == 1.0f && k.y == 1.0f) return;
    for (ImDrawList* list : data->CmdLists)
        for (ImDrawVert& v : list->VtxBuffer) {
            v.pos.x *= k.x;
            v.pos.y *= k.y;
        }
    data->ScaleClipRects(k);
    data->DisplaySize = ImVec2(g_width, g_height);
}

static void LogFocus(bool focused)
{
    static bool was = true;
    if (focused == was) return;
    was = focused;
    g_awaitInput = focused;
    Log("window: %s, menu %s", focused ? "in front again" : "left", g_visible ? "open" : "closed");
}

static void Draw(IDXGISwapChain* sc)
{
    std::lock_guard<std::recursive_mutex> guard(g_lock);
    if (!g_ready && !InitImGui(sc)) return;
    if (sc != g_swap && !FollowSwapChain(sc)) return;

    static bool wasDown = false;
    const bool focused = GetForegroundWindow() == g_window;
    LogFocus(focused);
    bool down = focused && KeyHeld(MenuKey::Open);
    const bool pad = UpdatePad(focused, g_visible);
    if ((down && !wasDown) || pad) g_visible = !g_visible;
    wasDown = down;
    static ULONGLONG nextSave = 0;
    if (GetTickCount64() >= nextSave) {
        nextSave = GetTickCount64() + 500;
        SaveMenuIfChanged();
    }
    const bool menu = g_visible; // the rest may change it
    static bool wasOpen = false;
    if (menu && !wasOpen) MenuOpened();
    wasOpen = menu;
    if (!menu && !HudWanted()) return;

    if (!g_rtv) {
        ID3D11Texture2D* back = NULL;
        if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back))) return;
        D3D11_TEXTURE2D_DESC picture;
        back->GetDesc(&picture);
        g_width = (float)picture.Width;
        g_height = (float)picture.Height;
        g_device->CreateRenderTargetView(back, NULL, &g_rtv);
        back->Release();
        if (!g_rtv) return;
    }

    RECT client = {};
    GetClientRect(g_window, &client);
    static LONG fontHeight = 0;
    if (client.bottom < 1) return; // minimised
    static LONG known[4] = {};
    const LONG sizes[4] = { client.right, client.bottom, (LONG)g_width, (LONG)g_height };
    if (memcmp(known, sizes, sizeof(sizes)) != 0) {
        memcpy(known, sizes, sizeof(sizes));
        Log("menu: window %ldx%ld, picture %ldx%ld", sizes[0], sizes[1], sizes[2], sizes[3]);
    }
    if (client.bottom != fontHeight) {
        fontHeight = client.bottom;
        LoadMenuFonts((float)fontHeight);
        ImGui_ImplDX11_InvalidateDeviceObjects(); // uploads the new font texture
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    if (menu) DrawMenu(focused, g_art);
    else ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    DrawHud();
    ImGui::Render();
    FitToPicture(ImGui::GetDrawData());
    if (menu) g_drawn = GetTickCount();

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
    StallPicture();
    if (!(flags & DXGI_PRESENT_TEST)) Draw(sc);
    return g_present(sc, sync, flags);
}

static HRESULT STDMETHODCALLTYPE HookResize(IDXGISwapChain* sc, UINT count, UINT w, UINT h,
                                            DXGI_FORMAT format, UINT flags)
{
    {
        std::lock_guard<std::recursive_mutex> guard(g_lock);
        if (sc == g_swap) ReleaseView();
    }
    const HRESULT hr = g_resize(sc, count, w, h, format, flags);
    Log("ResizeBuffers %ux%u: 0x%08lX", w, h, hr);
    return hr;
}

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