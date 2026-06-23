
#include "Homec/Renderer/Model.h"    
#include "Homec/Renderer/Material.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <stdexcept>
#include <cstdio>
#include "Homec/Renderer/Mesh.h"
#include "Homec/Renderer/Camera.h"
#include <DirectXMath.h>
#include <d3dcompiler.h>
#pragma comment(lib, "d3dcompiler.lib")
#include "WICTextureLoader.h"
#pragma comment(lib, "DirectXTK.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#include <filesystem>
#include <wincodec.h>

using namespace DirectX;
using namespace Homec::Renderer;

// Dizin agacini yukari dogru tarayarak Homec.Renderer/assets klasorunu bul
static std::filesystem::path FindAssetsPath()
{
    auto dir = std::filesystem::current_path();
    for (int i = 0; i < 6; i++)
    {
        auto candidate = dir / "Homec.Renderer" / "assets";
        if (std::filesystem::exists(candidate))
            return candidate;
        auto parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }

    wchar_t exePath[MAX_PATH];
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    dir = std::filesystem::path(exePath).parent_path();
    for (int i = 0; i < 6; i++)
    {
        auto candidate = dir / "Homec.Renderer" / "assets";
        if (std::filesystem::exists(candidate))
            return candidate;
        auto parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }

    return std::filesystem::current_path().parent_path() / "Homec.Renderer" / "assets";
}

// Per-object transform constant buffer (b0)
struct CBPerObject
{
    XMFLOAT4X4 WorldViewProj;
    XMFLOAT4X4 World;
    XMFLOAT4   MaterialFlags; // x=hasRoughness, y=hasColormap, z=hasSplatmap, w=hasDisplacement
    XMFLOAT4   MaterialFlags2; // x=hasNormalMap, y=0, z=hasLayerTextures, w=0
    XMFLOAT4   MaterialPBR;    // x=roughnessVal, y=metallicVal, z=specularVal, w=materialKind(1=bark,2=animal)
    XMFLOAT4   LayerTile0;     // world units per texture repeat for splat layers 0..3
    XMFLOAT4   LayerTile1;     // world units per texture repeat for splat layers 4..7
};

struct InstanceWorld
{
    XMFLOAT4X4 World;
};

DX11Renderer::DX11Renderer() {}

DX11Renderer::~DX11Renderer()
{
    if (m_InstancedShadowIL) m_InstancedShadowIL->Release();
    if (m_InstancedShadowVS) m_InstancedShadowVS->Release();
    if (m_ShadowIL)        m_ShadowIL->Release();
    if (m_ShadowVS)        m_ShadowVS->Release();
    if (m_SkinnedShadowIL) m_SkinnedShadowIL->Release();
    if (m_SkinnedShadowVS) m_SkinnedShadowVS->Release();
    if (m_ShadowSampler)   m_ShadowSampler->Release();
    if (m_ShadowSRV)       m_ShadowSRV->Release();
    if (m_ShadowDSV)       m_ShadowDSV->Release();
    if (m_ShadowMapTex)    m_ShadowMapTex->Release();
    // Direct2D / DirectWrite / WIC overlay now owned by m_UI (auto-released in its dtor).
    if (m_BoneBuffer)         m_BoneBuffer->Release();
    if (m_HoverBuffer)        m_HoverBuffer->Release();
    if (m_ClipPlaneBuffer)    m_ClipPlaneBuffer->Release();
    if (m_AlphaBlendState)   m_AlphaBlendState->Release();
    if (m_SkinnedInputLayout) m_SkinnedInputLayout->Release();
    if (m_SkinnedVS)          m_SkinnedVS->Release();
    // Sky pipeline now owned by m_SkyRenderer (auto-released in its dtor).
    if (m_SamplerState)       m_SamplerState->Release();
    if (m_NoCullRS)           m_NoCullRS->Release();
    if (m_BlackFallback)      m_BlackFallback->Release();
    if (m_WhiteFallback)      m_WhiteFallback->Release();
    if (m_TextureView)        m_TextureView->Release();
    if (m_LightBuffer)        m_LightBuffer->Release();
    if (m_ConstantBuffer)     m_ConstantBuffer->Release();
    if (m_InstanceBuffer)     m_InstanceBuffer->Release();
    if (m_InstancedInputLayout) m_InstancedInputLayout->Release();
    if (m_InstancedVS)        m_InstancedVS->Release();
    if (m_InputLayout)        m_InputLayout->Release();
    if (m_VertexShader)       m_VertexShader->Release();
    if (m_PixelShader)        m_PixelShader->Release();
    if (m_DepthStencilView)   m_DepthStencilView->Release();
    if (m_RenderTargetView)   m_RenderTargetView->Release();
    if (m_SwapChain)          m_SwapChain->Release();
    if (m_Context)            m_Context->Release();
    if (m_Device)             m_Device->Release();
}

bool DX11Renderer::Initialize(void* windowHandle, int width, int height)
{
    m_Width = width;
    m_Height = height;

    DXGI_SWAP_CHAIN_DESC scd = {};
    // Flip Model (Windows 10+): DWM bypass, 1:1 piksel sunum, daha dusuk gecikme.
    // Eski DXGI_SWAP_EFFECT_DISCARD modunda kompozitor ek bir blit/resample yapiyor
    // ve bu sebeple yuksek DPI ya da borderless fullscreen senaryolarinda ekran
    // "1080p hissi" vermez (yumusak/donuk gorunur).
    scd.BufferCount = 2;
    scd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; // D2D BGRA interop icin
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = (HWND)windowHandle;
    scd.SampleDesc.Count = 1;
    scd.SampleDesc.Quality = 0;
    scd.Windowed = TRUE;
    scd.BufferDesc.Width = width;
    scd.BufferDesc.Height = height;
    scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    scd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;

    UINT deviceFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef _DEBUG
    deviceFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        deviceFlags,
        nullptr, 0,
        D3D11_SDK_VERSION,
        &scd,
        &m_SwapChain,
        &m_Device,
        nullptr,
        &m_Context
    );

#ifdef _DEBUG
    if (FAILED(hr))
    {
        // Graphics Tools (Debug Layer) yuklu degil, debug flag olmadan tekrar dene
        deviceFlags &= ~D3D11_CREATE_DEVICE_DEBUG;
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            deviceFlags,
            nullptr, 0,
            D3D11_SDK_VERSION,
            &scd,
            &m_SwapChain,
            &m_Device,
            nullptr,
            &m_Context
        );
    }
