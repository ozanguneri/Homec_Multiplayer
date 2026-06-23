#pragma once
#include <DirectXMath.h>

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    static constexpr int MAX_POINT_LIGHTS = 4;
    static constexpr int MAX_SPOT_LIGHTS  = 2;

    // HLSL-uyumlu: her alan float4 sınırına hizalı
    struct GPUPointLight
    {
        DirectX::XMFLOAT3 Position;
        float Range;
        DirectX::XMFLOAT3 Color;
        float Intensity;
    };

    struct GPUSpotLight
    {
        DirectX::XMFLOAT3 Position;
        float Range;
        DirectX::XMFLOAT3 Direction;
        float InnerCos;       // cos(inner half-angle)
        DirectX::XMFLOAT3 Color;
        float OuterCos;       // cos(outer half-angle)
    };

    // Per-frame aydınlatma constant buffer (register b1)
    struct HOMEC_RENDERER_API CBLighting
    {
        DirectX::XMFLOAT4 DirLightDir;
        DirectX::XMFLOAT4 DirLightColor;
        DirectX::XMFLOAT4 AmbientColor;
        DirectX::XMFLOAT4 CameraPos;

        GPUPointLight PointLights[MAX_POINT_LIGHTS];
        GPUSpotLight  SpotLights[MAX_SPOT_LIGHTS];

        DirectX::XMFLOAT4 LightCounts;   // x = numPoint, y = numSpot

        // Shadow mapping
        DirectX::XMFLOAT4X4 LightViewProj;   // directional light view-projection
        DirectX::XMFLOAT4   ShadowParams;    // x=bias, y=shadowMapSize, z=hasShadow, w=pcfRadius

        // Fog
        DirectX::XMFLOAT4   FogParams;       // x=fogStart, y=fogEnd, z=0, w=0
        DirectX::XMFLOAT4   FogColor;        // rgb=fog color, a=0
    };

    // Per-frame gokyuzu constant buffer (register b2)
    struct HOMEC_RENDERER_API CBSky
    {
        DirectX::XMFLOAT4X4 InvViewProj;
        DirectX::XMFLOAT4   SunDir;        // xyz = gunes yonu (normalize), w = gunes boyutu
        DirectX::XMFLOAT4   ZenithColor;   // tepe rengi
        DirectX::XMFLOAT4   HorizonColor;  // ufuk rengi
        DirectX::XMFLOAT4   SunColor;      // rgb + w = yogunluk
        DirectX::XMFLOAT4   CloudParams;   // x=yogunluk, y=hiz, z=zaman, w=olcek
        DirectX::XMFLOAT4   CloudColor;    // bulut rengi
    };
}
