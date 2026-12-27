// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <d3d11.h>
#include <stdio.h>
#include <string.h>
#include "game_art.h"
#include "packfile.h"

void Log(const char* fmt, ...); // main.cpp

static Picture g_crest, g_marks[2];

static bool LoadArchive(Bytes& archive)
{
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(NULL, path, MAX_PATH);
    wchar_t* name = length && length < MAX_PATH ? wcsrchr(path, L'\\') : NULL;
    if (!name || wcscpy_s(name + 1, MAX_PATH - (name + 1 - path),
                          L"packfiles\\pc\\cache\\misc.vpp_pc") != 0) return false;
    FILE* f = _wfopen(path, L"rb");
    if (!f) return false;
    bool ok = false;
    if (fseek(f, 0, SEEK_END) == 0) {
        const long size = ftell(f);
        if (size > 0 && size <= 64 << 20 && fseek(f, 0, SEEK_SET) == 0) { // 10 MB in the Steam version
            archive.resize(size);
            ok = fread(archive.data(), 1, archive.size(), f) == archive.size();
        }
    }
    fclose(f);
    return ok;
}

static void Cut(const Picture& from, unsigned x, unsigned y, unsigned w, unsigned h, Picture& to)
{
    to.width = w;
    to.height = h;
    to.pixels.resize((size_t)w * h * 4);
    for (unsigned row = 0; row < h; ++row)
        memcpy(&to.pixels[(size_t)row * w * 4], &from.pixels[((size_t)(y + row) * from.width + x) * 4],
               (size_t)w * 4);
}

void ReadGameArt()
{
    Bytes archive;
    Picture sheet;
    if (!LoadArchive(archive)) {
        Log("pictures: misc.vpp_pc not found or not readable, using plain ones");
        return;
    }
    // The size check catches archives changed by other mods.
    if (ReadPicture(archive, "ui_mainmenu", "ui_bms_mainmenu.tga", sheet)
        && sheet.width == 1280 && sheet.height == 768)
        Cut(sheet, 750, 309, 312, 258, g_crest);
    if (ReadPicture(archive, "interface-backend", "ui_bms_02.tga", sheet)
        && sheet.width == 896 && sheet.height == 512) {
        Cut(sheet, 95, 282, 39, 37, g_marks[0]); // fleur-de-lis
        Cut(sheet, 53, 320, 47, 37, g_marks[1]); // "St"
    }
    Log("pictures: crest %s, pattern %s", g_crest.width ? "read" : "not found",
        g_marks[0].width ? "read" : "not found");
}

// Half the size, colours weighted by alpha so that no dark edge appears.
static Picture Halve(const Picture& p)
{
    Picture half;
    half.width = p.width / 2;
    half.height = p.height / 2;
    half.pixels.resize((size_t)half.width * half.height * 4);
    for (unsigned y = 0; y < half.height; ++y)
        for (unsigned x = 0; x < half.width; ++x) {
            unsigned sum[4] = {};
            for (int k = 0; k < 4; ++k) {
                const unsigned char* c =
                    &p.pixels[((size_t)(y * 2 + k / 2) * p.width + x * 2 + k % 2) * 4];
                for (int i = 0; i < 3; ++i) sum[i] += c[i] * c[3];
                sum[3] += c[3];
            }
            unsigned char* d = &half.pixels[((size_t)y * half.width + x) * 4];
            for (int i = 0; i < 3 && sum[3]; ++i) d[i] = (unsigned char)(sum[i] / sum[3]);
            d[3] = (unsigned char)(sum[3] / 4);
        }
    return half;
}

static MenuPicture Upload(ID3D11Device* device, const Picture& p)
{
    MenuPicture picture = { 0, 1.0f };
    if (p.pixels.empty()) return picture;
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = p.width;
    desc.Height = p.height;
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data = { p.pixels.data(), p.width * 4, 0 };
    ID3D11Texture2D* texture = NULL;
    ID3D11ShaderResourceView* view = NULL;
    HRESULT hr = device->CreateTexture2D(&desc, &data, &texture);
    if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(texture, NULL, &view);
    if (texture) texture->Release();
    if (FAILED(hr)) {
        Log("pictures: no texture, 0x%08lX", hr);
        return picture;
    }
    picture.texture = (ImTextureID)(size_t)view;
    picture.aspect = (float)p.width / p.height;
    return picture;
}

MenuArt CreateGameArt(ID3D11Device* device, unsigned screenHeight)
{
    MenuArt art = {};
    // Close to the drawn size, because there are no mipmaps.
    const bool halve = screenHeight <= 1200 && g_crest.width;
    art.header = Upload(device, halve ? Halve(g_crest) : g_crest);
    for (int i = 0; i < 2; ++i) art.marks[i] = Upload(device, g_marks[i]);
    return art;
}
