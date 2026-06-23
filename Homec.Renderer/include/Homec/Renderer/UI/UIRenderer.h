#pragma once
#include <d3d11.h>
#include <dxgi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <string>
#include "Homec/Renderer/UI/MSDFTextRenderer.h"

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    // Dedicated Direct2D / DirectWrite / WIC overlay subsystem.
    //
    // Owns the D2D factory + DXGI surface render target, the DWrite factory
    // and a default text format, plus a WIC factory used for loading PNG/JPEG
    // bitmaps onto D2D resources. Decoupled from the 3D pipeline.
    //
    // Initialize() needs the swap chain so it can grab buffer 0 as the
    // shared DXGI surface. The swap chain MUST be created with
    // D3D11_CREATE_DEVICE_BGRA_SUPPORT for D2D interop to succeed.
    //
    // The D3D device/context/RTV are also provided so the renderer can batch
    // MSDF text through a custom shader while keeping the existing D2D overlay
    // path for shapes and bitmaps.
    class HOMEC_RENDERER_API UIRenderer
    {
    public:
        UIRenderer() = default;
        ~UIRenderer();

        bool Initialize(IDXGISwapChain* swapChain,
                        ID3D11Device* device,
                        ID3D11DeviceContext* context,
                        ID3D11RenderTargetView* renderTargetView);
        void Shutdown();

        void BeginDraw();
        void EndDraw();

        void DrawText(const std::wstring& text, float x, float y,
            float fontSize, float r, float g, float b, float a = 1.0f);
        void DrawTextMSDF(const std::wstring& text,
            float x, float y, float scale,
            const MSDFTextStyle& style = MSDFTextStyle{},
            MSDFTextAlignment alignment = MSDFTextAlignment::Left);
        void DrawRect(float x, float y, float w, float h,
            float r, float g, float b, float a = 1.0f);
        void DrawFilledRect(float x, float y, float w, float h,
            float r, float g, float b, float a = 1.0f);
        void DrawLine(float x1, float y1, float x2, float y2,
            float r, float g, float b, float a = 1.0f, float thickness = 2.0f);
        void DrawEllipse(float cx, float cy, float rx, float ry,
            float r, float g, float b, float a = 1.0f, float thickness = 2.0f);
        void DrawFilledEllipse(float cx, float cy, float rx, float ry,
            float r, float g, float b, float a = 1.0f);

        // --- Loading screen background (single owned bitmap) ---
        bool LoadLoadingBackground(const std::wstring& filePath);
        bool UpdateLoadingBackgroundFromMemory(const BYTE* bgra, UINT width, UINT height, UINT stride);
        void DrawLoadingBackground(float x, float y, float w, float h, float opacity = 1.0f);
        void ClearLoadingBackground();
        bool HasLoadingBackground() const { return m_LoadingBgBitmap != nullptr; }

        // --- Generic UI bitmap (caller owns returned pointer; release with ->Release()) ---
        ID2D1Bitmap* LoadBitmap(const std::wstring& filePath);
        void DrawBitmap(ID2D1Bitmap* bitmap, float x, float y, float w, float h, float opacity = 1.0f);

        bool LoadMSDFFont(const std::string& fontId,
                          const std::wstring& metricsPath,
                          const std::wstring& atlasPath = L"");
        bool SetActiveMSDFFont(const std::string& fontId);
        bool HasActiveMSDFFont() const { return m_MSDFText.HasActiveFont(); }
        const MSDFFont* GetActiveMSDFFont() const { return m_MSDFText.GetActiveFont(); }

        ID2D1RenderTarget* GetD2DRenderTarget() const { return m_D2DRenderTarget; }

    private:
        void EnsureD2DDrawActive();
        void FlushPendingMSDFText(bool resumeD2D);

        ID2D1Factory*       m_D2DFactory        = nullptr;
        ID2D1RenderTarget*  m_D2DRenderTarget   = nullptr;
        IDWriteFactory*     m_DWriteFactory     = nullptr;
        IDWriteRenderingParams* m_TextRenderingParams = nullptr;
        IDWriteTextFormat*  m_DefaultTextFormat = nullptr;
        IWICImagingFactory* m_WICFactory        = nullptr;
        ID2D1Bitmap*        m_LoadingBgBitmap   = nullptr;
        MSDFTextRenderer    m_MSDFText;
        bool                m_D2DDrawActive     = false;
    };
}
