#include "Homec/Renderer/Water/WaterRenderer.h"
#include "Homec/Renderer/Water/LakeComponent.h"

#include <d3dcompiler.h>
#include <vector>
#include <cmath>
#include <cstdio>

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
    matrix ReflectionViewProj;   // Rastertek tut. 31 reflection matrix
    float4 RefRefrParams;        // x=reflectRefractScale, y=lerpFactor
    float4 WaterMaskParams;      // x=hasWaterMask
};

Texture2D    ReflectionTex : register(t0);  // Rastertek: reflection RTT
Texture2D    RefractionTex : register(t1);  // Rastertek: refraction RTT
Texture2D    NormalMap     : register(t2);
Texture2D    WaterMask     : register(t3);
SamplerState Samp          : register(s0);

struct PS_IN
{
    float4 pos             : SV_POSITION;
    float2 uv              : TEXCOORD0;
    float3 worldPos        : TEXCOORD1;
    float3 viewDir         : TEXCOORD2;
    // Rastertek tut. 31: projected reflection / refraction koordinatlari
    float4 reflectionPos   : TEXCOORD3;
    float4 refractionPos   : TEXCOORD4;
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
    o.pos          = mul(float4(wp, 1.0), ViewProj);
    o.uv           = c;
    o.worldPos     = wp;
    o.viewDir      = CamPos.xyz - wp;
    // Rastertek tut. 31 vertex shader: ayni dunya pozisyonunu reflection
    // ve refraction matrisleriyle tekrar projekte ediyoruz; pixel shader
    // bunu /w bolerek ekran-uzayi UV'ye ceviriyor.
    o.reflectionPos = mul(float4(wp, 1.0), ReflectionViewProj);
    o.refractionPos = mul(float4(wp, 1.0), ViewProj);
    return o;
}

