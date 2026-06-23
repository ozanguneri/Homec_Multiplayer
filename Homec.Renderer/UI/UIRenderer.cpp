#include "Homec/Renderer/UI/UIRenderer.h"
#include <Windows.h>
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

using namespace Homec::Renderer;

UIRenderer::~UIRenderer() { Shutdown(); }

void UIRenderer::Shutdown()
{
    if (m_LoadingBgBitmap)   { m_LoadingBgBitmap->Release();   m_LoadingBgBitmap = nullptr; }
    if (m_WICFactory)        { m_WICFactory->Release();        m_WICFactory = nullptr; }
    if (m_DefaultTextFormat) { m_DefaultTextFormat->Release(); m_DefaultTextFormat = nullptr; }
    if (m_DWriteFactory)     { m_DWriteFactory->Release();     m_DWriteFactory = nullptr; }
    if (m_D2DRenderTarget)   { m_D2DRenderTarget->Release();   m_D2DRenderTarget = nullptr; }
    if (m_D2DFactory)        { m_D2DFactory->Release();        m_D2DFactory = nullptr; }
}

bool UIRenderer::Initialize(IDXGISwapChain* swapChain)
{
    if (!swapChain) return false;

    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &m_D2DFactory);
    if (FAILED(hr)) { OutputDebugStringA("[UI] D2D Factory olusturulamadi!\n"); return false; }

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
        __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(&m_DWriteFactory));
    if (FAILED(hr)) { OutputDebugStringA("[UI] DWrite factory olusturulamadi!\n"); return false; }

    IDXGISurface* surface = nullptr;
    hr = swapChain->GetBuffer(0, __uuidof(IDXGISurface), (void**)&surface);
    if (FAILED(hr)) { OutputDebugStringA("[UI] DXGI surface alinamadi!\n"); return false; }

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);

    hr = m_D2DFactory->CreateDxgiSurfaceRenderTarget(surface, &rtProps, &m_D2DRenderTarget);
    surface->Release();
    if (FAILED(hr)) { OutputDebugStringA("[UI] RenderTarget olusturulamadi!\n"); return false; }

    hr = m_DWriteFactory->CreateTextFormat(
        L"Consolas", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        16.0f, L"tr-TR",
        &m_DefaultTextFormat);

    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&m_WICFactory));

    return SUCCEEDED(hr);
}

void UIRenderer::BeginDraw()
{
    if (m_D2DRenderTarget) m_D2DRenderTarget->BeginDraw();
}

void UIRenderer::EndDraw()
{
    if (m_D2DRenderTarget) m_D2DRenderTarget->EndDraw();
}

void UIRenderer::DrawText(const std::wstring& text, float x, float y,
    float fontSize, float r, float g, float b, float a)
{
    if (!m_D2DRenderTarget || !m_DWriteFactory) return;

    IDWriteTextFormat* fmt = nullptr;
    m_DWriteFactory->CreateTextFormat(
        L"Consolas", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        fontSize, L"tr-TR", &fmt);
    if (!fmt) return;

    ID2D1SolidColorBrush* brush = nullptr;
    m_D2DRenderTarget->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush);
    if (!brush) { fmt->Release(); return; }

    D2D1_RECT_F rect = { x, y, x + 800.0f, y + fontSize + 4.0f };
    m_D2DRenderTarget->DrawText(text.c_str(), static_cast<UINT32>(text.length()),
        fmt, rect, brush);

    brush->Release();
    fmt->Release();
}

void UIRenderer::DrawRect(float x, float y, float w, float h,
    float r, float g, float b, float a)
{
    if (!m_D2DRenderTarget) return;
    ID2D1SolidColorBrush* brush = nullptr;
    m_D2DRenderTarget->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush);
    if (!brush) return;
    m_D2DRenderTarget->DrawRectangle(D2D1::RectF(x, y, x + w, y + h), brush, 2.0f);
    brush->Release();
}

void UIRenderer::DrawFilledRect(float x, float y, float w, float h,
    float r, float g, float b, float a)
{
    if (!m_D2DRenderTarget) return;
    ID2D1SolidColorBrush* brush = nullptr;
    m_D2DRenderTarget->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush);
    if (!brush) return;
    m_D2DRenderTarget->FillRectangle(D2D1::RectF(x, y, x + w, y + h), brush);
    brush->Release();
}

void UIRenderer::DrawLine(float x1, float y1, float x2, float y2,
    float r, float g, float b, float a, float thickness)
{
    if (!m_D2DRenderTarget) return;
    ID2D1SolidColorBrush* brush = nullptr;
    m_D2DRenderTarget->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush);
    if (!brush) return;
    m_D2DRenderTarget->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), brush, thickness);
    brush->Release();
}

