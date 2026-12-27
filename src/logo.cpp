// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#include <windows.h>
#include <d3d11.h>
#include <wincodec.h>
#include <vector>
#include "logo.h"
#include "menu_art.h" // made from assets/ by CMake

void Log(const char* fmt, ...); // main.cpp

// Close to the drawn size, because there are no mipmaps.
static const UINT HEADER_SIDE = 256;
static const UINT MARK_SIDE = 96;

static HRESULT Decode(IWICImagingFactory* factory, const BYTE* file, UINT size,
                      UINT maxSide, std::vector<BYTE>& pixels, UINT& w, UINT& h)
{
    IWICStream* stream = NULL;
    IWICBitmapDecoder* decoder = NULL;
    IWICBitmapFrameDecode* frame = NULL;
    IWICFormatConverter* converter = NULL;
    IWICBitmapScaler* scaler = NULL;
    HRESULT hr = factory->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromMemory((BYTE*)file, size);
    if (SUCCEEDED(hr)) hr = factory->CreateDecoderFromStream(stream, NULL, WICDecodeMetadataCacheOnDemand, &decoder);
    if (SUCCEEDED(hr)) hr = decoder->GetFrame(0, &frame);
    if (SUCCEEDED(hr)) hr = frame->GetSize(&w, &h);
    if (SUCCEEDED(hr) && (!w || !h)) hr = E_FAIL;
    if (SUCCEEDED(hr)) hr = factory->CreateBitmapScaler(&scaler);
    if (SUCCEEDED(hr)) {
        const UINT side = w > h ? w : h;
        if (side > maxSide) {
            w = w * maxSide / side; if (!w) w = 1;
            h = h * maxSide / side; if (!h) h = 1;
        }
        hr = scaler->Initialize(frame, w, h, WICBitmapInterpolationModeFant);
    }
    // Convert last: the scaler may return another format, such as BGRA.
    if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr)) hr = converter->Initialize(scaler, GUID_WICPixelFormat32bppRGBA,
        WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr)) {
        pixels.resize((size_t)w * h * 4);
        hr = converter->CopyPixels(NULL, w * 4, (UINT)pixels.size(), pixels.data());
    }
    if (converter) converter->Release();
    if (scaler) scaler->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (stream) stream->Release();
    return hr;
}

static HRESULT Upload(ID3D11Device* device, const std::vector<BYTE>& pixels, UINT w, UINT h,
                      ID3D11ShaderResourceView** view)
{
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data = { pixels.data(), w * 4, 0 };
    ID3D11Texture2D* texture = NULL;
    HRESULT hr = device->CreateTexture2D(&desc, &data, &texture);
    if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(texture, NULL, view);
    if (texture) texture->Release();
    return hr;
}

static MenuPicture Load(ID3D11Device* device, IWICImagingFactory* factory, const char* name,
                        const unsigned char* file, size_t size, UINT maxSide)
{
    MenuPicture picture = { 0, 1.0f };
    if (size < 2) return picture; // this build has no such picture
    std::vector<BYTE> pixels;
    UINT w = 0, h = 0;
    ID3D11ShaderResourceView* view = NULL;
    HRESULT hr = Decode(factory, file, (UINT)size, maxSide, pixels, w, h);
    if (SUCCEEDED(hr)) hr = Upload(device, pixels, w, h, &view);
    if (FAILED(hr)) {
        Log("picture %s: failed, 0x%08lX", name, hr);
        return picture;
    }
    picture.texture = (ImTextureID)(size_t)view;
    picture.aspect = (float)w / h;
    return picture;
}

MenuArt LoadMenuArt(ID3D11Device* device)
{
    MenuArt art = {};
    const HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED); // may already be set up
    IWICImagingFactory* factory = NULL;
    const HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                        IID_IWICImagingFactory, (void**)&factory);
    if (SUCCEEDED(hr)) {
        art.header   = Load(device, factory, "logo", ART_LOGO, sizeof(ART_LOGO), HEADER_SIDE);
        art.marks[0] = Load(device, factory, "mark_fleur", ART_MARK_FLEUR, sizeof(ART_MARK_FLEUR), MARK_SIDE);
        art.marks[1] = Load(device, factory, "mark_st", ART_MARK_ST, sizeof(ART_MARK_ST), MARK_SIDE);
        factory->Release();
    } else {
        Log("pictures: Windows image reader failed, 0x%08lX", hr);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return art;
}