float4 PSMain(PS_IN i) : SV_Target
{
    // ---------------------------------------------------------------
    //  Rastertek tut. 31 reflective + refractive water
    //  + Knight Online tarzi derinlik tonlamasi (sahile dogru daha
    //    sig/turkuaz, derine dogru kobalt) sebep cunku Rastertek
    //    sadece lerp(refl,refr,0.6) ile tek tonlu sonuc veriyor;
    //    tint olarak bu uzerine carpilir.
    // ---------------------------------------------------------------

    // 1) Animasyonlu normal-map (iki katman, dunya-uzayi UV scroll)
    float2 uvS = i.worldPos.xz * 0.15;
    float2 uv1 = uvS + float2(Time * WaveSpeed,        Time * WaveSpeed * 0.5);
    float2 uv2 = uvS - float2(Time * WaveSpeed * 0.3,  Time * WaveSpeed);
    float3 n1  = NormalMap.Sample(Samp, uv1).xyz * 2.0 - 1.0;
    float3 n2  = NormalMap.Sample(Samp, uv2).xyz * 2.0 - 1.0;
    float3 nm  = normalize(n1 + n2);
    float3 N   = normalize(float3(nm.x * WaveStrength, 1.0, nm.y * WaveStrength));

    float2 ed             = min(i.uv, 1.0 - i.uv);
    float  shoreDist      = min(ed.x, ed.y);
    float  depthFactor    = saturate(shoreDist * 2.0);
    float  edgeAlpha      = smoothstep(0.0, ShoreBlend * 0.05, shoreDist);
    float  shoreProximity = saturate(1.0 - shoreDist / max(RefRefrParams.w, 1e-4));

    if (WaterMaskParams.x > 0.5)
    {
        uint maskW = 1, maskH = 1;
        WaterMask.GetDimensions(maskW, maskH);
        float2 texel = 1.0 / max(float2(maskW, maskH), float2(1.0, 1.0));
        float2 uvMin = texel * 0.5;
        float2 uvMax = 1.0 - uvMin;

        float mC  = WaterMask.Sample(Samp, clamp(i.uv, uvMin, uvMax)).r;
        float mL  = WaterMask.Sample(Samp, clamp(i.uv - float2(texel.x, 0.0), uvMin, uvMax)).r;
        float mR  = WaterMask.Sample(Samp, clamp(i.uv + float2(texel.x, 0.0), uvMin, uvMax)).r;
        float mD  = WaterMask.Sample(Samp, clamp(i.uv - float2(0.0, texel.y), uvMin, uvMax)).r;
        float mU  = WaterMask.Sample(Samp, clamp(i.uv + float2(0.0, texel.y), uvMin, uvMax)).r;
        float mDL = WaterMask.Sample(Samp, clamp(i.uv - texel, uvMin, uvMax)).r;
        float mDR = WaterMask.Sample(Samp, clamp(i.uv + float2(texel.x, -texel.y), uvMin, uvMax)).r;
        float mUL = WaterMask.Sample(Samp, clamp(i.uv + float2(-texel.x, texel.y), uvMin, uvMax)).r;
        float mUR = WaterMask.Sample(Samp, clamp(i.uv + texel, uvMin, uvMax)).r;

        float maskBlur = (mC * 4.0 + (mL + mR + mD + mU) * 2.0 + (mDL + mDR + mUL + mUR)) / 16.0;
        edgeAlpha      = smoothstep(0.16, 0.84, maskBlur);
        depthFactor    = smoothstep(0.18, 0.95, maskBlur);
        shoreProximity = saturate(1.0 - smoothstep(0.30, 0.88, maskBlur));
        shoreDist      = depthFactor;
    }

    float calmFactor = smoothstep(0.22, 0.72, depthFactor);
    N = normalize(lerp(float3(0.0, 1.0, 0.0), N, calmFactor));

    // 2) Rastertek pixel shader: projected UV [-1,+1] -> [0,1]
    float2 reflectUV;
    reflectUV.x =  i.reflectionPos.x / i.reflectionPos.w * 0.5 + 0.5;
    reflectUV.y = -i.reflectionPos.y / i.reflectionPos.w * 0.5 + 0.5;
    float2 refractUV;
    refractUV.x =  i.refractionPos.x / i.refractionPos.w * 0.5 + 0.5;
    refractUV.y = -i.refractionPos.y / i.refractionPos.w * 0.5 + 0.5;

    // 3) Normal map ile UV bozma (dalga distorsiyonu)
    float scale  = RefRefrParams.x;
    float distortMask = calmFactor;
    reflectUV   += nm.xy * scale * distortMask;
    refractUV   += nm.xy * scale * distortMask;
    reflectUV    = saturate(reflectUV);
    refractUV    = saturate(refractUV);

    float4 reflColor = ReflectionTex.Sample(Samp, reflectUV);
    float4 refrColor = RefractionTex.Sample(Samp, refractUV);

    // 4) Rastertek lerp(refl, refr, 0.6)
    float lerpF = RefRefrParams.y;
    float3 base = lerp(reflColor.rgb, refrColor.rgb, lerpF);

    // 5) Knight Online tarzi derinlik renk tinti:
    //    watermask varsa gercek kiyi cizgisine gore, yoksa UV-edge fallback.
    float3 tint = lerp(ShallowColor, MidColor, depthFactor);
    tint = lerp(tint, DeepColor, depthFactor * depthFactor);
    // Tinti hafif tutalim ki reflection/refraction tamamen bogulmasin.
    float3 surface = base * lerp(float3(1,1,1), tint * 1.6, 0.45);

    // 5b) Screen-space refraction depth softness:
    //     Gercek scene-depth okumadan, UV-edge proxy'sini "su altindaki
    //     opaque dogal mesafe" olarak kullaniyoruz. Sahile yaklastikca
    //     refraction katkisini sigligin rengine yumusak gecisle bogariz;
    //     bu, sert kiyi kesimini kaldirip "soft refraction edge" verir.
    float softT         = 1.0 - shoreProximity;
    float3 shoreShallow = ShallowColor * 1.4;
    surface = lerp(shoreShallow, surface, softT);

    // 5c) Shore foam — animasyonlu prosedurel kopuk bandi.
    //     Sadece kiyi yakininda gorunur (shoreDist < depthSoftness),
    //     normal map dalgalariyla modulate edilir. Ek texture yok.
    float foamBand   = shoreProximity;                    // 1 sahilde, 0 derinlikte
    float foamMask   = smoothstep(0.0, 1.0, foamBand) * edgeAlpha;
    float foamPattern= 0.72;
    float foam       = foamMask * foamPattern * RefRefrParams.z * 0.22;
    surface         += float3(foam, foam, foam);

    // 6) Fresnel: sky color ekle (sky reflection pass'te yok; burada katiyoruz)
    float3 V    = normalize(i.viewDir);
    float  fres = pow(1.0 - saturate(dot(V, N)), FresnelPower);
    fres *= lerp(0.18, 1.0, calmFactor);
    surface += SkyColor.rgb * SkyColor.a * fres * 0.35;

    // 7) Yumusak gunes spec
    float3 L    = normalize(-SunDir.xyz);
    float3 H    = normalize(L + V);
    float  spec = pow(saturate(dot(N, H)), 64.0) * 0.85;
    spec *= calmFactor;
    surface += SkyColor.rgb * spec;

    // 8) Alpha: shore'da yumusak gecis + fresnel boost + foam katkisi
    float alpha = saturate(0.82 + fres * 0.18);
    alpha *= edgeAlpha;
    // Foam, kiyida shore-fade'in altinda kalmamali; alpha'yi yukari iter.
    alpha = saturate(alpha + foam * 0.45);
    clip(alpha - 0.02);

    return float4(surface, alpha);
}
)";

    // ---------------------------------------------------------------
    WaterRenderer::~WaterRenderer() { Shutdown(); }

    void WaterRenderer::Shutdown()
    {
        ReleaseRTTs();
        if (m_DefaultWaterMaskSRV) { m_DefaultWaterMaskSRV->Release(); m_DefaultWaterMaskSRV = nullptr; }
        if (m_NormalSRV)  { m_NormalSRV->Release();  m_NormalSRV  = nullptr; }
        if (m_RS)         { m_RS->Release();         m_RS         = nullptr; }
        if (m_DepthState) { m_DepthState->Release(); m_DepthState = nullptr; }
        if (m_Blend)      { m_Blend->Release();      m_Blend      = nullptr; }
        if (m_Sampler)    { m_Sampler->Release();    m_Sampler    = nullptr; }
        if (m_CB)         { m_CB->Release();         m_CB         = nullptr; }
        if (m_PS)         { m_PS->Release();         m_PS         = nullptr; }
        if (m_VS)         { m_VS->Release();         m_VS         = nullptr; }
    }

    void WaterRenderer::ReleaseRTTs()
    {
        if (m_RTTDSV)        { m_RTTDSV->Release();        m_RTTDSV        = nullptr; }
        if (m_RTTDepthTex)   { m_RTTDepthTex->Release();   m_RTTDepthTex   = nullptr; }
        if (m_RefractionSRV) { m_RefractionSRV->Release(); m_RefractionSRV = nullptr; }
        if (m_RefractionRTV) { m_RefractionRTV->Release(); m_RefractionRTV = nullptr; }
        if (m_RefractionTex) { m_RefractionTex->Release(); m_RefractionTex = nullptr; }
        if (m_ReflectionSRV) { m_ReflectionSRV->Release(); m_ReflectionSRV = nullptr; }
        if (m_ReflectionRTV) { m_ReflectionRTV->Release(); m_ReflectionRTV = nullptr; }
        if (m_ReflectionTex) { m_ReflectionTex->Release(); m_ReflectionTex = nullptr; }
        m_RTTWidth = m_RTTHeight = 0;
    }

    bool WaterRenderer::Initialize(ID3D11Device* device)
    {
        if (!device) return false;
        if (!CreateShaders(device))  return false;
        if (!CreateStates(device))   return false;
        if (!CreateNormalMap(device)) return false;

        {
            const unsigned char white = 255;
            D3D11_TEXTURE2D_DESC td{};
            td.Width = 1;
            td.Height = 1;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_IMMUTABLE;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            D3D11_SUBRESOURCE_DATA init{};
            init.pSysMem = &white;
            init.SysMemPitch = 1;

            ID3D11Texture2D* tex = nullptr;
            if (FAILED(device->CreateTexture2D(&td, &init, &tex))) return false;
            HRESULT hr = device->CreateShaderResourceView(tex, nullptr, &m_DefaultWaterMaskSRV);
            tex->Release();
            if (FAILED(hr) || !m_DefaultWaterMaskSRV) return false;
        }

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
        ds.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
        if (FAILED(device->CreateDepthStencilState(&ds, &m_DepthState))) return false;

        // No-cull rasterizer (water plane winding may face away)
        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode        = D3D11_FILL_SOLID;
        rd.CullMode        = D3D11_CULL_NONE;
        // Kiyida terrain ile coplanar olan piksellerin frame-frame depth
        // kavgasini azaltmak icin suyu cok hafif one cek.
        rd.DepthBias       = -8;
        rd.SlopeScaledDepthBias = -1.0f;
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

    // ---------------------------------------------------------------
    //  Rastertek tut. 31 reflection / refraction RTT yonetimi
    // ---------------------------------------------------------------
    bool WaterRenderer::InitializeRTTs(ID3D11Device* device, int width, int height)
    {
        if (!device) return false;
        // Width/height clamp: 0 veya negatif gelirse en az 1px (DX11 sifir
        // boyutta texture kabul etmez, RTV/SRV create FAIL eder).
        if (width  < 1) width  = 1;
        if (height < 1) height = 1;
        if (m_RTTWidth == width && m_RTTHeight == height && m_ReflectionSRV && m_RefractionSRV)
            return true; // halihazirda dogru cozunurlukte var

        ReleaseRTTs();
        m_RTTWidth  = width;
        m_RTTHeight = height;

        auto makeColor = [&](ID3D11Texture2D** tex, ID3D11RenderTargetView** rtv,
                             ID3D11ShaderResourceView** srv) -> bool
        {
            D3D11_TEXTURE2D_DESC td{};
            td.Width            = width;
            td.Height           = height;
            td.MipLevels        = 1;
            td.ArraySize        = 1;
            td.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage            = D3D11_USAGE_DEFAULT;
            td.BindFlags        = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(device->CreateTexture2D(&td, nullptr, tex))) return false;
            if (FAILED(device->CreateRenderTargetView(*tex, nullptr, rtv))) return false;
            if (FAILED(device->CreateShaderResourceView(*tex, nullptr, srv))) return false;
            return true;
        };

        if (!makeColor(&m_ReflectionTex, &m_ReflectionRTV, &m_ReflectionSRV)) return false;
        if (!makeColor(&m_RefractionTex, &m_RefractionRTV, &m_RefractionSRV)) return false;

        // Iki RTT pass icin paylasilan depth buffer
        D3D11_TEXTURE2D_DESC dd{};
        dd.Width            = width;
        dd.Height           = height;
        dd.MipLevels        = 1;
        dd.ArraySize        = 1;
        dd.Format           = DXGI_FORMAT_D24_UNORM_S8_UINT;
        dd.SampleDesc.Count = 1;
        dd.Usage            = D3D11_USAGE_DEFAULT;
        dd.BindFlags        = D3D11_BIND_DEPTH_STENCIL;
        if (FAILED(device->CreateTexture2D(&dd, nullptr, &m_RTTDepthTex))) return false;
        if (FAILED(device->CreateDepthStencilView(m_RTTDepthTex, nullptr, &m_RTTDSV))) return false;

        OutputDebugStringA("[WaterRenderer] reflection/refraction RTT'leri olusturuldu.\n");
        return true;
    }

    bool WaterRenderer::OnResize(ID3D11Device* device, int newWidth, int newHeight)
    {
        if (!device) return false;
        // ReleaseRTTs zaten m_RTTWidth/m_RTTHeight'i sifirliyor; boylece
        // InitializeRTTs early-out etmeden tekrar olusturmaya zorlanir.
        ReleaseRTTs();
        const bool ok = InitializeRTTs(device, newWidth, newHeight);
        if (ok)
        {
            char buf[128];
            sprintf_s(buf, "[WaterRenderer] RTT resized: %dx%d\n", m_RTTWidth, m_RTTHeight);
            OutputDebugStringA(buf);
        }
        else
        {
            OutputDebugStringA("[WaterRenderer] RTT resize BASARISIZ.\n");
        }
        return ok;
    }

    static void BindRTT(ID3D11DeviceContext* ctx,
                        ID3D11RenderTargetView* rtv, ID3D11DepthStencilView* dsv,
                        int w, int h)
    {
        // Onceden bagli SRV'leri t0/t1'den cikar (read-write hazard onleme):
        // sahne shader'i normalde t0=diffuse okur; biz ayni texture'a yaziyoruz.
        ID3D11ShaderResourceView* nullSRV[2] = { nullptr, nullptr };
        ctx->PSSetShaderResources(0, 2, nullSRV);

        ctx->OMSetRenderTargets(1, &rtv, dsv);
        const float clear[4] = { 0.02f, 0.04f, 0.07f, 1.0f };
        ctx->ClearRenderTargetView(rtv, clear);
        ctx->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

        D3D11_VIEWPORT vp{};
        vp.Width    = static_cast<float>(w);
        vp.Height   = static_cast<float>(h);
        vp.MinDepth = 0.0f;
        vp.MaxDepth = 1.0f;
        ctx->RSSetViewports(1, &vp);
    }

    void WaterRenderer::BeginReflectionPass(ID3D11DeviceContext* ctx)
    {
        if (!ctx || !m_ReflectionRTV || !m_RTTDSV) return;
        BindRTT(ctx, m_ReflectionRTV, m_RTTDSV, m_RTTWidth, m_RTTHeight);
    }

    void WaterRenderer::EndReflectionPass(ID3D11DeviceContext* /*ctx*/)
    {
        // RTV/viewport restore'unu host yapacak (DX11Renderer::SetBackBufferRT).
    }

    void WaterRenderer::BeginRefractionPass(ID3D11DeviceContext* ctx)
    {
        if (!ctx || !m_RefractionRTV || !m_RTTDSV) return;
        BindRTT(ctx, m_RefractionRTV, m_RTTDSV, m_RTTWidth, m_RTTHeight);
    }

    void WaterRenderer::EndRefractionPass(ID3D11DeviceContext* /*ctx*/)
    {
    }

    void WaterRenderer::RenderLake(ID3D11DeviceContext* ctx,
                                   const LakeComponent& lake,
                                   const XMMATRIX& view,
                                   const XMMATRIX& proj,
                                   const XMFLOAT3& cameraPos,
                                   float timeSeconds,
                                   ID3D11ShaderResourceView* waterMaskSRV)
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
        cb.WaterMaskParams = { waterMaskSRV ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f };
        // ReflectionViewProj host tarafindan lake.Params().ReflectionViewProj'a
        // yazildiysa onu kullanir; aksi halde view*proj fallback olarak gider
        // (RTT yoksa Rastertek pass'i devre disi sayilir).
        // RefRefrParams da lake.Params()'tan alinir.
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
        // Rastertek tut. 31: t0=reflection, t1=refraction, t2=normal map.
        // RTT'ler yoksa null bagla — shader siyah okur, fallback Knight Online
        // tinti devreye girer (visual sadece tint olur, crash etmez).
        ID3D11ShaderResourceView* srvs[4] = {
            m_ReflectionSRV,
            m_RefractionSRV,
            m_NormalSRV,
            waterMaskSRV ? waterMaskSRV : m_DefaultWaterMaskSRV
        };
        ctx->PSSetShaderResources(0, 4, srvs);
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

        ID3D11ShaderResourceView* nullSRVs[4] = { nullptr, nullptr, nullptr, nullptr };
        ctx->PSSetShaderResources(0, 4, nullSRVs);
    }
}
