#include "Homec/Renderer/UI/UIRenderer.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <string>
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

using namespace Homec::Renderer;

namespace
{
    constexpr const wchar_t* kUIFontFamily = L"Consolas";

    inline float SnapToPixel(float value)
    {
        return std::roundf(value);
    }

    inline float SnapFontSize(float value)
    {
        const float safeValue = std::isfinite(value) ? value : 16.0f;
        return std::clamp(safeValue, 8.0f, 96.0f);
    }
}

UIRenderer::~UIRenderer() { Shutdown(); }

void UIRenderer::Shutdown()
{
    if (m_D2DRenderTarget && m_D2DDrawActive)
    {
        m_D2DRenderTarget->EndDraw();
        m_D2DDrawActive = false;
    }
    m_MSDFText.Shutdown();
    if (m_LoadingBgBitmap)   { m_LoadingBgBitmap->Release();   m_LoadingBgBitmap = nullptr; }
    if (m_WICFactory)        { m_WICFactory->Release();        m_WICFactory = nullptr; }
    if (m_TextRenderingParams) { m_TextRenderingParams->Release(); m_TextRenderingParams = nullptr; }
    if (m_DefaultTextFormat) { m_DefaultTextFormat->Release(); m_DefaultTextFormat = nullptr; }
    if (m_DWriteFactory)     { m_DWriteFactory->Release();     m_DWriteFactory = nullptr; }
    if (m_D2DRenderTarget)   { m_D2DRenderTarget->Release();   m_D2DRenderTarget = nullptr; }
    if (m_D2DFactory)        { m_D2DFactory->Release();        m_D2DFactory = nullptr; }
}

bool UIRenderer::Initialize(IDXGISwapChain* swapChain,
    ID3D11Device* device,
    ID3D11DeviceContext* context,
    ID3D11RenderTargetView* renderTargetView)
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

    m_D2DRenderTarget->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // ClearType, küçük UI yazılarını GRAYSCALE'e göre çok daha keskin gösterir.
    m_D2DRenderTarget->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);

    // Sistem varsayilan rendering params'i baz al, sadece pixel geometry'yi
    // monitor icin sorgula. Boylece monitorun kendi gamma/contrast degerleri
    // korunur ve yazi flu gorunmez.
    IDWriteRenderingParams* defaultParams = nullptr;
    hr = m_DWriteFactory->CreateRenderingParams(&defaultParams);
    if (SUCCEEDED(hr) && defaultParams)
    {
        hr = m_DWriteFactory->CreateCustomRenderingParams(
            defaultParams->GetGamma(),
            defaultParams->GetEnhancedContrast(),
            defaultParams->GetClearTypeLevel(),
            defaultParams->GetPixelGeometry(),
            DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
            &m_TextRenderingParams);
        defaultParams->Release();
    }
    if (SUCCEEDED(hr) && m_TextRenderingParams)
        m_D2DRenderTarget->SetTextRenderingParams(m_TextRenderingParams);

    hr = m_DWriteFactory->CreateTextFormat(
        kUIFontFamily, nullptr,
        DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        16.0f, L"tr-TR",
        &m_DefaultTextFormat);
    if (SUCCEEDED(hr) && m_DefaultTextFormat)
    {
        m_DefaultTextFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        m_DefaultTextFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        m_DefaultTextFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    }

    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&m_WICFactory));

    if (m_WICFactory && device && context && renderTargetView)
    {
        if (!m_MSDFText.Initialize(device, context, renderTargetView, m_WICFactory))
            OutputDebugStringA("[UI] MSDF text renderer hazir degil, DWrite fallback kullanilacak.\n");
    }

    return SUCCEEDED(hr);
}

void UIRenderer::BeginDraw()
{
    EnsureD2DDrawActive();

    if (m_D2DRenderTarget)
    {
        const D2D1_SIZE_F size = m_D2DRenderTarget->GetSize();
        m_MSDFText.BeginFrame(size.width, size.height);
    }
}

void UIRenderer::EndDraw()
{
    FlushPendingMSDFText(false);

    if (m_D2DRenderTarget && m_D2DDrawActive)
    {
        m_D2DRenderTarget->EndDraw();
        m_D2DDrawActive = false;
    }
}

void UIRenderer::DrawText(const std::wstring& text, float x, float y,
    float fontSize, float r, float g, float b, float a)
{
    if (m_MSDFText.HasActiveFont() && !text.empty())
    {
        const MSDFFont* activeFont = m_MSDFText.GetActiveFont();
        const float snappedX = SnapToPixel(x);
        const float snappedY = SnapToPixel(y);
        const float snappedFontSize = SnapFontSize(fontSize);
        const float designSize = activeFont
            ? (std::max)(activeFont->GetDesignSize(), 1.0f)
            : 16.0f;

        MSDFTextStyle style;
        style.fillColor = { r, g, b, a };
        DrawTextMSDF(text, snappedX, snappedY, snappedFontSize / designSize, style);
        return;
    }

    if (!m_D2DRenderTarget || !m_DWriteFactory || text.empty()) return;

    const float snappedX = SnapToPixel(x);
    const float snappedY = SnapToPixel(y);
    const float snappedFontSize = SnapFontSize(fontSize);

    IDWriteTextFormat* fmt = nullptr;
    const HRESULT hr = m_DWriteFactory->CreateTextFormat(
        kUIFontFamily, nullptr,
        DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        snappedFontSize, L"tr-TR", &fmt);
    if (FAILED(hr) || !fmt) return;

    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);

    ID2D1SolidColorBrush* brush = nullptr;
    m_D2DRenderTarget->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush);
    if (!brush) { fmt->Release(); return; }

    D2D1_RECT_F rect = {
        snappedX,
        snappedY,
        snappedX + 4096.0f,
        snappedY + snappedFontSize * 1.6f + 4.0f
    };
    m_D2DRenderTarget->DrawText(text.c_str(), static_cast<UINT32>(text.length()),
        fmt, rect, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP, DWRITE_MEASURING_MODE_NATURAL);

    brush->Release();
    fmt->Release();
}

