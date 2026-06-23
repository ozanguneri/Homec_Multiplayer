#pragma once
#include <DirectXMath.h>

namespace Homec::Renderer
{
    // CPU mirror of HLSL `cbuffer WaterParams : register(b0)`.
    // Layout MUST match the shader exactly (16-byte aligned).
    // All tunable rendering values for a single lake live here so the
    // renderer never has to reach for "magic numbers".
    struct WaterShaderParams
    {
        // --- depth-based color (3-stop gradient) ---
        DirectX::XMFLOAT3 ShallowColor;  float DepthMax;       // 16
        DirectX::XMFLOAT3 MidColor;      float Transparency;   // 16
        DirectX::XMFLOAT3 DeepColor;     float FresnelPower;   // 16

        // --- surface animation / shoreline ---
        float WaveSpeed;
        float WaveStrength;
        float ShoreBlend;
        float Time;                                            // 16

        // --- per-lake transform / world-space bounds ---
        DirectX::XMFLOAT4 PlaneMin;   // x=minX, y=waterY, z=minZ, w=_
        DirectX::XMFLOAT4 PlaneMax;   // x=maxX, y=_,      z=maxZ, w=_
        DirectX::XMFLOAT4 CamPos;     // xyz=camera world pos, w=_
        DirectX::XMFLOAT4 SunDir;     // xyz=light dir,        w=ambient
        DirectX::XMFLOAT4 SkyColor;   // rgb=sky tint,         a=intensity
        DirectX::XMFLOAT4X4 ViewProj; // transposed for HLSL

        // Rastertek tut. 31 reflection+refraction: yansitilmis kameranin
        // view*proj matrisi (transposed). Vertex shader bu matrisi kullanip
        // reflection RTT icin projected UV uretir.
        DirectX::XMFLOAT4X4 ReflectionViewProj;

        // x = reflectRefractScale (normal-map distortion gucu, ~0.01)
        // y = reflRefrLerp        (lerp(refl, refr, y) icin; ~0.6)
        // z = foamIntensity       (shore foam guc carpani; 0=kapali)
        // w = depthSoftness       (UV birim; refr soft-edge ve foam yayilim alani)
        DirectX::XMFLOAT4 RefRefrParams;
        DirectX::XMFLOAT4 WaterMaskParams;

        static WaterShaderParams Defaults()
        {
            WaterShaderParams p{};
            // Base lake color: float3(0.12, 0.35, 0.28) — used as mid stop.
            // Shallow/deep are tonal variants of the same hue so the depth
            // gradient still reads naturally without shifting the color.
            // Knight Online style water: shallow cyan-turquoise → deep cobalt blue
            p.ShallowColor = { 0.28f, 0.62f, 0.78f };  // açık turkuaz (sığ kıyı)
            p.MidColor     = { 0.10f, 0.42f, 0.72f };  // orta mavi
            p.DeepColor    = { 0.04f, 0.18f, 0.48f };  // koyu kobalt (derin)
            p.DepthMax     = 6.0f;
            p.Transparency = 0.72f;
            p.FresnelPower = 4.0f;
            p.WaveSpeed    = 0.07f;
            p.WaveStrength = 0.06f;
            p.ShoreBlend   = 1.2f;
            p.Time         = 0.0f;
            p.SkyColor     = { 0.52f, 0.76f, 0.98f, 1.1f };  // parlak gökyüzü yansıması
            p.SunDir       = { -0.5f, -1.0f, 0.3f, 0.40f };  // biraz daha yüksek ambient
            // Default reflection matrix: identity (host her frame override eder)
            DirectX::XMStoreFloat4x4(&p.ReflectionViewProj, DirectX::XMMatrixIdentity());
            // Rastertek tut. 31 onerilen degerler:
            //   reflectRefractScale = 0.01  (normal map ile UV bozulmasi)
            //   lerp factor         = 0.6   (refraction agirlikli)
            //   foamIntensity       = 1.0   (kiyi kopuk gucu)
            //   depthSoftness       = 0.12  (UV birim; ~%12'lik kiyi yumusak bandi)
            p.RefRefrParams = { 0.01f, 0.6f, 1.0f, 0.12f };
            p.WaterMaskParams = { 0.0f, 0.0f, 0.0f, 0.0f };
            return p;
        }
    };

    static_assert(sizeof(WaterShaderParams) % 16 == 0,
                  "WaterShaderParams must be 16-byte aligned for D3D11 constant buffer");
}
