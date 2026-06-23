#include "Homec/Renderer/UI/MSDFTextRenderer.h"

#include <Windows.h>
#include <d3dcompiler.h>
#include <nlohmann/json.hpp>
#include <pugixml.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

#pragma comment(lib, "d3dcompiler.lib")

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace Homec::Renderer
{
    namespace
    {
        struct MSDFFrameConstants
        {
            float viewportSize[2] = { 1.0f, 1.0f };
            float atlasSize[2] = { 1.0f, 1.0f };
            float distanceRange = 4.0f;
            float padding[3] = {};
        };

        constexpr float kMinimumSoftness = 0.5f;
        constexpr size_t kInitialVertexCapacity = 4096;

        const char* kMSDFShaderHLSL = R"(
cbuffer MSDFFrameCB : register(b0)
{
    float2 gViewportSize;
    float2 gAtlasSize;
    float  gDistanceRange;
    float3 gPadding;
};

struct VSInput
{
    float2 position     : POSITION;
    float2 texCoord     : TEXCOORD0;
    float4 fillColor    : COLOR0;
    float4 outlineColor : COLOR1;
    float4 params       : TEXCOORD1;
};

struct PSInput
{
    float4 position     : SV_POSITION;
    float2 texCoord     : TEXCOORD0;
    float4 fillColor    : COLOR0;
    float4 outlineColor : COLOR1;
    float4 params       : TEXCOORD1;
};

Texture2D gAtlasTexture : register(t0);
SamplerState gAtlasSampler : register(s0);

float Median(float a, float b, float c)
{
    return max(min(a, b), min(max(a, b), c));
}

float ComputeScreenPxRange(float2 texCoord)
{
    float2 unitRange = float2(gDistanceRange / max(gAtlasSize.x, 1.0f),
                              gDistanceRange / max(gAtlasSize.y, 1.0f));
    float2 screenTexSize = 1.0f / max(fwidth(texCoord), float2(1e-6f, 1e-6f));
    return max(0.5f * dot(unitRange, screenTexSize), 1.0f);
}

PSInput VSMain(VSInput input)
{
    PSInput output;
    float2 ndc;
    ndc.x = (input.position.x / max(gViewportSize.x, 1.0f)) * 2.0f - 1.0f;
    ndc.y = 1.0f - (input.position.y / max(gViewportSize.y, 1.0f)) * 2.0f;
    output.position = float4(ndc, 0.0f, 1.0f);
    output.texCoord = input.texCoord;
    output.fillColor = input.fillColor;
    output.outlineColor = input.outlineColor;
    output.params = input.params;
    return output;
}

float4 PSMain(PSInput input) : SV_Target
{
    float3 msdf = gAtlasTexture.Sample(gAtlasSampler, input.texCoord).rgb;
    float signedDistance = Median(msdf.r, msdf.g, msdf.b);
    float screenPxRange = ComputeScreenPxRange(input.texCoord);
    float weight = input.params.x;
    float outlineThickness = max(input.params.y, 0.0f);
    float softness = max(input.params.z, 0.5f);

    float distance = (signedDistance - 0.5f) * screenPxRange + weight;
    float fillAlpha = smoothstep(-softness, softness, distance);
    float outlineAlpha = smoothstep(-softness, softness, distance + outlineThickness);
    float borderAlpha = saturate(outlineAlpha - fillAlpha);

    float4 color = input.fillColor * fillAlpha + input.outlineColor * borderAlpha;
    color.a = saturate(color.a);
    return color;
}
)";

        std::wstring Utf8ToWide(const std::string& value)
        {
            if (value.empty())
                return {};

            const int size = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0);
            if (size <= 0)
                return std::wstring(value.begin(), value.end());

            std::wstring result(size, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), result.data(), size);
            return result;
        }

        std::string LowerAscii(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
                return static_cast<char>(std::tolower(ch));
            });
            return value;
        }

        uint64_t MakeKerningKey(uint32_t left, uint32_t right)
        {
            return (static_cast<uint64_t>(left) << 32ULL) | static_cast<uint64_t>(right);
        }

        float ReadJsonFloat(const json& value, const char* key, float fallback)
        {
            if (!value.contains(key))
                return fallback;

            if (value[key].is_number_float() || value[key].is_number_integer() || value[key].is_number_unsigned())
                return value[key].get<float>();

            return fallback;
        }

        int ReadJsonInt(const json& value, const char* key, int fallback)
        {
            if (!value.contains(key))
                return fallback;

            if (value[key].is_number_integer() || value[key].is_number_unsigned())
                return value[key].get<int>();

            return fallback;
        }

        std::wstring ResolveRelativePath(const std::wstring& anchorPath, const std::wstring& relativePath)
        {
            if (relativePath.empty())
                return {};

            fs::path path(relativePath);
            if (path.is_absolute())
                return path.wstring();

            return (fs::path(anchorPath).parent_path() / path).lexically_normal().wstring();
        }

        float DefaultAdvanceFromFont(const MSDFFont& font)
        {
            const MSDFGlyphMetrics* space = font.FindGlyph(static_cast<uint32_t>(' '));
            if (space && space->advance > 0.0f)
                return space->advance;

            return (std::max)(font.GetDesignSize() * 0.35f, 4.0f);
        }

        size_t NextPowerOfTwo(size_t value)
        {
            size_t result = 1;
            while (result < value)
                result <<= 1U;
            return result;
        }

        void PopulateVertex(MSDFTextVertex& vertex,
                            float x,
                            float y,
                            float u,
                            float v,
                            const MSDFColor& fillColor,
                            const MSDFColor& outlineColor,
                            float weight,
                            float outlineThickness,
                            float softness)
        {
            vertex.position[0] = x;
            vertex.position[1] = y;
            vertex.texCoord[0] = u;
            vertex.texCoord[1] = v;

            vertex.fillColor[0] = fillColor.r;
            vertex.fillColor[1] = fillColor.g;
            vertex.fillColor[2] = fillColor.b;
            vertex.fillColor[3] = fillColor.a;

            vertex.outlineColor[0] = outlineColor.r;
            vertex.outlineColor[1] = outlineColor.g;
            vertex.outlineColor[2] = outlineColor.b;
            vertex.outlineColor[3] = outlineColor.a;

            vertex.params[0] = weight;
            vertex.params[1] = outlineThickness;
            vertex.params[2] = (std::max)(softness, kMinimumSoftness);
            vertex.params[3] = 0.0f;
        }
    }

    MSDFFont::~MSDFFont()
    {
        Shutdown();
    }

    float MSDFFont::GetDesignSize() const
    {
        return m_DesignSize;
    }

    bool MSDFFont::Load(ID3D11Device* device,
                        IWICImagingFactory* wicFactory,
                        const std::wstring& metricsPath,
                        const std::wstring& atlasPath)
    {
        Shutdown();
        if (!device || !wicFactory || metricsPath.empty())
            return false;

        m_MetricsPath = metricsPath;

        std::wstring resolvedAtlasPath = atlasPath;
        std::string extension = LowerAscii(fs::path(metricsPath).extension().string());
        bool metricsLoaded = false;
        if (extension == ".json")
            metricsLoaded = LoadMetricsFromJson(metricsPath, resolvedAtlasPath);
        else if (extension == ".xml" || extension == ".fnt")
            metricsLoaded = LoadMetricsFromXml(metricsPath, resolvedAtlasPath);

        if (!metricsLoaded)
            return false;

        if (resolvedAtlasPath.empty())
            return false;

        if (!LoadAtlasTexture(device, wicFactory, resolvedAtlasPath))
        {
            Shutdown();
            return false;
        }

        if (m_LineHeight <= 0.0f)
            m_LineHeight = (std::max)(m_DesignSize, 16.0f);
        if (m_BaseLine <= 0.0f)
            m_BaseLine = m_LineHeight;
        if (m_DesignSize <= 0.0f)
            m_DesignSize = (std::max)(m_LineHeight, 16.0f);

        return IsLoaded();
    }

    void MSDFFont::Shutdown()
    {
        ClearAtlas();
        m_Glyphs.clear();
        m_KerningPairs.clear();
        m_MetricsPath.clear();
        m_LineHeight = 0.0f;
        m_BaseLine = 0.0f;
        m_DesignSize = 32.0f;
        m_DistanceRange = 4.0f;
        m_AtlasWidth = 1.0f;
        m_AtlasHeight = 1.0f;
    }

    const MSDFGlyphMetrics* MSDFFont::FindGlyph(uint32_t codepoint) const
    {
        auto it = m_Glyphs.find(codepoint);
        if (it != m_Glyphs.end())
            return &it->second;

        it = m_Glyphs.find(static_cast<uint32_t>('?'));
        if (it != m_Glyphs.end())
            return &it->second;

        return nullptr;
    }

    float MSDFFont::GetKerning(uint32_t left, uint32_t right) const
    {
        auto it = m_KerningPairs.find(MakeKerningKey(left, right));
        return it != m_KerningPairs.end() ? it->second : 0.0f;
    }

    bool MSDFFont::LoadMetricsFromJson(const std::wstring& metricsPath, std::wstring& resolvedAtlasPath)
    {
        std::ifstream file{ fs::path(metricsPath) };
        if (!file.is_open())
            return false;

        json root;
        try
        {
            file >> root;
        }
        catch (...)
        {
            return false;
        }

        const json* info = root.contains("info") ? &root["info"] : nullptr;
        const json* common = root.contains("common") ? &root["common"] : nullptr;
        const json* distanceField = root.contains("distanceField") ? &root["distanceField"] : nullptr;

        if (info)
            m_DesignSize = std::abs(ReadJsonFloat(*info, "size", m_DesignSize));

        if (common)
        {
            m_LineHeight = ReadJsonFloat(*common, "lineHeight", m_LineHeight);
            m_BaseLine = ReadJsonFloat(*common, "base", m_BaseLine);
            m_AtlasWidth = ReadJsonFloat(*common, "scaleW", m_AtlasWidth);
            m_AtlasHeight = ReadJsonFloat(*common, "scaleH", m_AtlasHeight);
        }

        if (distanceField)
            m_DistanceRange = ReadJsonFloat(*distanceField, "distanceRange", m_DistanceRange);

        if (resolvedAtlasPath.empty() && root.contains("pages") && root["pages"].is_array() && !root["pages"].empty())
        {
            if (root["pages"][0].is_string())
                resolvedAtlasPath = ResolveRelativePath(metricsPath, Utf8ToWide(root["pages"][0].get<std::string>()));
        }

        if (!root.contains("chars") || !root["chars"].is_array())
            return false;

        for (const auto& entry : root["chars"])
        {
            MSDFGlyphMetrics glyph;
            glyph.codepoint = static_cast<uint32_t>(ReadJsonInt(entry, "id", 0));
            const float x = ReadJsonFloat(entry, "x", 0.0f);
            const float y = ReadJsonFloat(entry, "y", 0.0f);
            const float width = ReadJsonFloat(entry, "width", 0.0f);
            const float height = ReadJsonFloat(entry, "height", 0.0f);
            glyph.bearing.x = ReadJsonFloat(entry, "xoffset", 0.0f);
            glyph.bearing.y = ReadJsonFloat(entry, "yoffset", 0.0f);
            glyph.advance = ReadJsonFloat(entry, "xadvance", width);
            glyph.size = { width, height };
            glyph.uvMin = { x / (std::max)(m_AtlasWidth, 1.0f), y / (std::max)(m_AtlasHeight, 1.0f) };
            glyph.uvMax = { (x + width) / (std::max)(m_AtlasWidth, 1.0f), (y + height) / (std::max)(m_AtlasHeight, 1.0f) };
            m_Glyphs[glyph.codepoint] = glyph;
        }

        if (root.contains("kernings") && root["kernings"].is_array())
        {
            for (const auto& entry : root["kernings"])
            {
                const uint32_t first = static_cast<uint32_t>(ReadJsonInt(entry, "first", 0));
                const uint32_t second = static_cast<uint32_t>(ReadJsonInt(entry, "second", 0));
                const float amount = ReadJsonFloat(entry, "amount", 0.0f);
                if (first != 0 || second != 0)
                    m_KerningPairs[MakeKerningKey(first, second)] = amount;
            }
        }

        return !m_Glyphs.empty();
    }

    bool MSDFFont::LoadMetricsFromXml(const std::wstring& metricsPath, std::wstring& resolvedAtlasPath)
    {
        pugi::xml_document doc;
        pugi::xml_parse_result parseResult = doc.load_file(metricsPath.c_str());
        if (!parseResult)
            return false;

        pugi::xml_node fontNode = doc.child("font");
        if (!fontNode)
            return false;

        pugi::xml_node infoNode = fontNode.child("info");
        pugi::xml_node commonNode = fontNode.child("common");
        pugi::xml_node distanceFieldNode = fontNode.child("distanceField");
        pugi::xml_node pagesNode = fontNode.child("pages");
        pugi::xml_node charsNode = fontNode.child("chars");

        if (infoNode)
            m_DesignSize = std::abs(infoNode.attribute("size").as_float(m_DesignSize));

        if (commonNode)
        {
            m_LineHeight = commonNode.attribute("lineHeight").as_float(m_LineHeight);
            m_BaseLine = commonNode.attribute("base").as_float(m_BaseLine);
            m_AtlasWidth = commonNode.attribute("scaleW").as_float(m_AtlasWidth);
            m_AtlasHeight = commonNode.attribute("scaleH").as_float(m_AtlasHeight);
        }

        if (distanceFieldNode)
            m_DistanceRange = distanceFieldNode.attribute("distanceRange").as_float(m_DistanceRange);

        if (resolvedAtlasPath.empty())
        {
            pugi::xml_node pageNode = pagesNode.child("page");
            if (pageNode)
                resolvedAtlasPath = ResolveRelativePath(metricsPath, Utf8ToWide(pageNode.attribute("file").as_string()));
        }

        for (pugi::xml_node charNode = charsNode.child("char"); charNode; charNode = charNode.next_sibling("char"))
        {
            MSDFGlyphMetrics glyph;
            glyph.codepoint = static_cast<uint32_t>(charNode.attribute("id").as_uint());
            const float x = charNode.attribute("x").as_float();
            const float y = charNode.attribute("y").as_float();
            const float width = charNode.attribute("width").as_float();
            const float height = charNode.attribute("height").as_float();
            glyph.bearing.x = charNode.attribute("xoffset").as_float();
            glyph.bearing.y = charNode.attribute("yoffset").as_float();
            glyph.advance = charNode.attribute("xadvance").as_float(width);
            glyph.size = { width, height };
            glyph.uvMin = { x / (std::max)(m_AtlasWidth, 1.0f), y / (std::max)(m_AtlasHeight, 1.0f) };
            glyph.uvMax = { (x + width) / (std::max)(m_AtlasWidth, 1.0f), (y + height) / (std::max)(m_AtlasHeight, 1.0f) };
            m_Glyphs[glyph.codepoint] = glyph;
        }

        pugi::xml_node kerningsNode = fontNode.child("kernings");
        for (pugi::xml_node kerningNode = kerningsNode.child("kerning"); kerningNode; kerningNode = kerningNode.next_sibling("kerning"))
        {
            const uint32_t first = static_cast<uint32_t>(kerningNode.attribute("first").as_uint());
            const uint32_t second = static_cast<uint32_t>(kerningNode.attribute("second").as_uint());
            const float amount = kerningNode.attribute("amount").as_float();
            if (first != 0 || second != 0)
                m_KerningPairs[MakeKerningKey(first, second)] = amount;
        }

        return !m_Glyphs.empty();
    }

    bool MSDFFont::LoadAtlasTexture(ID3D11Device* device, IWICImagingFactory* wicFactory, const std::wstring& atlasPath)
    {
        IWICBitmapDecoder* decoder = nullptr;
        HRESULT hr = wicFactory->CreateDecoderFromFilename(
            atlasPath.c_str(),
            nullptr,
            GENERIC_READ,
            WICDecodeMetadataCacheOnLoad,
            &decoder);
        if (FAILED(hr) || !decoder)
            return false;

        IWICBitmapFrameDecode* frame = nullptr;
        hr = decoder->GetFrame(0, &frame);
        if (FAILED(hr) || !frame)
        {
            decoder->Release();
            return false;
        }

        UINT width = 0;
        UINT height = 0;
        frame->GetSize(&width, &height);
        if (width == 0 || height == 0)
        {
            frame->Release();
            decoder->Release();
            return false;
        }

        IWICFormatConverter* converter = nullptr;
        hr = wicFactory->CreateFormatConverter(&converter);
        if (FAILED(hr) || !converter)
        {
            frame->Release();
            decoder->Release();
            return false;
        }

        hr = converter->Initialize(frame,
                                   GUID_WICPixelFormat32bppRGBA,
                                   WICBitmapDitherTypeNone,
                                   nullptr,
                                   0.0,
                                   WICBitmapPaletteTypeCustom);
        if (FAILED(hr))
        {
            converter->Release();
            frame->Release();
            decoder->Release();
            return false;
        }

        std::vector<unsigned char> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4U, 0U);
        hr = converter->CopyPixels(nullptr, width * 4U, static_cast<UINT>(pixels.size()), pixels.data());
        converter->Release();
        frame->Release();
        decoder->Release();
        if (FAILED(hr))
            return false;

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA initialData{};
        initialData.pSysMem = pixels.data();
        initialData.SysMemPitch = width * 4U;

        ID3D11Texture2D* texture = nullptr;
        hr = device->CreateTexture2D(&desc, &initialData, &texture);
        if (FAILED(hr) || !texture)
            return false;

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = desc.Format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;
        srvDesc.Texture2D.MostDetailedMip = 0;
        hr = device->CreateShaderResourceView(texture, &srvDesc, &m_AtlasSRV);
        texture->Release();
        if (FAILED(hr) || !m_AtlasSRV)
            return false;

        if (m_AtlasWidth <= 1.0f)
            m_AtlasWidth = static_cast<float>(width);
        if (m_AtlasHeight <= 1.0f)
            m_AtlasHeight = static_cast<float>(height);

        return true;
    }

    void MSDFFont::ClearAtlas()
    {
        if (m_AtlasSRV)
        {
            m_AtlasSRV->Release();
            m_AtlasSRV = nullptr;
        }
    }

    MSDFTextRenderer::~MSDFTextRenderer()
    {
        Shutdown();
    }

    bool MSDFTextRenderer::Initialize(ID3D11Device* device,
                                      ID3D11DeviceContext* context,
                                      ID3D11RenderTargetView* renderTargetView,
                                      IWICImagingFactory* wicFactory)
    {
        Shutdown();
        if (!device || !context || !renderTargetView || !wicFactory)
            return false;

        m_Device = device;
        m_Context = context;
        m_RenderTargetView = renderTargetView;
        m_WICFactory = wicFactory;

        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        ID3DBlob* errorBlob = nullptr;

        HRESULT hr = D3DCompile(kMSDFShaderHLSL,
                                std::strlen(kMSDFShaderHLSL),
                                nullptr,
                                nullptr,
                                nullptr,
                                "VSMain",
                                "vs_5_0",
                                0,
                                0,
                                &vsBlob,
                                &errorBlob);
        if (errorBlob)
        {
            OutputDebugStringA(static_cast<const char*>(errorBlob->GetBufferPointer()));
            errorBlob->Release();
            errorBlob = nullptr;
        }
        if (FAILED(hr) || !vsBlob)
            return false;

        hr = D3DCompile(kMSDFShaderHLSL,
                        std::strlen(kMSDFShaderHLSL),
                        nullptr,
                        nullptr,
                        nullptr,
                        "PSMain",
                        "ps_5_0",
                        0,
                        0,
                        &psBlob,
                        &errorBlob);
        if (errorBlob)
        {
            OutputDebugStringA(static_cast<const char*>(errorBlob->GetBufferPointer()));
            errorBlob->Release();
            errorBlob = nullptr;
        }
        if (FAILED(hr) || !psBlob)
        {
            if (vsBlob)
                vsBlob->Release();
            return false;
        }

        hr = m_Device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &m_VertexShader);
        if (FAILED(hr))
        {
            vsBlob->Release();
            psBlob->Release();
            return false;
        }

        hr = m_Device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &m_PixelShader);
        if (FAILED(hr))
        {
            vsBlob->Release();
            psBlob->Release();
            return false;
        }

        D3D11_INPUT_ELEMENT_DESC layout[] =
        {
            { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT,       0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0,  8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0 }
        };
        hr = m_Device->CreateInputLayout(layout,
                                         static_cast<UINT>(std::size(layout)),
                                         vsBlob->GetBufferPointer(),
                                         vsBlob->GetBufferSize(),
                                         &m_InputLayout);
        vsBlob->Release();
        psBlob->Release();
        if (FAILED(hr))
            return false;

        D3D11_BUFFER_DESC frameBufferDesc{};
        frameBufferDesc.ByteWidth = sizeof(MSDFFrameConstants);
        frameBufferDesc.Usage = D3D11_USAGE_DEFAULT;
        frameBufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        hr = m_Device->CreateBuffer(&frameBufferDesc, nullptr, &m_FrameBuffer);
        if (FAILED(hr))
            return false;

        D3D11_BLEND_DESC blendDesc{};
        blendDesc.RenderTarget[0].BlendEnable = TRUE;
        blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        hr = m_Device->CreateBlendState(&blendDesc, &m_BlendState);
        if (FAILED(hr))
            return false;

        D3D11_RASTERIZER_DESC rasterDesc{};
        rasterDesc.FillMode = D3D11_FILL_SOLID;
        rasterDesc.CullMode = D3D11_CULL_NONE;
        rasterDesc.DepthClipEnable = TRUE;
        rasterDesc.ScissorEnable = FALSE;
        hr = m_Device->CreateRasterizerState(&rasterDesc, &m_RasterizerState);
        if (FAILED(hr))
            return false;

        D3D11_DEPTH_STENCIL_DESC depthDesc{};
        depthDesc.DepthEnable = FALSE;
        depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        depthDesc.DepthFunc = D3D11_COMPARISON_ALWAYS;
        depthDesc.StencilEnable = FALSE;
        hr = m_Device->CreateDepthStencilState(&depthDesc, &m_DepthStencilState);
        if (FAILED(hr))
            return false;

        D3D11_SAMPLER_DESC samplerDesc{};
        samplerDesc.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
        samplerDesc.MinLOD = 0.0f;
        samplerDesc.MaxLOD = 0.0f;
        hr = m_Device->CreateSamplerState(&samplerDesc, &m_SamplerState);
        if (FAILED(hr))
            return false;

        EnsureVertexCapacity(kInitialVertexCapacity);
        return m_VertexBuffer != nullptr;
    }

    void MSDFTextRenderer::Shutdown()
    {
        m_Fonts.clear();
        m_ActiveFont = nullptr;
        m_Vertices.clear();
        m_Batches.clear();
        m_VertexCapacity = 0;

        if (m_SamplerState) { m_SamplerState->Release(); m_SamplerState = nullptr; }
        if (m_DepthStencilState) { m_DepthStencilState->Release(); m_DepthStencilState = nullptr; }
        if (m_RasterizerState) { m_RasterizerState->Release(); m_RasterizerState = nullptr; }
        if (m_BlendState) { m_BlendState->Release(); m_BlendState = nullptr; }
        if (m_FrameBuffer) { m_FrameBuffer->Release(); m_FrameBuffer = nullptr; }
        if (m_VertexBuffer) { m_VertexBuffer->Release(); m_VertexBuffer = nullptr; }
        if (m_InputLayout) { m_InputLayout->Release(); m_InputLayout = nullptr; }
        if (m_PixelShader) { m_PixelShader->Release(); m_PixelShader = nullptr; }
        if (m_VertexShader) { m_VertexShader->Release(); m_VertexShader = nullptr; }

        m_Device = nullptr;
        m_Context = nullptr;
        m_RenderTargetView = nullptr;
        m_WICFactory = nullptr;
        m_ViewportWidth = 1.0f;
        m_ViewportHeight = 1.0f;
    }

    bool MSDFTextRenderer::LoadFont(const std::string& fontId,
                                    const std::wstring& metricsPath,
                                    const std::wstring& atlasPath)
    {
        if (!m_Device || !m_WICFactory || fontId.empty())
            return false;

        auto font = std::make_unique<MSDFFont>();
        if (!font->Load(m_Device, m_WICFactory, metricsPath, atlasPath))
            return false;

        MSDFFont* fontPtr = font.get();
        m_Fonts[fontId] = std::move(font);
        if (!m_ActiveFont)
            m_ActiveFont = fontPtr;

        return true;
    }

    bool MSDFTextRenderer::SetActiveFont(const std::string& fontId)
    {
        m_ActiveFont = ResolveFont(fontId);
        return m_ActiveFont != nullptr;
    }

    void MSDFTextRenderer::BeginFrame(float viewportWidth, float viewportHeight)
    {
        m_ViewportWidth = (std::max)(viewportWidth, 1.0f);
        m_ViewportHeight = (std::max)(viewportHeight, 1.0f);
        m_Vertices.clear();
        m_Batches.clear();
    }

    void MSDFTextRenderer::DrawText(const std::wstring& text, float x, float y, float scale)
    {
        DrawText(text, x, y, scale, MSDFTextStyle{}, MSDFTextAlignment::Left);
    }

    void MSDFTextRenderer::DrawText(const std::wstring& text,
                                    float x,
                                    float y,
                                    float scale,
                                    const MSDFTextStyle& style,
                                    MSDFTextAlignment alignment)
    {
        QueueText(m_ActiveFont, text, x, y, scale, style, alignment);
    }

    void MSDFTextRenderer::DrawText(const std::string& fontId,
                                    const std::wstring& text,
                                    float x,
                                    float y,
                                    float scale,
                                    const MSDFTextStyle& style,
                                    MSDFTextAlignment alignment)
    {
        QueueText(ResolveFont(fontId), text, x, y, scale, style, alignment);
    }

    float MSDFTextRenderer::MeasureTextWidth(const std::wstring& text, float scale) const
    {
        return m_ActiveFont ? MeasureTextWidth(std::string(), text, scale) : 0.0f;
    }

    float MSDFTextRenderer::MeasureTextWidth(const std::string& fontId, const std::wstring& text, float scale) const
    {
        const MSDFFont* font = fontId.empty() ? m_ActiveFont : ResolveFont(fontId);
        if (!font || text.empty())
            return 0.0f;

        float maxWidth = 0.0f;
        std::wstring currentLine;
        currentLine.reserve(text.size());
        for (wchar_t ch : text)
        {
            if (ch == L'\n')
            {
                maxWidth = (std::max)(maxWidth, MeasureTextLine(*font, currentLine, scale));
                currentLine.clear();
                continue;
            }
            currentLine.push_back(ch);
        }

        maxWidth = (std::max)(maxWidth, MeasureTextLine(*font, currentLine, scale));
        return maxWidth;
    }

    void MSDFTextRenderer::Flush()
    {
        if (!m_Device || !m_Context || !m_RenderTargetView || m_Vertices.empty() || m_Batches.empty())
        {
            m_Vertices.clear();
            m_Batches.clear();
            return;
        }

        EnsureVertexCapacity(m_Vertices.size());
        if (!m_VertexBuffer)
        {
            m_Vertices.clear();
            m_Batches.clear();
            return;
        }

        D3D11_MAPPED_SUBRESOURCE mapped{};
        HRESULT hr = m_Context->Map(m_VertexBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        if (FAILED(hr))
        {
            m_Vertices.clear();
            m_Batches.clear();
            return;
        }

        std::memcpy(mapped.pData, m_Vertices.data(), m_Vertices.size() * sizeof(MSDFTextVertex));
        m_Context->Unmap(m_VertexBuffer, 0);

        const UINT stride = sizeof(MSDFTextVertex);
        const UINT offset = 0;
        const float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

        D3D11_VIEWPORT viewport{};
        viewport.TopLeftX = 0.0f;
        viewport.TopLeftY = 0.0f;
        viewport.Width = m_ViewportWidth;
        viewport.Height = m_ViewportHeight;
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;

        m_Context->OMSetRenderTargets(1, &m_RenderTargetView, nullptr);
        m_Context->RSSetViewports(1, &viewport);
        m_Context->RSSetState(m_RasterizerState);
        m_Context->OMSetBlendState(m_BlendState, blendFactor, 0xFFFFFFFFU);
        m_Context->OMSetDepthStencilState(m_DepthStencilState, 0);
        m_Context->IASetInputLayout(m_InputLayout);
        m_Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_Context->IASetVertexBuffers(0, 1, &m_VertexBuffer, &stride, &offset);
        m_Context->VSSetShader(m_VertexShader, nullptr, 0);
        m_Context->PSSetShader(m_PixelShader, nullptr, 0);
        m_Context->VSSetConstantBuffers(0, 1, &m_FrameBuffer);
        m_Context->PSSetConstantBuffers(0, 1, &m_FrameBuffer);
        m_Context->PSSetSamplers(0, 1, &m_SamplerState);

        for (const BatchRange& batch : m_Batches)
        {
            if (!batch.font || !batch.font->GetAtlasSRV() || batch.vertexCount == 0)
                continue;

            const MSDFVec2 atlasSize = batch.font->GetAtlasSize();
            MSDFFrameConstants constants{};
            constants.viewportSize[0] = m_ViewportWidth;
            constants.viewportSize[1] = m_ViewportHeight;
            constants.atlasSize[0] = (std::max)(atlasSize.x, 1.0f);
            constants.atlasSize[1] = (std::max)(atlasSize.y, 1.0f);
            constants.distanceRange = batch.font->GetDistanceRange();
            m_Context->UpdateSubresource(m_FrameBuffer, 0, nullptr, &constants, 0, 0);

            ID3D11ShaderResourceView* srv = batch.font->GetAtlasSRV();
            m_Context->PSSetShaderResources(0, 1, &srv);
            m_Context->Draw(batch.vertexCount, batch.startVertex);
        }

        ID3D11ShaderResourceView* nullSrv = nullptr;
        m_Context->PSSetShaderResources(0, 1, &nullSrv);

        m_Vertices.clear();
        m_Batches.clear();
    }

    void MSDFTextRenderer::QueueText(MSDFFont* font,
                                     const std::wstring& text,
                                     float x,
                                     float y,
                                     float scale,
                                     const MSDFTextStyle& style,
                                     MSDFTextAlignment alignment)
    {
        if (!font || !font->IsLoaded() || text.empty() || scale <= 0.0f)
            return;

        std::vector<std::wstring> lines;
        std::wstring currentLine;
        currentLine.reserve(text.size());
        for (wchar_t ch : text)
        {
            if (ch == L'\n')
            {
                lines.push_back(currentLine);
                currentLine.clear();
                continue;
            }
            currentLine.push_back(ch);
        }
        lines.push_back(currentLine);

        const float lineHeight = (std::max)(font->GetLineHeight() * scale * (std::max)(style.lineSpacing, 0.1f), 1.0f);
        float penY = y;
        for (const std::wstring& line : lines)
        {
            const float lineWidth = MeasureTextLine(*font, line, scale);
            float penX = x;
            if (alignment == MSDFTextAlignment::Center)
                penX -= lineWidth * 0.5f;
            else if (alignment == MSDFTextAlignment::Right)
                penX -= lineWidth;

            uint32_t previousCodepoint = 0;
            for (wchar_t ch : line)
            {
                if (ch == L'\t')
                {
                    penX += DefaultAdvanceFromFont(*font) * scale * 4.0f;
                    previousCodepoint = 0;
                    continue;
                }

                const uint32_t codepoint = static_cast<uint32_t>(ch);
                const MSDFGlyphMetrics* glyph = font->FindGlyph(codepoint);
                if (!glyph)
                    continue;

                if (previousCodepoint != 0)
                    penX += font->GetKerning(previousCodepoint, glyph->codepoint) * scale;

                if (style.shadowColor.a > 0.0f)
                {
                    MSDFTextStyle shadowStyle = style;
                    shadowStyle.outlineThickness = 0.0f;
                    shadowStyle.softness = (std::max)(style.shadowSoftness, style.softness);
                    QueueGlyphQuad(*glyph,
                                   penX + style.shadowOffset.x,
                                   penY + style.shadowOffset.y,
                                   scale,
                                   shadowStyle,
                                   style.shadowColor,
                                   MSDFColor{ 0.0f, 0.0f, 0.0f, 0.0f });
                    AppendBatch(font, glyph->size.x > 0.0f && glyph->size.y > 0.0f ? 6U : 0U);
                }

                QueueGlyphQuad(*glyph, penX, penY, scale, style, style.fillColor, style.outlineColor);
                AppendBatch(font, glyph->size.x > 0.0f && glyph->size.y > 0.0f ? 6U : 0U);

                penX += glyph->advance * scale;
                previousCodepoint = glyph->codepoint;
            }

            penY += lineHeight;
        }
    }

    float MSDFTextRenderer::MeasureTextLine(const MSDFFont& font, const std::wstring& line, float scale) const
    {
        if (line.empty() || scale <= 0.0f)
            return 0.0f;

        float width = 0.0f;
        uint32_t previousCodepoint = 0;
        const float defaultAdvance = DefaultAdvanceFromFont(font);
        for (wchar_t ch : line)
        {
            if (ch == L'\t')
            {
                width += defaultAdvance * scale * 4.0f;
                previousCodepoint = 0;
                continue;
            }

            const MSDFGlyphMetrics* glyph = font.FindGlyph(static_cast<uint32_t>(ch));
            if (!glyph)
                continue;

            if (previousCodepoint != 0)
                width += font.GetKerning(previousCodepoint, glyph->codepoint) * scale;

            width += glyph->advance * scale;
            previousCodepoint = glyph->codepoint;
        }

        return width;
    }

    void MSDFTextRenderer::QueueGlyphQuad(const MSDFGlyphMetrics& glyph,
                                          float penX,
                                          float penY,
                                          float scale,
                                          const MSDFTextStyle& style,
                                          const MSDFColor& fillColor,
                                          const MSDFColor& outlineColor)
    {
        const float width = glyph.size.x * scale;
        const float height = glyph.size.y * scale;
        if (width <= 0.0f || height <= 0.0f)
            return;

        const float left = penX + glyph.bearing.x * scale;
        const float top = penY + glyph.bearing.y * scale;
        const float right = left + width;
        const float bottom = top + height;

        const size_t startIndex = m_Vertices.size();
        m_Vertices.resize(startIndex + 6U);

        PopulateVertex(m_Vertices[startIndex + 0U], left,  top,    glyph.uvMin.x, glyph.uvMin.y, fillColor, outlineColor, style.weight, style.outlineThickness, style.softness);
        PopulateVertex(m_Vertices[startIndex + 1U], right, top,    glyph.uvMax.x, glyph.uvMin.y, fillColor, outlineColor, style.weight, style.outlineThickness, style.softness);
        PopulateVertex(m_Vertices[startIndex + 2U], right, bottom, glyph.uvMax.x, glyph.uvMax.y, fillColor, outlineColor, style.weight, style.outlineThickness, style.softness);
        PopulateVertex(m_Vertices[startIndex + 3U], left,  top,    glyph.uvMin.x, glyph.uvMin.y, fillColor, outlineColor, style.weight, style.outlineThickness, style.softness);
        PopulateVertex(m_Vertices[startIndex + 4U], right, bottom, glyph.uvMax.x, glyph.uvMax.y, fillColor, outlineColor, style.weight, style.outlineThickness, style.softness);
        PopulateVertex(m_Vertices[startIndex + 5U], left,  bottom, glyph.uvMin.x, glyph.uvMax.y, fillColor, outlineColor, style.weight, style.outlineThickness, style.softness);
    }

    void MSDFTextRenderer::AppendBatch(MSDFFont* font, UINT vertexCount)
    {
        if (!font || vertexCount == 0)
            return;

        if (!m_Batches.empty() && m_Batches.back().font == font)
        {
            m_Batches.back().vertexCount += vertexCount;
            return;
        }

        BatchRange range;
        range.font = font;
        range.startVertex = static_cast<UINT>(m_Vertices.size() - vertexCount);
        range.vertexCount = vertexCount;
        m_Batches.push_back(range);
    }

    void MSDFTextRenderer::EnsureVertexCapacity(size_t vertexCount)
    {
        if (m_VertexBuffer && m_VertexCapacity >= vertexCount)
            return;

        if (m_VertexBuffer)
        {
            m_VertexBuffer->Release();
            m_VertexBuffer = nullptr;
        }

        m_VertexCapacity = static_cast<size_t>(NextPowerOfTwo((std::max)(vertexCount, kInitialVertexCapacity)));
        D3D11_BUFFER_DESC bufferDesc{};
        bufferDesc.ByteWidth = static_cast<UINT>(m_VertexCapacity * sizeof(MSDFTextVertex));
        bufferDesc.Usage = D3D11_USAGE_DYNAMIC;
        bufferDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        bufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        m_Device->CreateBuffer(&bufferDesc, nullptr, &m_VertexBuffer);
    }

    MSDFFont* MSDFTextRenderer::ResolveFont(const std::string& fontId)
    {
        auto it = m_Fonts.find(fontId);
        return it != m_Fonts.end() ? it->second.get() : nullptr;
    }

    const MSDFFont* MSDFTextRenderer::ResolveFont(const std::string& fontId) const
    {
        auto it = m_Fonts.find(fontId);
        return it != m_Fonts.end() ? it->second.get() : nullptr;
    }
}
