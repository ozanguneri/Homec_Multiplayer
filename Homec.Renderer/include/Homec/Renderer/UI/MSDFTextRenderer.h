#pragma once

#include <d3d11.h>
#include <wincodec.h>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    enum class MSDFTextAlignment
    {
        Left,
        Center,
        Right
    };

    struct MSDFVec2
    {
        float x = 0.0f;
        float y = 0.0f;
    };

    struct MSDFColor
    {
        float r = 1.0f;
        float g = 1.0f;
        float b = 1.0f;
        float a = 1.0f;
    };

    struct MSDFGlyphMetrics
    {
        uint32_t codepoint = 0;
        MSDFVec2 uvMin{};
        MSDFVec2 uvMax{};
        MSDFVec2 bearing{};
        MSDFVec2 size{};
        float advance = 0.0f;
    };

    struct MSDFTextStyle
    {
        MSDFColor fillColor{ 1.0f, 1.0f, 1.0f, 1.0f };
        MSDFColor outlineColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        MSDFColor shadowColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        MSDFVec2 shadowOffset{ 0.0f, 0.0f };
        float weight = 0.0f;
        float outlineThickness = 0.0f;
        float softness = 0.75f;
        float shadowSoftness = 1.75f;
        float lineSpacing = 1.0f;
    };

    struct MSDFTextVertex
    {
        float position[2] = {};
        float texCoord[2] = {};
        float fillColor[4] = {};
        float outlineColor[4] = {};
        float params[4] = {};
    };

    class HOMEC_RENDERER_API MSDFFont
    {
    public:
        MSDFFont() = default;
        MSDFFont(const MSDFFont&) = delete;
        MSDFFont& operator=(const MSDFFont&) = delete;
        ~MSDFFont();

        bool Load(ID3D11Device* device,
                  IWICImagingFactory* wicFactory,
                  const std::wstring& metricsPath,
                  const std::wstring& atlasPath = L"");
        void Shutdown();

        const MSDFGlyphMetrics* FindGlyph(uint32_t codepoint) const;
        float GetKerning(uint32_t left, uint32_t right) const;

        float GetLineHeight() const { return m_LineHeight; }
        float GetBaseLine() const { return m_BaseLine; }
        float GetDesignSize() const;
        float GetDistanceRange() const { return m_DistanceRange; }
        MSDFVec2 GetAtlasSize() const { return { m_AtlasWidth, m_AtlasHeight }; }
        ID3D11ShaderResourceView* GetAtlasSRV() const { return m_AtlasSRV; }
        bool IsLoaded() const { return m_AtlasSRV != nullptr && !m_Glyphs.empty(); }

    private:
        bool LoadMetricsFromJson(const std::wstring& metricsPath, std::wstring& resolvedAtlasPath);
        bool LoadMetricsFromXml(const std::wstring& metricsPath, std::wstring& resolvedAtlasPath);
        bool LoadAtlasTexture(ID3D11Device* device, IWICImagingFactory* wicFactory, const std::wstring& atlasPath);
        void ClearAtlas();

        std::wstring m_MetricsPath;
        std::unordered_map<uint32_t, MSDFGlyphMetrics> m_Glyphs;
        std::unordered_map<uint64_t, float> m_KerningPairs;
        float m_LineHeight = 0.0f;
        float m_BaseLine = 0.0f;
        float m_DesignSize = 32.0f;
        float m_DistanceRange = 4.0f;
        float m_AtlasWidth = 1.0f;
        float m_AtlasHeight = 1.0f;
        ID3D11ShaderResourceView* m_AtlasSRV = nullptr;
    };

    class HOMEC_RENDERER_API MSDFTextRenderer
    {
    public:
        MSDFTextRenderer() = default;
        MSDFTextRenderer(const MSDFTextRenderer&) = delete;
        MSDFTextRenderer& operator=(const MSDFTextRenderer&) = delete;
        ~MSDFTextRenderer();

        bool Initialize(ID3D11Device* device,
                        ID3D11DeviceContext* context,
                        ID3D11RenderTargetView* renderTargetView,
                        IWICImagingFactory* wicFactory);
        void Shutdown();

        bool LoadFont(const std::string& fontId,
                      const std::wstring& metricsPath,
                      const std::wstring& atlasPath = L"");
        bool SetActiveFont(const std::string& fontId);
        bool HasActiveFont() const { return m_ActiveFont != nullptr; }

        void BeginFrame(float viewportWidth, float viewportHeight);
        void DrawText(const std::wstring& text, float x, float y, float scale);
        void DrawText(const std::wstring& text,
                      float x,
                      float y,
                      float scale,
                      const MSDFTextStyle& style,
                      MSDFTextAlignment alignment = MSDFTextAlignment::Left);
        void DrawText(const std::string& fontId,
                      const std::wstring& text,
                      float x,
                      float y,
                      float scale,
                      const MSDFTextStyle& style,
                      MSDFTextAlignment alignment = MSDFTextAlignment::Left);

        float MeasureTextWidth(const std::wstring& text, float scale) const;
        float MeasureTextWidth(const std::string& fontId, const std::wstring& text, float scale) const;

        bool HasPendingText() const { return !m_Vertices.empty(); }
        void Flush();

        const MSDFFont* GetActiveFont() const { return m_ActiveFont; }

    private:
        struct BatchRange
        {
            MSDFFont* font = nullptr;
            UINT startVertex = 0;
            UINT vertexCount = 0;
        };

        void QueueText(MSDFFont* font,
                       const std::wstring& text,
                       float x,
                       float y,
                       float scale,
                       const MSDFTextStyle& style,
                       MSDFTextAlignment alignment);
        float MeasureTextLine(const MSDFFont& font, const std::wstring& line, float scale) const;
        void QueueGlyphQuad(const MSDFGlyphMetrics& glyph,
                            float penX,
                            float penY,
                            float scale,
                            const MSDFTextStyle& style,
                            const MSDFColor& fillColor,
                            const MSDFColor& outlineColor);
        void AppendBatch(MSDFFont* font, UINT vertexCount);
        void EnsureVertexCapacity(size_t vertexCount);
        MSDFFont* ResolveFont(const std::string& fontId);
        const MSDFFont* ResolveFont(const std::string& fontId) const;

        ID3D11Device* m_Device = nullptr;
        ID3D11DeviceContext* m_Context = nullptr;
        ID3D11RenderTargetView* m_RenderTargetView = nullptr;
        IWICImagingFactory* m_WICFactory = nullptr;
        ID3D11VertexShader* m_VertexShader = nullptr;
        ID3D11PixelShader* m_PixelShader = nullptr;
        ID3D11InputLayout* m_InputLayout = nullptr;
        ID3D11Buffer* m_VertexBuffer = nullptr;
        ID3D11Buffer* m_FrameBuffer = nullptr;
        ID3D11BlendState* m_BlendState = nullptr;
        ID3D11RasterizerState* m_RasterizerState = nullptr;
        ID3D11DepthStencilState* m_DepthStencilState = nullptr;
        ID3D11SamplerState* m_SamplerState = nullptr;

        std::unordered_map<std::string, std::unique_ptr<MSDFFont>> m_Fonts;
        MSDFFont* m_ActiveFont = nullptr;
        std::vector<MSDFTextVertex> m_Vertices;
        std::vector<BatchRange> m_Batches;
        size_t m_VertexCapacity = 0;
        float m_ViewportWidth = 1.0f;
        float m_ViewportHeight = 1.0f;
    };
}
