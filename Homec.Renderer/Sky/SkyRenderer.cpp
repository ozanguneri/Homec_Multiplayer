#include "Homec/Renderer/Sky/SkyRenderer.h"
#include <d3dcompiler.h>
#include <Windows.h>
#pragma comment(lib, "d3dcompiler.lib")

using namespace Homec::Renderer;

SkyRenderer::~SkyRenderer() { Shutdown(); }

void SkyRenderer::Shutdown()
{
    if (m_DepthState) { m_DepthState->Release(); m_DepthState = nullptr; }
    if (m_CB)         { m_CB->Release();         m_CB = nullptr; }
    if (m_PS)         { m_PS->Release();         m_PS = nullptr; }
    if (m_VS)         { m_VS->Release();         m_VS = nullptr; }
}

bool SkyRenderer::Initialize(ID3D11Device* device)
{
    if (!device) return false;

    const char* skyVsCode = R"(
        cbuffer CBSky : register(b2)
        {
            matrix invViewProj;
            float4 sunDir;
            float4 zenithColor;
            float4 horizonColor;
            float4 sunColor;
            float4 cloudParams;
            float4 cloudColor;
        };
        struct PS_IN
        {
            float4 pos    : SV_POSITION;
            float2 ndc    : TEXCOORD0;
        };
        PS_IN main(uint id : SV_VertexID)
        {
            float2 uv = float2((id << 1) & 2, id & 2);
            PS_IN o;
            o.ndc = uv * float2(2, -2) + float2(-1, 1);
            o.pos = float4(o.ndc, 0.5, 1.0);
            return o;
        }
    )";

    const char* skyPsCode = R"(
        cbuffer CBSky : register(b2)
        {
            matrix invViewProj;
            float4 sunDir;
            float4 zenithColor;
            float4 horizonColor;
            float4 sunColor;
            float4 cloudParams;
            float4 cloudColor;
        };
        struct PS_IN
        {
            float4 pos    : SV_POSITION;
            float2 ndc    : TEXCOORD0;
        };

        float hash21(float2 p)
        {
            return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
        }
        float vnoise(float2 p)
        {
            float2 i = floor(p);
            float2 f = frac(p);
            f = f * f * (3.0 - 2.0 * f);
            float a = hash21(i);
            float b = hash21(i + float2(1, 0));
            float c = hash21(i + float2(0, 1));
            float d = hash21(i + float2(1, 1));
            return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
        }
        float fbm(float2 p)
        {
            float v = 0.0;
            float a = 0.5;
            for (int i = 0; i < 5; i++)
            {
                v += a * vnoise(p);
                p *= 2.0;
                a *= 0.5;
            }
            return v;
        }

        float4 main(PS_IN input) : SV_Target
        {
            float4 farPt  = mul(float4(input.ndc, 1.0, 1.0), invViewProj);
            farPt /= farPt.w;
            float4 nearPt = mul(float4(input.ndc, 0.0, 1.0), invViewProj);
            nearPt /= nearPt.w;
            float3 viewDir = normalize(farPt.xyz - nearPt.xyz);

            float elevation = viewDir.y;
            float t = saturate(elevation * 0.5 + 0.5);
            float3 sky = lerp(horizonColor.rgb, zenithColor.rgb, pow(t, 0.7));

            if (elevation < 0)
                sky = lerp(horizonColor.rgb * 0.4, sky, saturate(elevation * 3.0 + 1.0));

            float sunDot  = dot(viewDir, normalize(sunDir.xyz));
            float sunDisc = smoothstep(1.0 - sunDir.w * 0.015, 1.0 - sunDir.w * 0.003, sunDot);
            float sunGlow = pow(saturate(sunDot), 48.0) * 0.4;
            sky += sunColor.rgb * (sunDisc + sunGlow) * sunColor.w;

            if (elevation > 0.0 && cloudParams.x > 0.01)
            {
                float cloudScale = cloudParams.w;
                float2 cloudUV = viewDir.xz / (viewDir.y + 0.15) * cloudScale;
                cloudUV += cloudParams.y * cloudParams.z;

                float n = fbm(cloudUV);
                float cloudMask = smoothstep(1.0 - cloudParams.x, 1.0, n);

                float edgeFade = saturate(elevation * 4.0);
                sky = lerp(sky, cloudColor.rgb, cloudMask * edgeFade);
            }

            return float4(sky, 1.0);
        }
    )";

    ID3DBlob* vsBlob = nullptr;
    ID3DBlob* psBlob = nullptr;
    ID3DBlob* err    = nullptr;

    HRESULT hr = D3DCompile(skyVsCode, strlen(skyVsCode), nullptr, nullptr, nullptr,
        "main", "vs_5_0", 0, 0, &vsBlob, &err);
    if (FAILED(hr))
    {
        if (err) { OutputDebugStringA((const char*)err->GetBufferPointer()); err->Release(); err = nullptr; }
        OutputDebugStringA("[Sky] VS derleme hatasi!\n");
        return false;
    }

    hr = D3DCompile(skyPsCode, strlen(skyPsCode), nullptr, nullptr, nullptr,
        "main", "ps_5_0", 0, 0, &psBlob, &err);
    if (FAILED(hr))
    {
        if (err) { OutputDebugStringA((const char*)err->GetBufferPointer()); err->Release(); err = nullptr; }
        OutputDebugStringA("[Sky] PS derleme hatasi!\n");
        if (vsBlob) vsBlob->Release();
        return false;
    }

    device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &m_VS);
    device->CreatePixelShader (psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &m_PS);
    vsBlob->Release();
    psBlob->Release();

    D3D11_BUFFER_DESC cbd{};
    cbd.Usage     = D3D11_USAGE_DEFAULT;
    cbd.ByteWidth = sizeof(CBSky);
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device->CreateBuffer(&cbd, nullptr, &m_CB))) return false;

    D3D11_DEPTH_STENCIL_DESC dsOff{};
    dsOff.DepthEnable    = FALSE;
    dsOff.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if (FAILED(device->CreateDepthStencilState(&dsOff, &m_DepthState))) return false;

    OutputDebugStringA("[Sky] pipeline hazir.\n");
    return true;
}

void SkyRenderer::Render(ID3D11DeviceContext* ctx, const CBSky& skyData)
{
    if (!ctx || !m_VS || !m_PS || !m_CB) return;

    ctx->UpdateSubresource(m_CB, 0, nullptr, &skyData, 0, 0);

    ctx->OMSetDepthStencilState(m_DepthState, 0);

    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(m_VS, nullptr, 0);
    ctx->PSSetShader(m_PS, nullptr, 0);
    ctx->VSSetConstantBuffers(2, 1, &m_CB);
    ctx->PSSetConstantBuffers(2, 1, &m_CB);

    ctx->Draw(3, 0);

    ctx->OMSetDepthStencilState(nullptr, 0);
}
