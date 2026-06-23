#include "Rendering/WeaponEffectPreview.h"

#include "imgui.h"

#include <d3dcompiler.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <vector>

#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

using namespace DirectX;

namespace Homec::Animation::Rendering
{
    namespace
    {
        constexpr int kEffectKindCount = 4;
        constexpr std::array<int, 3> kUserEffectKinds = { 3, 2, 1 };

        const char* kSwordShaderHLSL = R"(
cbuffer CBSword : register(b0)
{
    matrix ViewProj;
};

struct VS_IN
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float4 color    : COLOR0;
    float2 uv       : TEXCOORD0;
};

struct PS_IN
{
    float4 position : SV_POSITION;
    float3 normal   : NORMAL;
    float4 color    : COLOR0;
};

PS_IN VSMain(VS_IN input)
{
    PS_IN output;
    output.position = mul(float4(input.position, 1.0f), ViewProj);
    output.normal = normalize(input.normal);
    output.color = input.color;
    return output;
}

float4 PSMain(PS_IN input) : SV_Target
{
    float light = saturate(dot(normalize(input.normal), normalize(float3(-0.35f, 0.82f, -0.44f))));
    float rim = pow(saturate(1.0f - abs(input.normal.z)), 1.8f) * 0.24f;
    float3 color = input.color.rgb * (0.42f + light * 0.58f + rim);
    return float4(color, input.color.a);
}
)";

        XMFLOAT3 Add(const XMFLOAT3& a, const XMFLOAT3& b)
        {
            return { a.x + b.x, a.y + b.y, a.z + b.z };
        }

        XMFLOAT3 Sub(const XMFLOAT3& a, const XMFLOAT3& b)
        {
            return { a.x - b.x, a.y - b.y, a.z - b.z };
        }

        XMFLOAT3 Mul(const XMFLOAT3& value, float scalar)
        {
            return { value.x * scalar, value.y * scalar, value.z * scalar };
        }

        float Length(const XMFLOAT3& value)
        {
            return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
        }

        XMFLOAT3 Normalize(const XMFLOAT3& value)
        {
            const float len = Length(value);
            if (len <= 0.00001f)
                return { 1.0f, 0.0f, 0.0f };
            return { value.x / len, value.y / len, value.z / len };
        }

        float Dot(const XMFLOAT3& a, const XMFLOAT3& b)
        {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        }

        XMFLOAT3 Cross(const XMFLOAT3& a, const XMFLOAT3& b)
        {
            return {
                a.y * b.z - a.z * b.y,
                a.z * b.x - a.x * b.z,
                a.x * b.y - a.y * b.x
            };
        }

        XMFLOAT3 ProjectOntoPlane(const XMFLOAT3& axis, const XMFLOAT3& normal, const XMFLOAT3& fallback)
        {
            XMFLOAT3 projected = Sub(axis, Mul(normal, Dot(axis, normal)));
            if (Length(projected) <= 0.0001f)
                projected = Sub(fallback, Mul(normal, Dot(fallback, normal)));
            if (Length(projected) <= 0.0001f)
                projected = Cross(normal, { 0.0f, 1.0f, 0.0f });
            if (Length(projected) <= 0.0001f)
                projected = Cross(normal, { 1.0f, 0.0f, 0.0f });
            return Normalize(projected);
        }

        void AddQuad(std::vector<WeaponEffectPreview::SwordVertex>& vertices,
                     const XMFLOAT3& a,
                     const XMFLOAT3& b,
                     const XMFLOAT3& c,
                     const XMFLOAT3& d,
                     const XMFLOAT4& colorA,
                     const XMFLOAT4& colorB)
        {
            const XMFLOAT3 normal{ 0.0f, 0.0f, -1.0f };
            vertices.push_back({ a, normal, colorA, { 0.0f, 0.0f } });
            vertices.push_back({ b, normal, colorB, { 0.0f, 1.0f } });
            vertices.push_back({ c, normal, colorA, { 1.0f, 0.0f } });
            vertices.push_back({ c, normal, colorA, { 1.0f, 0.0f } });
            vertices.push_back({ b, normal, colorB, { 0.0f, 1.0f } });
            vertices.push_back({ d, normal, colorB, { 1.0f, 1.0f } });
        }

        std::filesystem::path RepositoryRootFromSource()
        {
            std::filesystem::path root = std::filesystem::path(__FILE__).parent_path();
            for (int i = 0; i < 3; ++i)
                root = root.parent_path();
            return root;
        }

        bool HasEnvironmentFlag(const wchar_t* name)
        {
            wchar_t buffer[8]{};
            return GetEnvironmentVariableW(name, buffer, static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]))) > 0;
        }

        bool ShouldAutoExportWeaponEffectPng()
        {
            return HasEnvironmentFlag(L"HOMEC_EXPORT_WEAPON_EFFECT_PNG") ||
                   HasEnvironmentFlag(L"HOMEC_EXPORT_WEAPON_FLAME_PNG");
        }

        const char* EffectExportNameFromKind(int kind)
        {
            switch (kind)
            {
            case 1:
                return "glacier";
            case 2:
                return "lightning";
            case 3:
                return "test_flame";
            default:
                return "fire";
            }
        }

        void ApplyBasePreviewProfile(float outerWidth,
                                     float flameHeight,
                                     float intensity,
                                     float flameAlpha,
                                     Homec::Renderer::WeaponEffectRenderInstance& flame)
        {
            flame.EffectKind = Homec::Renderer::WeaponEffectKind::Fire;
            flame.ColorHot = { 1.0f, 0.965f, 0.110f, 0.98f };
            flame.ColorMid = { 1.0f, 0.480f, 0.000f, 0.88f };
            flame.ColorSmokeDark = { 1.0f, 0.080f, 0.000f, 0.55f };
            flame.CoreWidth = 0.038f;
            flame.OuterWidth = outerWidth;
            flame.FlameHeight = flameHeight;
            flame.FlameAlpha = flameAlpha;
            flame.Intensity = intensity;
            flame.FlameLength = 1.04f;
            flame.CoreBrightness = 2.9f;
            flame.OuterBrightness = 2.8f;
            flame.NoiseStrength = 0.34f;
            flame.NoiseScrollSpeed1 = 1.2f;
            flame.NoiseScrollSpeed2 = 3.8f;
        }

        void ConfigureTestFlameProfile(float outerWidth,
                                       float flameHeight,
                                       float intensity,
                                       float flameAlpha,
                                       Homec::Renderer::WeaponEffectRenderInstance& flame)
        {
            ApplyBasePreviewProfile(outerWidth, flameHeight, intensity, flameAlpha, flame);
            flame.EffectKind = Homec::Renderer::WeaponEffectKind::TestFlame;
            flame.ColorHot = { 1.00f, 1.00f, 0.95f, 1.00f };
            flame.ColorMid = { 1.00f, 0.72f, 0.02f, 0.98f };
            flame.ColorSmokeDark = { 1.00f, 0.15f, 0.00f, 0.76f };
            flame.CoreWidth = 0.078f;
            flame.OuterWidth = outerWidth;
            flame.FlameHeight = (std::min)(1.60f, flameHeight * 1.05f);
            flame.FlameAlpha = (std::min)(1.0f, flameAlpha * 1.10f);
            flame.Intensity = (std::min)(9.0f, intensity * 1.22f);
            flame.FlameLength = 1.06f;
            flame.CoreBrightness = 6.20f;
            flame.OuterBrightness = 5.20f;
            flame.NoiseStrength = 0.34f;
            flame.NoiseScrollSpeed1 = 2.10f;
            flame.NoiseScrollSpeed2 = 6.20f;
        }

        void ConfigureGlacierProfile(float outerWidth,
                                     float flameHeight,
                                     float intensity,
                                     float flameAlpha,
                                     Homec::Renderer::WeaponEffectRenderInstance& flame)
        {
            // Glacier intentionally reuses test_flame silhouette and only swaps to icy colors.
            ConfigureTestFlameProfile(outerWidth, flameHeight, intensity, flameAlpha, flame);
            flame.ColorHot = { 0.88f, 0.99f, 1.00f, 1.00f };
            flame.ColorMid = { 0.14f, 0.84f, 1.00f, 0.98f };
            flame.ColorSmokeDark = { 0.00f, 0.30f, 0.95f, 0.76f };
            flame.CoreBrightness = 6.00f;
            flame.OuterBrightness = 5.00f;
        }

        void ConfigureLightningProfile(float outerWidth,
                                       float flameHeight,
                                       float intensity,
                                       float flameAlpha,
                                       Homec::Renderer::WeaponEffectRenderInstance& flame)
        {
            ApplyBasePreviewProfile(outerWidth, flameHeight, intensity, flameAlpha, flame);
            flame.EffectKind = Homec::Renderer::WeaponEffectKind::Electric;
            flame.ColorHot = { 0.96f, 0.89f, 0.94f, 0.98f };
            flame.ColorMid = { 0.25f, 0.37f, 0.92f, 0.95f };
            flame.ColorSmokeDark = { 0.25f, 0.21f, 0.67f, 0.58f };
            flame.CoreWidth = 0.062f;
            flame.OuterWidth = outerWidth;
            flame.FlameHeight = flameHeight * 1.22f;
            flame.FlameAlpha = (std::min)(1.0f, flameAlpha * 1.02f);
            flame.Intensity = (std::min)(9.0f, intensity * 1.22f);
            flame.FlameLength = 1.06f;
            flame.CoreBrightness = 5.40f;
            flame.OuterBrightness = 5.10f;
            flame.NoiseStrength = 0.38f;
            flame.NoiseScrollSpeed1 = 0.62f;
            flame.NoiseScrollSpeed2 = 1.38f;
        }

        void ConfigurePreviewEffectProfile(int kind,
                                           float outerWidth,
                                           float flameHeight,
                                           float intensity,
                                           float flameAlpha,
                                           Homec::Renderer::WeaponEffectRenderInstance& flame)
        {
            switch (kind)
            {
            case 3:
                ConfigureTestFlameProfile(outerWidth, flameHeight, intensity, flameAlpha, flame);
                break;
            case 2:
                ConfigureLightningProfile(outerWidth, flameHeight, intensity, flameAlpha, flame);
                break;
            case 1:
                ConfigureGlacierProfile(outerWidth, flameHeight, intensity, flameAlpha, flame);
                break;
            default:
                ApplyBasePreviewProfile(outerWidth, flameHeight, intensity, flameAlpha, flame);
                break;
            }
        }

        struct PreviewLightningBasis
        {
            XMFLOAT3 up{};
            XMFLOAT3 forward{};
            XMFLOAT3 side{};
        };

        PreviewLightningBasis ResolvePreviewLightningBasis(const XMMATRIX& swordWorld, const XMFLOAT3& base, const XMFLOAT3& tip)
        {
            PreviewLightningBasis basis{};
            const XMFLOAT3 bladeDir = Normalize(Sub(tip, base));

            XMFLOAT3 swordSide{};
            XMStoreFloat3(&swordSide,
                          XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(-1.0f, 0.0f, 0.0f, 0.0f), swordWorld)));
            XMFLOAT3 swordUp{};
            XMStoreFloat3(&swordUp,
                          XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f), swordWorld)));
            XMFLOAT3 swordDepth{};
            XMStoreFloat3(&swordDepth,
                          XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), swordWorld)));

            const XMFLOAT3 emissionSide = ProjectOntoPlane(Add(swordSide, Mul(swordDepth, 0.46f)), bladeDir, swordUp);
            const XMFLOAT3 emissionForward = Normalize(Add(Add(Mul(bladeDir, 0.58f), Mul(emissionSide, 0.56f)), Mul(swordDepth, 0.14f)));
            const XMFLOAT3 emissionUp = Normalize(Cross(emissionForward, emissionSide));

            basis.up = Length(emissionUp) > 0.0001f ? emissionUp : swordUp;
            basis.forward = Length(emissionForward) > 0.0001f ? emissionForward : bladeDir;
            basis.side = emissionSide;
            return basis;
        }

        XMFLOAT3 ResolvePreviewEffectUp(const XMMATRIX& swordWorld, int kind)
        {
            if (kind != 1 && kind != 2 && kind != 3)
                return {};

            XMFLOAT3 side{};
            XMStoreFloat3(&side,
                          XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(-1.0f, 0.0f, 0.0f, 0.0f), swordWorld)));
            return side;
        }
    }

    bool WeaponEffectPreview::Initialize(ID3D11Device* device, ID3D11DeviceContext* context)
    {
        m_device = device;
        m_context = context;
        if (!m_device || !m_context)
            return false;

        m_effectRendererReady = m_effectRenderer.Initialize(m_device);
        m_swordModelLoaded = EnsureSwordModel();
        DescribeTestFlameSource();
        const bool ready = m_effectRendererReady && EnsureSwordPipeline();
        if (ready && ShouldAutoExportWeaponEffectPng())
            ExportWeaponEffectPngSet();
        return ready;
    }

    void WeaponEffectPreview::Shutdown()
    {
        m_effectRenderer.Shutdown();
        m_effectRendererReady = false;
        m_swordRasterizerState.Reset();
        m_swordConstantBuffer.Reset();
        m_swordVertexBuffer.Reset();
        m_swordInputLayout.Reset();
        m_swordPS.Reset();
        m_swordVS.Reset();
        m_depthStencilView.Reset();
        m_shaderResourceView.Reset();
        m_renderTargetView.Reset();
        m_depthTexture.Reset();
        m_colorTexture.Reset();
        m_targetWidth = 0;
        m_targetHeight = 0;
        m_testFlameSourceStatus.clear();
    }

    bool WeaponEffectPreview::IsVisible() const
    {
        return m_showWindow;
    }

    void WeaponEffectPreview::SetVisible(bool visible)
    {
        m_showWindow = visible;
    }

    bool WeaponEffectPreview::EnsureSwordPipeline()
    {
        if (m_swordVS && m_swordPS && m_swordInputLayout && m_swordVertexBuffer && m_swordConstantBuffer)
            return true;

        Microsoft::WRL::ComPtr<ID3DBlob> vsBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> psBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;

        HRESULT hr = D3DCompile(kSwordShaderHLSL,
                                std::strlen(kSwordShaderHLSL),
                                nullptr,
                                nullptr,
                                nullptr,
                                "VSMain",
                                "vs_5_0",
                                0,
                                0,
                                vsBlob.GetAddressOf(),
                                errors.GetAddressOf());
        if (FAILED(hr))
            return false;

        hr = D3DCompile(kSwordShaderHLSL,
                        std::strlen(kSwordShaderHLSL),
                        nullptr,
                        nullptr,
                        nullptr,
                        "PSMain",
                        "ps_5_0",
                        0,
                        0,
                        psBlob.GetAddressOf(),
                        errors.ReleaseAndGetAddressOf());
        if (FAILED(hr))
            return false;

        if (FAILED(m_device->CreateVertexShader(vsBlob->GetBufferPointer(),
                                                vsBlob->GetBufferSize(),
                                                nullptr,
                                                m_swordVS.GetAddressOf())))
        {
            return false;
        }

        if (FAILED(m_device->CreatePixelShader(psBlob->GetBufferPointer(),
                                               psBlob->GetBufferSize(),
                                               nullptr,
                                               m_swordPS.GetAddressOf())))
        {
            return false;
        }

        D3D11_INPUT_ELEMENT_DESC inputLayout[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };

        if (FAILED(m_device->CreateInputLayout(inputLayout,
                                               4,
                                               vsBlob->GetBufferPointer(),
                                               vsBlob->GetBufferSize(),
                                               m_swordInputLayout.GetAddressOf())))
        {
            return false;
        }

        D3D11_BUFFER_DESC vertexDesc{};
        vertexDesc.ByteWidth = sizeof(SwordVertex) * 64;
        vertexDesc.Usage = D3D11_USAGE_DYNAMIC;
        vertexDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vertexDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(m_device->CreateBuffer(&vertexDesc, nullptr, m_swordVertexBuffer.GetAddressOf())))
            return false;

        D3D11_BUFFER_DESC cbDesc{};
        cbDesc.ByteWidth = sizeof(CBSword);
        cbDesc.Usage = D3D11_USAGE_DEFAULT;
        cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(m_device->CreateBuffer(&cbDesc, nullptr, m_swordConstantBuffer.GetAddressOf())))
            return false;

        D3D11_RASTERIZER_DESC rasterDesc{};
        rasterDesc.FillMode = D3D11_FILL_SOLID;
        rasterDesc.CullMode = D3D11_CULL_NONE;
        rasterDesc.DepthClipEnable = TRUE;
        return SUCCEEDED(m_device->CreateRasterizerState(&rasterDesc, m_swordRasterizerState.GetAddressOf()));
    }

    bool WeaponEffectPreview::EnsureSwordModel()
    {
        if (m_swordModelLoaded)
            return true;
        if (!m_device)
            return false;

        const std::filesystem::path repoRoot = std::filesystem::path(__FILE__)
            .parent_path()
            .parent_path()
            .parent_path()
            .parent_path();
        const std::filesystem::path swordPath = repoRoot /
            "Homec.Renderer" / "assets" / "Weapons" / "Swords" / "Sword_01" / "Sword_01.fbx";

        if (!std::filesystem::exists(swordPath))
        {
            m_swordModelStatus = "Sword_01.fbx not found: " + swordPath.string();
            return false;
        }

        if (!m_swordModel.LoadFromFile(swordPath.string(), m_device, true))
        {
            m_swordModelStatus = "Sword_01.fbx import failed: " + swordPath.string();
            return false;
        }

        m_swordModel.ForceAllOpaque(true);
        m_swordModelStatus = "Imported Sword_01.fbx";
        m_swordModelLoaded = true;
        return true;
    }

    bool WeaponEffectPreview::EnsurePreviewTarget(int width, int height)
    {
        width = (std::max)(1, width);
        height = (std::max)(1, height);
        if (width == m_targetWidth && height == m_targetHeight && m_renderTargetView && m_shaderResourceView && m_depthStencilView)
            return true;

        m_depthStencilView.Reset();
        m_shaderResourceView.Reset();
        m_renderTargetView.Reset();
        m_depthTexture.Reset();
        m_colorTexture.Reset();

        D3D11_TEXTURE2D_DESC colorDesc{};
        colorDesc.Width = static_cast<UINT>(width);
        colorDesc.Height = static_cast<UINT>(height);
        colorDesc.MipLevels = 1;
        colorDesc.ArraySize = 1;
        colorDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        colorDesc.SampleDesc.Count = 1;
        colorDesc.Usage = D3D11_USAGE_DEFAULT;
        colorDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

        if (FAILED(m_device->CreateTexture2D(&colorDesc, nullptr, m_colorTexture.GetAddressOf())))
            return false;
        if (FAILED(m_device->CreateRenderTargetView(m_colorTexture.Get(), nullptr, m_renderTargetView.GetAddressOf())))
            return false;
        if (FAILED(m_device->CreateShaderResourceView(m_colorTexture.Get(), nullptr, m_shaderResourceView.GetAddressOf())))
            return false;

        D3D11_TEXTURE2D_DESC depthDesc{};
        depthDesc.Width = static_cast<UINT>(width);
        depthDesc.Height = static_cast<UINT>(height);
        depthDesc.MipLevels = 1;
        depthDesc.ArraySize = 1;
        depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        depthDesc.SampleDesc.Count = 1;
        depthDesc.Usage = D3D11_USAGE_DEFAULT;
        depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        if (FAILED(m_device->CreateTexture2D(&depthDesc, nullptr, m_depthTexture.GetAddressOf())))
            return false;
        if (FAILED(m_device->CreateDepthStencilView(m_depthTexture.Get(), nullptr, m_depthStencilView.GetAddressOf())))
            return false;

        m_targetWidth = width;
        m_targetHeight = height;
        return true;
    }

    XMMATRIX WeaponEffectPreview::BuildSwordWorld(const XMFLOAT3& offset, int effectKind) const
    {
        if (!m_swordModelLoaded)
            return XMMatrixTranslation(offset.x, offset.y, offset.z);

        const XMFLOAT3 minBounds = m_swordModel.GetBoundsMin();
        const XMFLOAT3 maxBounds = m_swordModel.GetBoundsMax();
        const XMFLOAT3 center{
            (minBounds.x + maxBounds.x) * 0.5f,
            (minBounds.y + maxBounds.y) * 0.5f,
            (minBounds.z + maxBounds.z) * 0.5f
        };
        const float extentX = (std::max)(0.001f, maxBounds.x - minBounds.x);
        const float extentY = (std::max)(0.001f, maxBounds.y - minBounds.y);
        const float extentZ = (std::max)(0.001f, maxBounds.z - minBounds.z);
        const float maxExtent = (std::max)(extentX, (std::max)(extentY, extentZ));
        const float scale = 3.55f / maxExtent;

        XMMATRIX world = XMMatrixTranslation(-center.x, -center.y, -center.z) *
            XMMatrixScaling(scale, scale, scale);

        if (effectKind == 3 || effectKind == 2 || effectKind == 1)
            world *= XMMatrixRotationZ(-XM_PIDIV2);

        return world * XMMatrixTranslation(offset.x, offset.y, offset.z);
    }

    bool WeaponEffectPreview::ResolveSwordFxSegment(const XMMATRIX& swordWorld,
                                                   XMFLOAT3& outBase,
                                                   XMFLOAT3& outTip) const
    {
        auto transformPoint = [&](const XMFLOAT3& point)
        {
            XMFLOAT3 out{};
            XMStoreFloat3(&out, XMVector3TransformCoord(XMLoadFloat3(&point), swordWorld));
            return out;
        };

        if (m_swordModelLoaded)
        {
            int baseNode = m_swordModel.FindNodeIndexByExactNames({ "weapon_fx_base" });
            if (baseNode < 0)
                baseNode = m_swordModel.FindNodeIndexByKeywords({ "weapon_fx_base", "weaponfxbase", "fx_base", "fxbase" });

            int tipNode = m_swordModel.FindNodeIndexByExactNames({ "weapon_fx_tip" });
            if (tipNode < 0)
                tipNode = m_swordModel.FindNodeIndexByKeywords({ "weapon_fx_tip", "weaponfxtip", "blade_tip", "bladetip", "tip" });

            XMFLOAT3 modelBase{};
            XMFLOAT3 modelTip{};
            if (baseNode >= 0 && tipNode >= 0 &&
                m_swordModel.GetNodeModelSpacePosition(baseNode, modelBase) &&
                m_swordModel.GetNodeModelSpacePosition(tipNode, modelTip))
            {
                outBase = transformPoint(modelBase);
                outTip = transformPoint(modelTip);
                return true;
            }

            const XMFLOAT3 minBounds = m_swordModel.GetBoundsMin();
            const XMFLOAT3 maxBounds = m_swordModel.GetBoundsMax();
            const XMFLOAT3 center{
                (minBounds.x + maxBounds.x) * 0.5f,
                (minBounds.y + maxBounds.y) * 0.5f,
                (minBounds.z + maxBounds.z) * 0.5f
            };
            const float extentX = maxBounds.x - minBounds.x;
            const float extentY = maxBounds.y - minBounds.y;
            const float extentZ = maxBounds.z - minBounds.z;

            XMFLOAT3 modelStart = center;
            XMFLOAT3 modelEnd = center;
            if (extentX >= extentY && extentX >= extentZ)
            {
                modelStart.x = minBounds.x;
                modelEnd.x = maxBounds.x;
            }
            else if (extentY >= extentZ)
            {
                modelStart.y = minBounds.y;
                modelEnd.y = maxBounds.y;
            }
            else
            {
                modelStart.z = minBounds.z;
                modelEnd.z = maxBounds.z;
            }

            outBase = transformPoint(modelStart);
            outTip = transformPoint(modelEnd);
            return true;
        }

        outBase = { -1.70f, 0.00f, 0.0f };
        outTip = { 1.90f, 0.22f, 0.0f };
        return true;
    }

    void WeaponEffectPreview::DescribeTestFlameSource()
    {
        m_testFlameSourceStatus =
            "test_flame: fire sword source path, fx.tbl 10021 main + 10022 tail + yellow trace color.";
    }

    void WeaponEffectPreview::DrawSword(const XMMATRIX& viewProj)
    {
        const XMFLOAT3 base{ -1.70f, 0.00f, 0.0f };
        const XMFLOAT3 tip{ 1.90f, 0.22f, 0.0f };
        const XMFLOAT3 bladeDir = Normalize(Sub(tip, base));
        const XMFLOAT3 bladeSide = Normalize(XMFLOAT3{ -bladeDir.y, bladeDir.x, 0.0f });
        const XMFLOAT3 handleBack = Sub(base, Mul(bladeDir, 0.58f));
        const XMFLOAT3 guardLeft = Sub(base, Mul(bladeSide, 0.46f));
        const XMFLOAT3 guardRight = Add(base, Mul(bladeSide, 0.46f));

        std::vector<SwordVertex> vertices;
        vertices.reserve(24);

        const XMFLOAT4 bladeRootColor{ 0.34f, 0.34f, 0.32f, 1.0f };
        const XMFLOAT4 bladeTipColor{ 0.62f, 0.60f, 0.54f, 1.0f };
        const XMFLOAT4 edgeColor{ 0.20f, 0.20f, 0.22f, 1.0f };
        const XMFLOAT4 guardColor{ 0.50f, 0.38f, 0.26f, 1.0f };
        const XMFLOAT4 handleColor{ 0.22f, 0.12f, 0.08f, 1.0f };

        const XMFLOAT3 bladeLeftBase = Add(base, Mul(bladeSide, 0.105f));
        const XMFLOAT3 bladeRightBase = Sub(base, Mul(bladeSide, 0.105f));
        const XMFLOAT3 bladeLeftTip = Add(tip, Mul(bladeSide, 0.035f));
        const XMFLOAT3 bladeRightTip = Sub(tip, Mul(bladeSide, 0.035f));
        AddQuad(vertices, bladeLeftBase, bladeLeftTip, bladeRightBase, bladeRightTip, bladeRootColor, bladeTipColor);

        const XMFLOAT3 ridgeA = Add(base, Mul(bladeSide, 0.016f));
        const XMFLOAT3 ridgeB = Add(tip, Mul(bladeSide, 0.006f));
        const XMFLOAT3 ridgeC = Sub(base, Mul(bladeSide, 0.016f));
        const XMFLOAT3 ridgeD = Sub(tip, Mul(bladeSide, 0.006f));
        AddQuad(vertices, ridgeA, ridgeB, ridgeC, ridgeD, bladeTipColor, bladeTipColor);

        AddQuad(vertices,
                Add(guardLeft, Mul(bladeDir, 0.035f)),
                Add(guardRight, Mul(bladeDir, 0.035f)),
                Sub(guardLeft, Mul(bladeDir, 0.035f)),
                Sub(guardRight, Mul(bladeDir, 0.035f)),
                guardColor,
                guardColor);

        AddQuad(vertices,
                Add(handleBack, Mul(bladeSide, 0.070f)),
                Add(base, Mul(bladeSide, 0.055f)),
                Sub(handleBack, Mul(bladeSide, 0.070f)),
                Sub(base, Mul(bladeSide, 0.055f)),
                handleColor,
                edgeColor);

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_context->Map(m_swordVertexBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
            return;
        std::memcpy(mapped.pData, vertices.data(), sizeof(SwordVertex) * vertices.size());
        m_context->Unmap(m_swordVertexBuffer.Get(), 0);

        CBSword cb{};
        XMStoreFloat4x4(&cb.ViewProj, XMMatrixTranspose(viewProj));
        m_context->UpdateSubresource(m_swordConstantBuffer.Get(), 0, nullptr, &cb, 0, 0);

        UINT stride = sizeof(SwordVertex);
        UINT offset = 0;
        m_context->IASetInputLayout(m_swordInputLayout.Get());
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11Buffer* vb = m_swordVertexBuffer.Get();
        m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        m_context->VSSetShader(m_swordVS.Get(), nullptr, 0);
        m_context->PSSetShader(m_swordPS.Get(), nullptr, 0);
        ID3D11Buffer* cbuff = m_swordConstantBuffer.Get();
        m_context->VSSetConstantBuffers(0, 1, &cbuff);
        m_context->PSSetConstantBuffers(0, 1, &cbuff);
        m_context->RSSetState(m_swordRasterizerState.Get());
        m_context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
        m_context->OMSetDepthStencilState(nullptr, 0);
        m_context->Draw(static_cast<UINT>(vertices.size()), 0);
    }

    void WeaponEffectPreview::DrawSwordModel(const XMMATRIX& viewProj, const XMFLOAT3& offset, int effectKind)
    {
        if (!m_swordModelLoaded)
        {
            DrawSword(viewProj);
            return;
        }

        const XMMATRIX swordWorld = BuildSwordWorld(offset, effectKind);
        CBSword cb{};
        XMStoreFloat4x4(&cb.ViewProj, XMMatrixTranspose(swordWorld * viewProj));
        m_context->UpdateSubresource(m_swordConstantBuffer.Get(), 0, nullptr, &cb, 0, 0);

        m_context->IASetInputLayout(m_swordInputLayout.Get());
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_swordVS.Get(), nullptr, 0);
        m_context->PSSetShader(m_swordPS.Get(), nullptr, 0);
        ID3D11Buffer* cbuff = m_swordConstantBuffer.Get();
        m_context->VSSetConstantBuffers(0, 1, &cbuff);
        m_context->PSSetConstantBuffers(0, 1, &cbuff);
        m_context->RSSetState(m_swordRasterizerState.Get());
        m_context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
        m_context->OMSetDepthStencilState(nullptr, 0);
        m_swordModel.Draw(m_context, nullptr, nullptr);
    }

    void WeaponEffectPreview::RenderPreview(int width, int height)
    {
        const float yawDegrees = m_showAllEffects ? 0.0f : (m_orbitCamera ? fmodf(m_timeSeconds * 28.0f, 360.0f) : m_cameraYawDegrees);
        RenderPreviewAtYaw(width, height, yawDegrees);
    }

    void WeaponEffectPreview::RenderPreviewAtYaw(int width, int height, float cameraYawDegrees)
    {
        if (!m_device || !m_context || !m_effectRendererReady || !EnsurePreviewTarget(width, height))
            return;

        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> previousRTV;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilView> previousDSV;
        m_context->OMGetRenderTargets(1, previousRTV.GetAddressOf(), previousDSV.GetAddressOf());

        UINT previousViewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> previousViewports{};
        m_context->RSGetViewports(&previousViewportCount, previousViewports.data());

        ID3D11ShaderResourceView* nullSrvs[8] = {};
        m_context->PSSetShaderResources(0, 8, nullSrvs);

        ID3D11RenderTargetView* rtv = m_renderTargetView.Get();
        m_context->OMSetRenderTargets(1, &rtv, m_depthStencilView.Get());
        const float clearColor[4] = { 0.08f, 0.10f, 0.11f, 1.0f };
        m_context->ClearRenderTargetView(m_renderTargetView.Get(), clearColor);
        m_context->ClearDepthStencilView(m_depthStencilView.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

        D3D11_VIEWPORT viewport{};
        viewport.TopLeftX = 0.0f;
        viewport.TopLeftY = 0.0f;
        viewport.Width = static_cast<float>(width);
        viewport.Height = static_cast<float>(height);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        m_context->RSSetViewports(1, &viewport);

        const float yaw = XMConvertToRadians(cameraYawDegrees);
        const float cameraRadius = m_showAllEffects ? 13.5f : 6.3f;
        const XMFLOAT3 camera{ sinf(yaw) * cameraRadius, m_showAllEffects ? 1.35f : 1.05f, -cosf(yaw) * cameraRadius };
        const XMMATRIX view = XMMatrixLookAtLH(XMLoadFloat3(&camera),
                                               XMVectorSet(0.0f, 0.42f, 0.0f, 1.0f),
                                               XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
        const float aspect = static_cast<float>(width) / static_cast<float>((std::max)(1, height));
        const XMMATRIX proj = XMMatrixPerspectiveFovLH(XMConvertToRadians(38.0f), aspect, 0.05f, 100.0f);

        std::vector<Homec::Renderer::WeaponEffectRenderInstance> effects;
        effects.reserve(kEffectKindCount);
        auto configureEffect = [&](int kind, Homec::Renderer::WeaponEffectRenderInstance& effect)
        {
            ConfigurePreviewEffectProfile(kind, m_outerWidth, m_flameHeight, m_intensity, m_flameAlpha, effect);
        };

        auto drawPreviewSword = [&](int kind, int index, int count)
        {
            const float spacing = m_showAllEffects ? 3.65f : 0.0f;
            const float centered = static_cast<float>(index) - (static_cast<float>(count) - 1.0f) * 0.5f;
            const XMFLOAT3 offset{ centered * spacing, 0.0f, 0.0f };
            const XMMATRIX swordWorld = BuildSwordWorld(offset, kind);
            DrawSwordModel(view * proj, offset, kind);

            Homec::Renderer::WeaponEffectRenderInstance effect{};
            ResolveSwordFxSegment(swordWorld, effect.Base, effect.Tip);
            configureEffect(kind, effect);
            if (kind == 3 || kind == 2 || kind == 1)
            {
                const XMFLOAT3 effectUp = ResolvePreviewEffectUp(swordWorld, kind);
                effect.EffectUp = effectUp;
                if (kind == 2)
                {
                    const PreviewLightningBasis lightningBasis = ResolvePreviewLightningBasis(swordWorld, effect.Base, effect.Tip);
                    effect.EffectUp = lightningBasis.up;
                    effect.EffectForward = lightningBasis.forward;
                    effect.EffectSide = lightningBasis.side;
                }
            }
            effects.push_back(effect);
        };

        const int clampedKind = (std::max)(0, (std::min)(kEffectKindCount - 1, m_effectKind));
        if (m_showAllEffects)
        {
            for (int i = 0; i < static_cast<int>(kUserEffectKinds.size()); ++i)
                drawPreviewSword(kUserEffectKinds[static_cast<size_t>(i)], i, static_cast<int>(kUserEffectKinds.size()));
        }
        else
        {
            drawPreviewSword(clampedKind, 0, 1);
        }

        if (!effects.empty())
            m_effectRenderer.Render(m_context, effects, view, proj, camera, m_timeSeconds);

        ID3D11RenderTargetView* restoreRTV = previousRTV.Get();
        m_context->OMSetRenderTargets(1, &restoreRTV, previousDSV.Get());
        if (previousViewportCount > 0)
            m_context->RSSetViewports(previousViewportCount, previousViewports.data());
    }

    bool WeaponEffectPreview::SavePreviewTargetPng(const std::wstring& path) const
    {
        if (!m_device || !m_context || !m_colorTexture)
            return false;

        D3D11_TEXTURE2D_DESC desc{};
        m_colorTexture->GetDesc(&desc);
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.MiscFlags = 0;
        desc.Usage = D3D11_USAGE_STAGING;

        Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
        if (FAILED(m_device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())))
            return false;

        m_context->CopyResource(staging.Get(), m_colorTexture.Get());

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
            return false;

        HRESULT coResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        const bool shouldUninitializeCom = SUCCEEDED(coResult);
        bool saved = false;

        do
        {
            Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()))))
                break;

            Microsoft::WRL::ComPtr<IWICBitmapEncoder> encoder;
            if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf())))
                break;

            Microsoft::WRL::ComPtr<IWICStream> stream;
            if (FAILED(factory->CreateStream(stream.GetAddressOf())))
                break;
            if (FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)))
                break;
            if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)))
                break;

            Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> frame;
            Microsoft::WRL::ComPtr<IPropertyBag2> propertyBag;
            if (FAILED(encoder->CreateNewFrame(frame.GetAddressOf(), propertyBag.GetAddressOf())))
                break;
            if (FAILED(frame->Initialize(propertyBag.Get())))
                break;
            if (FAILED(frame->SetSize(desc.Width, desc.Height)))
                break;

            const UINT bufferSize = mapped.RowPitch * desc.Height;
            Microsoft::WRL::ComPtr<IWICBitmap> sourceBitmap;
            if (FAILED(factory->CreateBitmapFromMemory(desc.Width,
                                                        desc.Height,
                                                        GUID_WICPixelFormat32bppRGBA,
                                                        mapped.RowPitch,
                                                        bufferSize,
                                                        static_cast<BYTE*>(mapped.pData),
                                                        sourceBitmap.GetAddressOf())))
                break;

            WICPixelFormatGUID targetPixelFormat = GUID_WICPixelFormat32bppRGBA;
            if (FAILED(frame->SetPixelFormat(&targetPixelFormat)))
                break;

            Microsoft::WRL::ComPtr<IWICBitmapSource> sourceToWrite = sourceBitmap;
            Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
            if (!IsEqualGUID(targetPixelFormat, GUID_WICPixelFormat32bppRGBA))
            {
                if (FAILED(factory->CreateFormatConverter(converter.GetAddressOf())))
                    break;
                if (FAILED(converter->Initialize(sourceBitmap.Get(),
                                                 targetPixelFormat,
                                                 WICBitmapDitherTypeNone,
                                                 nullptr,
                                                 0.0,
                                                 WICBitmapPaletteTypeCustom)))
                    break;
                sourceToWrite = converter;
            }

            if (FAILED(frame->WriteSource(sourceToWrite.Get(), nullptr)))
                break;
            if (FAILED(frame->Commit()))
                break;
            if (FAILED(encoder->Commit()))
                break;

            saved = true;
        }
        while (false);

        m_context->Unmap(staging.Get(), 0);
        if (shouldUninitializeCom)
            CoUninitialize();
        return saved;
    }

    bool WeaponEffectPreview::ExportWeaponEffectPngSet()
    {
        const bool oldOrbit = m_orbitCamera;
        const bool oldShowAllEffects = m_showAllEffects;
        const float oldCameraYaw = m_cameraYawDegrees;
        const float oldTime = m_timeSeconds;
        const int oldEffectKind = m_effectKind;
        const std::array<float, 3> cameraYaws = { -42.0f, 0.0f, 42.0f };
        const std::array<int, 3> exportKinds = { 3, 2, 1 };
        bool allSaved = true;
        std::string failedPath;
        int savedCount = 0;

        m_orbitCamera = false;
        m_showAllEffects = false;
        m_timeSeconds = 1.35f;

        for (int kind : exportKinds)
        {
            m_effectKind = kind;
            const char* effectName = EffectExportNameFromKind(kind);
            const std::filesystem::path outputDirectory =
                RepositoryRootFromSource() / "exports" / ("weapon_effect_" + std::string(effectName));
            std::error_code ec;
            std::filesystem::create_directories(outputDirectory, ec);
            if (ec)
            {
                allSaved = false;
                failedPath = outputDirectory.string();
                continue;
            }

            for (size_t i = 0; i < cameraYaws.size(); ++i)
            {
                m_cameraYawDegrees = cameraYaws[i];
                RenderPreviewAtYaw(1024, 768, cameraYaws[i]);
                m_context->Flush();

                const std::filesystem::path outputPath =
                    outputDirectory / (std::string(effectName) + "_angle_" + std::to_string(i + 1) + ".png");
                if (SavePreviewTargetPng(outputPath.wstring()))
                {
                    ++savedCount;
                }
                else
                {
                    allSaved = false;
                    if (failedPath.empty())
                        failedPath = outputPath.string();
                }
            }
        }

        m_orbitCamera = oldOrbit;
        m_showAllEffects = oldShowAllEffects;
        m_cameraYawDegrees = oldCameraYaw;
        m_timeSeconds = oldTime;
        m_effectKind = oldEffectKind;

        m_exportStatus = allSaved
            ? "Exported " + std::to_string(savedCount) + " PNGs under exports/weapon_effect_*."
            : "Export failed while writing: " + failedPath;
        return allSaved;
    }

    void WeaponEffectPreview::DrawWindow(float deltaSeconds)
    {
        m_timeSeconds += deltaSeconds;
        if (!m_showWindow)
            return;

        ImGui::SetNextWindowSize({ 760.0f, 520.0f }, ImGuiCond_FirstUseEver);
        constexpr ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoCollapse;
        if (!ImGui::Begin("Weapon Effect VFX Preview", &m_showWindow, windowFlags))
        {
            ImGui::End();
            return;
        }

        ImGui::TextUnformatted("Sword_01.fbx preview: weapon_fx_base -> weapon_fx_tip, same renderer path as the game.");
        if (!m_swordModelStatus.empty())
            ImGui::TextWrapped("%s", m_swordModelStatus.c_str());
        if (!m_testFlameSourceStatus.empty())
            ImGui::TextWrapped("%s", m_testFlameSourceStatus.c_str());
        static const char* effectNames[] = {
            "test_flame",
            "lightning",
            "glacier"
        };
        m_effectKind = (std::max)(0, (std::min)(kEffectKindCount - 1, m_effectKind));
        int selectedEffectIndex = 0;
        if (m_effectKind == 2)
            selectedEffectIndex = 1;
        else if (m_effectKind == 1)
            selectedEffectIndex = 2;
        if (ImGui::Combo("Active effect", &selectedEffectIndex, effectNames, static_cast<int>(kUserEffectKinds.size())))
            m_effectKind = kUserEffectKinds[static_cast<size_t>(selectedEffectIndex)];
        ImGui::SameLine();
        ImGui::Checkbox("Show all", &m_showAllEffects);
        ImGui::SliderFloat("Outer Width", &m_outerWidth, 0.12f, 1.30f, "%.2f");
        ImGui::SliderFloat("Effect Height", &m_flameHeight, 0.25f, 1.60f, "%.2f");
        ImGui::SliderFloat("Intensity", &m_intensity, 2.0f, 9.0f, "%.2f");
        ImGui::SliderFloat("Alpha", &m_flameAlpha, 0.35f, 1.0f, "%.2f");
        if (m_showAllEffects)
        {
            ImGui::TextUnformatted("Show all uses a fixed camera: left test_flame, center lightning, right glacier.");
        }
        else
        {
            ImGui::Checkbox("Orbit camera", &m_orbitCamera);
        }
        if (!m_showAllEffects && !m_orbitCamera)
            ImGui::SliderFloat("Camera Yaw", &m_cameraYawDegrees, -180.0f, 180.0f, "%.0f deg");
        if (ImGui::Button("Export weapon effect PNGs"))
            ExportWeaponEffectPngSet();
        if (!m_exportStatus.empty())
            ImGui::TextWrapped("%s", m_exportStatus.c_str());

        ImVec2 available = ImGui::GetContentRegionAvail();
        const int width = (std::max)(320, static_cast<int>(available.x));
        const int height = (std::max)(260, static_cast<int>(available.y));
        RenderPreview(width, height);

        if (m_shaderResourceView)
        {
            ImGui::Image(reinterpret_cast<ImTextureID>(m_shaderResourceView.Get()),
                         ImVec2(static_cast<float>(width), static_cast<float>(height)));
        }
        else
        {
            ImGui::TextUnformatted("Preview render target could not be created.");
        }

        ImGui::End();
    }
}