void UIRenderer::DrawTextMSDF(const std::wstring& text,
    float x, float y, float scale,
    const MSDFTextStyle& style,
    MSDFTextAlignment alignment)
{
    if (!m_MSDFText.HasActiveFont() || text.empty() || scale <= 0.0f)
        return;

    m_MSDFText.DrawText(text, SnapToPixel(x), SnapToPixel(y), scale, style, alignment);
}

void UIRenderer::DrawRect(float x, float y, float w, float h,
    float r, float g, float b, float a)
{
    FlushPendingMSDFText(true);
    if (!m_D2DRenderTarget) return;
    ID2D1SolidColorBrush* brush = nullptr;
    m_D2DRenderTarget->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush);
    if (!brush) return;
    // 1px stroke + .5 piksel offset, kenari tam piksele oturtur (keskin cerceve).
    const float sx = SnapToPixel(x) + 0.5f;
    const float sy = SnapToPixel(y) + 0.5f;
    const float sr = SnapToPixel(x + w) - 0.5f;
    const float sb = SnapToPixel(y + h) - 0.5f;
    m_D2DRenderTarget->DrawRectangle(D2D1::RectF(sx, sy, sr, sb), brush, 1.0f);
    brush->Release();
}

void UIRenderer::DrawFilledRect(float x, float y, float w, float h,
    float r, float g, float b, float a)
{
    FlushPendingMSDFText(true);
    if (!m_D2DRenderTarget) return;
    ID2D1SolidColorBrush* brush = nullptr;
    m_D2DRenderTarget->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush);
    if (!brush) return;
    const float sx = SnapToPixel(x);
    const float sy = SnapToPixel(y);
    const float sr = SnapToPixel(x + w);
    const float sb = SnapToPixel(y + h);
    m_D2DRenderTarget->FillRectangle(D2D1::RectF(sx, sy, sr, sb), brush);
    brush->Release();
}

void UIRenderer::DrawLine(float x1, float y1, float x2, float y2,
    float r, float g, float b, float a, float thickness)
{
    FlushPendingMSDFText(true);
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
    FlushPendingMSDFText(true);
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
    FlushPendingMSDFText(true);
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
    FlushPendingMSDFText(true);
    if (!m_D2DRenderTarget || !m_LoadingBgBitmap) return;
    // Sub-pixel offset bilinear filter ile bulanikliga yol acar; tam piksele yasla.
    const float sx = SnapToPixel(x);
    const float sy = SnapToPixel(y);
    const float sw = SnapToPixel(x + w) - sx;
    const float sh = SnapToPixel(y + h) - sy;
    D2D1_RECT_F rect = D2D1::RectF(sx, sy, sx + sw, sy + sh);
    m_D2DRenderTarget->DrawBitmap(m_LoadingBgBitmap, rect, opacity,
        D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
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
    FlushPendingMSDFText(true);
    if (!m_D2DRenderTarget || !bitmap) return;
    // Pikselle hizalanmis hedef dikdortgen + lineer filtre ile keskin sonuc.
    const float sx = SnapToPixel(x);
    const float sy = SnapToPixel(y);
    const float sw = SnapToPixel(x + w) - sx;
    const float sh = SnapToPixel(y + h) - sy;
    D2D1_RECT_F rect = D2D1::RectF(sx, sy, sx + sw, sy + sh);
    m_D2DRenderTarget->DrawBitmap(bitmap, rect, opacity,
        D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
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

bool UIRenderer::LoadMSDFFont(const std::string& fontId,
    const std::wstring& metricsPath,
    const std::wstring& atlasPath)
{
    return m_MSDFText.LoadFont(fontId, metricsPath, atlasPath);
}

bool UIRenderer::SetActiveMSDFFont(const std::string& fontId)
{
    return m_MSDFText.SetActiveFont(fontId);
}

void UIRenderer::EnsureD2DDrawActive()
{
    if (!m_D2DRenderTarget || m_D2DDrawActive)
        return;

    m_D2DRenderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    m_D2DRenderTarget->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    m_D2DRenderTarget->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    if (m_TextRenderingParams)
        m_D2DRenderTarget->SetTextRenderingParams(m_TextRenderingParams);
    m_D2DRenderTarget->BeginDraw();
    m_D2DDrawActive = true;
}

void UIRenderer::FlushPendingMSDFText(bool resumeD2D)
{
    if (!m_MSDFText.HasPendingText())
        return;

    if (m_D2DRenderTarget && m_D2DDrawActive)
    {
        m_D2DRenderTarget->EndDraw();
        m_D2DDrawActive = false;
    }

    m_MSDFText.Flush();

    if (resumeD2D)
        EnsureD2DDrawActive();
}