void UIRenderer::DrawEllipse(float cx, float cy, float rx, float ry,
    float r, float g, float b, float a, float thickness)
{
    if (!m_D2DRenderTarget) return;
    ID2D1SolidColorBrush* brush = nullptr;
    m_D2DRenderTarget->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush);
    if (!brush) return;
    m_D2DRenderTarget->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), brush, thickness);
    brush->Release();
}

void UIRenderer::DrawFilledEllipse(float cx, float cy, float rx, float ry,
    float r, float g, float b, float a)
{
    if (!m_D2DRenderTarget) return;
    ID2D1SolidColorBrush* brush = nullptr;
    m_D2DRenderTarget->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush);
    if (!brush) return;
    m_D2DRenderTarget->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), brush);
    brush->Release();
}

bool UIRenderer::LoadLoadingBackground(const std::wstring& filePath)
{
    ClearLoadingBackground();
    if (!m_D2DRenderTarget || !m_WICFactory) return false;

    IWICBitmapDecoder* decoder = nullptr;
    HRESULT hr = m_WICFactory->CreateDecoderFromFilename(
        filePath.c_str(), nullptr,
        GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr)) return false;

    IWICBitmapFrameDecode* frame = nullptr;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr)) { decoder->Release(); return false; }

    IWICFormatConverter* converter = nullptr;
    hr = m_WICFactory->CreateFormatConverter(&converter);
    if (FAILED(hr)) { frame->Release(); decoder->Release(); return false; }

    hr = converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone, nullptr, 0.0f, WICBitmapPaletteTypeMedianCut);
    if (SUCCEEDED(hr))
        hr = m_D2DRenderTarget->CreateBitmapFromWicBitmap(converter, nullptr, &m_LoadingBgBitmap);

    converter->Release();
    frame->Release();
    decoder->Release();
    return SUCCEEDED(hr) && m_LoadingBgBitmap != nullptr;
}

void UIRenderer::DrawLoadingBackground(float x, float y, float w, float h, float opacity)
{
    if (!m_D2DRenderTarget || !m_LoadingBgBitmap) return;
    D2D1_RECT_F rect = D2D1::RectF(x, y, x + w, y + h);
    m_D2DRenderTarget->DrawBitmap(m_LoadingBgBitmap, rect, opacity);
}

void UIRenderer::ClearLoadingBackground()
{
    if (m_LoadingBgBitmap) { m_LoadingBgBitmap->Release(); m_LoadingBgBitmap = nullptr; }
}

ID2D1Bitmap* UIRenderer::LoadBitmap(const std::wstring& filePath)
{
    if (!m_D2DRenderTarget || !m_WICFactory) return nullptr;

    IWICBitmapDecoder* decoder = nullptr;
    HRESULT hr = m_WICFactory->CreateDecoderFromFilename(
        filePath.c_str(), nullptr,
        GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr)) return nullptr;

    IWICBitmapFrameDecode* frame = nullptr;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr)) { decoder->Release(); return nullptr; }

    IWICFormatConverter* converter = nullptr;
    hr = m_WICFactory->CreateFormatConverter(&converter);
    if (FAILED(hr)) { frame->Release(); decoder->Release(); return nullptr; }

    hr = converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone, nullptr, 0.0f, WICBitmapPaletteTypeMedianCut);

    ID2D1Bitmap* bitmap = nullptr;
    if (SUCCEEDED(hr))
        hr = m_D2DRenderTarget->CreateBitmapFromWicBitmap(converter, nullptr, &bitmap);

    converter->Release();
    frame->Release();
    decoder->Release();
    return SUCCEEDED(hr) ? bitmap : nullptr;
}

void UIRenderer::DrawBitmap(ID2D1Bitmap* bitmap, float x, float y, float w, float h, float opacity)
{
    if (!m_D2DRenderTarget || !bitmap) return;
    D2D1_RECT_F rect = D2D1::RectF(x, y, x + w, y + h);
    m_D2DRenderTarget->DrawBitmap(bitmap, rect, opacity);
}

bool UIRenderer::UpdateLoadingBackgroundFromMemory(const BYTE* bgra, UINT width, UINT height, UINT stride)
{
    if (!m_D2DRenderTarget || !bgra) return false;

    if (m_LoadingBgBitmap)
    {
        D2D1_SIZE_U sz = m_LoadingBgBitmap->GetPixelSize();
        if (sz.width == width && sz.height == height)
        {
            D2D1_RECT_U rect = D2D1::RectU(0, 0, width, height);
            HRESULT hr = m_LoadingBgBitmap->CopyFromMemory(&rect, bgra, stride);
            return SUCCEEDED(hr);
        }
        m_LoadingBgBitmap->Release();
        m_LoadingBgBitmap = nullptr;
    }

    D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));

    HRESULT hr = m_D2DRenderTarget->CreateBitmap(
        D2D1::SizeU(width, height),
        bgra, stride, props,
        &m_LoadingBgBitmap);

    return SUCCEEDED(hr);
}
