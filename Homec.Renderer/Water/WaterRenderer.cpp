#include "Homec/Renderer/Water/WaterRenderer.h"
#include "Homec/Renderer/Water/LakeComponent.h"

#include <d3dcompiler.h>
#include <vector>
#include <cmath>

#pragma comment(lib, "d3dcompiler.lib")

using namespace DirectX;

namespace Homec::Renderer
{
    // ---------------------------------------------------------------
    //  HLSL — clean, dedicated water shader.
    //  Layout matches WaterShaderParams exactly. Uses an internal
    //  procedural normal map + UV-edge-distance as a depth proxy so
    //  no scene-color/scene-depth readback is required.
    // ---------------------------------------------------------------
    static const char* kWaterHLSL = R"(
cbuffer WaterParams : register(b0)
{
    float3 ShallowColor;  float DepthMax;
    float3 MidColor;      float Transparency;
    float3 DeepColor;     float FresnelPower;
    float  WaveSpeed;
    float  WaveStrength;
    float  ShoreBlend;
    float  Time;
    float4 PlaneMin;   // x=minX, y=waterY, z=minZ
    float4 PlaneMax;   // x=maxX,           z=maxZ
    float4 CamPos;
    float4 SunDir;     // xyz=dir, w=ambient
    float4 SkyColor;   // rgb=sky tint, a=intensity
    matrix ViewProj;
};

Texture2D    NormalMap : register(t2);
SamplerState Samp      : register(s0);

struct PS_IN
{
    float4 pos      : SV_POSITION;
    float2 uv       : TEXCOORD0;
    float3 worldPos : TEXCOORD1;
    float3 viewDir  : TEXCOORD2;
};

PS_IN VSMain(uint vid : SV_VertexID)
{
    float2 corners[6] = {
        float2(0,0), float2(0,1), float2(1,1),
        float2(0,0), float2(1,1), float2(1,0)
    };
    float2 c  = corners[vid];
    float  wx = lerp(PlaneMin.x, PlaneMax.x, c.x);
    float  wz = lerp(PlaneMin.z, PlaneMax.z, c.y);
    float3 wp = float3(wx, PlaneMin.y, wz);

    PS_IN o;
    o.pos      = mul(float4(wp, 1.0), ViewProj);
    o.uv       = c;
    o.worldPos = wp;
    o.viewDir  = CamPos.xyz - wp;
    return o;
}

float4 PSMain(PS_IN i) : SV_Target
{
    // 1) Depth proxy: distance from shore (UV edges). Closer to edge = shallow.
    float2 ed         = min(i.uv, 1.0 - i.uv);
    float  shoreDist  = min(ed.x, ed.y);
    float  waterDepth = saturate(shoreDist * 2.0) * DepthMax;
    float  depthFactor = saturate(waterDepth / DepthMax);

    // 2) Depth-based color (3-stop gradient)
    float3 wcol = lerp(ShallowColor, MidColor, depthFactor);
    wcol = lerp(wcol, DeepColor, depthFactor * depthFactor);

    // 3) Animated normals (two-layer noise tap, world-space scrolling)
    float2 uvS = i.worldPos.xz * 0.15;
    float2 uv1 = uvS + float2(Time * WaveSpeed,        Time * WaveSpeed * 0.5);
    float2 uv2 = uvS - float2(Time * WaveSpeed * 0.3,  Time * WaveSpeed);

    float3 n1 = NormalMap.Sample(Samp, uv1).xyz * 2.0 - 1.0;
    float3 n2 = NormalMap.Sample(Samp, uv2).xyz * 2.0 - 1.0;
    float3 nm = normalize(n1 + n2);
    nm.xy *= WaveStrength;
    float3 N = normalize(float3(nm.x, 1.0, nm.y));

    // 4) Fresnel
    float3 V    = normalize(i.viewDir);
    float  fres = pow(1.0 - saturate(dot(V, N)), FresnelPower);

    // 5) Cheap sky reflection
    float3 sky = SkyColor.rgb * SkyColor.a;

    // 6) Soft specular highlight from sun
    float3 L    = normalize(-SunDir.xyz);
    float3 H    = normalize(L + V);
    float  spec = pow(saturate(dot(N, H)), 64.0) * 0.85;

    // 7) Underwater absorption (multiplicative tint with depth)
    float3 absorb = lerp(float3(1,1,1), DeepColor * 1.4, depthFactor);

    // 8) Compose surface
    float3 surface = wcol * absorb
                   + sky  * fres * 0.55
                   + spec * SkyColor.rgb;

    // 9) Transparency: shallow=clear, deep=opaque-ish, fresnel boost at grazing
    float alpha = saturate(depthFactor * Transparency + fres * 0.55);

    // 10) Soft shoreline blending
    float shore = smoothstep(0.0, ShoreBlend * 0.05, shoreDist);
    alpha *= shore;

    return float4(surface, alpha);
}
)";

    // ---------------------------------------------------------------
    WaterRenderer::~WaterRenderer() { Shutdown(); }

    void WaterRenderer::Shutdown()
    {
        if (m_NormalSRV)  { m_NormalSRV->Release();  m_NormalSRV  = nullptr; }
        if (m_RS)         { m_RS->Release();         m_RS         = nullptr; }
        if (m_DepthState) { m_DepthState->Release(); m_DepthState = nullptr; }
        if (m_Blend)      { m_Blend->Release();      m_Blend      = nullptr; }
        if (m_Sampler)    { m_Sampler->Release();    m_Sampler    = nullptr; }
        if (m_CB)         { m_CB->Release();         m_CB         = nullptr; }
        if (m_PS)         { m_PS->Release();         m_PS         = nullptr; }
        if (m_VS)         { m_VS->Release();         m_VS         = nullptr; }
    }

    bool WaterRenderer::Initialize(ID3D11Device* device)
    {
        if (!device) return false;
        if (!CreateShaders(device))  return false;
        if (!CreateStates(device))   return false;
        if (!CreateNormalMap(device)) return false;

        D3D11_BUFFER_DESC bd{};
        bd.Usage     = D3D11_USAGE_DEFAULT;
        bd.ByteWidth = sizeof(WaterShaderParams);
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device->CreateBuffer(&bd, nullptr, &m_CB))) return false;

        OutputDebugStringA("[WaterRenderer] hazir.\n");
        return true;
    }

    bool WaterRenderer::CreateShaders(ID3D11Device* device)
    {
        ID3DBlob* vsBlob = nullptr; ID3DBlob* psBlob = nullptr; ID3DBlob* err = nullptr;

        HRESULT hr = D3DCompile(kWaterHLSL, strlen(kWaterHLSL), nullptr, nullptr, nullptr,
                                "VSMain", "vs_5_0", 0, 0, &vsBlob, &err);
        if (err) { OutputDebugStringA((const char*)err->GetBufferPointer()); err->Release(); err = nullptr; }
        if (FAILED(hr) || !vsBlob) { OutputDebugStringA("[WaterRenderer] VS compile failed\n"); return false; }

        hr = D3DCompile(kWaterHLSL, strlen(kWaterHLSL), nullptr, nullptr, nullptr,
                        "PSMain", "ps_5_0", 0, 0, &psBlob, &err);
        if (err) { OutputDebugStringA((const char*)err->GetBufferPointer()); err->Release(); }
        if (FAILED(hr) || !psBlob) { OutputDebugStringA("[WaterRenderer] PS compile failed\n"); vsBlob->Release(); return false; }

        device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &m_VS);
        device->CreatePixelShader (psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &m_PS);
        vsBlob->Release(); psBlob->Release();
        return m_VS && m_PS;
    }

    bool WaterRenderer::CreateStates(ID3D11Device* device)
    {
        // Linear wrap sampler
        D3D11_SAMPLER_DESC sd{};
        sd.Filter   = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sd.MaxLOD   = D3D11_FLOAT32_MAX;
        if (FAILED(device->CreateSamplerState(&sd, &m_Sampler))) return false;

        // Standard alpha blend
        D3D11_BLEND_DESC bd{};
        auto& rt = bd.RenderTarget[0];
        rt.BlendEnable           = TRUE;
        rt.SrcBlend              = D3D11_BLEND_SRC_ALPHA;
        rt.DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOp               = D3D11_BLEND_OP_ADD;
        rt.SrcBlendAlpha         = D3D11_BLEND_ONE;
        rt.DestBlendAlpha        = D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOpAlpha          = D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(device->CreateBlendState(&bd, &m_Blend))) return false;

        // Depth-test ON, depth-write OFF
        D3D11_DEPTH_STENCIL_DESC ds{};
        ds.DepthEnable    = TRUE;
        ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        ds.DepthFunc      = D3D11_COMPARISON_LESS;
        if (FAILED(device->CreateDepthStencilState(&ds, &m_DepthState))) return false;

        // No-cull rasterizer (water plane winding may face away)
        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode        = D3D11_FILL_SOLID;
        rd.CullMode        = D3D11_CULL_NONE;
        rd.DepthClipEnable = TRUE;
        if (FAILED(device->CreateRasterizerState(&rd, &m_RS))) return false;

        return true;
    }

    bool WaterRenderer::CreateNormalMap(ID3D11Device* device)
    {
        // Procedural tileable normal map (no asset dependency).
        constexpr int N = 128;
        std::vector<uint32_t> pixels(N * N);

        auto h = [](int xx, int yy)
        {
            const float twoPi = 6.2831853f;
            float fx = (float)xx / (float)N * twoPi;
            float fy = (float)yy / (float)N * twoPi;
            return std::sinf(fx) * std::cosf(fy * 0.7f)
                 + std::sinf(fx * 0.5f + fy) * 0.5f
                 + std::sinf(fx * 1.7f - fy * 1.3f) * 0.25f;
        };

        for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x)
        {
            float hL = h(x - 1, y), hR = h(x + 1, y);
            float hD = h(x, y - 1), hU = h(x, y + 1);
            float dx = (hR - hL) * 0.5f;
            float dy = (hU - hD) * 0.5f;
            float nx = -dx, ny = -dy, nz = 1.0f;
            float L = std::sqrtf(nx * nx + ny * ny + nz * nz);
            nx /= L; ny /= L; nz /= L;

            auto enc = [](float v) -> uint8_t
            { return (uint8_t)((v * 0.5f + 0.5f) * 255.0f); };

            uint8_t r = enc(nx);
            uint8_t g = enc(ny);
            uint8_t b = enc(nz);
            uint8_t a = 255;
            pixels[y * N + x] = ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | r;
        }

        D3D11_TEXTURE2D_DESC td{};
        td.Width      = N;
        td.Height     = N;
        td.MipLevels  = 1;
        td.ArraySize  = 1;
        td.Format     = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage      = D3D11_USAGE_IMMUTABLE;
        td.BindFlags  = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA sd{};
        sd.pSysMem     = pixels.data();
        sd.SysMemPitch = N * sizeof(uint32_t);

        ID3D11Texture2D* tex = nullptr;
        if (FAILED(device->CreateTexture2D(&td, &sd, &tex))) return false;
        HRESULT hr = device->CreateShaderResourceView(tex, nullptr, &m_NormalSRV);
        tex->Release();
        return SUCCEEDED(hr);
    }

    void WaterRenderer::RenderLake(ID3D11DeviceContext* ctx,
                                   const LakeComponent& lake,
                                   const XMMATRIX& view,
                                   const XMMATRIX& proj,
                                   const XMFLOAT3& cameraPos,
                                   float timeSeconds)
    {
        if (!ctx || !m_VS || !m_PS || !m_CB) return;
        if (!lake.IsEnabled()) return;
        if (lake.GetMaxX() <= lake.GetMinX() || lake.GetMaxZ() <= lake.GetMinZ()) return;

        // Build cbuffer payload from lake params + per-frame data.
        WaterShaderParams cb = lake.Params();
        cb.Time     = timeSeconds;
        cb.PlaneMin = { lake.GetMinX(), lake.GetWaterLevel(), lake.GetMinZ(), 0.0f };
        cb.PlaneMax = { lake.GetMaxX(), 0.0f,                 lake.GetMaxZ(), 0.0f };
        cb.CamPos   = { cameraPos.x, cameraPos.y, cameraPos.z, 0.0f };
        XMStoreFloat4x4(&cb.ViewProj, XMMatrixTranspose(view * proj));

        ctx->UpdateSubresource(m_CB, 0, nullptr, &cb, 0, 0);

        // --- Bind pipeline (fully self-contained) ---
        ID3D11Buffer*  nullVB     = nullptr;
        UINT           zeroStride = 0;
        UINT           zeroOffset = 0;
        ctx->IASetVertexBuffers(0, 1, &nullVB, &zeroStride, &zeroOffset);
        ctx->IASetIndexBuffer(nullptr, DXGI_FORMAT_R32_UINT, 0);
        ctx->IASetInputLayout(nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        ctx->VSSetShader(m_VS, nullptr, 0);
        ctx->PSSetShader(m_PS, nullptr, 0);
        ctx->GSSetShader(nullptr, nullptr, 0);
        ctx->HSSetShader(nullptr, nullptr, 0);
        ctx->DSSetShader(nullptr, nullptr, 0);

        ctx->VSSetConstantBuffers(0, 1, &m_CB);
        ctx->PSSetConstantBuffers(0, 1, &m_CB);
        ctx->PSSetShaderResources(2, 1, &m_NormalSRV);
        ctx->PSSetSamplers(0, 1, &m_Sampler);

        const float blendFactor[4] = { 0.f, 0.f, 0.f, 0.f };
        ctx->OMSetBlendState(m_Blend, blendFactor, 0xFFFFFFFF);
        ctx->OMSetDepthStencilState(m_DepthState, 0);
        ctx->RSSetState(m_RS);

        ctx->Draw(6, 0);

        // --- Restore neutral state ---
        ctx->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFF);
        ctx->OMSetDepthStencilState(nullptr, 0);
        ctx->RSSetState(nullptr);

        // NOTE: deliberately do NOT null-out cbuffer slot 0 here.
        // The host renderer shares slot b0 for its per-object CB and the
        // next opaque draw call will UpdateSubresource into it; clearing
        // it leaves entities with zero matrices (invisible).

        ID3D11ShaderResourceView* nullSRV = nullptr;
        ctx->PSSetShaderResources(2, 1, &nullSRV);
    }
}