#endif

    if (FAILED(hr)) return false;

    ID3D11Texture2D* backBuffer = nullptr;
    m_SwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (LPVOID*)&backBuffer);
    m_Device->CreateRenderTargetView(backBuffer, nullptr, &m_RenderTargetView);
    backBuffer->Release();

    // --- Vertex Shader: WorldPos + Normal + ShadowCoord ---
    const char* vsCode = R"(
            cbuffer CBPerObject : register(b0)
            {
                matrix worldViewProj;
                matrix world;
                float4 materialFlags;
                float4 materialFlags2;
                float4 materialPBR;
            };

            // Rastertek tut. 31 reflection/refraction clip plane (b2).
            // clipEnabled=0 iken clipDistance=1 (kirpilma yok); reflection ve
            // refraction pass'larinda host bunu 1 yapip plane'i yaziyor.
            cbuffer CBClipPlane : register(b2)
            {
                float4 gClipPlane;     // (a,b,c,d) — dot(worldPos.xyz, abc) + d
                float4 gClipEnabled;   // x = 0/1
            };

            #define MAX_POINT_LIGHTS 4
            #define MAX_SPOT_LIGHTS  2
            struct PointLight { float3 Position; float Range; float3 Color; float Intensity; };
            struct SpotLight  { float3 Position; float Range; float3 Direction; float InnerCos; float3 Color; float OuterCos; };

            cbuffer CBLighting : register(b1)
            {
                float4     dirLightDir;
                float4     dirLightColor;
                float4     ambientColor;
                float4     cameraPos;
                PointLight pointLights[MAX_POINT_LIGHTS];
                SpotLight  spotLights[MAX_SPOT_LIGHTS];
                float4     lightCounts;
                matrix     lightViewProj;
                float4     shadowParams;
                float4     fogParams;
                float4     fogColor;
            };

            struct VS_IN
            {
                float3 pos    : POSITION;
                float3 normal : NORMAL;
                float4 color  : COLOR;
                float2 tex    : TEXCOORD;
            };
            struct PS_IN
            {
                float4 pos        : SV_POSITION;
                float3 worldPos   : WORLDPOS;
                float3 worldNorm  : NORMAL;
                float4 color      : COLOR;
                float2 tex        : TEXCOORD;
                float4 shadowCoord: TEXCOORD1;
                float  clipDist   : SV_ClipDistance0;
            };
            PS_IN main(VS_IN input)
            {
                PS_IN o;
                float4 wp = mul(float4(input.pos, 1), world);
                o.pos        = mul(float4(input.pos, 1), worldViewProj);
                o.worldPos   = wp.xyz;
                o.worldNorm  = normalize(mul(input.normal, (float3x3)world));
                o.color      = input.color;
                o.tex        = input.tex;
                o.shadowCoord = mul(wp, lightViewProj);
                o.clipDist = (gClipEnabled.x > 0.5)
                    ? dot(float4(wp.xyz, 1.0), gClipPlane)
                    : 1.0;
                return o;
            }
        )";

    // --- Pixel Shader: Dir+Point+Spot + Shadow + NormalMap + Fog + Tonemap ---
    const char* psCode = R"(
            #define MAX_POINT_LIGHTS 4
            #define MAX_SPOT_LIGHTS  2

            struct PointLight
            {
                float3 Position; float Range;
                float3 Color;    float Intensity;
            };
            struct SpotLight
            {
                float3 Position;  float Range;
                float3 Direction; float InnerCos;
                float3 Color;     float OuterCos;
            };

            cbuffer CBPerObject : register(b0)
            {
                matrix worldViewProj;
                matrix world;
                float4 materialFlags;  // x=hasRoughness, y=hasColormap, z=hasSplatmap, w=hasDisplacement
                float4 materialFlags2; // x=hasNormalMap
                float4 materialPBR;    // x=roughness, y=metallic, z=specular, w=isBark
                float4 layerTile0;     // layers 0..3, world units per texture repeat
                float4 layerTile1;     // layers 4..7, world units per texture repeat
            };

            cbuffer CBLighting : register(b1)
            {
                float4     dirLightDir;
                float4     dirLightColor;
                float4     ambientColor;
                float4     cameraPos;
                PointLight pointLights[MAX_POINT_LIGHTS];
                SpotLight  spotLights[MAX_SPOT_LIGHTS];
                float4     lightCounts;   // x=numPoint, y=numSpot
                matrix     lightViewProj;
                float4     shadowParams;  // x=bias, y=shadowMapSize, z=hasShadow, w=pcfRadius
                float4     fogParams;     // x=fogStart, y=fogEnd
                float4     fogColor;
            };

            cbuffer CBHoverParams : register(b4)
            {
                float4 hoverData;       // x=hoverAmount, y=totalTime, z=0, w=0
                float4 highlightColor;  // rgb=highlight color, a=0
            };

            Texture2D    tex0      : register(t0);   // diffuse
            Texture2D    tex1      : register(t1);   // roughness
            Texture2D    tex2      : register(t2);   // colormap
            Texture2D    tex3      : register(t3);   // splatmap 0
            Texture2D    tex4      : register(t4);   // displacement
            Texture2D    texNormal : register(t5);   // normal map
            Texture2D    texShadow : register(t6);   // shadow map (depth)
            Texture2D    texSplat1 : register(t7);   // splatmap 1
            Texture2D    layerTex0 : register(t8);   // splat layer 0 ground pattern
            Texture2D    layerTex1 : register(t9);   // splat layer 1 ground pattern
            Texture2D    layerTex2 : register(t10);  // splat layer 2 ground pattern
            Texture2D    layerTex3 : register(t11);  // splat layer 3 ground pattern
            Texture2D    layerTex4 : register(t12);  // splat layer 4 ground pattern
            Texture2D    layerTex5 : register(t13);  // splat layer 5 ground pattern
            Texture2D    layerTex6 : register(t14);  // splat layer 6 ground pattern
            Texture2D    layerTex7 : register(t15);  // splat layer 7 ground pattern
            SamplerState samp      : register(s0);
            SamplerComparisonState shadowSamp : register(s1);

            struct PS_IN
            {
                float4 pos        : SV_POSITION;
                float3 worldPos   : WORLDPOS;
                float3 worldNorm  : NORMAL;
                float4 color      : COLOR;
                float2 tex        : TEXCOORD;
                float4 shadowCoord: TEXCOORD1;
            };

            float ShadowPCF(float3 projCoords, float bias)
            {
                float mapSize = shadowParams.y;
                float texelSize = 1.0 / mapSize;
                float shadow = 0.0;
                int pcfRange = (int)shadowParams.w;
                float sampleCount = 0.0;
                [unroll] for (int x = -2; x <= 2; x++)
                {
                    [unroll] for (int y = -2; y <= 2; y++)
                    {
                        shadow += texShadow.SampleCmpLevelZero(
                            shadowSamp,
                            projCoords.xy + float2(x, y) * texelSize,
                            projCoords.z - bias);
                        sampleCount += 1.0;
                    }
                }
                return shadow / sampleCount;
            }

                float4 main(PS_IN input) : SV_Target
            {
                float4 texColor = tex0.Sample(samp, input.tex);

                if (materialFlags2.w > 0.0)
                {
                    // -1 mip bias ile alpha'yi daha keskin mip'ten oku
                    // (mipmap ortalamasi cutoff altina dusurmesin).
                    float aSharp = tex0.SampleBias(samp, input.tex, -1.0).a;
                    if (aSharp < materialFlags2.w) discard;

                    // Textured foliage keeps the authored atlas/base-color.
                    // Color-only FBX foliage (no diffuse texture) uses
                    // material/vertex color; tex0 is the white fallback there.
                    float3 foliageRGB = (materialFlags.y > 0.5)
                        ? texColor.rgb
                        : texColor.rgb * input.color.rgb;

                    // Hafif sRGB->linear telafisi (RT UNORM oldugu icin
                    // diger materyallerde kullanilan ayni egri).
                    foliageRGB = pow(saturate(foliageRGB), 0.75);

                    // NOT: Eskiden burada `foliageRGB *= 0.6` ile sertce
                    // karartiyorduk; bu sazlik/yapraklarin oyun icinde
                    // Blender'a gore "silik" gorunmesine yol aciyordu.
                    // Bunun yerine ambient + zayif lambert ile basit bir
                    // shading ekliyoruz; yine lighting+gece ayarlariyla
                    // uyumlu kalsin diye karartmiyoruz.
                    float3 N = normalize(input.worldNorm);
                    float3 L = normalize(-dirLightDir.xyz);
                    float NdotL = saturate(dot(N, L)) * 0.5 + 0.5; // half-lambert
                    float3 foliageLighting = ambientColor.rgb + dirLightColor.rgb * NdotL * 0.5;
                    foliageRGB *= foliageLighting;

                    // Distance fog: agaclar/yapraklar uzaktan sise karissin.
                    if (fogParams.w > 0.5 && fogParams.y > fogParams.x)
                    {
                        float eyeDist = length(cameraPos.xyz - input.worldPos);
                        float fogF = saturate((eyeDist - fogParams.x) / (fogParams.y - fogParams.x));
                        fogF = saturate(fogF * fogParams.z);
                        foliageRGB = lerp(foliageRGB, fogColor.rgb, fogF);
                    }

                    // EntityFadeAlpha (DistanceVisibilityManager) destegi:
                    // hoverData.z > 0 ise global alpha multiplier olarak
                    // kullanilir. Aksi halde 1.0 (foliage opaque-cutout).
                    // GhostMode kendi yolunda zaten alpha blend kullaniyor
                    // ve foliage path'e dusmuyor.
                    float fade = (hoverData.z > 0.001) ? hoverData.z : 1.0;
                    return float4(foliageRGB, fade);
                }

                float3 N = normalize(input.worldNorm);
                bool isBarkMaterial = (materialPBR.w > 0.5 && materialPBR.w < 1.5);
                bool isAnimalMaterial = (materialPBR.w > 1.5);

                if (materialFlags.z > 0.5)
                {
                    float4 splatW0 = tex3.Sample(samp, input.tex);
                    // If per-layer ground textures are bound (materialFlags2.z),
                    // blend the actual sampled patterns by RGBA splat weights so
                    // sprayed strokes immediately show the selected pattern.
                    if (materialFlags2.z > 0.5)
                    {
                        float4 splatW1 = texSplat1.Sample(samp, input.tex);
                        float2 wuv = input.worldPos.xz;
                        float3 c0 = layerTex0.Sample(samp, wuv / max(0.5, layerTile0.x)).rgb;
                        float3 c1 = layerTex1.Sample(samp, wuv / max(0.5, layerTile0.y)).rgb;
                        float3 c2 = layerTex2.Sample(samp, wuv / max(0.5, layerTile0.z)).rgb;
                        float3 c3 = layerTex3.Sample(samp, wuv / max(0.5, layerTile0.w)).rgb;
                        float3 c4 = layerTex4.Sample(samp, wuv / max(0.5, layerTile1.x)).rgb;
                        float3 c5 = layerTex5.Sample(samp, wuv / max(0.5, layerTile1.y)).rgb;
                        float3 c6 = layerTex6.Sample(samp, wuv / max(0.5, layerTile1.z)).rgb;
                        float3 c7 = layerTex7.Sample(samp, wuv / max(0.5, layerTile1.w)).rgb;
                        float wsum = max(1e-4,
                            splatW0.r + splatW0.g + splatW0.b + splatW0.a +
                            splatW1.r + splatW1.g + splatW1.b + splatW1.a);
                        float3 layered =
                            (c0 * splatW0.r + c1 * splatW0.g + c2 * splatW0.b + c3 * splatW0.a +
                             c4 * splatW1.r + c5 * splatW1.g + c6 * splatW1.b + c7 * splatW1.a) / wsum;
                        float coverage = saturate(
                            splatW0.r + splatW0.g + splatW0.b + splatW0.a +
                            splatW1.r + splatW1.g + splatW1.b + splatW1.a);
                        texColor.rgb = lerp(texColor.rgb, layered, coverage);
                    }
                    else if (materialFlags.y > 0.5)
                    {
                        float4 colormapColor = tex2.Sample(samp, input.tex);
                        texColor = lerp(texColor, colormapColor, splatW0.r);
                    }
                }

                float shadowFactor = 1.0;
                if (shadowParams.z > 0.5 && materialFlags2.y < 0.5)
                {
                    float3 sc = input.shadowCoord.xyz / input.shadowCoord.w;
                    sc.x =  sc.x * 0.5 + 0.5;
                    sc.y = -sc.y * 0.5 + 0.5;
                    if (sc.x >= 0.0 && sc.x <= 1.0 && sc.y >= 0.0 && sc.y <= 1.0 && sc.z >= 0.0 && sc.z <= 1.0)
                    {
                        shadowFactor = ShadowPCF(sc, shadowParams.x);
                    }
                }
                if (isAnimalMaterial)
                {
                    shadowFactor = lerp(shadowFactor, 1.0, 0.58);
                }

                float3 L = normalize(-dirLightDir.xyz);
                float  NdotL = saturate(dot(N, L));
                float3 diffuse = dirLightColor.rgb * NdotL * shadowFactor;

                if (isBarkMaterial)
                {
                    texColor.rgb *= 0.6;
                }

                float roughness = materialPBR.x;
                if (materialFlags.x > 0.5)
                {
                    // Roughness from map (Non-Color, so read directly)
                    roughness = tex1.Sample(samp, input.tex).r;

                    // IF it's bark, ensure we don't accidentally invert it or something weird if it was wrong in texture map
                    if (isBarkMaterial && roughness < 0.5)
                    {
                        roughness = 1.0 - roughness; // some textures are smoothness maps actually
                    }
                }
                else if (isBarkMaterial)
                {
                    // Bark fallback if no roughness map
                    roughness = 0.9;
                }

                float smoothness = saturate(1.0 - roughness);
                float shininess = exp2(1.0 + smoothness * 10.0);
                float3 V = normalize(cameraPos.xyz - input.worldPos);
                float3 H = normalize(L + V);
                float  NdotH = saturate(dot(N, H));

                float specBase = materialPBR.z;
                if (isBarkMaterial) specBase = min(specBase, 0.15); // force low spec
                if (isAnimalMaterial) specBase = min(specBase, 0.08);

                float specIntensity = pow(NdotH, shininess) * smoothness * specBase;
                float3 specular = dirLightColor.rgb * specIntensity * shadowFactor;

                float3 lighting = ambientColor.rgb + diffuse + specular;
                if (isAnimalMaterial)
                {
                    lighting = max(lighting, float3(0.68, 0.68, 0.68));
                }

                int numPoint = (int)lightCounts.x;
                for (int i = 0; i < numPoint; i++)
                {
                    float3 toLight = pointLights[i].Position - input.worldPos;
                    float  dist    = length(toLight);
                    if (dist > pointLights[i].Range) continue;

                    float3 Lp    = toLight / dist;
                    float  NdotLp = saturate(dot(N, Lp));
                    float  atten  = saturate(1.0 - dist / pointLights[i].Range);
                    atten *= atten;

                    lighting += pointLights[i].Color * pointLights[i].Intensity * NdotLp * atten;
                }

                int numSpot = (int)lightCounts.y;
                for (int j = 0; j < numSpot; j++)
                {
                    float3 toLight = spotLights[j].Position - input.worldPos;
                    float  dist    = length(toLight);
                    if (dist > spotLights[j].Range) continue;

                    float3 Ls    = toLight / dist;
                    float  NdotLs = saturate(dot(N, Ls));
                    float  atten  = saturate(1.0 - dist / spotLights[j].Range);
                    atten *= atten;

                    float cosAngle = dot(-Ls, normalize(spotLights[j].Direction));
                    float spotFactor = smoothstep(spotLights[j].OuterCos, spotLights[j].InnerCos, cosAngle);

                    lighting += spotLights[j].Color * NdotLs * atten * spotFactor;
                }

                float3 finalColor = texColor.rgb * input.color.rgb * lighting;

                finalColor = pow(saturate(finalColor), 0.75);

                float hoverAmount = hoverData.x;
                if (hoverAmount > 0.001)
                {
                    float3 viewDir = normalize(cameraPos.xyz - input.worldPos);
                    float fresnel = pow(1.0 - saturate(dot(viewDir, N)), 2.5);
                    finalColor += fresnel * highlightColor.rgb * hoverAmount * 1.2;
                    finalColor *= 1.0 + 0.15 * hoverAmount;
                }

                if (fogParams.w > 0.5 && fogParams.y > fogParams.x)
                {
                    float eyeDist = length(cameraPos.xyz - input.worldPos);
                    float fogF = saturate((eyeDist - fogParams.x) / (fogParams.y - fogParams.x));
                    fogF = saturate(fogF * fogParams.z);
                    finalColor = lerp(finalColor, fogColor.rgb, fogF);
                }

                return float4(finalColor, texColor.a * input.color.a * (hoverData.z > 0.001 ? hoverData.z : 1.0));
            }
        )";

    ID3DBlob* vsBlob = nullptr;
    ID3DBlob* psBlob = nullptr;
    D3DCompile(vsCode, strlen(vsCode), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vsBlob, nullptr);
    D3DCompile(psCode, strlen(psCode), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &psBlob, nullptr);

    m_Device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &m_VertexShader);
    m_Device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &m_PixelShader);

    // --- Input layout: POSITION, NORMAL, COLOR, TEXCOORD ---
    D3D11_INPUT_ELEMENT_DESC layout[] =
    {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT,  0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,        0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    m_Device->CreateInputLayout(layout, 4, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &m_InputLayout);

    const char* instancedVsCode = R"(
            cbuffer CBPerObject : register(b0)
            {
                matrix viewProj;
                matrix unusedWorld;
                float4 materialFlags;
                float4 materialFlags2;
                float4 materialPBR;
            };
            cbuffer CBClipPlane : register(b2)
            {
                float4 gClipPlane;
                float4 gClipEnabled;
            };
            #define MAX_POINT_LIGHTS 4
            #define MAX_SPOT_LIGHTS  2
            struct PointLight { float3 Position; float Range; float3 Color; float Intensity; };
            struct SpotLight  { float3 Position; float Range; float3 Direction; float InnerCos; float3 Color; float OuterCos; };
            cbuffer CBLighting : register(b1)
            {
                float4     dirLightDir;
                float4     dirLightColor;
                float4     ambientColor;
                float4     cameraPos;
                PointLight pointLights[MAX_POINT_LIGHTS];
                SpotLight  spotLights[MAX_SPOT_LIGHTS];
                float4     lightCounts;
                matrix     lightViewProj;
                float4     shadowParams;
                float4     fogParams;
                float4     fogColor;
            };
            struct VS_IN
            {
                float3 pos    : POSITION;
                float3 normal : NORMAL;
                float4 color  : COLOR;
                float2 tex    : TEXCOORD;
                float4 i0     : INSTANCEWORLD0;
                float4 i1     : INSTANCEWORLD1;
                float4 i2     : INSTANCEWORLD2;
                float4 i3     : INSTANCEWORLD3;
            };
            struct PS_IN
            {
                float4 pos        : SV_POSITION;
                float3 worldPos   : WORLDPOS;
                float3 worldNorm  : NORMAL;
                float4 color      : COLOR;
                float2 tex        : TEXCOORD;
                float4 shadowCoord: TEXCOORD1;
                float  clipDist   : SV_ClipDistance0;
            };
            PS_IN main(VS_IN input)
            {
                PS_IN o;
                float4x4 world = float4x4(input.i0, input.i1, input.i2, input.i3);
                float4 wp = mul(float4(input.pos, 1), world);
                o.pos         = mul(wp, viewProj);
                o.worldPos    = wp.xyz;
                o.worldNorm   = normalize(mul(input.normal, (float3x3)world));
                o.color       = input.color;
                o.tex         = input.tex;
                o.shadowCoord = mul(wp, lightViewProj);
                o.clipDist = (gClipEnabled.x > 0.5)
                    ? dot(float4(wp.xyz, 1.0), gClipPlane)
                    : 1.0;
                return o;
            }
        )";

    ID3DBlob* instVsBlob = nullptr;
    ID3DBlob* instErr = nullptr;
    HRESULT instHr = D3DCompile(instancedVsCode, strlen(instancedVsCode), nullptr, nullptr, nullptr,
        "main", "vs_5_0", 0, 0, &instVsBlob, &instErr);
    if (instErr) { OutputDebugStringA((const char*)instErr->GetBufferPointer()); instErr->Release(); }
    if (SUCCEEDED(instHr) && instVsBlob)
    {
        m_Device->CreateVertexShader(instVsBlob->GetBufferPointer(), instVsBlob->GetBufferSize(), nullptr, &m_InstancedVS);
        D3D11_INPUT_ELEMENT_DESC instancedLayout[] =
        {
            {"POSITION",      0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA,   0},
            {"NORMAL",        0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA,   0},
            {"COLOR",         0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA,   0},
            {"TEXCOORD",      0, DXGI_FORMAT_R32G32_FLOAT,       0, 40, D3D11_INPUT_PER_VERTEX_DATA,   0},
            {"INSTANCEWORLD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,  0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
            {"INSTANCEWORLD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
            {"INSTANCEWORLD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
            {"INSTANCEWORLD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        };
        m_Device->CreateInputLayout(instancedLayout, 8,
            instVsBlob->GetBufferPointer(), instVsBlob->GetBufferSize(), &m_InstancedInputLayout);
        instVsBlob->Release();
        OutputDebugStringA("[DX11] Instanced model VS hazir.\n");
    }

    vsBlob->Release();
    psBlob->Release();

    // --- Constant buffer (b0: per-object) ---
    D3D11_BUFFER_DESC cbd{};
    cbd.Usage = D3D11_USAGE_DEFAULT;
    cbd.ByteWidth = sizeof(CBPerObject);
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    m_Device->CreateBuffer(&cbd, nullptr, &m_ConstantBuffer);

    // --- Light constant buffer (b1: per-frame) ---
    D3D11_BUFFER_DESC lbd{};
    lbd.Usage = D3D11_USAGE_DEFAULT;
    lbd.ByteWidth = sizeof(CBLighting);
    lbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    m_Device->CreateBuffer(&lbd, nullptr, &m_LightBuffer);

    // --- Hover highlight constant buffer (b4: per-draw) ---
    {
        D3D11_BUFFER_DESC hbd{};
        hbd.Usage = D3D11_USAGE_DEFAULT;
        hbd.ByteWidth = 32; // 2 x float4 = 32 bytes
        hbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        m_Device->CreateBuffer(&hbd, nullptr, &m_HoverBuffer);
    }

    // --- Clip plane constant buffer (b2) — Rastertek tut. 31 ---
    // Default: enabled=0 ile her shader clipDist=1 yazar; var olan render
    // davranisi degismez. Sadece reflection/refraction pass'larinda doldurulur.
    {
        D3D11_BUFFER_DESC cpd{};
        cpd.Usage = D3D11_USAGE_DEFAULT;
        cpd.ByteWidth = 32; // 2 x float4 = 32 bytes
        cpd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        m_Device->CreateBuffer(&cpd, nullptr, &m_ClipPlaneBuffer);
        if (m_ClipPlaneBuffer)
        {
            // Baslangicta disabled
            float zero[8] = { 0,0,0,0, 0,0,0,0 };
            m_Context->UpdateSubresource(m_ClipPlaneBuffer, 0, nullptr, zero, 0, 0);
        }
    }

    // --- Alpha blend state (ghost preview rendering) ---
    {
        D3D11_BLEND_DESC blendDesc = {};
        blendDesc.RenderTarget[0].BlendEnable = TRUE;
        blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
        blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        m_Device->CreateBlendState(&blendDesc, &m_AlphaBlendState);
    }

    // --- Viewport ---
    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(width);
    viewport.Height = static_cast<float>(height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    m_Context->RSSetViewports(1, &viewport);

    // --- Depth buffer ---
    D3D11_TEXTURE2D_DESC depthDesc{};
    depthDesc.Width = width;
    depthDesc.Height = height;
    depthDesc.MipLevels = 1;
    depthDesc.ArraySize = 1;
    depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.Usage = D3D11_USAGE_DEFAULT;
    depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;

    ID3D11Texture2D* depthBuffer = nullptr;
    m_Device->CreateTexture2D(&depthDesc, nullptr, &depthBuffer);
    m_Device->CreateDepthStencilView(depthBuffer, nullptr, &m_DepthStencilView);
    depthBuffer->Release();

    m_Context->OMSetRenderTargets(1, &m_RenderTargetView, m_DepthStencilView);

    // --- PNG texture yÃ¼kleme ---
    std::wstring texPath =
        (FindAssetsPath() / L"Textures" / L"test.png").wstring();

    HRESULT texRes = CreateWICTextureFromFile(
        m_Device, m_Context,
        texPath.c_str(),
        nullptr, &m_TextureView
    );

    if (FAILED(texRes))
        OutputDebugStringA("[DX11] Varsayilan texture yuklenemedi (test.png bulunamadi), atlaniyor.\n");

    // --- Sampler state ---
    // Anisotropic filtering (16x) instead of plain MIN_MAG_MIP_LINEAR.
    // Terrain layer ground patterns use world-space tiling, and grazing
    // camera angles can produce strong shimmer on splat-painted areas;
    // ANISOTROPIC + a real mip-chain on the layer textures helps.
    D3D11_SAMPLER_DESC sampDesc{};
    sampDesc.Filter = D3D11_FILTER_ANISOTROPIC;
    sampDesc.MaxAnisotropy = 16;
    sampDesc.AddressU = sampDesc.AddressV = sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sampDesc.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    sampDesc.MinLOD = 0;
    sampDesc.MaxLOD = D3D11_FLOAT32_MAX;
    m_Device->CreateSamplerState(&sampDesc, &m_SamplerState);

    // --- No-cull rasterizer state (yaprak/grass modelleri icin) ---
    {
        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        rd.DepthClipEnable = TRUE;
        m_Device->CreateRasterizerState(&rd, &m_NoCullRS);
    }

    // --- White 1x1 fallback texture (model vertex-color rendering icin) ---
    {
        uint32_t whitePixel = 0xFFFFFFFF;
        D3D11_TEXTURE2D_DESC wtd{};
        wtd.Width = 1; wtd.Height = 1; wtd.MipLevels = 1; wtd.ArraySize = 1;
        wtd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        wtd.SampleDesc.Count = 1; wtd.Usage = D3D11_USAGE_IMMUTABLE;
        wtd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA wsd{};
        wsd.pSysMem = &whitePixel; wsd.SysMemPitch = 4;
        ID3D11Texture2D* wTex = nullptr;
        if (SUCCEEDED(m_Device->CreateTexture2D(&wtd, &wsd, &wTex)))
        {
            m_Device->CreateShaderResourceView(wTex, nullptr, &m_WhiteFallback);
            wTex->Release();
        }
    }

    // --- Black 1x1 fallback texture (empty splat weights icin) ---
    {
        uint32_t blackPixel = 0x00000000;
        D3D11_TEXTURE2D_DESC btd{};
        btd.Width = 1; btd.Height = 1; btd.MipLevels = 1; btd.ArraySize = 1;
        btd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        btd.SampleDesc.Count = 1; btd.Usage = D3D11_USAGE_IMMUTABLE;
        btd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA bsd{};
        bsd.pSysMem = &blackPixel; bsd.SysMemPitch = 4;
        ID3D11Texture2D* bTex = nullptr;
        if (SUCCEEDED(m_Device->CreateTexture2D(&btd, &bsd, &bTex)))
        {
            m_Device->CreateShaderResourceView(bTex, nullptr, &m_BlackFallback);
            bTex->Release();
        }
    }

    if (m_TextureView)
        OutputDebugString(L"[DX11] TextureView OK\n");
    else
        OutputDebugString(L"[DX11] TextureView is NULL\n");

    // ============================================
    //  SKINNED PIPELINE â€” GPU skeletal animation
    // ============================================
    {
        const char* skinnedVsCode = R"(
                cbuffer CBPerObject : register(b0)
                {
                    matrix worldViewProj;
                    matrix world;
                    float4 materialFlags;
                    float4 materialFlags2;
                };

                cbuffer CBClipPlane : register(b2)
                {
                    float4 gClipPlane;
                    float4 gClipEnabled;
                };

                #define MAX_POINT_LIGHTS 4
                #define MAX_SPOT_LIGHTS  2
                struct PointLight { float3 Position; float Range; float3 Color; float Intensity; };
                struct SpotLight  { float3 Position; float Range; float3 Direction; float InnerCos; float3 Color; float OuterCos; };

                cbuffer CBLighting : register(b1)
                {
                    float4     dirLightDir;
                    float4     dirLightColor;
                    float4     ambientColor;
                    float4     cameraPos;
                    PointLight pointLights[MAX_POINT_LIGHTS];
                    SpotLight  spotLights[MAX_SPOT_LIGHTS];
                    float4     lightCounts;
                    matrix     lightViewProj;
                    float4     shadowParams;
                    float4     fogParams;
                    float4     fogColor;
                };

                cbuffer CBBones : register(b3)
                {
                    matrix bones[128];
                };
                struct VS_IN
                {
                    float3 pos      : POSITION;
                    float3 normal   : NORMAL;
                    float4 color    : COLOR;
                    float2 tex      : TEXCOORD;
                    int4   boneIDs  : BLENDINDICES;
                    float4 weights  : BLENDWEIGHT;
                };
                struct PS_IN
                {
                    float4 pos        : SV_POSITION;
                    float3 worldPos   : WORLDPOS;
                    float3 worldNorm  : NORMAL;
                    float4 color      : COLOR;
                    float2 tex        : TEXCOORD;
                    float4 shadowCoord: TEXCOORD1;
                    float  clipDist   : SV_ClipDistance0;
                };
                PS_IN main(VS_IN input)
                {
                    float4 skinPos  = float4(0,0,0,0);
                    float3 skinNorm = float3(0,0,0);
                    [unroll] for (int i = 0; i < 4; i++)
                    {
                        int   id = max(0, input.boneIDs[i]);
                        float w  = input.weights[i];
                        skinPos  += mul(float4(input.pos, 1), bones[id]) * w;
                        skinNorm += mul(input.normal, (float3x3)bones[id]) * w;
                    }
                    float tw = input.weights.x + input.weights.y + input.weights.z + input.weights.w;
                    if (tw < 0.001)
                    {
                        skinPos  = float4(input.pos, 1);
                        skinNorm = input.normal;
                    }
                    skinNorm = normalize(skinNorm);
                    float4 wp = mul(skinPos, world);
                    PS_IN o;
                    o.pos        = mul(skinPos, worldViewProj);
                    o.worldPos   = wp.xyz;
                    o.worldNorm  = normalize(mul(skinNorm, (float3x3)world));
                    o.color      = input.color;
                    o.tex        = input.tex;
                    o.shadowCoord = mul(wp, lightViewProj);
                    o.clipDist = (gClipEnabled.x > 0.5)
                        ? dot(float4(wp.xyz, 1.0), gClipPlane)
                        : 1.0;
                    return o;
                }
            )";

        ID3DBlob* skinnedBlob = nullptr;
        ID3DBlob* skinnedErr = nullptr;
        hr = D3DCompile(skinnedVsCode, strlen(skinnedVsCode), nullptr, nullptr, nullptr,
            "main", "vs_5_0", 0, 0, &skinnedBlob, &skinnedErr);
        if (skinnedErr)
        {
            OutputDebugStringA((const char*)skinnedErr->GetBufferPointer());
            skinnedErr->Release();
        }
        if (SUCCEEDED(hr) && skinnedBlob)
        {
            m_Device->CreateVertexShader(skinnedBlob->GetBufferPointer(),
                skinnedBlob->GetBufferSize(), nullptr, &m_SkinnedVS);

            D3D11_INPUT_ELEMENT_DESC skinnedLayout[] =
            {
                {"POSITION",     0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"NORMAL",       0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"COLOR",        0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"TEXCOORD",     0, DXGI_FORMAT_R32G32_FLOAT,       0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_SINT,  0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"BLENDWEIGHT",  0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64, D3D11_INPUT_PER_VERTEX_DATA, 0},
            };
            m_Device->CreateInputLayout(skinnedLayout, 6,
                skinnedBlob->GetBufferPointer(), skinnedBlob->GetBufferSize(),
                &m_SkinnedInputLayout);

            skinnedBlob->Release();
            OutputDebugStringA("[DX11] Skinned pipeline hazir.\n");
        }
        else
        {
            OutputDebugStringA("[DX11] Skinned VS derleme hatasi!\n");
        }

        // Bone constant buffer (b3: 128 matrices)
        D3D11_BUFFER_DESC boneBd{};
        boneBd.Usage = D3D11_USAGE_DEFAULT;
        boneBd.ByteWidth = sizeof(DirectX::XMFLOAT4X4) * 128;
        boneBd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        m_Device->CreateBuffer(&boneBd, nullptr, &m_BoneBuffer);
    }

    // --- Sky pipeline (delegated to dedicated subsystem) ---
    if (!m_SkyRenderer.Initialize(m_Device))
        OutputDebugStringA("[DX11] SkyRenderer init BASARISIZ!\n");

    // ============================================
    //  SHADOW MAP RESOURCES
    // ============================================
    {
        D3D11_TEXTURE2D_DESC smDesc{};
        smDesc.Width = SHADOW_MAP_SIZE;
        smDesc.Height = SHADOW_MAP_SIZE;
        smDesc.MipLevels = 1;
        smDesc.ArraySize = 1;
        smDesc.Format = DXGI_FORMAT_R32_TYPELESS;
        smDesc.SampleDesc.Count = 1;
        smDesc.Usage = D3D11_USAGE_DEFAULT;
        smDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        m_Device->CreateTexture2D(&smDesc, nullptr, &m_ShadowMapTex);

        D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
        dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
        dsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        m_Device->CreateDepthStencilView(m_ShadowMapTex, &dsvDesc, &m_ShadowDSV);

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = DXGI_FORMAT_R32_FLOAT;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;
        m_Device->CreateShaderResourceView(m_ShadowMapTex, &srvDesc, &m_ShadowSRV);

        // Comparison sampler for PCF
        D3D11_SAMPLER_DESC cmpDesc{};
        cmpDesc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        cmpDesc.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
        cmpDesc.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;
        cmpDesc.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
        cmpDesc.BorderColor[0] = 1.0f;
        cmpDesc.BorderColor[1] = 1.0f;
        cmpDesc.BorderColor[2] = 1.0f;
        cmpDesc.BorderColor[3] = 1.0f;
        cmpDesc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        m_Device->CreateSamplerState(&cmpDesc, &m_ShadowSampler);

        // Shadow depth-only VS (position only, no lighting)
        const char* shadowVsCode = R"(
                cbuffer CBPerObject : register(b0)
                {
                    matrix worldViewProj;
                    matrix world;
                    float4 materialFlags;
                    float4 materialFlags2;
                    float4 materialPBR;
                };
                struct VS_IN
                {
                    float3 pos    : POSITION;
                    float3 normal : NORMAL;
                    float4 color  : COLOR;
                    float2 tex    : TEXCOORD;
                };
                float4 main(VS_IN input) : SV_POSITION
                {
                    return mul(float4(input.pos, 1), worldViewProj);
                }
            )";

        ID3DBlob* shadowVsBlob = nullptr;
        ID3DBlob* shadowErr = nullptr;
        hr = D3DCompile(shadowVsCode, strlen(shadowVsCode), nullptr, nullptr, nullptr,
            "main", "vs_5_0", 0, 0, &shadowVsBlob, &shadowErr);
        if (shadowErr) { OutputDebugStringA((const char*)shadowErr->GetBufferPointer()); shadowErr->Release(); }
        if (SUCCEEDED(hr) && shadowVsBlob)
        {
            m_Device->CreateVertexShader(shadowVsBlob->GetBufferPointer(),
                shadowVsBlob->GetBufferSize(), nullptr, &m_ShadowVS);
            m_Device->CreateInputLayout(layout, 4,
                shadowVsBlob->GetBufferPointer(), shadowVsBlob->GetBufferSize(), &m_ShadowIL);
            shadowVsBlob->Release();
            OutputDebugStringA("[DX11] Shadow pipeline hazir.\n");
        }

        const char* instancedShadowVsCode = R"(
                cbuffer CBPerObject : register(b0)
                {
                    matrix lightViewProj;
                    matrix unusedWorld;
                    float4 materialFlags;
                    float4 materialFlags2;
                    float4 materialPBR;
                };
                struct VS_IN
                {
                    float3 pos    : POSITION;
                    float3 normal : NORMAL;
                    float4 color  : COLOR;
                    float2 tex    : TEXCOORD;
                    float4 i0     : INSTANCEWORLD0;
                    float4 i1     : INSTANCEWORLD1;
                    float4 i2     : INSTANCEWORLD2;
                    float4 i3     : INSTANCEWORLD3;
                };
                float4 main(VS_IN input) : SV_POSITION
                {
                    float4x4 world = float4x4(input.i0, input.i1, input.i2, input.i3);
                    float4 wp = mul(float4(input.pos, 1), world);
                    return mul(wp, lightViewProj);
                }
            )";

        ID3DBlob* instShadowBlob = nullptr;
        ID3DBlob* instShadowErr = nullptr;
        hr = D3DCompile(instancedShadowVsCode, strlen(instancedShadowVsCode), nullptr, nullptr, nullptr,
            "main", "vs_5_0", 0, 0, &instShadowBlob, &instShadowErr);
        if (instShadowErr) { OutputDebugStringA((const char*)instShadowErr->GetBufferPointer()); instShadowErr->Release(); }
        if (SUCCEEDED(hr) && instShadowBlob)
        {
            m_Device->CreateVertexShader(instShadowBlob->GetBufferPointer(),
                instShadowBlob->GetBufferSize(), nullptr, &m_InstancedShadowVS);
            D3D11_INPUT_ELEMENT_DESC instancedShadowLayout[] =
            {
                {"POSITION",      0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA,   0},
                {"NORMAL",        0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA,   0},
                {"COLOR",         0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA,   0},
                {"TEXCOORD",      0, DXGI_FORMAT_R32G32_FLOAT,       0, 40, D3D11_INPUT_PER_VERTEX_DATA,   0},
                {"INSTANCEWORLD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,  0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
                {"INSTANCEWORLD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
                {"INSTANCEWORLD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
                {"INSTANCEWORLD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
            };
            m_Device->CreateInputLayout(instancedShadowLayout, 8,
                instShadowBlob->GetBufferPointer(), instShadowBlob->GetBufferSize(), &m_InstancedShadowIL);
            instShadowBlob->Release();
            OutputDebugStringA("[DX11] Instanced shadow pipeline hazir.\n");
        }

        // Skinned shadow VS â€” same depth-only output but applies bone palette so
        // animated meshes cast properly deformed shadows. Reuses CBBones at b3.
        const char* skinnedShadowVsCode = R"(
                cbuffer CBPerObject : register(b0)
                {
                    matrix worldViewProj;
                    matrix world;
                    float4 materialFlags;
                    float4 materialFlags2;
                    float4 materialPBR;
                };
                cbuffer CBBones : register(b3)
                {
                    matrix bones[128];
                };
                struct VS_IN
                {
                    float3 pos      : POSITION;
                    float3 normal   : NORMAL;
                    float4 color    : COLOR;
                    float2 tex      : TEXCOORD;
                    int4   boneIDs  : BLENDINDICES;
                    float4 weights  : BLENDWEIGHT;
                };
                float4 main(VS_IN input) : SV_POSITION
                {
                    float4 skinPos = float4(0,0,0,0);
                    [unroll] for (int i = 0; i < 4; i++)
                    {
                        int   id = max(0, input.boneIDs[i]);
                        float w  = input.weights[i];
                        skinPos += mul(float4(input.pos, 1), bones[id]) * w;
                    }
                    float tw = input.weights.x + input.weights.y + input.weights.z + input.weights.w;
                    if (tw < 0.001) skinPos = float4(input.pos, 1);
                    return mul(skinPos, worldViewProj);
                }
            )";

        ID3DBlob* skShadowBlob = nullptr;
        ID3DBlob* skShadowErr = nullptr;
        hr = D3DCompile(skinnedShadowVsCode, strlen(skinnedShadowVsCode), nullptr, nullptr, nullptr,
            "main", "vs_5_0", 0, 0, &skShadowBlob, &skShadowErr);
        if (skShadowErr) { OutputDebugStringA((const char*)skShadowErr->GetBufferPointer()); skShadowErr->Release(); }
        if (SUCCEEDED(hr) && skShadowBlob)
        {
            m_Device->CreateVertexShader(skShadowBlob->GetBufferPointer(),
                skShadowBlob->GetBufferSize(), nullptr, &m_SkinnedShadowVS);

            D3D11_INPUT_ELEMENT_DESC skinnedLayout[] =
            {
                {"POSITION",     0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"NORMAL",       0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"COLOR",        0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"TEXCOORD",     0, DXGI_FORMAT_R32G32_FLOAT,       0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_SINT,  0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"BLENDWEIGHT",  0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64, D3D11_INPUT_PER_VERTEX_DATA, 0},
            };
            m_Device->CreateInputLayout(skinnedLayout, 6,
                skShadowBlob->GetBufferPointer(), skShadowBlob->GetBufferSize(), &m_SkinnedShadowIL);
            skShadowBlob->Release();
            OutputDebugStringA("[DX11] Skinned shadow pipeline hazir.\n");
        }
        else
        {
            OutputDebugStringA("[DX11] Skinned shadow VS derleme hatasi!\n");
        }
    }

    // --- Water pipeline (dedicated subsystem) ---
    if (!m_WaterRenderer.Initialize(m_Device))
        OutputDebugStringA("[DX11] WaterRenderer init BASARISIZ!\n");
    // Rastertek tut. 31 reflection/refraction RTT'leri — backbuffer cozunurlugunun
    // 1/downscale(quality) kati. Default Medium = 1/2 yari cozunurluk; bozulmus
    // su yansimasinda kalite kaybi gozle ayirt edilemez ama VRAM/fillrate ~4x dusuk.
    {
        const int ds   = DownscaleFromWaterRTTQuality(m_WaterRTTQuality);
        const int rttW = (std::max)(1, m_Width  / ds);
        const int rttH = (std::max)(1, m_Height / ds);
        if (!m_WaterRenderer.InitializeRTTs(m_Device, rttW, rttH))
            OutputDebugStringA("[DX11] WaterRenderer RTT init BASARISIZ!\n");
    }

    if (!m_WeaponEffectRenderer.Initialize(m_Device))
        OutputDebugStringA("[DX11] WeaponEffectRenderer init BASARISIZ!\n");


    // --- Direct2D overlay (delegated to dedicated subsystem) ---
    if (!m_UI.Initialize(m_SwapChain, m_Device, m_Context, m_RenderTargetView))
        OutputDebugStringA("[DX11] UIRenderer init basarisiz!\n");
    else
        OutputDebugStringA("[DX11] UIRenderer hazir.\n");

    return true;
}

void DX11Renderer::BeginFrame(float r, float g, float b)
{
    float color[4] = { r, g, b, 1.0f };
    m_Context->OMSetRenderTargets(1, &m_RenderTargetView, m_DepthStencilView);
    m_Context->ClearRenderTargetView(m_RenderTargetView, color);
    m_Context->ClearDepthStencilView(m_DepthStencilView, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
}

void DX11Renderer::EndFrame()
{
    // HARD FPS cap mantigi:
    //   MaxFPS > 0  -> Present SyncInterval = 0 (limiter host loop'ta kitliyor).
    //                  VSync acik olsa bile Present'i monitore kitlemiyoruz; aksi
    //                  halde 240Hz ekranda 240 FPS olurdu, soft limiter is gormezdi.
    //   MaxFPS <= 0 -> uncapped mod; VSync ayari devreye girer (1 veya 0).
    UINT syncInterval;
    if (m_MaxFPS > 0)
        syncInterval = 0;
    else
        syncInterval = m_VSync ? 1 : 0;

    m_SwapChain->Present(syncInterval, 0);
}

void DX11Renderer::SetVegetationAlphaCutoff(float cutoff)
{
    m_VegAlphaCutoffOverride = cutoff;
}

void DX11Renderer::SetVegetationForceDoubleSided(int mode)
{
    m_VegForceDoubleSided = mode;
}

void DX11Renderer::PrepareScene()
{
    m_Context->IASetInputLayout(m_InputLayout);
    m_Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_Context->VSSetShader(m_VertexShader, nullptr, 0);
    m_Context->PSSetShader(m_PixelShader, nullptr, 0);
    m_Context->VSSetConstantBuffers(0, 1, &m_ConstantBuffer);
    m_Context->VSSetConstantBuffers(1, 1, &m_LightBuffer);
    m_Context->PSSetConstantBuffers(0, 1, &m_ConstantBuffer);
    m_Context->PSSetConstantBuffers(1, 1, &m_LightBuffer);
    m_Context->PSSetSamplers(0, 1, &m_SamplerState);

    // Clip plane (b2) — Rastertek tut. 31; her shader'a baglanir cunku
    // skinned VS de ayni slotu paylasir.
    if (m_ClipPlaneBuffer)
        m_Context->VSSetConstantBuffers(2, 1, &m_ClipPlaneBuffer);

    // Bind hover highlight buffer (b4)
    if (m_HoverBuffer)
        m_Context->PSSetConstantBuffers(4, 1, &m_HoverBuffer);

    // Bind shadow map and comparison sampler
    if (m_ShadowSRV)
        m_Context->PSSetShaderResources(6, 1, &m_ShadowSRV);
    if (m_ShadowSampler)
        m_Context->PSSetSamplers(1, 1, &m_ShadowSampler);
}

// =============================================================
//  Rastertek tut. 31 — clip plane / pass yardimcilari
// =============================================================
void DX11Renderer::SetClipPlane(const DirectX::XMFLOAT4& plane, bool enabled)
{
    if (!m_ClipPlaneBuffer || !m_Context) return;
    struct { DirectX::XMFLOAT4 plane; DirectX::XMFLOAT4 enabled; } data;
    data.plane   = plane;
    data.enabled = { enabled ? 1.0f : 0.0f, 0, 0, 0 };
    m_Context->UpdateSubresource(m_ClipPlaneBuffer, 0, nullptr, &data, 0, 0);
}

void DX11Renderer::SetBackBufferRenderTarget()
{
    if (!m_Context) return;
    m_Context->OMSetRenderTargets(1, &m_RenderTargetView, m_DepthStencilView);
    D3D11_VIEWPORT vp{};
    vp.Width    = static_cast<float>(m_Width);
    vp.Height   = static_cast<float>(m_Height);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    m_Context->RSSetViewports(1, &vp);
}

void DX11Renderer::SetSkipWaterDraw(bool v)
{
    m_SkipWaterDraw = v;
}

void DX11Renderer::SetReflectionViewMatrix(const DirectX::XMMATRIX& m)
{
    m_ReflectionView = m;
    m_HasReflectionView = true;
}

void DX11Renderer::ClearReflectionViewMatrix()
{
    m_HasReflectionView = false;
}

void DX11Renderer::SetWaterRefRefrParams(float scale, float lerp)
{
    if (scale < 0.0f) scale = 0.0f; else if (scale > 1.0f) scale = 1.0f;
    if (lerp  < 0.0f) lerp  = 0.0f; else if (lerp  > 1.0f) lerp  = 1.0f;
    m_WaterRefRefrParams.x = scale;
    m_WaterRefRefrParams.y = lerp;
}

DirectX::XMFLOAT2 DX11Renderer::GetWaterRefRefrParams() const
{
    return m_WaterRefRefrParams;
}

void DX11Renderer::BeginReflectionPass() { m_WaterRenderer.BeginReflectionPass(m_Context); }
void DX11Renderer::EndReflectionPass()
{
    m_WaterRenderer.EndReflectionPass(m_Context);
    // Pass sonu garantisi (Rastertek tut. 31): backbuffer RTV+DSV+main viewport restore,
    // ve clip plane'i kapali default state'e cek (main pass'te entity'ler clip'lenmesin).
    SetBackBufferRenderTarget();
    SetClipPlane({ 0.f, 0.f, 0.f, 0.f }, false);
#ifdef _DEBUG
    char buf[160];
    sprintf_s(buf, "[DX11] EndReflectionPass: RTV/DSV/viewport=%dx%d restored, clipPlane=disabled\n",
              m_Width, m_Height);
    OutputDebugStringA(buf);
#endif
}
void DX11Renderer::BeginRefractionPass() { m_WaterRenderer.BeginRefractionPass(m_Context); }
void DX11Renderer::EndRefractionPass()
{
    m_WaterRenderer.EndRefractionPass(m_Context);
    SetBackBufferRenderTarget();
    SetClipPlane({ 0.f, 0.f, 0.f, 0.f }, false);
#ifdef _DEBUG
    char buf[160];
    sprintf_s(buf, "[DX11] EndRefractionPass: RTV/DSV/viewport=%dx%d restored, clipPlane=disabled\n",
              m_Width, m_Height);
    OutputDebugStringA(buf);
#endif
}

void DX11Renderer::OnWindowResize(int newWidth, int newHeight)
{
    if (!m_Device) return;
    if (newWidth  < 1) newWidth  = 1;
    if (newHeight < 1) newHeight = 1;
    // Backbuffer / DSV resize'i bu commit'in scope'unda DEGIL — host kendi
    // ResizeBuffers akisi ekleyince viewport restore SetBackBufferRenderTarget
    // uzerinden m_Width/m_Height kullanir, dolayisiyla onlari guncelliyoruz.
    m_Width  = newWidth;
    m_Height = newHeight;
    // Su RTT'leri quality-derived downscale ile birlikte yeniden olustur.
    const int ds   = DownscaleFromWaterRTTQuality(m_WaterRTTQuality);
    const int rttW = (std::max)(1, m_Width  / ds);
    const int rttH = (std::max)(1, m_Height / ds);
    m_WaterRenderer.OnResize(m_Device, rttW, rttH);
}

void DX11Renderer::SetWaterRTTQuality(WaterRTTQuality q)
{
    if (!m_Device) { m_WaterRTTQuality = q; return; }
    // Ayni kalite tekrar set edilirse no-op (gereksiz GPU isi yok).
    if (q == m_WaterRTTQuality && m_WaterRenderer.HasRTTs()) return;

    m_WaterRTTQuality = q;
    const int ds   = DownscaleFromWaterRTTQuality(q);
    const int rttW = (std::max)(1, m_Width  / ds);
    const int rttH = (std::max)(1, m_Height / ds);

    const char* qname =
        (q == WaterRTTQuality::Low)    ? "Low"    :
        (q == WaterRTTQuality::Medium) ? "Medium" : "High";
    char buf[160];
    sprintf_s(buf, "[DX11] Water RTT quality changed: %s, downscale=%d, target=%dx%d\n",
              qname, ds, rttW, rttH);
    OutputDebugStringA(buf);

    m_WaterRenderer.OnResize(m_Device, rttW, rttH);
}

void DX11Renderer::SetHoverParams(float hoverAmount, float r, float g, float b, float totalTime)
{
    if (!m_HoverBuffer || !m_Context) return;
    struct { XMFLOAT4 hoverData; XMFLOAT4 highlightColor; } data;
    data.hoverData = { hoverAmount, totalTime, 0.0f, 0.0f };
    data.highlightColor = { r, g, b, 0.0f };
    m_Context->UpdateSubresource(m_HoverBuffer, 0, nullptr, &data, 0, 0);
}

void DX11Renderer::ClearHoverParams()
{
    SetHoverParams(0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
}

void DX11Renderer::SetGhostMode(float alpha)
{
    if (!m_HoverBuffer || !m_Context) return;
    struct { XMFLOAT4 hoverData; XMFLOAT4 highlightColor; } data;
    data.hoverData = { 0.55f, 0.0f, alpha, 0.0f };
    data.highlightColor = { 0.3f, 0.85f, 0.5f, 0.0f };
    m_Context->UpdateSubresource(m_HoverBuffer, 0, nullptr, &data, 0, 0);
    if (m_AlphaBlendState)
    {
        float blendFactor[4] = { 0, 0, 0, 0 };
        m_Context->OMSetBlendState(m_AlphaBlendState, blendFactor, 0xFFFFFFFF);
    }
}

void DX11Renderer::ClearGhostMode()
{
    ClearHoverParams();
    m_Context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
}

void DX11Renderer::SetEntityFadeAlpha(float alpha)
{
    if (!m_HoverBuffer || !m_Context) return;
    if (alpha > 0.999f)
    {
        // Full visible: blend kapali kalsin, hover slot temiz olsun.
        ClearEntityFadeAlpha();
        return;
    }
    if (alpha < 0.0f) alpha = 0.0f;

    // Shader'da CBHoverParams.hoverData.z global alpha multiplier olarak
    // kullaniliyor (output.a *= z when z > 0.001). hoverAmount=0 birakarak
    // GhostMode'in yesil tint/glow etkilerinden uzak duruyoruz.
    struct { DirectX::XMFLOAT4 hoverData; DirectX::XMFLOAT4 highlightColor; } data{};
    data.hoverData = { 0.0f, 0.0f, alpha, 0.0f };
    data.highlightColor = { 0.0f, 0.0f, 0.0f, 0.0f };
    m_Context->UpdateSubresource(m_HoverBuffer, 0, nullptr, &data, 0, 0);

    if (m_AlphaBlendState)
    {
        float blendFactor[4] = { 0, 0, 0, 0 };
        m_Context->OMSetBlendState(m_AlphaBlendState, blendFactor, 0xFFFFFFFF);
    }
}

void DX11Renderer::ClearEntityFadeAlpha()
{
    ClearHoverParams();
    if (m_Context)
        m_Context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
}

void DX11Renderer::DrawMesh(const Mesh& mesh,
    const DirectX::XMMATRIX& world,
    const DirectX::XMMATRIX& view,
    const DirectX::XMMATRIX& proj,
    Material* material)
{
    using namespace DirectX;

    CBPerObject cb{};
    XMStoreFloat4x4(&cb.WorldViewProj, XMMatrixTranspose(world * view * proj));
    XMStoreFloat4x4(&cb.World, XMMatrixTranspose(world));
    cb.MaterialFlags = { 0.0f, 0.0f, 0.0f, 0.0f };
    cb.MaterialFlags2 = { 0.0f, 0.0f, 0.0f, 0.0f };

    if (material && material->HasNormalMap())
    {
        cb.MaterialFlags2.x = 1.0f;
        ID3D11ShaderResourceView* normSrv = material->GetNormalView();
        m_Context->PSSetShaderResources(5, 1, &normSrv);
    }

    if (m_NoShadowReceive)
        cb.MaterialFlags2.y = 1.0f;

    m_Context->UpdateSubresource(m_ConstantBuffer, 0, nullptr, &cb, 0, 0);

    ID3D11ShaderResourceView* srv = (material && material->HasTexture())
        ? material->GetTextureView()
        : m_TextureView;
    if (srv)
        m_Context->PSSetShaderResources(0, 1, &srv);

    mesh.Draw(m_Context);

    // Clear normal map slot
    if (material && material->HasNormalMap())
    {
        ID3D11ShaderResourceView* nullSRV = nullptr;
        m_Context->PSSetShaderResources(5, 1, &nullSRV);
    }
}

void DX11Renderer::DrawModel(Model& model,
    const DirectX::XMMATRIX& world,
    const DirectX::XMMATRIX& view,
    const DirectX::XMMATRIX& proj,
    Material* material,
    bool noCull)
{
    using namespace DirectX;

    XMMATRIX drawWorld = world;
    const bool mirrorLocalX = model.MirrorLocalXOnDraw();
    if (mirrorLocalX)
        drawWorld = XMMatrixScaling(-1.0f, 1.0f, 1.0f) * drawWorld;

    CBPerObject cb{};
    XMStoreFloat4x4(&cb.WorldViewProj, XMMatrixTranspose(drawWorld * view * proj));
    XMStoreFloat4x4(&cb.World, XMMatrixTranspose(drawWorld));
    cb.MaterialFlags = { 0.0f, 0.0f, 0.0f, 0.0f };
    cb.MaterialFlags2 = { 0.0f, 0.0f, 0.0f, 0.0f };

    if (material && material->HasNormalMap())
    {
        cb.MaterialFlags2.x = 1.0f;
        ID3D11ShaderResourceView* normSrv = material->GetNormalView();
        m_Context->PSSetShaderResources(5, 1, &normSrv);
    }

    if (m_NoShadowReceive)
        cb.MaterialFlags2.y = 1.0f;

    // GPU skinning: kemikli model icin skinned pipeline'a gec
    bool skinned = model.HasSkinning() && model.GetBoneCount() > 0 && m_SkinnedVS;
    if (skinned)
    {
        m_Context->VSSetConstantBuffers(3, 1, &m_BoneBuffer);
        m_Context->IASetInputLayout(m_SkinnedInputLayout);
        m_Context->VSSetShader(m_SkinnedVS, nullptr, 0);
    }

    // Save current rasterizer state once so we can restore after per-submesh
    // overrides (foliage AlphaClip submeshes need CULL_NONE).
    ID3D11RasterizerState* prevRS = nullptr;
    m_Context->RSGetState(&prevRS);

    // Force no-cull for the whole model when caller requested it (legacy path).
    bool callerForcedNoCull = (noCull || mirrorLocalX) && m_NoCullRS;
    if (callerForcedNoCull)
        m_Context->RSSetState(m_NoCullRS);

    ID3D11ShaderResourceView* fallbackSrv = (material && material->HasTexture())
        ? material->GetTextureView()
        : m_WhiteFallback;

    UINT stride = skinned ? sizeof(SkinnedVertex) : sizeof(Vertex);
    UINT offset = 0;
    bool currentNoCull = callerForcedNoCull;

    const auto& submeshes = model.GetSubMeshes();
    for (size_t subMeshIndex = 0; subMeshIndex < submeshes.size(); subMeshIndex++)
    {
        const auto& sub = submeshes[subMeshIndex];
        if (!sub.Visible)
            continue;

        if (skinned)
        {
            XMFLOAT4X4 boneData[128]{};
            model.GetSubMeshBoneMatrices(subMeshIndex, boneData, 128);
            m_Context->UpdateSubresource(m_BoneBuffer, 0, nullptr, boneData, 0, 0);
        }

        // Per-submesh material flags
        cb.MaterialFlags2.w = (sub.Mode == AlphaMode::AlphaClip)
                              ? sub.AlphaCutoff : 0.0f;

        // Vegetation alpha cutoff runtime override (/veg alpha N).
        // Sadece vegetation+AlphaClip submesh'lerine uygulanir; agac/cim
        // disindaki AlphaClip materyalleri (orn. cit, telorgu) etkilenmez.
        if (sub.IsVegetation && sub.Mode == AlphaMode::AlphaClip &&
            m_VegAlphaCutoffOverride >= 0.0f)
        {
            cb.MaterialFlags2.w = m_VegAlphaCutoffOverride;
        }

        // Per-submesh material PBR
        cb.MaterialPBR.x = sub.Roughness;
        cb.MaterialPBR.y = sub.Metallic;
        cb.MaterialPBR.z = sub.Specular;
        cb.MaterialPBR.w = sub.IsAnimalMaterial ? 2.0f : (sub.IsBarkMaterial ? 1.0f : 0.0f);

        // HasRoughness map + diffuse texture presence for foliage color-only FBX fallback
        cb.MaterialFlags.x = sub.RoughnessTexture != nullptr ? 1.0f : 0.0f;
        cb.MaterialFlags.y = (sub.HasDiffuseTexture || (material && material->HasTexture())) ? 1.0f : 0.0f;

        m_Context->UpdateSubresource(m_ConstantBuffer, 0, nullptr, &cb, 0, 0);

        // Per-submesh rasterizer (double-sided foliage)
        bool wantNoCull = callerForcedNoCull || sub.DoubleSided;
        // /veg doublesided on|off override (vegetation only).
        if (sub.IsVegetation && m_VegForceDoubleSided >= 0)
            wantNoCull = (m_VegForceDoubleSided > 0) || callerForcedNoCull;
        if (wantNoCull != currentNoCull)
        {
            m_Context->RSSetState(wantNoCull ? m_NoCullRS : prevRS);
            currentNoCull = wantNoCull;
        }

        ID3D11ShaderResourceView* tex = sub.DiffuseTexture.Get()
            ? sub.DiffuseTexture.Get() : fallbackSrv;
        if (tex)
            m_Context->PSSetShaderResources(0, 1, &tex);

        ID3D11ShaderResourceView* roughTex = sub.RoughnessTexture.Get();
        if (roughTex)
            m_Context->PSSetShaderResources(1, 1, &roughTex);

        m_Context->IASetVertexBuffers(0, 1, sub.VertexBuffer.GetAddressOf(), &stride, &offset);
        m_Context->IASetIndexBuffer(sub.IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
        m_Context->DrawIndexed(sub.IndexCount, 0, 0);
    }

    // Restore rasterizer state
    m_Context->RSSetState(prevRS);
    if (prevRS) prevRS->Release();

    // Reset alpha cutoff so subsequent draw calls (otherEntities, terrain)
    // start from a clean Opaque state.
    cb.MaterialFlags2.w = 0.0f;
    cb.MaterialFlags.x = 0.0f; // reset roughness flag
    cb.MaterialFlags.y = 0.0f;
    m_Context->UpdateSubresource(m_ConstantBuffer, 0, nullptr, &cb, 0, 0);

    // Skinned pipeline'i geri al
    if (skinned)
    {
        m_Context->IASetInputLayout(m_InputLayout);
        m_Context->VSSetShader(m_VertexShader, nullptr, 0);
    }

    // Clear normal map and roughness map slots
    if (material && material->HasNormalMap())
    {
        ID3D11ShaderResourceView* nullSRV = nullptr;
        m_Context->PSSetShaderResources(5, 1, &nullSRV);
    }
    ID3D11ShaderResourceView* nullSRV = nullptr;
    m_Context->PSSetShaderResources(1, 1, &nullSRV);
}

bool DX11Renderer::EnsureInstanceBuffer(unsigned int instanceCount)
{
    if (!m_Device || instanceCount == 0)
        return false;

    if (m_InstanceBuffer && m_InstanceBufferCapacity >= instanceCount)
        return true;

    if (m_InstanceBuffer)
    {
        m_InstanceBuffer->Release();
        m_InstanceBuffer = nullptr;
        m_InstanceBufferCapacity = 0;
    }

    unsigned int capacity = m_InstanceBufferCapacity > 0 ? m_InstanceBufferCapacity : 64;
    while (capacity < instanceCount)
        capacity *= 2;

    D3D11_BUFFER_DESC bd{};
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.ByteWidth = sizeof(InstanceWorld) * capacity;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    if (FAILED(m_Device->CreateBuffer(&bd, nullptr, &m_InstanceBuffer)))
        return false;

    m_InstanceBufferCapacity = capacity;
    return true;
}

void DX11Renderer::DrawModelInstanced(Model& model,
    const DirectX::XMFLOAT4X4* worlds,
    unsigned int instanceCount,
    const DirectX::XMMATRIX& view,
    const DirectX::XMMATRIX& proj,
    Material* material,
    bool noCull)
{
    using namespace DirectX;

    if (!worlds || instanceCount == 0)
        return;

    if (model.HasSkinning() || !m_InstancedVS || !m_InstancedInputLayout || !EnsureInstanceBuffer(instanceCount))
    {
        for (unsigned int i = 0; i < instanceCount; ++i)
            DrawModel(model, XMLoadFloat4x4(&worlds[i]), view, proj, material, noCull);
        return;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(m_Context->Map(m_InstanceBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        for (unsigned int i = 0; i < instanceCount; ++i)
            DrawModel(model, XMLoadFloat4x4(&worlds[i]), view, proj, material, noCull);
        return;
    }

    auto* dst = reinterpret_cast<InstanceWorld*>(mapped.pData);
    const bool mirrorLocalX = model.MirrorLocalXOnDraw();
    for (unsigned int i = 0; i < instanceCount; ++i)
    {
        XMMATRIX world = XMLoadFloat4x4(&worlds[i]);
        if (mirrorLocalX)
            world = XMMatrixScaling(-1.0f, 1.0f, 1.0f) * world;
        XMStoreFloat4x4(&dst[i].World, world);
    }
    m_Context->Unmap(m_InstanceBuffer, 0);

    CBPerObject cb{};
    XMStoreFloat4x4(&cb.WorldViewProj, XMMatrixTranspose(view * proj));
    XMStoreFloat4x4(&cb.World, XMMatrixIdentity());
    cb.MaterialFlags = { 0.0f, 0.0f, 0.0f, 0.0f };
    cb.MaterialFlags2 = { 0.0f, 0.0f, 0.0f, 0.0f };

    if (material && material->HasNormalMap())
    {
        cb.MaterialFlags2.x = 1.0f;
        ID3D11ShaderResourceView* normSrv = material->GetNormalView();
        m_Context->PSSetShaderResources(5, 1, &normSrv);
    }

    if (m_NoShadowReceive)
        cb.MaterialFlags2.y = 1.0f;

    ID3D11RasterizerState* prevRS = nullptr;
    m_Context->RSGetState(&prevRS);

    bool callerForcedNoCull = (noCull || mirrorLocalX) && m_NoCullRS;
    if (callerForcedNoCull)
        m_Context->RSSetState(m_NoCullRS);

    m_Context->IASetInputLayout(m_InstancedInputLayout);
    m_Context->VSSetShader(m_InstancedVS, nullptr, 0);

    ID3D11ShaderResourceView* fallbackSrv = (material && material->HasTexture())
        ? material->GetTextureView()
        : m_WhiteFallback;

    UINT vertexStride = sizeof(Vertex);
    UINT instanceStride = sizeof(InstanceWorld);
    UINT offsets[] = { 0, 0 };
    bool currentNoCull = callerForcedNoCull;

    const auto& submeshes = model.GetSubMeshes();
    for (const auto& sub : submeshes)
    {
        if (!sub.Visible)
            continue;

        cb.MaterialFlags2.w = (sub.Mode == AlphaMode::AlphaClip)
                              ? sub.AlphaCutoff : 0.0f;
        if (sub.IsVegetation && sub.Mode == AlphaMode::AlphaClip &&
            m_VegAlphaCutoffOverride >= 0.0f)
        {
            cb.MaterialFlags2.w = m_VegAlphaCutoffOverride;
        }

        cb.MaterialPBR.x = sub.Roughness;
        cb.MaterialPBR.y = sub.Metallic;
        cb.MaterialPBR.z = sub.Specular;
        cb.MaterialPBR.w = sub.IsAnimalMaterial ? 2.0f : (sub.IsBarkMaterial ? 1.0f : 0.0f);
        cb.MaterialFlags.x = sub.RoughnessTexture != nullptr ? 1.0f : 0.0f;
        cb.MaterialFlags.y = (sub.HasDiffuseTexture || (material && material->HasTexture())) ? 1.0f : 0.0f;
        m_Context->UpdateSubresource(m_ConstantBuffer, 0, nullptr, &cb, 0, 0);

        bool wantNoCull = callerForcedNoCull || sub.DoubleSided;
        if (sub.IsVegetation && m_VegForceDoubleSided >= 0)
            wantNoCull = (m_VegForceDoubleSided > 0) || callerForcedNoCull;
        if (wantNoCull != currentNoCull)
        {
            m_Context->RSSetState(wantNoCull ? m_NoCullRS : prevRS);
            currentNoCull = wantNoCull;
        }

        ID3D11ShaderResourceView* tex = sub.DiffuseTexture.Get()
            ? sub.DiffuseTexture.Get() : fallbackSrv;
        if (tex)
            m_Context->PSSetShaderResources(0, 1, &tex);

        ID3D11ShaderResourceView* roughTex = sub.RoughnessTexture.Get();
        if (roughTex)
            m_Context->PSSetShaderResources(1, 1, &roughTex);

        ID3D11Buffer* buffers[] = { sub.VertexBuffer.Get(), m_InstanceBuffer };
        UINT strides[] = { vertexStride, instanceStride };
        m_Context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
        m_Context->IASetIndexBuffer(sub.IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
        m_Context->DrawIndexedInstanced(sub.IndexCount, instanceCount, 0, 0, 0);
    }

    m_Context->RSSetState(prevRS);
    if (prevRS) prevRS->Release();

    cb.MaterialFlags2.w = 0.0f;
    cb.MaterialFlags.x = 0.0f;
    cb.MaterialFlags.y = 0.0f;
    m_Context->UpdateSubresource(m_ConstantBuffer, 0, nullptr, &cb, 0, 0);

    m_Context->IASetInputLayout(m_InputLayout);
    m_Context->VSSetShader(m_VertexShader, nullptr, 0);

    if (material && material->HasNormalMap())
    {
        ID3D11ShaderResourceView* nullSRV = nullptr;
        m_Context->PSSetShaderResources(5, 1, &nullSRV);
    }
    ID3D11ShaderResourceView* nullSRV = nullptr;
    m_Context->PSSetShaderResources(1, 1, &nullSRV);
}
void DX11Renderer::DrawTerrain(const Terrain& terrain,
    const DirectX::XMMATRIX& world,
    const DirectX::XMMATRIX& view,
    const DirectX::XMMATRIX& proj,
    Material* material)
{
    using namespace DirectX;

    CBPerObject cb{};
    XMStoreFloat4x4(&cb.WorldViewProj, XMMatrixTranspose(world * view * proj));
    XMStoreFloat4x4(&cb.World, XMMatrixTranspose(world));
    cb.LayerTile0 = {
        terrain.GetLayerTextureTile(0), terrain.GetLayerTextureTile(1),
        terrain.GetLayerTextureTile(2), terrain.GetLayerTextureTile(3)
    };
    cb.LayerTile1 = {
        terrain.GetLayerTextureTile(4), terrain.GetLayerTextureTile(5),
        terrain.GetLayerTextureTile(6), terrain.GetLayerTextureTile(7)
    };

    // Terrain material flag'lari
    cb.MaterialFlags = { 0.0f, 0.0f, 0.0f, 0.0f };
    cb.MaterialFlags2 = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (material)
    {
        cb.MaterialFlags.x = material->HasRoughnessMap() ? 1.0f : 0.0f;
        cb.MaterialFlags.y = material->HasColormap() ? 1.0f : 0.0f;
        cb.MaterialFlags.z = material->HasSplatmap() ? 1.0f : 0.0f;
        cb.MaterialFlags.w = material->HasDisplacementMap() ? 1.0f : 0.0f;
        if (material->HasNormalMap())
        {
            cb.MaterialFlags2.x = 1.0f;
            ID3D11ShaderResourceView* normSrv = material->GetNormalView();
            m_Context->PSSetShaderResources(5, 1, &normSrv);
        }
    }
    // Live admin paint splat overrides the baked splatmap so the user sees strokes immediately.
    if (terrain.HasSplat())
        cb.MaterialFlags.z = 1.0f;
    // Per-layer ground textures (sampled in PS, weighted by splat RGBA channels)
    if (terrain.HasAnyLayerTexture())
        cb.MaterialFlags2.z = 1.0f;

    m_Context->UpdateSubresource(m_ConstantBuffer, 0, nullptr, &cb, 0, 0);

    // t0: diffuse
    ID3D11ShaderResourceView* srv = (material && material->HasTexture())
        ? material->GetTextureView()
        : m_TextureView;
    if (srv)
        m_Context->PSSetShaderResources(0, 1, &srv);

    // t1: roughness
    if (material && material->HasRoughnessMap()) {
        ID3D11ShaderResourceView* roughSrv = material->GetRoughnessView();
        m_Context->PSSetShaderResources(1, 1, &roughSrv);
    }
    // t2: colormap
    if (material && material->HasColormap()) {
        ID3D11ShaderResourceView* cmSrv = material->GetColormapView();
        m_Context->PSSetShaderResources(2, 1, &cmSrv);
    }
    // t3/t7: splatmaps (live admin splat uses two RGBA maps for 8 layers)
    {
        ID3D11ShaderResourceView* spSrv0 = m_BlackFallback;
        ID3D11ShaderResourceView* spSrv1 = m_BlackFallback;
        if (terrain.HasSplat())
        {
            spSrv0 = terrain.GetSplatSRV(0) ? terrain.GetSplatSRV(0) : m_BlackFallback;
            spSrv1 = terrain.GetSplatSRV(1) ? terrain.GetSplatSRV(1) : m_BlackFallback;
        }
        else if (material && material->HasSplatmap())
        {
            spSrv0 = material->GetSplatmapView();
        }
        m_Context->PSSetShaderResources(3, 1, &spSrv0);
        m_Context->PSSetShaderResources(7, 1, &spSrv1);
    }
    // t4: displacement
    if (material && material->HasDisplacementMap()) {
        ID3D11ShaderResourceView* dspSrv = material->GetDisplacementView();
        m_Context->PSSetShaderResources(4, 1, &dspSrv);
    }

    // t8..t15: per-layer ground pattern textures (use white fallback so empty
    // layers contribute nothing visually but keep the sampler well-defined).
    {
        ID3D11ShaderResourceView* layerSrvs[8] = {
            terrain.GetLayerSRV(0) ? terrain.GetLayerSRV(0) : m_WhiteFallback,
            terrain.GetLayerSRV(1) ? terrain.GetLayerSRV(1) : m_WhiteFallback,
            terrain.GetLayerSRV(2) ? terrain.GetLayerSRV(2) : m_WhiteFallback,
            terrain.GetLayerSRV(3) ? terrain.GetLayerSRV(3) : m_WhiteFallback,
            terrain.GetLayerSRV(4) ? terrain.GetLayerSRV(4) : m_WhiteFallback,
            terrain.GetLayerSRV(5) ? terrain.GetLayerSRV(5) : m_WhiteFallback,
            terrain.GetLayerSRV(6) ? terrain.GetLayerSRV(6) : m_WhiteFallback,
            terrain.GetLayerSRV(7) ? terrain.GetLayerSRV(7) : m_WhiteFallback,
        };
        m_Context->PSSetShaderResources(8, 8, layerSrvs);
    }

    terrain.Draw(m_Context);

    // Ek texture slotlarini temizle (diger draw call'lari etkilemesin)
    ID3D11ShaderResourceView* nullSRV = nullptr;
    m_Context->PSSetShaderResources(1, 1, &nullSRV);
    m_Context->PSSetShaderResources(2, 1, &nullSRV);
    m_Context->PSSetShaderResources(3, 1, &nullSRV);
    m_Context->PSSetShaderResources(4, 1, &nullSRV);
    m_Context->PSSetShaderResources(5, 1, &nullSRV);
    m_Context->PSSetShaderResources(7, 1, &nullSRV);
    {
        ID3D11ShaderResourceView* nullLayers[8] = {
            nullptr, nullptr, nullptr, nullptr,
            nullptr, nullptr, nullptr, nullptr
        };
        m_Context->PSSetShaderResources(8, 8, nullLayers);
    }
}

void DX11Renderer::SetLighting(const CBLighting& lightData)
{
    // Eger renderer-tarafinda fog override aktifse, Scene'in gonderdigi fog
    // alanlarini kendi FogSettings ile ezeriz. Bu sayede SettingsMenu /
    // Console "fog distance" slider'larini Scene'e dokunmadan degistirebilir.
    if (m_FogOverride)
    {
        CBLighting copy = lightData;
        if (m_FogSettings.Enabled)
        {
            copy.FogParams = { m_FogSettings.FogStart,
                               m_FogSettings.FogEnd,
                               m_FogSettings.FogDensity,
                               1.0f /* enabled flag */ };
            copy.FogColor  = { m_FogSettings.FogColor.x,
                               m_FogSettings.FogColor.y,
                               m_FogSettings.FogColor.z,
                               0.0f };
        }
        else
        {
            // Disabled: PS shader factor'u 0 yapsin diye start==end ve flag=0.
            copy.FogParams = { 0.0f, 0.0f, 0.0f, 0.0f };
        }
        m_Context->UpdateSubresource(m_LightBuffer, 0, nullptr, &copy, 0, 0);
        return;
    }
    m_Context->UpdateSubresource(m_LightBuffer, 0, nullptr, &lightData, 0, 0);
}

void DX11Renderer::DrawSky(const CBSky& skyData)
{
    // Delegated to the dedicated SkyRenderer subsystem. It draws a fullscreen
    // triangle with depth disabled and restores the default depth-stencil
    // state so subsequent opaque passes are unaffected.
    m_SkyRenderer.Render(m_Context, skyData);
}

void DX11Renderer::DrawWater(const Terrain& terrain,
    const DirectX::XMMATRIX& world,
    const DirectX::XMMATRIX& view,
    const DirectX::XMMATRIX& proj)
{
    using namespace DirectX;
    if (terrain.GetWidth() <= 0 || terrain.GetHeight() <= 0) return;
    const float waterY = terrain.GetWaterLevel();
    if (waterY <= -1e6f) return; // sentinel: water disabled

    // Rastertek tut. 31: reflection / refraction RTT'leri uretiliyorken
    // (Scene su pass'inda) DrawWater cagrisi atlanmali, aksi halde
    // RTT'nin uzerine cizip read-write hazard olusur.
    if (m_SkipWaterDraw) return;

    // Build a transient LakeComponent describing this terrain's water.
    // Bounds are computed from the terrain dimensions and world transform
    // (mesh is centered at the local origin, so world.r[3].xz is the center).
    const float ws = terrain.GetWorldScale();
    const float spanX = (terrain.GetWidth() - 1) * ws;
    const float spanZ = (terrain.GetHeight() - 1) * ws;
    const float cX = XMVectorGetX(world.r[3]);
    const float cZ = XMVectorGetZ(world.r[3]);

    LakeComponent lake;
    lake.SetBounds(cX - spanX * 0.5f, cZ - spanZ * 0.5f,
        cX + spanX * 0.5f, cZ + spanZ * 0.5f);
    lake.SetWaterLevel(waterY);
    // map.json'dan yuklenip SetWaterRefRefrParams ile push edilen lake tuning'i
    // (default'lara fallback ile) burada CB'ye giren transient LakeComponent'a
    // uygulayalim. Editor "WATER SETTINGS" panelinde ayarlanan slider'lar bu
    // path uzerinden gerceklesir.
    lake.Params().RefRefrParams = { m_WaterRefRefrParams.x,
                                    m_WaterRefRefrParams.y,
                                    1.0f,    // foamIntensity (shore foam guc carpani)
                                    0.12f }; // depthSoftness (UV birim, ~%12 kiyi yumusak band)
    // Rastertek tut. 31: Scene tarafindan set edilen reflection view matrisi
    // ile su shader'inin ReflectionViewProj cbuffer alanini doldur. Set
    // edilmediyse view*proj fallback kullanilir (yansima fade out).
    XMMATRIX reflVP = m_HasReflectionView ? (m_ReflectionView * proj) : (view * proj);
    XMStoreFloat4x4(&lake.Params().ReflectionViewProj, XMMatrixTranspose(reflVP));

    XMMATRIX invView = XMMatrixInverse(nullptr, view);
    XMFLOAT3 camPos{ XMVectorGetX(invView.r[3]),
                     XMVectorGetY(invView.r[3]),
                     XMVectorGetZ(invView.r[3]) };
    const float t = (float)GetTickCount() * 0.001f;

    m_WaterRenderer.RenderLake(m_Context, lake, view, proj, camPos, t, terrain.GetWaterMaskSRV());

    // Re-bind the scene's default VS/PS/IL so the next opaque draw is correct.
    m_Context->IASetInputLayout(m_InputLayout);
    m_Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_Context->VSSetShader(m_VertexShader, nullptr, 0);
    m_Context->PSSetShader(m_PixelShader, nullptr, 0);

    // Re-bind scene cbuffers (water uses slot b0 for its own params; the
    // next entity must see the per-object CB at b0 and lighting at b1).
    m_Context->VSSetConstantBuffers(0, 1, &m_ConstantBuffer);
    m_Context->VSSetConstantBuffers(1, 1, &m_LightBuffer);
    m_Context->PSSetConstantBuffers(0, 1, &m_ConstantBuffer);
    m_Context->PSSetConstantBuffers(1, 1, &m_LightBuffer);
    return;
    // (legacy implementation below kept under #if 0 for reference)
}

void DX11Renderer::DrawWeaponEffects(const std::vector<WeaponEffectRenderInstance>& instances,
    const DirectX::XMMATRIX& view,
    const DirectX::XMMATRIX& proj,
    const DirectX::XMFLOAT3& cameraPos,
    float timeSeconds)
{
    if (instances.empty())
        return;

    SetBackBufferRenderTarget();
    m_WeaponEffectRenderer.Render(m_Context, instances, view, proj, cameraPos, timeSeconds);

    const float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    m_Context->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFFu);
    m_Context->OMSetDepthStencilState(nullptr, 0);
    m_Context->RSSetState(nullptr);

    m_Context->IASetInputLayout(m_InputLayout);
    m_Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_Context->VSSetShader(m_VertexShader, nullptr, 0);
    m_Context->PSSetShader(m_PixelShader, nullptr, 0);
    m_Context->VSSetConstantBuffers(0, 1, &m_ConstantBuffer);
    m_Context->VSSetConstantBuffers(1, 1, &m_LightBuffer);
    m_Context->PSSetConstantBuffers(0, 1, &m_ConstantBuffer);
    m_Context->PSSetConstantBuffers(1, 1, &m_LightBuffer);
    m_Context->PSSetSamplers(0, 1, &m_SamplerState);
}

// ============================================
//  SHADOW PASS METHODS
// ============================================
void DX11Renderer::BeginShadowPass()
{
    if (!m_ShadowDSV || !m_ShadowVS) return;

    // Unbind shadow SRV from slot t6 to avoid read-write conflict
    ID3D11ShaderResourceView* nullSRV = nullptr;
    m_Context->PSSetShaderResources(6, 1, &nullSRV);

    // Clear shadow depth buffer
    m_Context->ClearDepthStencilView(m_ShadowDSV, D3D11_CLEAR_DEPTH, 1.0f, 0);

    // Set shadow map as render target (no color target)
    ID3D11RenderTargetView* nullRTV = nullptr;
    m_Context->OMSetRenderTargets(1, &nullRTV, m_ShadowDSV);

    // Set shadow viewport
    D3D11_VIEWPORT svp{};
    svp.Width = static_cast<float>(SHADOW_MAP_SIZE);
    svp.Height = static_cast<float>(SHADOW_MAP_SIZE);
    svp.MinDepth = 0.0f;
    svp.MaxDepth = 1.0f;
    m_Context->RSSetViewports(1, &svp);

    // Set shadow VS and input layout
    m_Context->IASetInputLayout(m_ShadowIL);
    m_Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_Context->VSSetShader(m_ShadowVS, nullptr, 0);
    m_Context->PSSetShader(nullptr, nullptr, 0); // No pixel shader needed
    m_Context->VSSetConstantBuffers(0, 1, &m_ConstantBuffer);
}

void DX11Renderer::EndShadowPass()
{
    // Restore main render target
    m_Context->OMSetRenderTargets(1, &m_RenderTargetView, m_DepthStencilView);

    // Restore main viewport
    D3D11_VIEWPORT mainVP{};
    mainVP.Width = static_cast<float>(m_Width);
    mainVP.Height = static_cast<float>(m_Height);
    mainVP.MinDepth = 0.0f;
    mainVP.MaxDepth = 1.0f;
    m_Context->RSSetViewports(1, &mainVP);
}

void DX11Renderer::DrawMeshShadow(const Mesh& mesh,
    const DirectX::XMMATRIX& world,
    const DirectX::XMMATRIX& lightVP)
{
    CBPerObject cb{};
    XMStoreFloat4x4(&cb.WorldViewProj, XMMatrixTranspose(world * lightVP));
    XMStoreFloat4x4(&cb.World, XMMatrixTranspose(world));
    cb.MaterialFlags = { 0,0,0,0 };
    cb.MaterialFlags2 = { 0,0,0,0 };
    m_Context->UpdateSubresource(m_ConstantBuffer, 0, nullptr, &cb, 0, 0);
    mesh.Draw(m_Context);
}

void DX11Renderer::DrawModelShadow(Model& model,
    const DirectX::XMMATRIX& world,
    const DirectX::XMMATRIX& lightVP)
{
    using namespace DirectX;

    XMMATRIX drawWorld = world;
    const bool mirrorLocalX = model.MirrorLocalXOnDraw();
    if (mirrorLocalX)
        drawWorld = XMMatrixScaling(-1.0f, 1.0f, 1.0f) * drawWorld;

    CBPerObject cb{};
    XMStoreFloat4x4(&cb.WorldViewProj, XMMatrixTranspose(drawWorld * lightVP));
    XMStoreFloat4x4(&cb.World, XMMatrixTranspose(drawWorld));
    cb.MaterialFlags = { 0,0,0,0 };
    cb.MaterialFlags2 = { 0,0,0,0 };
    m_Context->UpdateSubresource(m_ConstantBuffer, 0, nullptr, &cb, 0, 0);

    bool skinned = model.HasSkinning() && model.GetBoneCount() > 0
        && m_SkinnedShadowVS && m_SkinnedShadowIL && m_BoneBuffer;

    if (skinned)
    {
        // Switch to skinned depth-only VS; each submesh uploads its own palette
        // below because attached FBX pieces can have mesh-specific bind offsets.
        m_Context->VSSetConstantBuffers(3, 1, &m_BoneBuffer);
        m_Context->IASetInputLayout(m_SkinnedShadowIL);
        m_Context->VSSetShader(m_SkinnedShadowVS, nullptr, 0);
    }

    ID3D11RasterizerState* prevRS = nullptr;
    bool mirrorCullApplied = false;
    if (mirrorLocalX && m_NoCullRS)
    {
        m_Context->RSGetState(&prevRS);
        m_Context->RSSetState(m_NoCullRS);
        mirrorCullApplied = true;
    }

    UINT stride = skinned ? sizeof(SkinnedVertex) : sizeof(Vertex);
    UINT offset = 0;
    const auto& submeshes = model.GetSubMeshes();
    for (size_t subMeshIndex = 0; subMeshIndex < submeshes.size(); subMeshIndex++)
    {
        const auto& sub = submeshes[subMeshIndex];
        if (!sub.Visible)
            continue;

        if (skinned)
        {
            XMFLOAT4X4 boneData[128]{};
            model.GetSubMeshBoneMatrices(subMeshIndex, boneData, 128);
            m_Context->UpdateSubresource(m_BoneBuffer, 0, nullptr, boneData, 0, 0);
        }

        m_Context->IASetVertexBuffers(0, 1, sub.VertexBuffer.GetAddressOf(), &stride, &offset);
        m_Context->IASetIndexBuffer(sub.IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
        m_Context->DrawIndexed(sub.IndexCount, 0, 0);
    }

    if (skinned)
    {
        // Restore the static depth-only shadow VS/IL so subsequent shadow draws
        // (terrain, static meshes) keep working without re-binding from the caller.
        m_Context->IASetInputLayout(m_ShadowIL);
        m_Context->VSSetShader(m_ShadowVS, nullptr, 0);
    }

    if (mirrorCullApplied)
    {
        m_Context->RSSetState(prevRS);
        if (prevRS)
            prevRS->Release();
    }
}

void DX11Renderer::DrawModelShadowInstanced(Model& model,
    const DirectX::XMFLOAT4X4* worlds,
    unsigned int instanceCount,
    const DirectX::XMMATRIX& lightVP)
{
    using namespace DirectX;

    if (!worlds || instanceCount == 0)
        return;

    if (model.HasSkinning() || !m_InstancedShadowVS || !m_InstancedShadowIL || !EnsureInstanceBuffer(instanceCount))
    {
        for (unsigned int i = 0; i < instanceCount; ++i)
            DrawModelShadow(model, XMLoadFloat4x4(&worlds[i]), lightVP);
        return;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(m_Context->Map(m_InstanceBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        for (unsigned int i = 0; i < instanceCount; ++i)
            DrawModelShadow(model, XMLoadFloat4x4(&worlds[i]), lightVP);
        return;
    }

    auto* dst = reinterpret_cast<InstanceWorld*>(mapped.pData);
    const bool mirrorLocalX = model.MirrorLocalXOnDraw();
    for (unsigned int i = 0; i < instanceCount; ++i)
    {
        XMMATRIX world = XMLoadFloat4x4(&worlds[i]);
        if (mirrorLocalX)
            world = XMMatrixScaling(-1.0f, 1.0f, 1.0f) * world;
        XMStoreFloat4x4(&dst[i].World, world);
    }
    m_Context->Unmap(m_InstanceBuffer, 0);

    CBPerObject cb{};
    XMStoreFloat4x4(&cb.WorldViewProj, XMMatrixTranspose(lightVP));
    XMStoreFloat4x4(&cb.World, XMMatrixIdentity());
    cb.MaterialFlags = { 0,0,0,0 };
    cb.MaterialFlags2 = { 0,0,0,0 };
    m_Context->UpdateSubresource(m_ConstantBuffer, 0, nullptr, &cb, 0, 0);

    ID3D11RasterizerState* prevRS = nullptr;
    bool mirrorCullApplied = false;
    if (mirrorLocalX && m_NoCullRS)
    {
        m_Context->RSGetState(&prevRS);
        m_Context->RSSetState(m_NoCullRS);
        mirrorCullApplied = true;
    }

    m_Context->IASetInputLayout(m_InstancedShadowIL);
    m_Context->VSSetShader(m_InstancedShadowVS, nullptr, 0);

    UINT vertexStride = sizeof(Vertex);
    UINT instanceStride = sizeof(InstanceWorld);
    UINT offsets[] = { 0, 0 };
    const auto& submeshes = model.GetSubMeshes();
    for (const auto& sub : submeshes)
    {
        if (!sub.Visible)
            continue;

        ID3D11Buffer* buffers[] = { sub.VertexBuffer.Get(), m_InstanceBuffer };
        UINT strides[] = { vertexStride, instanceStride };
        m_Context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
        m_Context->IASetIndexBuffer(sub.IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
        m_Context->DrawIndexedInstanced(sub.IndexCount, instanceCount, 0, 0, 0);
    }

    m_Context->IASetInputLayout(m_ShadowIL);
    m_Context->VSSetShader(m_ShadowVS, nullptr, 0);

    if (mirrorCullApplied)
    {
        m_Context->RSSetState(prevRS);
        if (prevRS)
            prevRS->Release();
    }
}
void DX11Renderer::DrawTerrainShadow(const Terrain& terrain,
    const DirectX::XMMATRIX& world,
    const DirectX::XMMATRIX& lightVP)
{
    CBPerObject cb{};
    XMStoreFloat4x4(&cb.WorldViewProj, XMMatrixTranspose(world * lightVP));
    XMStoreFloat4x4(&cb.World, XMMatrixTranspose(world));
    cb.MaterialFlags = { 0,0,0,0 };
    cb.MaterialFlags2 = { 0,0,0,0 };
    m_Context->UpdateSubresource(m_ConstantBuffer, 0, nullptr, &cb, 0, 0);
    terrain.Draw(m_Context);
}

void DX11Renderer::Shutdown()
{
    if (m_Context) { m_Context->Release();  m_Context = nullptr; }
    if (m_Device) { m_Device->Release();   m_Device = nullptr; }
    if (m_SwapChain) { m_SwapChain->Release(); m_SwapChain = nullptr; }
}

// =====================================================
//  UI Overlay — thin delegates to m_UI (UIRenderer)
// =====================================================

void DX11Renderer::BeginUI() { m_UI.BeginDraw(); }
void DX11Renderer::EndUI()   { m_UI.EndDraw(); }

void DX11Renderer::DrawTextUI(const std::wstring& text, float x, float y,
    float fontSize, float r, float g, float b, float a)
{
    m_UI.DrawText(text, x, y, fontSize, r, g, b, a);
}

void DX11Renderer::DrawTextMSDFUI(const std::wstring& text,
    float x, float y, float scale,
    const MSDFTextStyle& style,
    MSDFTextAlignment alignment)
{
    m_UI.DrawTextMSDF(text, x, y, scale, style, alignment);
}

void DX11Renderer::DrawRectUI(float x, float y, float w, float h,
    float r, float g, float b, float a)
{
    m_UI.DrawRect(x, y, w, h, r, g, b, a);
}

void DX11Renderer::DrawFilledRectUI(float x, float y, float w, float h,
    float r, float g, float b, float a)
{
    m_UI.DrawFilledRect(x, y, w, h, r, g, b, a);
}

void DX11Renderer::DrawLineUI(float x1, float y1, float x2, float y2,
    float r, float g, float b, float a, float thickness)
{
    m_UI.DrawLine(x1, y1, x2, y2, r, g, b, a, thickness);
}

void DX11Renderer::DrawEllipseUI(float cx, float cy, float rx, float ry,
    float r, float g, float b, float a, float thickness)
{
    m_UI.DrawEllipse(cx, cy, rx, ry, r, g, b, a, thickness);
}

void DX11Renderer::DrawFilledEllipseUI(float cx, float cy, float rx, float ry,
    float r, float g, float b, float a)
{
    m_UI.DrawFilledEllipse(cx, cy, rx, ry, r, g, b, a);
}

std::wstring DX11Renderer::GetAssetsPath() const
{
    return FindAssetsPath().wstring();
}

bool DX11Renderer::LoadLoadingBackground(const std::wstring& filePath)
{
    return m_UI.LoadLoadingBackground(filePath);
}

void DX11Renderer::DrawLoadingBackground(float x, float y, float w, float h, float opacity)
{
    m_UI.DrawLoadingBackground(x, y, w, h, opacity);
}

void DX11Renderer::ClearLoadingBackground()
{
    m_UI.ClearLoadingBackground();
}

ID2D1Bitmap* DX11Renderer::LoadBitmapUI(const std::wstring& filePath)
{
    return m_UI.LoadBitmap(filePath);
}

bool DX11Renderer::LoadMSDFFontUI(const std::string& fontId,
    const std::wstring& metricsPath,
    const std::wstring& atlasPath)
{
    return m_UI.LoadMSDFFont(fontId, metricsPath, atlasPath);
}

bool DX11Renderer::SetActiveMSDFFontUI(const std::string& fontId)
{
    return m_UI.SetActiveMSDFFont(fontId);
}

bool DX11Renderer::HasActiveMSDFFontUI() const
{
    return m_UI.HasActiveMSDFFont();
}

const MSDFFont* DX11Renderer::GetActiveMSDFFontUI() const
{
    return m_UI.GetActiveMSDFFont();
}

void DX11Renderer::DrawBitmapUI(ID2D1Bitmap* bitmap, float x, float y, float w, float h, float opacity)
{
    m_UI.DrawBitmap(bitmap, x, y, w, h, opacity);
}

bool DX11Renderer::UpdateLoadingBackgroundFromMemory(const BYTE* bgra, UINT width, UINT height, UINT stride)
{
    return m_UI.UpdateLoadingBackgroundFromMemory(bgra, width, height, stride);
}


