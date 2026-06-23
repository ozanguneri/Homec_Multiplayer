#include "Homec/Renderer/WeaponEffectRenderer.h"
#include "Homec/Renderer/WeaponEffects/WeaponEffect.h"

#include <d3dcompiler.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#pragma comment(lib, "d3dcompiler.lib")

using namespace DirectX;

namespace Homec::Renderer
{
	namespace
	{
		struct FlameVertex
		{
			XMFLOAT3 Position;
			XMFLOAT2 UV;
		};

		constexpr int kFlameSegments = 20;
		constexpr int kVolumeRadialSegments = 9;
		constexpr int kMaxFlameVertices = kFlameSegments * kVolumeRadialSegments * 6;
		constexpr int kLightningStreamSegments = 48;
		constexpr int kLightningForkSegments = 28;
		constexpr int kLightningBoltSegments = 64;
		constexpr float kPi = 3.14159265358979323846f;

		struct CBWeaponEffect
		{
			XMFLOAT4X4 ViewProj;
			XMFLOAT4 ColorHot;
			XMFLOAT4 ColorMid;
			XMFLOAT4 ColorSmokeDark;
			XMFLOAT4 Params0; // x=time, y=intensity, z=noiseStrength, w=layerKind
			XMFLOAT4 Params1; // x=scroll1, y=scroll2, z=distanceFade, w=brightness
			XMFLOAT4 Params2; // x=flameAlpha, y=layerAlpha, z=effectKind, w=unused
		};

		static const char* kWeaponEffectHLSL = R"(
cbuffer CBWeaponEffect : register(b0)
{
    matrix ViewProj;
    float4 ColorHot;
    float4 ColorMid;
    float4 ColorSmokeDark;
    float4 Params0;
    float4 Params1;
    float4 Params2;
};

Texture2D NoiseTex : register(t0);
Texture2D AlphaTex : register(t1);
SamplerState EffectSampler : register(s0);

struct VS_IN
{
    float3 position : POSITION;
    float2 uv       : TEXCOORD0;
};

struct PS_IN
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD0;
};

PS_IN VSMain(VS_IN input)
{
    PS_IN output;
    output.position = mul(float4(input.position, 1.0f), ViewProj);
    output.uv = input.uv;
    return output;
}

float4 PSMain(PS_IN input) : SV_Target
{
    const float time = Params0.x;
    const float intensity = Params0.y;
    const float noiseStrength = Params0.z;
    const float layerKind = Params0.w; // 0=outer soft card, 1=wisps, 2=hot core, 3=solid body, 4=dense flame lobes, 6=no-gap fill, 7=electric bolt, 8=frost shell
    const float scroll1 = Params1.x;
    const float scroll2 = Params1.y;
    const float distanceFade = Params1.z;
    const float brightness = Params1.w;
    const float flameAlpha = Params2.x;
    const float layerAlpha = Params2.y;
    const float effectKind = Params2.z;

    float2 uv = input.uv;
    float2 largeNoiseUV = frac(uv * float2(1.5f, 2.5f) + float2(0.11f, -time * scroll1));
    float2 smallNoiseUV = frac(uv * float2(5.0f, 8.0f) + float2(-0.19f, -time * scroll2));

    float n1 = NoiseTex.Sample(EffectSampler, largeNoiseUV).r;
    float n2 = NoiseTex.Sample(EffectSampler, smallNoiseUV).r;
    float noise = n1 * 0.62f + n2 * 0.38f;

    float distortedX = uv.x + (noise - 0.5f) * noiseStrength;
    float center = abs(distortedX - 0.5f) * 2.0f;
    float sideFade = saturate(1.0f - center);

    const bool isKoVariant = effectKind > 2.5f;
    const bool isKoFire = isKoVariant && (ColorMid.r + ColorSmokeDark.r) >= (ColorMid.b + ColorSmokeDark.b + 0.04f);
    const bool isKoIcy = isKoVariant && !isKoFire;

    float3 hotColor = ColorHot.rgb;
    float3 midColor = ColorMid.rgb;
    float3 edgeColor = ColorSmokeDark.rgb;
    if (isKoVariant)
    {
        hotColor = ColorHot.rgb;
        midColor = ColorMid.rgb;
        edgeColor = ColorSmokeDark.rgb;
    }
    else if (effectKind > 1.5f)
    {
        hotColor = float3(0.94f, 1.00f, 1.00f);
        midColor = float3(0.08f, 0.72f, 1.00f);
        edgeColor = float3(0.26f, 0.06f, 0.95f);
    }
    else if (effectKind > 0.5f)
    {
        hotColor = float3(0.90f, 1.00f, 1.00f);
        midColor = float3(0.24f, 0.82f, 1.00f);
        edgeColor = float3(0.04f, 0.15f, 0.46f);
    }
)" R"(

    if (layerKind > 25.5f)
    {
        float2 p = (saturate(uv) - 0.5f) * 2.0f;
        float ellipse = saturate(1.0f - (p.x * p.x * 0.82f + p.y * p.y * 1.18f));
        float side = saturate(1.0f - abs(p.y));
        float core = pow(side, 2.8f) * smoothstep(0.08f, 0.82f, uv.x);
        float plasmaNoise = NoiseTex.Sample(EffectSampler, frac(uv * float2(3.2f, 5.6f) + float2(time * 0.05f, -time * 0.08f))).r;
        float filament = smoothstep(0.46f, 1.0f, plasmaNoise + core * 0.24f);
        float alpha = pow(ellipse, 0.70f) * (0.30f + filament * 0.42f + core * 0.24f);
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.86f);
        alpha = saturate(alpha);
        float3 color = lerp(float3(0.02f, 0.07f, 0.56f), float3(0.02f, 0.48f, 1.00f), saturate(plasmaNoise * 0.68f + ellipse * 0.20f));
        color = lerp(color, float3(0.14f, 0.86f, 1.00f), saturate(core * 0.40f));
        color = lerp(color, float3(0.55f, 0.10f, 0.90f), saturate((1.0f - core) * ellipse * 0.16f));
        clip(alpha - 0.006f);
        return float4(color * brightness * 1.68f, alpha);
    }

    if (layerKind > 24.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float ribbon = pow(side, 1.22f);
        float flowA = sin(v * 34.0f + time * scroll2 * 0.44f);
        float flowB = sin(v * 61.0f - u * 9.0f - time * scroll1 * 0.36f);
        float emberNoise = NoiseTex.Sample(EffectSampler, frac(float2(u * 5.2f, v * 8.8f) + float2(time * 0.24f, -time * 0.18f))).r;
        float sparks = smoothstep(0.42f, 1.0f, flowA * 0.36f + flowB * 0.22f + emberNoise * 0.86f);
        float core = pow(side, 4.4f);
        float alpha = ribbon * (0.42f + sparks * 1.12f) * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 1.00f);
        alpha = saturate(alpha);
        float3 color = lerp(float3(0.93f, 0.49f, 0.35f), float3(1.0f, 0.26f, 0.04f), saturate(sparks * 0.54f + v * 0.10f));
        color = lerp(color, float3(1.0f, 0.72f, 0.16f), saturate(core * 0.24f));
        clip(alpha - 0.014f);
        return float4(color * brightness * 2.46f, alpha);
    }

    if (layerKind > 23.5f)
    {
        float2 p = (saturate(uv) - 0.5f) * 2.0f;
        float radial = saturate(1.0f - dot(p, p));
        float core = pow(radial, 3.2f);
        float glow = pow(radial, 0.46f);
        float n = NoiseTex.Sample(EffectSampler, frac(uv * float2(5.0f, 5.0f) + float2(time * 0.08f, -time * 0.10f))).r;
        float pulse = 0.74f + 0.26f * sin(time * 2.6f + n * 3.2f);
        float alpha = (glow * 0.60f + core * 0.52f) * (0.78f + n * 0.28f) * pulse;
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 1.15f);
        alpha = saturate(alpha);
        float3 color = lerp(float3(0.53f, 0.22f, 0.88f), float3(0.91f, 0.50f, 0.89f), saturate(glow * 0.72f + n * 0.18f));
        color = lerp(color, float3(0.96f, 0.89f, 0.94f), saturate(core * 0.72f));
        clip(alpha - 0.006f);
        return float4(color * 1.78f, alpha);
    }

    if (layerKind > 22.5f)
    {
        float2 p = (saturate(uv) - 0.5f) * 2.0f;
        float radial = saturate(1.0f - dot(p, p));
        float core = pow(radial, 4.0f);
        float ember = pow(radial, 0.58f);
        float n = NoiseTex.Sample(EffectSampler, frac(uv * float2(6.2f, 6.2f) + float2(time * 0.12f, -time * 0.16f))).r;
        float pulse = 0.76f + 0.24f * sin(time * 3.2f + n * 4.0f);
        float alpha = (ember * 0.92f + core * 0.28f) * (0.86f + n * 0.46f) * pulse;
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 1.24f);
        alpha = saturate(alpha);
        float3 color = lerp(float3(1.00f, 0.18f, 0.00f), float3(1.0f, 0.36f, 0.02f), saturate(ember * 0.72f + n * 0.22f));
        color = lerp(color, float3(1.0f, 0.72f, 0.10f), saturate(core * 0.20f));
        clip(alpha - 0.007f);
        return float4(color * 3.18f, alpha);
    }
)" R"(

    if (layerKind > 21.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float2 p = (float2(u, v) - 0.5f) * 2.0f;
        float along = smoothstep(0.00f, 0.10f, u) * (1.0f - smoothstep(0.88f, 1.0f, u) * 0.34f);
        float side = saturate(1.0f - abs(p.y));
        float body = pow(side, 0.58f) * along;
        float core = pow(side, 4.2f) * along;
        float heatNoise = NoiseTex.Sample(EffectSampler, frac(float2(u * 4.4f, v * 5.2f) + float2(time * 0.08f, -time * 0.20f))).r;
        float pulse = 0.74f + 0.26f * sin(time * 3.5f + u * 26.0f);
        float alpha = (body * 0.74f + core * 0.68f) * (0.76f + heatNoise * 0.50f) * pulse;
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 1.20f);
        alpha = saturate(alpha);
        float edgeHeat = pow(saturate(1.0f - side), 0.48f);
        float3 color = lerp(float3(0.93f, 0.49f, 0.35f), float3(0.91f, 0.50f, 0.89f), saturate(side * 0.58f + heatNoise * 0.18f));
        color = lerp(color, float3(0.96f, 0.89f, 0.94f), saturate(core * 0.84f));
        color = lerp(color, float3(0.53f, 0.22f, 0.88f), saturate(edgeHeat * smoothstep(0.58f, 1.0f, u) * 0.34f));
        clip(alpha - 0.006f);
        float colorPower = 1.10f + saturate(brightness * 0.050f) * 0.85f;
        return float4(color * colorPower, alpha);
    }

    if (layerKind > 20.5f)
    {
        float2 p = (saturate(uv) - 0.5f) * 2.0f;
        float ellipse = saturate(1.0f - (p.x * p.x * 0.92f + p.y * p.y * 1.04f));
        float centerBand = pow(saturate(1.0f - abs(p.y)), 1.9f);
        float plasmaNoise = NoiseTex.Sample(EffectSampler, frac(uv * float2(3.4f, 4.8f) + float2(time * 0.06f, -time * 0.10f))).r;
        float filament = smoothstep(0.42f, 1.0f, plasmaNoise + centerBand * 0.34f);
        float pulse = 0.68f + 0.32f * sin(time * 2.0f + p.x * 3.2f);
        float alpha = pow(ellipse, 0.92f) * (0.38f + filament * 0.74f) * pulse;
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 1.10f);
        alpha = saturate(alpha);
        float3 color = lerp(float3(0.25f, 0.21f, 0.67f), float3(0.53f, 0.22f, 0.88f), saturate(plasmaNoise * 0.62f + ellipse * 0.16f));
        color = lerp(color, float3(0.91f, 0.50f, 0.89f), saturate(centerBand * 0.28f + plasmaNoise * 0.18f));
        color = lerp(color, float3(0.54f, 0.64f, 0.85f), saturate(centerBand * 0.12f));
        clip(alpha - 0.006f);
        float colorPower = 1.05f + saturate(brightness * 0.045f) * 0.65f;
        return float4(color * colorPower, alpha);
    }

    if (layerKind > 19.5f)
    {
        float2 p = (saturate(uv) - 0.5f) * 2.0f;
        float radial = saturate(1.0f - dot(p, p));
        float core = pow(radial, 4.0f);
        float ring = pow(saturate(radial), 0.62f) * (1.0f - core * 0.35f);
        float flicker = 0.62f + 0.38f * sin(time * 5.5f + atan2(p.y, p.x) * 5.0f);
        float alpha = (core * 0.82f + ring * 0.30f) * flicker * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.70f);
        alpha = saturate(alpha);
        float3 color = lerp(float3(0.25f, 0.37f, 0.92f), float3(0.96f, 0.89f, 0.94f), saturate(core * 1.40f));
        color = lerp(color, float3(0.91f, 0.50f, 0.89f), saturate((1.0f - radial) * 0.28f));
        clip(alpha - 0.018f);
        return float4(color * brightness * 1.65f, alpha);
    }

    if (layerKind > 18.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float lengthFade = smoothstep(0.00f, 0.14f, v) * (1.0f - smoothstep(0.86f, 1.0f, v) * 0.38f);
        float plasmaNoise = NoiseTex.Sample(EffectSampler, frac(float2(u * 3.0f, v * 4.5f) + float2(time * 0.06f, -time * 0.10f))).r;
        float pulse = 0.68f + 0.32f * sin(time * 2.4f + v * 7.0f);
        float haze = pow(side, 0.42f) * lengthFade * smoothstep(0.18f, 0.88f, plasmaNoise + side * 0.54f);
        float alpha = haze * pulse * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.86f);
        alpha = saturate(alpha);
        float3 color = lerp(float3(0.25f, 0.21f, 0.67f), float3(0.53f, 0.22f, 0.88f), saturate(plasmaNoise * 0.74f + v * 0.18f));
        color = lerp(color, float3(0.91f, 0.50f, 0.89f), saturate(pow(side, 2.2f) * 0.22f));
        clip(alpha - 0.010f);
        return float4(color * brightness * 1.78f, alpha);
    }

    if (layerKind > 17.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float root = smoothstep(0.00f, 0.10f, v);
        float tip = 1.0f - smoothstep(0.92f, 1.0f, v) * 0.28f;
        float pulse = 0.70f + 0.30f * sin(time * 4.0f + v * 38.0f);
        float core = pow(side, 4.4f);
        float warmBody = pow(side, 1.35f) * root * tip;
        float alpha = warmBody * pulse * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.52f);
        alpha = saturate(alpha);
        float purpleTip = smoothstep(0.62f, 1.0f, v) * (0.42f + 0.58f * pow(saturate(1.0f - side), 0.58f));
        float3 color = lerp(float3(1.0f, 0.16f, 0.00f), float3(1.0f, 0.72f, 0.08f), saturate(side * 0.72f + pulse * 0.18f));
        color = lerp(color, float3(1.0f, 0.96f, 0.72f), saturate(core * 0.72f));
        color = lerp(color, float3(0.78f, 0.10f, 1.0f), saturate(purpleTip * 0.56f));
        clip(alpha - 0.010f);
        return float4(color * brightness * 1.32f, alpha);
    }
)" R"(

    if (layerKind > 16.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float root = smoothstep(0.01f, 0.08f, v);
        float tip = 1.0f - smoothstep(0.78f, 1.0f, v);
        float slash = pow(side, 4.8f) * root * tip;
        float pulse = 0.72f + 0.28f * sin(time * 4.0f + v * 25.0f);
        float alpha = slash * pulse * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.52f);
        alpha = saturate(alpha);
        float3 coreWhite = isKoIcy ? float3(0.90f, 0.98f, 1.0f) : float3(1.0f, 0.97f, 0.92f);
        float3 color = lerp(hotColor, coreWhite, saturate(pow(side, 7.8f) * 2.2f));
        clip(alpha - 0.012f);
        return float4(color * brightness * 1.46f, alpha);
    }

    if (layerKind > 15.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float rim = pow(saturate(1.0f - side), 0.42f);
        float root = smoothstep(0.00f, 0.12f, v);
        float body = saturate(sin(v * 3.14159f) * 1.06f + 0.12f);
        float flicker = NoiseTex.Sample(EffectSampler, frac(float2(u * 4.2f, v * 5.4f) + float2(time * 0.26f, -time * scroll1 * 0.44f))).r;
        float rimBreak = smoothstep(0.34f, 0.92f, rim + (flicker - 0.5f) * 0.44f);
        float alpha = rim * body * root * rimBreak * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.50f);
        alpha = saturate(alpha);
        float3 rimColor = isKoIcy ? float3(0.06f, 0.72f, 1.00f) : float3(1.00f, 0.18f, 0.00f);
        float3 edgeHot = isKoIcy ? float3(0.54f, 0.98f, 1.00f) : float3(1.00f, 0.56f, 0.00f);
        float3 color = lerp(edgeColor, rimColor, saturate(rim * 1.18f));
        color = lerp(color, edgeHot, saturate(rimBreak * 0.44f));
        clip(alpha - 0.010f);
        return float4(color * brightness * 1.22f, alpha);
    }

    if (layerKind > 14.5f)
    {
        float2 p = (saturate(uv) - 0.5f) * 2.0f;
        float radial = saturate(1.0f - dot(p * float2(1.2f, 1.0f), p * float2(1.2f, 1.0f)));
        float spokes = 0.50f + 0.50f * sin(atan2(p.y, p.x) * 7.0f + time * 8.5f);
        float flicker = NoiseTex.Sample(EffectSampler, frac(uv * float2(6.0f, 5.0f) + float2(time * 0.68f, -time * 0.44f))).r;
        float alpha = radial * (0.24f + spokes * 0.40f + flicker * 0.36f) * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.62f);
        alpha = saturate(alpha);
        float3 color = lerp(float3(0.04f, 0.52f, 1.0f), float3(0.62f, 0.95f, 1.0f), saturate(flicker + radial * 0.55f));
        clip(alpha - 0.014f);
        return float4(color * brightness * 1.34f, alpha);
    }

    if (layerKind > 13.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float halo = pow(side, 0.62f);
        float core = pow(side, 7.20f);
        float veinNoise = NoiseTex.Sample(EffectSampler, frac(float2(u * 2.6f, v * 8.8f) + float2(time * 0.025f, -time * 0.045f))).r;
        float pulse = 0.78f + veinNoise * 0.22f;
        float alpha = (halo * 0.42f + core * 0.50f) * pulse * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.96f);
        alpha = saturate(alpha);
        float3 color = lerp(float3(0.00f, 0.22f, 1.00f), float3(0.05f, 0.72f, 1.00f), saturate(0.28f + veinNoise * 0.32f + core * 0.82f));
        color = lerp(color, float3(0.48f, 0.92f, 1.00f), saturate(core * 0.18f));
        clip(alpha - 0.015f);
        return float4(color * brightness * (1.92f + core * 0.42f), alpha);
    }

    if (layerKind > 12.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float core = pow(side, 3.20f);
        float pulse = 0.74f + 0.26f * sin(v * 17.0f + time * scroll2 * 0.20f);
        float alpha = core * pulse * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.62f);
        alpha = saturate(alpha);
        float3 color = lerp(float3(0.25f, 0.37f, 0.92f), float3(0.92f, 0.96f, 1.00f), saturate(core * 0.46f));
        clip(alpha - 0.012f);
        return float4(color * brightness * 1.18f, alpha);
    }

    if (layerKind > 11.5f)
    {
        if (effectKind > 1.5f && effectKind <= 2.5f)
        {
            float u = saturate(uv.x);
            float v = saturate(uv.y);
            float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
            float ribbon = pow(side, 1.55f);
            float flowA = sin(v * 13.0f + time * scroll1 * 0.18f);
            float flowB = sin(v * 27.0f - u * 5.0f - time * scroll2 * 0.12f);
            float noisePulse = NoiseTex.Sample(EffectSampler, frac(float2(u * 3.2f, v * 4.8f) + float2(time * 0.05f, -time * 0.08f))).r;
            float energy = smoothstep(0.26f, 1.0f, flowA * 0.18f + flowB * 0.10f + noisePulse * 0.82f);
            float alpha = ribbon * (0.14f + energy * 0.54f) * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.44f);
            alpha = saturate(alpha);
            float3 color = lerp(float3(0.25f, 0.21f, 0.67f), float3(0.25f, 0.37f, 0.92f), saturate(energy * 0.62f + pow(side, 2.6f) * 0.16f));
            clip(alpha - 0.012f);
            return float4(color * brightness * 1.16f, alpha);
        }

        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float root = smoothstep(0.00f, 0.09f, v);
        float tipFade = 1.0f - smoothstep(0.92f, 1.0f, v) * 0.18f;
        float body = pow(saturate(sin(v * 3.14159f) * 1.10f + 0.08f), 0.36f);
        float nLarge = NoiseTex.Sample(EffectSampler, frac(float2(u * 2.6f, v * 2.4f) + float2(time * 0.18f, -time * scroll1 * 0.32f))).r;
        float nSmall = NoiseTex.Sample(EffectSampler, frac(float2(u * 8.0f, v * 7.4f) + float2(-time * 0.30f, -time * scroll2 * 0.26f))).r;
        float flow = nLarge * 0.60f + nSmall * 0.40f;
        float torn = smoothstep(0.10f, 0.84f, flow + pow(side, 0.46f) * 0.76f + body * 0.20f);
        float alpha = pow(side, 0.32f) * body * root * tipFade * (0.58f + torn * 0.56f);
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.78f);
        alpha = saturate(alpha);

        float edgeHeat = pow(saturate(1.0f - side), 0.42f);
        float redTip = smoothstep(0.48f, 1.0f, v) * (0.62f + edgeHeat * 1.05f);
        float hotRoot = pow(side, 2.4f) * smoothstep(0.02f, 0.46f, 1.0f - v);
        float3 color = lerp(edgeColor, midColor, saturate(torn * 0.56f + side * 0.28f));
        color = lerp(color, hotColor, saturate(hotRoot * 0.64f));
        color = lerp(color, edgeColor, saturate(redTip * 0.66f + edgeHeat * 0.22f));
        if (isKoFire)
        {
            color = lerp(float3(1.0f, 0.12f, 0.00f), float3(1.0f, 0.72f, 0.00f), saturate(torn * 0.44f + side * 0.22f));
            color = lerp(color, float3(1.0f, 0.93f, 0.10f), saturate(hotRoot * 0.14f));
            color = lerp(color, float3(1.0f, 0.04f, 0.00f), saturate(redTip * 0.86f + edgeHeat * 0.28f));
        }
        clip(alpha - 0.014f);
        return float4(color * brightness * (isKoFire ? 1.96f : (isKoIcy ? 1.78f : 1.88f)), alpha);
    }

    if (layerKind > 10.5f)
    {
        float2 p = (saturate(uv) - 0.5f) * 2.0f;
        float ellipse = saturate(1.0f - dot(p * float2(1.02f, 1.18f), p * float2(1.02f, 1.18f)));
        float core = saturate(1.0f - dot(p * float2(1.18f, 1.32f), p * float2(1.18f, 1.32f)));
        float nLarge = NoiseTex.Sample(EffectSampler, frac(uv * float2(2.2f, 2.0f) + float2(time * 0.18f, -time * scroll1 * 0.25f))).r;
        float nSmall = NoiseTex.Sample(EffectSampler, frac(uv * float2(6.8f, 5.8f) + float2(-time * 0.24f, -time * scroll2 * 0.20f))).r;
        float flow = nLarge * 0.66f + nSmall * 0.34f;
        float torn = smoothstep(-0.04f, 0.74f, ellipse + (flow - 0.5f) * 0.30f);
        float bottomHold = smoothstep(-1.05f, -0.45f, p.y);
        float flameBody = pow(ellipse, 0.62f) * torn * bottomHold;
        float alpha = flameBody * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.26f);
        alpha = saturate(alpha);

        float whiteHeat = pow(core, 3.20f) * saturate((-0.22f - p.y) * 4.20f) * 0.16f;
        float yellowFill = saturate(pow(ellipse, 0.42f) + flow * 0.18f);
        float orangeEdge = saturate(1.0f - ellipse) * 0.35f;
        float redTip = smoothstep(0.30f, 0.92f, p.y) * smoothstep(0.18f, 0.86f, abs(p.x)) * pow(ellipse, 0.26f);
        float3 color = lerp(edgeColor, midColor, yellowFill);
        color = lerp(color, hotColor, saturate(whiteHeat * 1.06f));
        color = lerp(color, edgeColor, orangeEdge * (1.0f - whiteHeat));
        color = lerp(color, edgeColor, saturate(redTip * 0.56f));
        if (isKoFire)
        {
            color = lerp(float3(1.0f, 0.50f, 0.00f), float3(1.0f, 0.86f, 0.00f), yellowFill);
            color = lerp(color, float3(1.0f, 1.0f, 0.80f), saturate(whiteHeat * 0.82f));
            color = lerp(color, float3(1.0f, 0.38f, 0.00f), orangeEdge * (1.0f - whiteHeat));
            color = lerp(color, float3(1.0f, 0.15f, 0.02f), saturate(redTip * 0.70f));
        }
        clip(alpha - 0.018f);
        return float4(color * brightness * (isKoIcy ? 1.18f : 1.00f), alpha);
    }

    if (layerKind > 9.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float root = saturate(v * 8.0f + 0.10f);
        float tip = lerp(1.0f, 0.10f, saturate((v - 0.74f) * 3.85f));
        float body = pow(saturate(sin(v * 3.14159f) * 1.12f + 0.08f), 0.46f);
        float nLarge = NoiseTex.Sample(EffectSampler, frac(float2(u * 2.8f, v * 3.0f) + float2(time * 0.20f, -time * scroll1 * 0.38f))).r;
        float nSmall = NoiseTex.Sample(EffectSampler, frac(float2(u * 9.0f, v * 8.0f) + float2(-time * 0.32f, -time * scroll2 * 0.24f))).r;
        float flow = nLarge * 0.64f + nSmall * 0.36f;
        float edgeBreak = smoothstep(0.14f, 0.88f, flow + pow(side, 0.48f) * 0.72f + body * 0.18f);
        float softBody = pow(side, 0.34f);
        float alpha = softBody * body * root * tip * (0.34f + edgeBreak * 0.48f);
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.28f);
        alpha = saturate(alpha);

        float hotCore = pow(side, 3.25f) * (0.58f + flow * 0.18f);
        float warmBody = saturate(pow(side, 0.52f) * 0.72f + body * 0.22f + edgeBreak * 0.20f);
        float3 color = lerp(edgeColor, midColor, warmBody);
        color = lerp(color, hotColor, saturate(hotCore * 0.86f));
        if (isKoFire)
        {
            float3 koEdge = float3(1.00f, 0.48f, 0.00f);
            float3 koMid = float3(1.00f, 0.86f, 0.00f);
            float3 koHot = float3(1.00f, 0.99f, 0.78f);
            color = lerp(koEdge, koMid, saturate(warmBody * 1.18f));
            color = lerp(color, koHot, saturate(hotCore * 0.54f));
        }
        clip(alpha - 0.012f);
        return float4(color * brightness * (isKoFire ? 1.58f : (isKoIcy ? 1.48f : 1.34f)), alpha);
    }
)" R"(

    if (layerKind > 8.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float along = saturate(sin(u * 3.14159f) * 1.22f + 0.04f);
        float root = saturate(u * 7.0f + 0.12f);
        float tip = lerp(1.0f, 0.22f, saturate((u - 0.70f) * 3.35f));
        float inner = saturate(1.0f - v);
        float bladeLift = smoothstep(0.055f, 0.30f, v);
        float nLarge = NoiseTex.Sample(EffectSampler, frac(float2(u * 3.0f, v * 2.3f) + float2(time * 0.22f, -time * scroll1 * 0.42f))).r;
        float nSmall = NoiseTex.Sample(EffectSampler, frac(float2(u * 12.0f, v * 5.2f) + float2(-time * 0.34f, -time * scroll2 * 0.28f))).r;
        float flow = nLarge * 0.62f + nSmall * 0.38f;
        float lick = smoothstep(0.18f, 0.90f, flow * 0.50f + along * 0.36f + inner * 0.34f);
        float edgeFade = pow(inner, 0.44f) * bladeLift;
        float alpha = along * root * tip * edgeFade * (0.54f + lick * 0.46f);
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.30f);
        alpha = saturate(alpha);

        float hotBand = saturate(1.0f - abs(v - 0.20f) * 4.2f);
        float hotCore = pow(hotBand, 2.85f) * (0.66f + flow * 0.20f);
        float warmBody = saturate(inner * 0.34f + lick * 0.54f + along * 0.22f);
        float3 color = lerp(edgeColor, midColor, warmBody);
        color = lerp(color, hotColor, saturate(hotCore * 0.78f));
        if (isKoFire)
        {
            float3 koEdge = float3(1.00f, 0.50f, 0.00f);
            float3 koMid = float3(1.00f, 0.84f, 0.00f);
            float3 koHot = float3(1.00f, 0.99f, 0.78f);
            color = lerp(koEdge, koMid, saturate(warmBody * 1.16f));
            color = lerp(color, koHot, saturate(hotCore * 0.56f));
        }
        clip(alpha - 0.008f);
        return float4(color * brightness * (isKoFire ? 1.28f : (isKoIcy ? 1.20f : 1.05f)), alpha);
    }

    if (layerKind > 7.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float lengthBody = saturate(sin(v * 3.14159f) * 1.08f + 0.10f);
        float frostNoise = NoiseTex.Sample(EffectSampler, frac(float2(u * 3.1f, v * 4.4f) + float2(time * 0.045f, -time * scroll1 * 0.20f))).r;
        frostNoise = frostNoise * 0.70f + NoiseTex.Sample(EffectSampler, frac(float2(u * 9.0f, v * 8.0f) + float2(-time * 0.05f, time * 0.08f))).r * 0.30f;
        float mist = pow(side, 0.48f) * lengthBody;
        float glint = smoothstep(0.62f, 0.94f, frostNoise) * pow(side, 0.95f);
        float frozenCore = pow(side, 2.40f) * (0.72f + frostNoise * 0.28f);
        float alpha = (mist * 0.78f + glint * 0.42f + frozenCore * 0.24f) * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.27f);
        alpha = saturate(alpha);
        float3 color = lerp(edgeColor, midColor, saturate(mist * 0.65f + frostNoise * 0.20f));
        color = lerp(color, hotColor, saturate(glint * 0.64f + frozenCore * 0.34f));
        clip(alpha - 0.010f);
        return float4(color * brightness * 0.82f, alpha);
    }

    if (layerKind > 6.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float flowA = sin(v * 48.0f + time * scroll2 * 0.54f);
        float flowB = sin(v * 19.0f - u * 11.0f - time * scroll1 * 0.70f);
        float sparkNoise = NoiseTex.Sample(EffectSampler, frac(float2(u * 7.5f, v * 14.0f) + float2(time * 0.16f, -time * scroll1 * 0.36f))).r;
        float pulse = smoothstep(0.34f, 1.0f, flowA * 0.36f + flowB * 0.22f + sparkNoise * 0.72f);
        float filament = pow(side, 5.4f) * (0.74f + pulse * 0.82f);
        float hotRim = pow(side, 2.1f) * smoothstep(0.42f, 1.0f, pulse);
        float halo = pow(side, 0.42f) * (0.22f + pulse * 0.24f);
        float alpha = (filament + hotRim * 0.42f + halo) * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.34f);
        alpha = saturate(alpha);
        float3 color = lerp(edgeColor, midColor, saturate(halo * 1.8f + pulse * 0.42f));
        color = lerp(color, hotColor, saturate(filament * 0.48f + hotRim * 0.22f + pulse * 0.12f));
        clip(alpha - 0.020f);
        return float4(color * brightness * 0.98f, alpha);
    }

    if (layerKind > 5.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);
        float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
        float centerOnly = pow(side, 2.15f);
        float sideFill = pow(saturate((side - 0.18f) * 1.22f), 1.45f);
        float lengthFill = saturate(sin(v * 3.14159f) * 1.10f + 0.24f);

        float nLarge = NoiseTex.Sample(EffectSampler, frac(float2(u * 2.0f, v * 2.6f) + float2(time * 0.13f, -time * scroll1 * 0.42f))).r;
        float nSmall = NoiseTex.Sample(EffectSampler, frac(float2(u * 5.5f, v * 6.0f) + float2(-time * 0.20f, -time * scroll2 * 0.32f))).r;
        float fillNoise = nLarge * 0.72f + nSmall * 0.28f;

        float softEdge = saturate(sideFill * 1.10f + fillNoise * 0.06f);
        float alpha = softEdge * centerOnly * lengthFill * (0.68f + fillNoise * 0.12f);
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.18f);
        alpha = saturate(alpha);

        float hotCore = pow(side, 2.25f) * (0.56f + fillNoise * 0.12f);
        float warmBody = saturate(sideFill * 0.72f + lengthFill * 0.18f);
        float3 color = lerp(edgeColor, midColor, warmBody);
        color = lerp(color, hotColor, saturate(hotCore * 0.30f));

        clip(alpha - 0.020f);
        return float4(color * brightness * 0.40f, alpha);
    }
)" R"(

    if (layerKind > 4.5f)
    {
        float u = saturate(uv.x);
        float v = saturate(uv.y);

        if (isKoFire)
        {
            float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
            float body = saturate(sin(v * 3.14159f) * 1.10f + 0.18f);
            float root = saturate(v * 10.0f + 0.18f);
            float tip = lerp(1.0f, 0.52f, saturate((v - 0.86f) * 7.0f));
            float nLarge = NoiseTex.Sample(EffectSampler, frac(float2(u * 2.4f, v * 3.2f) + float2(time * 0.18f, -time * scroll1 * 0.46f))).r;
            float nSmall = NoiseTex.Sample(EffectSampler, frac(float2(u * 7.2f, v * 8.4f) + float2(-time * 0.24f, -time * scroll2 * 0.34f))).r;
            float flow = nLarge * 0.66f + nSmall * 0.34f;
            float tornEdge = smoothstep(0.20f, 0.92f, flow + pow(side, 0.62f) * 0.62f + body * 0.18f);
            float sideBody = pow(side, 0.42f);
            float alpha = sideBody * body * root * tip * (0.56f + tornEdge * 0.52f);
            alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.34f);
            alpha = saturate(alpha);

            float hotCore = pow(side, 2.35f) * (0.48f + flow * 0.20f);
            float warmBody = saturate(sideBody * 0.72f + body * 0.24f + tornEdge * 0.20f);
            float3 color = lerp(edgeColor, midColor, warmBody);
            color = lerp(color, hotColor, saturate(hotCore * 0.58f));
            clip(alpha - 0.018f);
            return float4(color * brightness * 0.86f, alpha);
        }

        if (effectKind > 1.5f && effectKind <= 2.5f)
        {
            float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
            float ribbon = pow(side, 1.65f);
            float flowA = sin(u * 19.0f + v * 8.0f + time * scroll2);
            float flowB = sin(u * 35.0f - v * 13.0f - time * scroll1 * 1.6f);
            float energy = smoothstep(0.46f, 1.0f, flowA * 0.5f + 0.5f) * 0.64f
                         + smoothstep(0.74f, 1.0f, flowB * 0.5f + 0.5f) * 0.36f;
            float alpha = ribbon * (0.22f + energy * 0.90f) * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.26f);
            alpha = saturate(alpha);
            float3 color = lerp(midColor, hotColor, saturate(energy * 0.86f + pow(side, 4.0f) * 0.20f));
            clip(alpha - 0.016f);
            return float4(color * brightness * 1.08f, alpha);
        }

        if (effectKind > 0.5f || isKoIcy)
        {
            float side = saturate(1.0f - abs(u - 0.5f) * 2.0f);
            float nLarge = NoiseTex.Sample(EffectSampler, frac(float2(u * 2.0f, v * 2.6f) + float2(time * 0.04f, -time * 0.08f))).r;
            float nSmall = NoiseTex.Sample(EffectSampler, frac(float2(u * 7.0f, v * 6.2f) + float2(-time * 0.05f, time * 0.10f))).r;
            float frost = nLarge * 0.68f + nSmall * 0.32f;
            float centerMass = pow(side, 0.72f) * saturate(sin(v * 3.14159f) * 1.18f + 0.10f);
            float glint = smoothstep(0.74f, 1.0f, frost) * pow(side, 2.0f);
            float alpha = (centerMass * 0.78f + glint * 0.42f + pow(side, 3.0f) * 0.18f) * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.28f);
            alpha = saturate(alpha);
            float3 color = lerp(edgeColor, midColor, saturate(centerMass * 0.72f));
            color = lerp(color, hotColor, saturate(glint * 0.62f + pow(side, 4.0f) * 0.18f));
            clip(alpha - 0.018f);
            return float4(color * brightness * 0.88f, alpha);
        }

        float nLarge = NoiseTex.Sample(EffectSampler, frac(float2(u * 2.6f, v * 1.7f) + float2(time * 0.18f, -time * 0.55f))).r;
        float nSmall = NoiseTex.Sample(EffectSampler, frac(float2(u * 6.0f, v * 3.5f) + float2(-time * 0.22f, -time * 0.95f))).r;
        float stylizedNoise = nLarge * 0.72f + nSmall * 0.28f;

        float alongBody = pow(saturate(sin(u * 3.14159f) * 1.18f), 0.38f);
        float tongueHeight = 0.62f
                           + 0.19f * sin(u * 12.566f + time * 1.45f)
                           + 0.11f * sin(u * 25.133f - time * 1.05f + 1.4f)
                           + (stylizedNoise - 0.5f) * 0.16f;
        tongueHeight *= lerp(0.62f, 1.06f, alongBody);
        tongueHeight = min(tongueHeight, 0.90f + nSmall * 0.08f);

        float topCut = saturate((tongueHeight - v) * 9.5f);
        float rootNoise = NoiseTex.Sample(EffectSampler, frac(float2(u * 5.0f, v * 2.0f) + float2(time * 0.30f, -time * 0.70f))).r;
        float rootFade = saturate((v + rootNoise * 0.20f - 0.08f) * 7.5f);
        float bodyFill = saturate((alongBody * 0.90f + topCut * 0.30f + stylizedNoise * 0.12f) + 0.02f);
        float alpha = topCut * rootFade * bodyFill * (0.82f + stylizedNoise * 0.18f);
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.34f);
        alpha = saturate(alpha);

        float3 mmoHotColor = hotColor;
        float3 mmoMidColor = midColor;
        float3 mmoEdgeColor = edgeColor;

        float hotCore = pow(saturate(1.0f - v * 2.25f), 2.15f) * pow(alongBody, 0.72f);
        float edgeTint = saturate(v * 1.05f + (1.0f - alongBody) * 0.46f + (1.0f - topCut) * 0.18f);
        float3 color = lerp(mmoMidColor, mmoEdgeColor, saturate(edgeTint * 0.82f));
        color = lerp(color, mmoHotColor, saturate(hotCore * 0.52f));

        clip(alpha - 0.035f);
        return float4(color * brightness * 0.54f, alpha);
    }

    if (layerKind > 3.5f)
    {
        float alphaShape = AlphaTex.Sample(EffectSampler, float2(saturate(distortedX), uv.y)).r;
        float verticalEnergy = pow(saturate(1.0f - uv.y * 0.86f), 0.55f);
        float baseFill = saturate(1.04f - uv.y * 0.62f);
        float tongueMask = saturate((noise - (0.11f + uv.y * 0.13f)) * 2.85f);
        float topBreak = saturate(noise * 1.65f + (1.0f - uv.y) * 0.92f - 0.36f - uv.y * 0.18f);
        float sideBody = pow(sideFade, 0.34f);
        float centerPlug = pow(saturate(1.0f - abs(uv.x - 0.5f) * 2.0f), 0.72f);
        float brokenEdge = saturate((noise * 1.08f + alphaShape * 0.90f + sideFade * 0.34f + (1.0f - uv.y) * 0.18f - 0.72f) * 2.85f);

        float rootBand = saturate((0.34f - uv.y) * 3.40f);
        float rootNoise = NoiseTex.Sample(EffectSampler, frac(uv * float2(7.0f, 5.0f) + float2(time * 0.37f, -time * 1.60f))).r;
        float rootBreak = saturate((rootNoise + alphaShape * 0.65f + sideFade * 0.42f - 0.78f) * 3.40f);
        float alpha = (0.68f + tongueMask * 0.32f) * sideBody * alphaShape * verticalEnergy * topBreak * baseFill;
        alpha *= lerp(0.70f, brokenEdge, saturate((1.0f - sideFade) * 0.82f + uv.y * 0.34f));
        alpha *= lerp(1.0f, rootBreak, rootBand);
        float rootCover = centerPlug * rootBand * rootBreak * (0.58f + tongueMask * 0.12f);
        alpha = max(alpha, rootCover);
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.28f);
        alpha = saturate(alpha);

        float hotCore = pow(centerPlug, 2.45f) * (0.48f + tongueMask * 0.14f);
        float warmBody = saturate(sideFade * 0.66f + tongueMask * 0.22f + (1.0f - uv.y) * 0.08f);
        float3 color = lerp(edgeColor, midColor, warmBody);
        color = lerp(color, hotColor, saturate(hotCore * 0.38f));

        clip(alpha - 0.045f);
        return float4(color * brightness * 0.54f, alpha);
    }

    if (layerKind > 2.5f)
    {
        float alphaShape = AlphaTex.Sample(EffectSampler, float2(saturate(distortedX), uv.y)).r;
        float lengthBody = saturate(sin(saturate(uv.y) * 3.14159f) * 1.22f + 0.18f);
        float tipFade = lerp(1.0f, 0.55f, saturate((uv.y - 0.88f) * 8.0f));
        float baseFade = saturate(uv.y * 9.0f + 0.18f);
        float tongueMask = saturate((noise - (0.16f + uv.y * 0.10f)) * 2.55f);
        float softBody = pow(sideFade, 0.42f);
        float brokenEdge = lerp(0.76f, alphaShape, 0.54f);
        float alpha = (0.84f + tongueMask * 0.28f) * softBody * brokenEdge * lengthBody * tipFade * baseFade;
        alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.34f);
        float centerCover = pow(sideFade, 1.55f) * lengthBody * tipFade * baseFade;
        alpha = max(alpha, centerCover * flameAlpha * layerAlpha * distanceFade * 0.98f);
        alpha = saturate(alpha);

        float centerHeat = pow(sideFade, 1.60f) * (0.50f + tongueMask * 0.18f);
        float edgeMix = saturate(sideFade * 0.58f + tongueMask * 0.24f);
        float3 color = lerp(edgeColor, midColor, edgeMix);
        color = lerp(color, hotColor, saturate(centerHeat * 0.32f));

        clip(alpha - 0.050f);
        return float4(color * brightness * 0.56f, alpha);
    }

    if (layerKind > 1.5f)
    {
        float coreSide = pow(sideFade, 3.6f);
        float lengthFade = lerp(0.92f, 0.72f, uv.y);
        float alpha = coreSide * lengthFade * ColorHot.a * flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.30f);
        clip(alpha - 0.018f);
        return float4(hotColor * brightness * 0.48f, saturate(alpha));
    }

    float alphaShape = AlphaTex.Sample(EffectSampler, float2(saturate(distortedX), uv.y)).r;
    float vertical = saturate(1.0f - uv.y);
    float tongueMask = saturate((noise - (0.09f + uv.y * 0.20f)) * 2.95f);
    float sideMask = pow(sideFade, 0.92f);
    float verticalMask = pow(vertical, 0.40f) * lerp(1.30f, 0.72f, uv.y);
    float topBreak = saturate((noise * 1.32f + vertical * 0.92f - uv.y * 0.48f) * 1.50f);
    float rootBand = saturate((0.24f - uv.y) * 4.00f);
    float rootNoise = NoiseTex.Sample(EffectSampler, frac(uv * float2(6.0f, 4.0f) + float2(time * 0.28f, -time * 1.40f))).r;
    float rootBreak = saturate((rootNoise + alphaShape * 0.60f + sideFade * 0.38f - 0.72f) * 3.00f);
    float rootFeather = lerp(1.0f, rootBreak, rootBand);
    float alpha = (0.38f + tongueMask * 0.88f) * verticalMask * sideMask * alphaShape * topBreak * rootFeather;

    float hotCore = pow(sideFade, 10.0f) * pow(vertical, 0.55f);
    float hotBody = pow(sideFade, 2.35f) * pow(vertical, 0.26f) * (0.34f + tongueMask * 0.42f);
    float warmBody = saturate(0.30f + sideFade * 0.34f + tongueMask * 0.18f);
    float3 color = lerp(edgeColor, midColor, warmBody);
    color = lerp(color, hotColor, saturate(hotBody * (layerKind > 0.5f ? 0.24f : 0.06f) + hotCore * 0.020f));

    if (layerKind < 0.5f)
    {
        alpha *= ColorSmokeDark.a * 1.20f;
        color = lerp(edgeColor, midColor, saturate(warmBody * 0.24f));
    }
    else
    {
        alpha *= ColorMid.a * 0.96f;
    }

    alpha *= flameAlpha * layerAlpha * distanceFade * saturate(intensity * 0.20f);
    alpha = saturate(alpha);

    clip(alpha - 0.018f);
    return float4(color * brightness * (layerKind > 0.5f ? 0.64f : 0.85f), alpha);
}
)";

		float Length(const XMFLOAT3& value)
		{
			return sqrtf(value.x * value.x + value.y * value.y + value.z * value.z);
		}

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

		XMFLOAT3 Lerp(const XMFLOAT3& a, const XMFLOAT3& b, float t)
		{
			return {
				a.x + (b.x - a.x) * t,
				a.y + (b.y - a.y) * t,
				a.z + (b.z - a.z) * t
			};
		}

		XMFLOAT3 Normalize(const XMFLOAT3& value)
		{
			const float len = Length(value);
			if (len <= 0.00001f)
				return { 0.0f, 1.0f, 0.0f };
			return { value.x / len, value.y / len, value.z / len };
		}

		XMFLOAT3 Cross(const XMFLOAT3& a, const XMFLOAT3& b)
		{
			return {
				a.y * b.z - a.z * b.y,
				a.z * b.x - a.x * b.z,
				a.x * b.y - a.y * b.x
			};
		}

		float Saturate(float value)
		{
			return (std::max)(0.0f, (std::min)(1.0f, value));
		}

		float Frac(float value)
		{
			return value - floorf(value);
		}

		float Hash01(float seed)
		{
			return Frac(sinf(seed) * 43758.5453123f);
		}

		float HashNormalApprox(float seed)
		{
			const float sum = Hash01(seed + 0.17f) +
				Hash01(seed + 7.31f) +
				Hash01(seed + 13.97f) +
				Hash01(seed + 29.53f);
			return (sum - 2.0f) * 0.82f;
		}

		float Dot(const XMFLOAT3& a, const XMFLOAT3& b)
		{
			return a.x * b.x + a.y * b.y + a.z * b.z;
		}

		XMFLOAT3 ProjectOntoBladePlane(const XMFLOAT3& axis,
			const XMFLOAT3& bladeDir,
			const XMFLOAT3& fallback)
		{
			XMFLOAT3 projected = Sub(axis, Mul(bladeDir, Dot(axis, bladeDir)));
			if (Length(projected) <= 0.0001f)
				projected = Sub(fallback, Mul(bladeDir, Dot(fallback, bladeDir)));
			if (Length(projected) <= 0.0001f)
				projected = Cross(bladeDir, { 1.0f, 0.0f, 0.0f });
			if (Length(projected) <= 0.0001f)
				projected = Cross(bladeDir, { 0.0f, 0.0f, 1.0f });
			return Normalize(projected);
		}

		float FlameBodyCurve(float t)
		{
			return Saturate(sinf(t * kPi));
		}

		int BuildHotCoreRibbonVertices(const XMFLOAT3& base,
			const XMFLOAT3& tip,
			const XMFLOAT3& sideDir,
			float halfWidth,
			FlameVertex* outVertices)
		{
			const XMFLOAT3 v0 = Sub(base, Mul(sideDir, halfWidth));
			const XMFLOAT3 v1 = Add(base, Mul(sideDir, halfWidth));
			const XMFLOAT3 v2 = Sub(tip, Mul(sideDir, halfWidth * 0.74f));
			const XMFLOAT3 v3 = Add(tip, Mul(sideDir, halfWidth * 0.74f));

			outVertices[0] = { v0, { 0.0f, 0.0f } };
			outVertices[1] = { v2, { 0.0f, 1.0f } };
			outVertices[2] = { v1, { 1.0f, 0.0f } };
			outVertices[3] = { v1, { 1.0f, 0.0f } };
			outVertices[4] = { v2, { 0.0f, 1.0f } };
			outVertices[5] = { v3, { 1.0f, 1.0f } };
			return 6;
		}

		int BuildHelixRibbonVertices(const XMFLOAT3& base,
			const XMFLOAT3& tip,
			const XMFLOAT3& sideDir,
			const XMFLOAT3& depthDir,
			float radius,
			float ribbonHalfWidth,
			float turns,
			float phase,
			float timeSeconds,
			FlameVertex* outVertices)
		{
			int vertexCount = 0;

			auto centerAt = [&](float t) -> XMFLOAT3
				{
					const float body = 0.45f + FlameBodyCurve(t) * 0.85f;
					const float theta = phase + turns * kPi * 2.0f * t + timeSeconds * 1.35f;
					const float wobble = 0.84f + 0.12f * sinf(timeSeconds * 4.2f + phase * 0.7f + t * 13.0f);
					const XMFLOAT3 radial = Normalize(Add(Mul(sideDir, cosf(theta)), Mul(depthDir, sinf(theta))));
					return Add(Lerp(base, tip, t), Mul(radial, radius * body * wobble));
				};

			for (int segment = 0; segment < kFlameSegments; ++segment)
			{
				const float t0 = static_cast<float>(segment) / static_cast<float>(kFlameSegments);
				const float t1 = static_cast<float>(segment + 1) / static_cast<float>(kFlameSegments);
				const float tm = (t0 + t1) * 0.5f;
				const float theta = phase + turns * kPi * 2.0f * tm + timeSeconds * 1.35f;
				const XMFLOAT3 radial = Normalize(Add(Mul(sideDir, cosf(theta)), Mul(depthDir, sinf(theta))));
				const XMFLOAT3 widthDir = Normalize(Add(radial, Mul(depthDir, 0.12f * sinf(theta * 1.7f + phase))));
				const float body = 0.70f + FlameBodyCurve(tm) * 0.45f;
				const float halfWidth = ribbonHalfWidth * body;

				const XMFLOAT3 c0 = centerAt(t0);
				const XMFLOAT3 c1 = centerAt(t1);
				const XMFLOAT3 a0 = Sub(c0, Mul(widthDir, halfWidth));
				const XMFLOAT3 b0 = Add(c0, Mul(widthDir, halfWidth));
				const XMFLOAT3 a1 = Sub(c1, Mul(widthDir, halfWidth));
				const XMFLOAT3 b1 = Add(c1, Mul(widthDir, halfWidth));

				outVertices[vertexCount++] = { a0, { 0.0f, t0 } };
				outVertices[vertexCount++] = { a1, { 0.0f, t1 } };
				outVertices[vertexCount++] = { b0, { 1.0f, t0 } };
				outVertices[vertexCount++] = { b0, { 1.0f, t0 } };
				outVertices[vertexCount++] = { a1, { 0.0f, t1 } };
				outVertices[vertexCount++] = { b1, { 1.0f, t1 } };
			}

			return vertexCount;
		}

		struct LightningStreamProfile
		{
			float RootT = 0.08f;
			float RootSideOffset = 0.0f;
			float RootUpOffset = 0.0f;
			float ForwardWeight = 0.80f;
			float SideWeight = 0.20f;
			float UpWeight = 0.10f;
			float LengthMultiplier = 1.2f;
			float JitterAmplitude = 0.24f;
			float WidthScale = 1.0f;
			float Seed = 1.0f;
		};

		struct LightningForkProfile
		{
			int ParentStream = 0;
			float ParentT = 0.50f;
			float SideSign = 1.0f;
			float ForwardWeight = 0.52f;
			float SideWeight = 0.72f;
			float UpWeight = 0.48f;
			float LengthScale = 0.62f;
			float JitterScale = 1.0f;
			float WidthScale = 1.0f;
			float Seed = 21.0f;
		};

		struct LightningLayerProfile
		{
			float LayerKind = 7.0f;
			float IntensityScale = 1.0f;
			float BrightnessScale = 1.0f;
			float LayerAlpha = 0.6f;
		};

		int BuildLightningStreamRibbonVertices(const XMFLOAT3& base,
			const XMFLOAT3& tip,
			const XMFLOAT3& streamDir,
			const XMFLOAT3& sideDir,
			const XMFLOAT3& depthDir,
			float lengthMultiplier,
			float jitterAmplitude,
			float forkSeed,
			float ribbonHalfWidth,
			float timeSeconds,
			FlameVertex* outVertices,
			std::array<XMFLOAT3, kLightningStreamSegments + 1>* outJoints = nullptr,
			bool angularPattern = false)
		{
			const XMFLOAT3 bladeVector = Sub(tip, base);
			const float bladeLength = (std::max)(0.001f, Length(bladeVector));
			const XMFLOAT3 bladeDir = Normalize(bladeVector);
			XMFLOAT3 forwardDir = Length(streamDir) > 0.0001f ? Normalize(streamDir) : bladeDir;

			XMFLOAT3 streamSide = ProjectOntoBladePlane(sideDir, forwardDir, depthDir);
			if (Length(streamSide) <= 0.0001f)
				streamSide = ProjectOntoBladePlane(depthDir, forwardDir, { 1.0f, 0.0f, 0.0f });
			XMFLOAT3 streamDepth = Normalize(Cross(forwardDir, streamSide));
			if (Length(streamDepth) <= 0.0001f)
				streamDepth = Normalize(Cross(forwardDir, bladeDir));
			if (Length(streamDepth) <= 0.0001f)
				streamDepth = { 0.0f, 1.0f, 0.0f };

			const float streamLength = bladeLength * std::clamp(lengthMultiplier, 0.30f, 3.40f);
			const float timeStep = floorf(timeSeconds * 0.62f + forkSeed * 4.9f);
			const float rootLift = bladeLength * (0.02f + Hash01(forkSeed * 5.71f + 2.1f) * 0.05f);
			const XMFLOAT3 streamStart = Add(base, Mul(bladeDir, rootLift * 0.32f));
			std::array<XMFLOAT3, kLightningStreamSegments + 1> joints{};

			if (angularPattern)
			{
				constexpr int kControlSegments = 32;
				std::array<XMFLOAT3, kControlSegments + 1> controls{};
				controls[0] = streamStart;
				controls[kControlSegments] = Add(streamStart, Mul(forwardDir, streamLength));

				float sigma = std::clamp(jitterAmplitude * 4.60f, 0.120f, 0.340f);
				for (int stride = kControlSegments; stride > 1; stride /= 2)
				{
					const int halfStride = stride / 2;
					for (int start = 0; start < kControlSegments; start += stride)
					{
						const int mid = start + halfStride;
						const int end = start + stride;
						const XMFLOAT3 a = controls[static_cast<size_t>(start)];
						const XMFLOAT3 b = controls[static_cast<size_t>(end)];
						const float tMid = static_cast<float>(mid) / static_cast<float>(kControlSegments);
						const float segmentLen = (std::max)(0.001f, Length(Sub(b, a)));
						const float envelope = 0.34f + powf(tMid, 0.58f) * 1.08f;
						const float seed = forkSeed * 73.91f + static_cast<float>(mid) * 31.17f + timeStep * 2.41f + static_cast<float>(stride) * 11.3f;
						const XMFLOAT3 offset = Add(Mul(streamSide, HashNormalApprox(seed) * segmentLen * sigma * envelope),
							Mul(streamDepth, HashNormalApprox(seed + 17.7f) * segmentLen * sigma * 0.34f * envelope));
						controls[static_cast<size_t>(mid)] = Add(Lerp(a, b, 0.5f), offset);
					}
					sigma *= 0.56f;
				}

				for (int joint = 0; joint <= kLightningStreamSegments; ++joint)
				{
					const float t = static_cast<float>(joint) / static_cast<float>(kLightningStreamSegments);
					const float controlT = t * static_cast<float>(kControlSegments);
					const int controlIndex = std::clamp(static_cast<int>(floorf(controlT)), 0, kControlSegments - 1);
					const float localT = controlT - static_cast<float>(controlIndex);
					joints[static_cast<size_t>(joint)] = Add(Lerp(controls[static_cast<size_t>(controlIndex)],
						controls[static_cast<size_t>(controlIndex + 1)],
						localT),
						Mul(bladeDir, rootLift * (1.0f - t) * 0.20f));
				}
			}
			else
			{
				for (int joint = 0; joint <= kLightningStreamSegments; ++joint)
				{
					const float t = static_cast<float>(joint) / static_cast<float>(kLightningStreamSegments);
					const float envelope = 0.12f + powf((std::max)(0.0f, t), 0.72f) * 0.78f;
					const float seed = forkSeed * 71.17f + static_cast<float>(joint) * 19.31f + timeStep * 3.17f;
					const float sideNoise = (Hash01(seed + 0.23f) - 0.5f) * 2.0f;
					const float depthNoise = (Hash01(seed + 6.79f) - 0.5f) * 2.0f;
					const float sideWaveA = sinf(t * kPi * (2.35f + Hash01(forkSeed + 1.23f) * 1.35f) + forkSeed * 0.29f + timeStep * 0.53f);
					const float sideWaveB = sinf(t * kPi * (5.20f + Hash01(forkSeed + 4.77f) * 1.20f) + forkSeed * 0.17f - timeStep * 0.31f);
					const float depthWaveA = sinf(t * kPi * (2.80f + Hash01(forkSeed + 9.41f) * 1.10f) + forkSeed * 0.23f + timeStep * 0.44f);
					const float depthWaveB = sinf(t * kPi * (4.45f + Hash01(forkSeed + 12.8f) * 1.40f) + forkSeed * 0.11f - timeStep * 0.27f);
					const float sideOffset = std::clamp(sideWaveA * 0.58f + sideWaveB * 0.22f + sideNoise * 0.12f, -1.0f, 1.0f);
					const float depthOffset = std::clamp(depthWaveA * 0.42f + depthWaveB * 0.18f + depthNoise * 0.08f, -1.0f, 1.0f);
					const float jitter = bladeLength * std::clamp(jitterAmplitude, 0.01f, 0.55f) * envelope;
					const float alongNoise = ((Hash01(seed + 10.11f) - 0.5f) * 2.0f) * jitter * 0.06f;
					const XMFLOAT3 center = Add(streamStart,
						Add(Mul(forwardDir, streamLength * t + alongNoise),
							Add(Add(Mul(streamSide, sideOffset * jitter), Mul(streamDepth, depthOffset * jitter)),
								Mul(bladeDir, rootLift * (1.0f - t) * 0.28f))));
					joints[static_cast<size_t>(joint)] = center;
				}
			}
			if (outJoints)
				*outJoints = joints;

			int vertexCount = 0;
			for (int segment = 0; segment < kLightningStreamSegments; ++segment)
			{
				const float t0 = static_cast<float>(segment) / static_cast<float>(kLightningStreamSegments);
				const float t1 = static_cast<float>(segment + 1) / static_cast<float>(kLightningStreamSegments);
				const float tm = (t0 + t1) * 0.5f;
				const XMFLOAT3 c0 = joints[static_cast<size_t>(segment)];
				const XMFLOAT3 c1 = joints[static_cast<size_t>(segment + 1)];
				const XMFLOAT3 tangent = Normalize(Sub(c1, c0));
				XMFLOAT3 widthDir = Cross(streamDepth, tangent);
				if (Length(widthDir) <= 0.0001f)
					widthDir = Cross(tangent, streamSide);
				if (Length(widthDir) <= 0.0001f)
					widthDir = streamSide;
				widthDir = Normalize(widthDir);

				const float widthPulse = 0.78f + Hash01(forkSeed * 23.11f + static_cast<float>(segment) * 5.31f + timeStep) * 0.22f;
				const float halfWidth = ribbonHalfWidth * (0.62f + FlameBodyCurve(tm) * 0.55f) * widthPulse;
				const XMFLOAT3 a0 = Sub(c0, Mul(widthDir, halfWidth));
				const XMFLOAT3 b0 = Add(c0, Mul(widthDir, halfWidth));
				const XMFLOAT3 a1 = Sub(c1, Mul(widthDir, halfWidth));
				const XMFLOAT3 b1 = Add(c1, Mul(widthDir, halfWidth));

				outVertices[vertexCount++] = { a0, { 0.0f, t0 } };
				outVertices[vertexCount++] = { a1, { 0.0f, t1 } };
				outVertices[vertexCount++] = { b0, { 1.0f, t0 } };
				outVertices[vertexCount++] = { b0, { 1.0f, t0 } };
				outVertices[vertexCount++] = { a1, { 0.0f, t1 } };
				outVertices[vertexCount++] = { b1, { 1.0f, t1 } };
			}

			return vertexCount;
		}

		int BuildLightningForkRibbonVertices(const XMFLOAT3& branchRoot,
			const XMFLOAT3& parentDir,
			const XMFLOAT3& forkDir,
			const XMFLOAT3& sideDir,
			const XMFLOAT3& depthDir,
			float forkLength,
			float jitterAmplitude,
			float forkSeed,
			float ribbonHalfWidth,
			float timeSeconds,
			FlameVertex* outVertices,
			bool angularPattern = false)
		{
			const float segmentLength = (std::max)(0.001f, forkLength) / static_cast<float>(kLightningForkSegments);
			const XMFLOAT3 parent = Length(parentDir) > 0.0001f ? Normalize(parentDir) : Normalize(forkDir);
			XMFLOAT3 forkForward = Length(forkDir) > 0.0001f ? Normalize(forkDir) : parent;

			XMFLOAT3 forkSide = ProjectOntoBladePlane(sideDir, forkForward, depthDir);
			if (Length(forkSide) <= 0.0001f)
				forkSide = ProjectOntoBladePlane(depthDir, forkForward, parent);
			XMFLOAT3 forkDepth = Normalize(Cross(forkForward, forkSide));
			if (Length(forkDepth) <= 0.0001f)
				forkDepth = Normalize(Cross(forkForward, parent));
			if (Length(forkDepth) <= 0.0001f)
				forkDepth = { 0.0f, 1.0f, 0.0f };

			std::array<XMFLOAT3, kLightningForkSegments + 1> joints{};
			joints[0] = Add(branchRoot, Mul(parent, segmentLength * 0.06f));

			const float timeStep = floorf(timeSeconds * 0.72f + forkSeed * 2.1f);
			if (angularPattern)
			{
				constexpr int kControlSegments = 16;
				std::array<XMFLOAT3, kControlSegments + 1> controls{};
				const XMFLOAT3 branchAxis = Normalize(Add(Mul(parent, 0.22f), Mul(forkForward, 0.78f)));
				controls[0] = joints[0];
				controls[kControlSegments] = Add(joints[0], Mul(branchAxis, forkLength));

				float sigma = std::clamp(jitterAmplitude * 2.30f, 0.080f, 0.260f);
				for (int stride = kControlSegments; stride > 1; stride /= 2)
				{
					const int halfStride = stride / 2;
					for (int start = 0; start < kControlSegments; start += stride)
					{
						const int mid = start + halfStride;
						const int end = start + stride;
						const XMFLOAT3 a = controls[static_cast<size_t>(start)];
						const XMFLOAT3 b = controls[static_cast<size_t>(end)];
						const float tMid = static_cast<float>(mid) / static_cast<float>(kControlSegments);
						const float taper = 1.0f - tMid * 0.42f;
						const float segmentLen = (std::max)(0.001f, Length(Sub(b, a)));
						const float seed = forkSeed * 59.33f + static_cast<float>(mid) * 19.71f + timeStep * 1.83f + static_cast<float>(stride) * 7.9f;
						const XMFLOAT3 offset = Add(Mul(forkSide, HashNormalApprox(seed) * segmentLen * sigma * taper),
							Mul(forkDepth, HashNormalApprox(seed + 11.6f) * segmentLen * sigma * 0.28f * taper));
						controls[static_cast<size_t>(mid)] = Add(Lerp(a, b, 0.5f), offset);
					}
					sigma *= 0.56f;
				}

				for (int joint = 1; joint <= kLightningForkSegments; ++joint)
				{
					const float t = static_cast<float>(joint) / static_cast<float>(kLightningForkSegments);
					const float controlT = t * static_cast<float>(kControlSegments);
					const int controlIndex = std::clamp(static_cast<int>(floorf(controlT)), 0, kControlSegments - 1);
					const float localT = controlT - static_cast<float>(controlIndex);
					joints[static_cast<size_t>(joint)] = Lerp(controls[static_cast<size_t>(controlIndex)],
						controls[static_cast<size_t>(controlIndex + 1)],
						localT);
				}
			}
			else
			{
				for (int joint = 1; joint <= kLightningForkSegments; ++joint)
				{
					const float t = static_cast<float>(joint) / static_cast<float>(kLightningForkSegments);
					const float dirLerp = 0.28f + t * 0.72f;
					const XMFLOAT3 blendedDir = Normalize(Add(Mul(parent, 1.0f - dirLerp), Mul(forkForward, dirLerp)));
					const float taper = 1.0f - t * 0.72f;
					const float seed = forkSeed * 43.81f + static_cast<float>(joint) * 12.73f + timeStep * 1.91f;
					const float sideNoise = (Hash01(seed + 0.15f) - 0.5f) * 2.0f;
					const float depthNoise = (Hash01(seed + 2.29f) - 0.5f) * 2.0f;
					const float sideWaveA = sinf(t * kPi * (2.10f + Hash01(forkSeed + 1.73f) * 1.40f) + forkSeed * 0.31f + timeStep * 0.48f);
					const float sideWaveB = sinf(t * kPi * (4.90f + Hash01(forkSeed + 8.19f) * 1.20f) + forkSeed * 0.12f - timeStep * 0.25f);
					const float depthWave = sinf(t * kPi * (2.80f + Hash01(forkSeed + 13.2f) * 1.10f) + forkSeed * 0.24f + timeStep * 0.34f);
					const float sideOffset = std::clamp(sideWaveA * 0.52f + sideWaveB * 0.20f + sideNoise * 0.10f, -1.0f, 1.0f);
					const float depthOffset = std::clamp(depthWave * 0.34f + depthNoise * 0.07f, -1.0f, 1.0f);
					const float jitter = forkLength * std::clamp(jitterAmplitude, 0.01f, 1.0f) * taper;
					const XMFLOAT3 next = Add(joints[static_cast<size_t>(joint - 1)],
						Add(Mul(blendedDir, segmentLength),
							Add(Mul(forkSide, sideOffset * jitter * 0.075f),
								Mul(forkDepth, depthOffset * jitter * 0.050f))));
					joints[static_cast<size_t>(joint)] = next;
				}
			}

			int vertexCount = 0;
			for (int segment = 0; segment < kLightningForkSegments; ++segment)
			{
				const float t0 = static_cast<float>(segment) / static_cast<float>(kLightningForkSegments);
				const float t1 = static_cast<float>(segment + 1) / static_cast<float>(kLightningForkSegments);
				const float tm = (t0 + t1) * 0.5f;
				const XMFLOAT3 c0 = joints[static_cast<size_t>(segment)];
				const XMFLOAT3 c1 = joints[static_cast<size_t>(segment + 1)];
				const XMFLOAT3 tangent = Normalize(Sub(c1, c0));
				XMFLOAT3 widthDir = Normalize(Cross(forkDepth, tangent));
				if (Length(widthDir) <= 0.0001f)
					widthDir = forkSide;

				const float widthTaper = 1.0f - tm * 0.76f;
				const float halfWidth = ribbonHalfWidth * (0.54f + FlameBodyCurve(tm) * 0.42f) * widthTaper;
				const XMFLOAT3 a0 = Sub(c0, Mul(widthDir, halfWidth));
				const XMFLOAT3 b0 = Add(c0, Mul(widthDir, halfWidth));
				const XMFLOAT3 a1 = Sub(c1, Mul(widthDir, halfWidth));
				const XMFLOAT3 b1 = Add(c1, Mul(widthDir, halfWidth));

				outVertices[vertexCount++] = { a0, { 0.0f, t0 } };
				outVertices[vertexCount++] = { a1, { 0.0f, t1 } };
				outVertices[vertexCount++] = { b0, { 1.0f, t0 } };
				outVertices[vertexCount++] = { b0, { 1.0f, t0 } };
				outVertices[vertexCount++] = { a1, { 0.0f, t1 } };
				outVertices[vertexCount++] = { b1, { 1.0f, t1 } };
			}

			return vertexCount;
		}

		int BuildLightningCenterLineVertices(const std::array<XMFLOAT3, kLightningBoltSegments + 1>& controls,
			const XMFLOAT3& spreadDir,
			const XMFLOAT3& depthDir,
			float forkSeed,
			float ribbonHalfWidth,
			float timeSeconds,
			FlameVertex* outVertices)
		{
			const XMFLOAT3 lineAxis = Normalize(Sub(controls[kLightningBoltSegments], controls[0]));
			XMFLOAT3 boltSide = ProjectOntoBladePlane(spreadDir, lineAxis, depthDir);
			if (Length(boltSide) <= 0.0001f)
				boltSide = ProjectOntoBladePlane(depthDir, lineAxis, { 0.0f, 1.0f, 0.0f });
			XMFLOAT3 boltDepth = Normalize(Cross(lineAxis, boltSide));
			if (Length(boltDepth) <= 0.0001f)
				boltDepth = Normalize(Cross(lineAxis, { 0.0f, 1.0f, 0.0f }));
			if (Length(boltDepth) <= 0.0001f)
				boltDepth = { 0.0f, 0.0f, 1.0f };

			const float timeStep = floorf(timeSeconds * 0.62f + forkSeed * 1.91f);
			int vertexCount = 0;
			for (int segment = 0; segment < kLightningBoltSegments; ++segment)
			{
				const float t0 = static_cast<float>(segment) / static_cast<float>(kLightningBoltSegments);
				const float t1 = static_cast<float>(segment + 1) / static_cast<float>(kLightningBoltSegments);
				const XMFLOAT3 c0 = controls[static_cast<size_t>(segment)];
				const XMFLOAT3 c1 = controls[static_cast<size_t>(segment + 1)];
				const XMFLOAT3 tangent = Normalize(Sub(c1, c0));
				XMFLOAT3 widthDir = Cross(boltDepth, tangent);
				if (Length(widthDir) <= 0.0001f)
					widthDir = Cross(tangent, boltSide);
				if (Length(widthDir) <= 0.0001f)
					widthDir = boltSide;
				widthDir = Normalize(widthDir);

				const float taper0 = powf((std::max)(0.0f, 1.0f - t0), 0.58f);
				const float taper1 = powf((std::max)(0.0f, 1.0f - t1), 0.58f);
				const float widthPulse0 = 0.74f + Hash01(forkSeed * 23.11f + static_cast<float>(segment) * 5.31f + timeStep) * 0.28f;
				const float widthPulse1 = 0.74f + Hash01(forkSeed * 23.11f + static_cast<float>(segment + 1) * 5.31f + timeStep) * 0.28f;
				const float halfWidth0 = ribbonHalfWidth * (0.08f + taper0 * 0.92f) * widthPulse0;
				const float halfWidth1 = ribbonHalfWidth * (0.08f + taper1 * 0.92f) * widthPulse1;
				const XMFLOAT3 a0 = Sub(c0, Mul(widthDir, halfWidth0));
				const XMFLOAT3 b0 = Add(c0, Mul(widthDir, halfWidth0));
				const XMFLOAT3 a1 = Sub(c1, Mul(widthDir, halfWidth1));
				const XMFLOAT3 b1 = Add(c1, Mul(widthDir, halfWidth1));

				outVertices[vertexCount++] = { a0, { 0.0f, t0 } };
				outVertices[vertexCount++] = { a1, { 0.0f, t1 } };
				outVertices[vertexCount++] = { b0, { 1.0f, t0 } };
				outVertices[vertexCount++] = { b0, { 1.0f, t0 } };
				outVertices[vertexCount++] = { a1, { 0.0f, t1 } };
				outVertices[vertexCount++] = { b1, { 1.0f, t1 } };
			}

			return vertexCount;
		}

		int BuildLightningBoltPolylineVertices(const XMFLOAT3& origin,
			const XMFLOAT3& direction,
			const XMFLOAT3& spreadDir,
			const XMFLOAT3& depthDir,
			float boltLength,
			float displacementScale,
			float forkSeed,
			float ribbonHalfWidth,
			float timeSeconds,
			FlameVertex* outVertices,
			std::array<XMFLOAT3, kLightningBoltSegments + 1>* outCenterLine = nullptr)
		{
			const XMFLOAT3 boltDir = Length(direction) > 0.0001f ? Normalize(direction) : XMFLOAT3{ 1.0f, 0.0f, 0.0f };
			XMFLOAT3 boltSide = ProjectOntoBladePlane(spreadDir, boltDir, depthDir);
			if (Length(boltSide) <= 0.0001f)
				boltSide = ProjectOntoBladePlane(depthDir, boltDir, { 0.0f, 1.0f, 0.0f });
			XMFLOAT3 boltDepth = Normalize(Cross(boltDir, boltSide));
			if (Length(boltDepth) <= 0.0001f)
				boltDepth = Normalize(Cross(boltDir, { 0.0f, 1.0f, 0.0f }));
			if (Length(boltDepth) <= 0.0001f)
				boltDepth = { 0.0f, 0.0f, 1.0f };

			std::array<XMFLOAT3, kLightningBoltSegments + 1> controls{};
			controls[0] = origin;

			const float timeStep = floorf(timeSeconds * 0.62f + forkSeed * 1.91f);
			const float boltLen = (std::max)(0.001f, boltLength);
			const float maxSideOffset = boltLen * std::clamp(displacementScale, 0.05f, 0.34f) * 0.26f;
			const float maxDepthOffset = maxSideOffset * 0.16f;
			float sideOffset = 0.0f;
			float depthOffset = 0.0f;
			int joint = 1;
			bool diagonalRun = true;
			int runIndex = 0;
			while (joint <= kLightningBoltSegments)
			{
				const float seed = forkSeed * 97.13f + static_cast<float>(runIndex) * 53.29f + timeStep * 3.17f;
				const int runLength = diagonalRun
					? 1 + static_cast<int>(Hash01(seed + 3.0f) * 3.0f)
					: 2 + static_cast<int>(Hash01(seed + 5.0f) * 5.0f);
				const int runStart = joint;
				const int runEnd = (std::min)(kLightningBoltSegments, joint + runLength - 1);
				const float startSideOffset = sideOffset;
				const float startDepthOffset = depthOffset;
				float targetSideOffset = sideOffset;
				float targetDepthOffset = depthOffset;

				if (diagonalRun)
				{
					float sign = Hash01(seed + 1.0f) > 0.5f ? 1.0f : -1.0f;
					if (fabsf(sideOffset) > maxSideOffset * 0.66f)
						sign = sideOffset > 0.0f ? -1.0f : 1.0f;
					const float jump = maxSideOffset * (0.10f + Hash01(seed + 2.0f) * 0.32f);
					targetSideOffset = std::clamp(sideOffset + sign * jump, -maxSideOffset, maxSideOffset);
					targetDepthOffset = std::clamp(depthOffset + HashNormalApprox(seed + 11.0f) * maxDepthOffset * 0.34f,
						-maxDepthOffset,
						maxDepthOffset);
				}
				else
				{
					targetSideOffset = std::clamp(sideOffset + HashNormalApprox(seed + 7.0f) * maxSideOffset * 0.020f,
						-maxSideOffset,
						maxSideOffset);
					targetDepthOffset = std::clamp(depthOffset + HashNormalApprox(seed + 13.0f) * maxDepthOffset * 0.040f,
						-maxDepthOffset,
						maxDepthOffset);
				}

				for (; joint <= runEnd; ++joint)
				{
					const float t = static_cast<float>(joint) / static_cast<float>(kLightningBoltSegments);
					const float localT = static_cast<float>(joint - runStart + 1) / static_cast<float>(runEnd - runStart + 1);
					const float side = diagonalRun ? (startSideOffset + (targetSideOffset - startSideOffset) * localT) : startSideOffset;
					const float depth = diagonalRun ? (startDepthOffset + (targetDepthOffset - startDepthOffset) * localT) : startDepthOffset;
					const float envelope = 0.24f + powf(t, 0.62f) * 0.76f;
					const float alongJitter = HashNormalApprox(seed + static_cast<float>(joint) * 2.7f + 17.0f) * boltLen * 0.0018f;
					controls[static_cast<size_t>(joint)] = Add(origin,
						Add(Mul(boltDir, boltLen * t + alongJitter),
							Add(Mul(boltSide, side * envelope),
								Mul(boltDepth, depth * envelope))));
				}

				sideOffset = targetSideOffset;
				depthOffset = targetDepthOffset;
				diagonalRun = !diagonalRun;
				++runIndex;
			}

			if (outCenterLine)
				*outCenterLine = controls;

			return BuildLightningCenterLineVertices(controls,
				spreadDir,
				depthDir,
				forkSeed,
				ribbonHalfWidth,
				timeSeconds,
				outVertices);
		}

		int BuildElectricSparkCardVertices(const XMFLOAT3& origin,
			const XMFLOAT3& bladeDir,
			const XMFLOAT3& spreadDir,
			const XMFLOAT3& rollDir,
			float axisLength,
			float spreadRadius,
			float timeSeconds,
			float seedBase,
			FlameVertex* outVertices)
		{
			constexpr int kSparkCards = 18;
			int vertexCount = 0;
			const float timeStep = floorf(timeSeconds * 1.15f + seedBase * 1.7f);

			for (int spark = 0; spark < kSparkCards; ++spark)
			{
				const float seed = seedBase + static_cast<float>(spark) * 19.37f + timeStep * 3.11f;
				const float along = Hash01(seed + 0.13f);
				const float side = (Hash01(seed + 1.71f) - 0.5f) * 2.0f;
				const float up = (Hash01(seed + 4.37f) - 0.5f) * 2.0f;
				const float burst = powf(Hash01(seed + 7.91f), 0.62f);
				const XMFLOAT3 center = Add(origin,
					Add(Mul(bladeDir, axisLength * (0.18f + along * 0.94f)),
						Add(Mul(spreadDir, spreadRadius * side * (0.22f + burst * 0.84f)),
							Mul(rollDir, spreadRadius * up * (0.18f + burst * 0.72f)))));

				const float angle = seed * 1.37f;
				const float size = spreadRadius * (0.030f + Hash01(seed + 2.23f) * 0.070f);
				const XMFLOAT3 right = Mul(Normalize(Add(Mul(spreadDir, cosf(angle)), Mul(rollDir, sinf(angle)))), size);
				const XMFLOAT3 upAxis = Mul(Normalize(Add(Mul(spreadDir, -sinf(angle)), Mul(rollDir, cosf(angle)))), size * (0.55f + burst * 0.60f));

				const XMFLOAT3 p0 = Sub(Sub(center, right), upAxis);
				const XMFLOAT3 p1 = Add(Sub(center, right), upAxis);
				const XMFLOAT3 p2 = Sub(Add(center, right), upAxis);
				const XMFLOAT3 p3 = Add(Add(center, right), upAxis);

				outVertices[vertexCount++] = { p0, { 0.0f, 0.0f } };
				outVertices[vertexCount++] = { p1, { 0.0f, 1.0f } };
				outVertices[vertexCount++] = { p2, { 1.0f, 0.0f } };
				outVertices[vertexCount++] = { p2, { 1.0f, 0.0f } };
				outVertices[vertexCount++] = { p1, { 0.0f, 1.0f } };
				outVertices[vertexCount++] = { p3, { 1.0f, 1.0f } };
			}

			return vertexCount;
		}

		int BuildElectricGlowCardVertices(const XMFLOAT3& center,
			const XMFLOAT3& bladeDir,
			const XMFLOAT3& upDir,
			float axisLength,
			float height,
			FlameVertex* outVertices)
		{
			const XMFLOAT3 along = Mul(Normalize(bladeDir), axisLength * 0.5f);
			const XMFLOAT3 lift = Mul(Normalize(upDir), height * 0.5f);
			const XMFLOAT3 p0 = Sub(Sub(center, along), lift);
			const XMFLOAT3 p1 = Add(Sub(center, along), lift);
			const XMFLOAT3 p2 = Sub(Add(center, along), lift);
			const XMFLOAT3 p3 = Add(Add(center, along), lift);

			outVertices[0] = { p0, { 0.0f, 0.0f } };
			outVertices[1] = { p1, { 0.0f, 1.0f } };
			outVertices[2] = { p2, { 1.0f, 0.0f } };
			outVertices[3] = { p2, { 1.0f, 0.0f } };
			outVertices[4] = { p1, { 0.0f, 1.0f } };
			outVertices[5] = { p3, { 1.0f, 1.0f } };
			return 6;
		}

		class BladeFlamePlumeRenderer
		{
		public:
			static int BuildEngulfingSheet(const XMFLOAT3& base,
				const XMFLOAT3& tip,
				const XMFLOAT3& bladeDir,
				const XMFLOAT3& sheetRight,
				const XMFLOAT3& sheetDepth,
				float outerWidth,
				float phase,
				float timeSeconds,
				FlameVertex* outVertices)
			{
				int vertexCount = 0;

				auto pointAt = [&](float u, float sideSign) -> XMFLOAT3
					{
						const float t = -0.04f + u * 1.18f;
						const float body = FlameBodyCurve(u);
						const float tipBloom = Saturate((u - 0.36f) / 0.52f);
						const float tipTaper = 1.0f - 0.22f * Saturate((u - 0.88f) / 0.12f);
						const float slowWave = sinf(timeSeconds * 2.0f + phase + u * 7.0f + sideSign * 1.6f);
						const float fastWave = sinf(timeSeconds * 5.1f + phase * 1.7f + u * 16.0f - sideSign * 0.9f);
						const float widthNoise = 0.92f + slowWave * 0.12f + fastWave * 0.07f;
						const float halfWidth = outerWidth * (0.56f + body * 0.78f + tipBloom * 0.12f) * tipTaper * widthNoise;

						const XMFLOAT3 center = Add(Lerp(base, tip, t),
							Add(Mul(sheetDepth, outerWidth * ((0.12f + body * 0.10f) + (0.05f + body * 0.06f) * slowWave)),
								Add(Mul(sheetRight, outerWidth * 0.08f * fastWave),
									Mul(bladeDir, outerWidth * 0.03f * body))));
						return Add(center, Mul(sheetRight, sideSign * halfWidth));
					};

				for (int segment = 0; segment < kFlameSegments; ++segment)
				{
					const float u0 = static_cast<float>(segment) / static_cast<float>(kFlameSegments);
					const float u1 = static_cast<float>(segment + 1) / static_cast<float>(kFlameSegments);

					const XMFLOAT3 left0 = pointAt(u0, -1.0f);
					const XMFLOAT3 right0 = pointAt(u0, 1.0f);
					const XMFLOAT3 left1 = pointAt(u1, -1.0f);
					const XMFLOAT3 right1 = pointAt(u1, 1.0f);

					outVertices[vertexCount++] = { left0, { 0.0f, u0 } };
					outVertices[vertexCount++] = { left1, { 0.0f, u1 } };
					outVertices[vertexCount++] = { right0, { 1.0f, u0 } };
					outVertices[vertexCount++] = { right0, { 1.0f, u0 } };
					outVertices[vertexCount++] = { left1, { 0.0f, u1 } };
					outVertices[vertexCount++] = { right1, { 1.0f, u1 } };
				}

				return vertexCount;
			}

			static int BuildVolumeShell(const XMFLOAT3& base,
				const XMFLOAT3& tip,
				const XMFLOAT3& bladeDir,
				const XMFLOAT3& sideDir,
				const XMFLOAT3& depthDir,
				float outerWidth,
				float phase,
				float timeSeconds,
				FlameVertex* outVertices)
			{
				int vertexCount = 0;

				auto ringPoint = [&](float t, int radialIndex) -> XMFLOAT3
					{
						const float body = FlameBodyCurve(t);
						const float angle = (static_cast<float>(radialIndex) / static_cast<float>(kVolumeRadialSegments)) * kPi * 2.0f;
						const float slowWave = sinf(timeSeconds * 2.2f + phase + t * 8.0f + angle * 1.7f);
						const float fastWave = sinf(timeSeconds * 5.4f + phase * 1.3f + t * 17.0f - angle * 2.3f);
						const float lobe = 0.74f + 0.26f * fabsf(sinf(angle * 1.5f + phase + t * 4.0f));
						const float angleNoise = 0.82f + slowWave * 0.16f + fastWave * 0.08f;
						const float radiusCurve = (0.26f + body * 1.06f) * (1.08f - t * 0.24f);
						const float radius = outerWidth * radiusCurve * angleNoise * lobe;
						const XMFLOAT3 radialDir = Normalize(Add(Mul(sideDir, cosf(angle)), Mul(depthDir, sinf(angle))));
						const XMFLOAT3 centerJitter = Add(Mul(sideDir, outerWidth * 0.08f * slowWave),
							Mul(depthDir, outerWidth * 0.10f * fastWave));
						const XMFLOAT3 center = Add(Lerp(base, tip, t),
							Add(Mul(bladeDir, outerWidth * 0.05f * body),
								centerJitter));
						return Add(center, Mul(radialDir, radius));
					};

				for (int segment = 0; segment < kFlameSegments; ++segment)
				{
					const float t0 = static_cast<float>(segment) / static_cast<float>(kFlameSegments);
					const float t1 = static_cast<float>(segment + 1) / static_cast<float>(kFlameSegments);

					for (int radial = 0; radial < kVolumeRadialSegments; ++radial)
					{
						const int nextRadial = (radial + 1) % kVolumeRadialSegments;
						const XMFLOAT3 p00 = ringPoint(t0, radial);
						const XMFLOAT3 p01 = ringPoint(t1, radial);
						const XMFLOAT3 p10 = ringPoint(t0, nextRadial);
						const XMFLOAT3 p11 = ringPoint(t1, nextRadial);

						outVertices[vertexCount++] = { p00, { 0.0f, t0 } };
						outVertices[vertexCount++] = { p01, { 0.0f, t1 } };
						outVertices[vertexCount++] = { p10, { 1.0f, t0 } };
						outVertices[vertexCount++] = { p10, { 1.0f, t0 } };
						outVertices[vertexCount++] = { p01, { 0.0f, t1 } };
						outVertices[vertexCount++] = { p11, { 1.0f, t1 } };
					}
				}

				return vertexCount;
			}

			static int BuildMassSheet(const XMFLOAT3& base,
				const XMFLOAT3& tip,
				const XMFLOAT3& bladeDir,
				const XMFLOAT3& flowDir,
				const XMFLOAT3& sideDir,
				const XMFLOAT3& viewDir,
				float outerWidth,
				float flameHeight,
				float phase,
				float timeSeconds,
				FlameVertex* outVertices)
			{
				int vertexCount = 0;

				auto bottomPoint = [&](float u) -> XMFLOAT3
					{
						const float body = FlameBodyCurve(u);
						const float slowWave = sinf(timeSeconds * 2.4f + phase + u * 9.3f);
						const float fastWave = sinf(timeSeconds * 5.7f + phase * 1.7f + u * 17.0f);
						const float rootWave = sinf(timeSeconds * 4.1f + phase * 1.3f + u * 37.0f);
						const float t = 0.06f + u * 0.92f + slowWave * 0.010f;
						const XMFLOAT3 anchor = Lerp(base, tip, t);
						const XMFLOAT3 lift = Add(Mul(viewDir, outerWidth * (0.10f + body * 0.08f + fastWave * 0.035f)),
							Add(Mul(flowDir, outerWidth * (0.01f + body * 0.05f + rootWave * 0.05f)),
								Add(Mul(sideDir, outerWidth * (slowWave * 0.20f + rootWave * 0.08f)),
									Mul(bladeDir, outerWidth * body * 0.02f))));
						return Add(anchor, lift);
					};

				auto topPoint = [&](float u) -> XMFLOAT3
					{
						const float body = FlameBodyCurve(u);
						const float slowWave = sinf(timeSeconds * 2.9f + phase + u * 8.0f);
						const float fastWave = sinf(timeSeconds * 6.0f + phase * 1.5f + u * 19.0f);
						const float tongueWave = sinf(timeSeconds * 3.5f + phase * 2.1f + u * 29.0f);
						const float t = 0.12f + u * 0.86f + fastWave * 0.014f;
						const XMFLOAT3 anchor = Lerp(base, tip, t);
						const XMFLOAT3 lift = Add(Mul(viewDir, outerWidth * (0.48f + body * 0.22f + slowWave * 0.08f)),
							Add(Mul(flowDir, flameHeight * (0.34f + body * 0.50f + fastWave * 0.06f)),
								Add(Mul(sideDir, outerWidth * (fastWave * 0.42f + tongueWave * 0.14f)),
									Mul(bladeDir, outerWidth * tongueWave * 0.12f))));
						return Add(anchor, lift);
					};

				for (int segment = 0; segment < kFlameSegments; ++segment)
				{
					const float u0 = static_cast<float>(segment) / static_cast<float>(kFlameSegments);
					const float u1 = static_cast<float>(segment + 1) / static_cast<float>(kFlameSegments);

					const XMFLOAT3 bottom0 = bottomPoint(u0);
					const XMFLOAT3 top0 = topPoint(u0);
					const XMFLOAT3 bottom1 = bottomPoint(u1);
					const XMFLOAT3 top1 = topPoint(u1);

					outVertices[vertexCount++] = { bottom0, { u0, 0.0f } };
					outVertices[vertexCount++] = { top0, { u0, 1.0f } };
					outVertices[vertexCount++] = { bottom1, { u1, 0.0f } };
					outVertices[vertexCount++] = { bottom1, { u1, 0.0f } };
					outVertices[vertexCount++] = { top0, { u0, 1.0f } };
					outVertices[vertexCount++] = { top1, { u1, 1.0f } };
				}

				return vertexCount;
			}

			static int BuildMmoSheet(const XMFLOAT3& base,
				const XMFLOAT3& tip,
				const XMFLOAT3& bladeDir,
				const XMFLOAT3& heightDir,
				const XMFLOAT3& depthDir,
				float outerWidth,
				float phase,
				float timeSeconds,
				FlameVertex* outVertices)
			{
				int vertexCount = 0;

				auto pointAt = [&](float u, bool topEdge) -> XMFLOAT3
					{
						const float body = FlameBodyCurve(u);
						const float tipBloom = Saturate((u - 0.64f) / 0.36f);
						const float rootTaper = 0.58f + 0.42f * Saturate(u / 0.060f);
						const float tipTaper = 1.0f - 0.18f * Saturate((u - 0.94f) / 0.06f);
						const float waveA = sinf(timeSeconds * 2.1f + phase + u * 11.0f);
						const float waveB = sinf(timeSeconds * 3.8f + phase * 1.7f + u * 23.0f);
						const float anchorT = -0.015f + u * 1.035f;
						const XMFLOAT3 anchor = Lerp(base, tip, anchorT);
						const XMFLOAT3 center = Add(anchor,
							Add(Mul(depthDir, outerWidth * (0.10f + body * 0.08f)),
								Mul(bladeDir, outerWidth * 0.04f * waveB)));

						if (!topEdge)
						{
							const float rootHide = outerWidth * (0.08f + body * 0.04f + waveA * 0.03f);
							return Add(center,
								Add(Mul(heightDir, -rootHide),
									Mul(bladeDir, outerWidth * 0.025f * waveA)));
						}

						const float height = outerWidth * (1.22f + body * 0.56f + tipBloom * 0.08f) * tipTaper * (0.98f + waveA * 0.025f);
						const XMFLOAT3 tongue = Add(Mul(heightDir, height * rootTaper),
							Add(Mul(bladeDir, outerWidth * (0.055f * waveA + 0.025f * tipBloom)),
								Mul(depthDir, outerWidth * 0.05f * waveB)));
						return Add(center, tongue);
					};

				for (int segment = 0; segment < kFlameSegments; ++segment)
				{
					const float u0 = static_cast<float>(segment) / static_cast<float>(kFlameSegments);
					const float u1 = static_cast<float>(segment + 1) / static_cast<float>(kFlameSegments);

					const XMFLOAT3 bottom0 = pointAt(u0, false);
					const XMFLOAT3 top0 = pointAt(u0, true);
					const XMFLOAT3 bottom1 = pointAt(u1, false);
					const XMFLOAT3 top1 = pointAt(u1, true);

					outVertices[vertexCount++] = { bottom0, { u0, 0.0f } };
					outVertices[vertexCount++] = { top0, { u0, 1.0f } };
					outVertices[vertexCount++] = { bottom1, { u1, 0.0f } };
					outVertices[vertexCount++] = { bottom1, { u1, 0.0f } };
					outVertices[vertexCount++] = { top0, { u0, 1.0f } };
					outVertices[vertexCount++] = { top1, { u1, 1.0f } };
				}

				return vertexCount;
			}

			static int BuildFlameTongueSheet(const XMFLOAT3& base,
				const XMFLOAT3& tip,
				const XMFLOAT3& bladeDir,
				const XMFLOAT3& flameDir,
				const XMFLOAT3& depthDir,
				float width,
				float phase,
				float timeSeconds,
				FlameVertex* outVertices)
			{
				int vertexCount = 0;

				auto pointAt = [&](float u, bool outerEdge) -> XMFLOAT3
					{
						const float body = powf(FlameBodyCurve(u), 0.48f);
						const float tipBloom = Saturate((u - 0.62f) / 0.38f);
						const float rootTaper = powf(Saturate(u / 0.16f), 0.72f);
						const float tipTaper = 1.0f - 0.92f * Saturate((u - 0.60f) / 0.40f);
						const float lickA = expf(-powf((u - 0.26f) / 0.105f, 2.0f));
						const float lickB = expf(-powf((u - 0.48f) / 0.135f, 2.0f));
						const float lickC = expf(-powf((u - 0.74f) / 0.115f, 2.0f));
						const float waveA = sinf(timeSeconds * 3.1f + phase + u * 14.0f);
						const float waveB = sinf(timeSeconds * 5.8f + phase * 1.9f + u * 27.0f);
						const float tear = sinf(timeSeconds * 8.4f + phase * 2.7f + u * 43.0f);
						const float anchorT = -0.025f + u * 1.070f;
						const XMFLOAT3 anchor = Lerp(base, tip, anchorT);
						const XMFLOAT3 center = Add(anchor,
							Add(Mul(depthDir, width * (0.025f * waveB + body * 0.040f)),
								Mul(bladeDir, width * (0.025f * waveA + tipBloom * 0.055f))));

						if (!outerEdge)
						{
							const float bladeHug = width * (0.045f + body * 0.050f + waveA * 0.018f);
							return Add(center,
								Add(Mul(flameDir, -bladeHug),
									Mul(depthDir, width * 0.018f * tear)));
						}

						const float ragged = 0.82f + waveA * 0.105f + waveB * 0.075f + tear * 0.060f;
						const float licks = lickA * 0.32f + lickB * 0.44f + lickC * 0.28f;
						const float height = width * (0.10f + body * 0.78f + licks + tipBloom * 0.02f) * rootTaper * tipTaper * ragged;
						return Add(center,
							Add(Mul(flameDir, height),
								Add(Mul(depthDir, width * (0.050f * waveA + 0.035f * tear)),
									Mul(bladeDir, width * (0.055f * waveB + tipBloom * 0.12f)))));
					};

				for (int segment = 0; segment < kFlameSegments; ++segment)
				{
					const float u0 = static_cast<float>(segment) / static_cast<float>(kFlameSegments);
					const float u1 = static_cast<float>(segment + 1) / static_cast<float>(kFlameSegments);

					const XMFLOAT3 inner0 = pointAt(u0, false);
					const XMFLOAT3 outer0 = pointAt(u0, true);
					const XMFLOAT3 inner1 = pointAt(u1, false);
					const XMFLOAT3 outer1 = pointAt(u1, true);

					outVertices[vertexCount++] = { inner0, { u0, 0.0f } };
					outVertices[vertexCount++] = { outer0, { u0, 1.0f } };
					outVertices[vertexCount++] = { inner1, { u1, 0.0f } };
					outVertices[vertexCount++] = { inner1, { u1, 0.0f } };
					outVertices[vertexCount++] = { outer0, { u0, 1.0f } };
					outVertices[vertexCount++] = { outer1, { u1, 1.0f } };
				}

				return vertexCount;
			}

			static int BuildSideJetSheet(const XMFLOAT3& origin,
				const XMFLOAT3& direction,
				const XMFLOAT3& spreadDir,
				const XMFLOAT3& depthDir,
				float length,
				float width,
				float phase,
				float timeSeconds,
				FlameVertex* outVertices)
			{
				int vertexCount = 0;

				auto pointAt = [&](float t, float sideSign) -> XMFLOAT3
					{
						const float body = powf(FlameBodyCurve(t), 0.42f);
						const float head = Saturate((t - 0.54f) / 0.46f);
						const float root = Saturate(t / 0.16f);
						const float taper = 1.0f - 0.82f * Saturate((t - 0.68f) / 0.32f);
						const float waveA = sinf(timeSeconds * 3.6f + phase + t * 10.0f + sideSign * 1.2f);
						const float waveB = sinf(timeSeconds * 7.3f + phase * 1.7f + t * 23.0f - sideSign * 0.8f);
						const float halfWidth = width * (0.22f + body * 0.86f + head * 0.16f) * root * taper *
							(0.94f + waveA * 0.09f + waveB * 0.05f);

						const XMFLOAT3 center = Add(origin,
							Add(Mul(direction, length * t),
								Add(Mul(depthDir, width * (0.10f + body * 0.18f + waveA * 0.06f)),
									Mul(spreadDir, width * 0.10f * waveB))));
						return Add(center, Mul(spreadDir, sideSign * halfWidth));
					};

				for (int segment = 0; segment < kFlameSegments; ++segment)
				{
					const float t0 = static_cast<float>(segment) / static_cast<float>(kFlameSegments);
					const float t1 = static_cast<float>(segment + 1) / static_cast<float>(kFlameSegments);

					const XMFLOAT3 left0 = pointAt(t0, -1.0f);
					const XMFLOAT3 right0 = pointAt(t0, 1.0f);
					const XMFLOAT3 left1 = pointAt(t1, -1.0f);
					const XMFLOAT3 right1 = pointAt(t1, 1.0f);

					outVertices[vertexCount++] = { left0, { 0.0f, t0 } };
					outVertices[vertexCount++] = { left1, { 0.0f, t1 } };
					outVertices[vertexCount++] = { right0, { 1.0f, t0 } };
					outVertices[vertexCount++] = { right0, { 1.0f, t0 } };
					outVertices[vertexCount++] = { left1, { 0.0f, t1 } };
					outVertices[vertexCount++] = { right1, { 1.0f, t1 } };
				}

				return vertexCount;
			}

			static int BuildFlameCloudCards(const XMFLOAT3& base,
				const XMFLOAT3& bladeDir,
				const XMFLOAT3& upDir,
				const XMFLOAT3& depthDir,
				float axisLength,
				float width,
				float phase,
				float timeSeconds,
				FlameVertex* outVertices)
			{
				struct Puff
				{
					float t;
					float up;
					float depth;
					float halfAlong;
					float halfUp;
					float drift;
				};

				const Puff puffs[] =
				{
					{ 0.08f, 0.07f,  0.00f, 0.120f, 0.20f, 0.7f },
					{ 0.18f, 0.18f,  0.04f, 0.182f, 0.28f, 1.9f },
					{ 0.31f, 0.25f, -0.03f, 0.230f, 0.36f, 3.1f },
					{ 0.45f, 0.25f,  0.02f, 0.248f, 0.37f, 4.4f },
					{ 0.59f, 0.20f, -0.04f, 0.220f, 0.30f, 5.8f },
					{ 0.73f, 0.13f,  0.03f, 0.180f, 0.22f, 6.7f },
					{ 0.34f, 0.50f,  0.02f, 0.165f, 0.18f, 8.2f },
					{ 0.54f, 0.58f, -0.03f, 0.182f, 0.20f, 9.6f },
					{ 0.69f, 0.45f,  0.05f, 0.165f, 0.17f, 11.0f },
					{ 0.42f, 0.05f,  0.00f, 0.280f, 0.13f, 12.4f }
				};

				int vertexCount = 0;
				for (const Puff& puff : puffs)
				{
					const float waveA = sinf(timeSeconds * 3.4f + phase + puff.drift);
					const float waveB = sinf(timeSeconds * 5.1f + phase * 1.7f + puff.drift * 1.6f);
					const float alongSize = axisLength * puff.halfAlong * (0.92f + 0.10f * waveA);
					const float upSize = width * puff.halfUp * (0.92f + 0.12f * waveB);
					const XMFLOAT3 center = Add(base,
						Add(Mul(bladeDir, axisLength * (puff.t + waveB * 0.012f)),
							Add(Mul(upDir, width * (puff.up + waveA * 0.035f)),
								Mul(depthDir, width * (puff.depth + waveB * 0.045f)))));

					const XMFLOAT3 left = Mul(bladeDir, alongSize);
					const XMFLOAT3 up = Mul(upDir, upSize);
					const XMFLOAT3 p0 = Sub(Sub(center, left), up);
					const XMFLOAT3 p1 = Add(Sub(center, left), up);
					const XMFLOAT3 p2 = Sub(Add(center, left), up);
					const XMFLOAT3 p3 = Add(Add(center, left), up);

					outVertices[vertexCount++] = { p0, { 0.0f, 0.0f } };
					outVertices[vertexCount++] = { p1, { 0.0f, 1.0f } };
					outVertices[vertexCount++] = { p2, { 1.0f, 0.0f } };
					outVertices[vertexCount++] = { p2, { 1.0f, 0.0f } };
					outVertices[vertexCount++] = { p1, { 0.0f, 1.0f } };
					outVertices[vertexCount++] = { p3, { 1.0f, 1.0f } };
				}

				return vertexCount;
			}

			static int BuildCards(const XMFLOAT3& base,
				const XMFLOAT3& tip,
				const XMFLOAT3& bladeDir,
				const XMFLOAT3& cardRight,
				const XMFLOAT3& flowDir,
				const XMFLOAT3& sideDir,
				const XMFLOAT3& viewDir,
				float outerWidth,
				float flameHeight,
				float phase,
				float timeSeconds,
				FlameVertex* outVertices)
			{
				int vertexCount = 0;
				for (int segment = 0; segment < kFlameSegments; ++segment)
				{
					const float t = (static_cast<float>(segment) + 0.5f) / static_cast<float>(kFlameSegments);
					const float body = FlameBodyCurve(t);
					const float slowWave = sinf(timeSeconds * 3.0f + phase + t * 10.7f);
					const float fastWave = sinf(timeSeconds * 6.2f + phase * 1.9f + t * 19.1f);

					const float width = outerWidth * (0.82f + body * 1.12f) * (0.92f + 0.12f * slowWave);
					const float tipTaper = 1.0f - 0.55f * Saturate((t - 0.82f) / 0.18f);
					const float height = flameHeight * (0.36f + body * 0.98f) * (0.84f + 0.20f * fastWave) * tipTaper;
					const float rootHalfWidth = width * (0.13f + body * 0.06f) * (0.90f + 0.10f * fastWave);
					const float lowerHalfWidth = width * (0.42f + body * 0.18f);
					const float topHalfWidth = width * (0.30f + body * 0.10f);

					const XMFLOAT3 bladePoint = Lerp(base, tip, t);
					const XMFLOAT3 rootJitter = Add(Mul(sideDir, outerWidth * (0.12f * slowWave + 0.05f * fastWave)),
						Add(Mul(cardRight, outerWidth * 0.04f * fastWave),
							Mul(bladeDir, outerWidth * 0.04f * slowWave)));
					const XMFLOAT3 rootCenter = Add(bladePoint,
						Add(Mul(viewDir, outerWidth * (0.01f + body * 0.03f)),
							Add(Mul(flowDir, outerWidth * (-0.07f + body * 0.03f + fastWave * 0.03f)),
								rootJitter)));
					const XMFLOAT3 lowerCenter = Add(rootCenter,
						Add(Mul(flowDir, height * 0.26f),
							Add(Mul(viewDir, outerWidth * (0.16f + body * 0.12f)),
								Add(Mul(sideDir, outerWidth * 0.20f * slowWave),
									Mul(cardRight, outerWidth * 0.06f * fastWave)))));
					const XMFLOAT3 topCenter = Add(rootCenter,
						Add(Mul(flowDir, height),
							Add(Mul(sideDir, outerWidth * 0.28f * fastWave),
								Add(Mul(cardRight, outerWidth * 0.10f * slowWave),
									Mul(viewDir, outerWidth * (0.24f + body * 0.28f))))));

					const XMFLOAT3 rootLeftCenter = Add(rootCenter,
						Add(Mul(sideDir, outerWidth * 0.08f * slowWave),
							Mul(flowDir, outerWidth * 0.04f * fastWave)));
					const XMFLOAT3 rootRightCenter = Add(rootCenter,
						Add(Mul(sideDir, outerWidth * -0.07f * fastWave),
							Mul(flowDir, outerWidth * -0.03f * slowWave)));
					const XMFLOAT3 rootLeft = Sub(rootLeftCenter, Mul(cardRight, rootHalfWidth * (0.82f + 0.12f * slowWave)));
					const XMFLOAT3 rootRight = Add(rootRightCenter, Mul(cardRight, rootHalfWidth * (0.78f - 0.10f * fastWave)));
					const XMFLOAT3 lowerLeft = Sub(lowerCenter, Mul(cardRight, lowerHalfWidth));
					const XMFLOAT3 lowerRight = Add(lowerCenter, Mul(cardRight, lowerHalfWidth));
					const XMFLOAT3 topLeft = Sub(topCenter, Mul(cardRight, topHalfWidth));
					const XMFLOAT3 topRight = Add(topCenter, Mul(cardRight, topHalfWidth));

					outVertices[vertexCount++] = { rootLeft, { 0.18f, 0.0f } };
					outVertices[vertexCount++] = { lowerLeft, { 0.0f, 0.24f } };
					outVertices[vertexCount++] = { rootRight, { 0.82f, 0.0f } };
					outVertices[vertexCount++] = { rootRight, { 0.82f, 0.0f } };
					outVertices[vertexCount++] = { lowerLeft, { 0.0f, 0.24f } };
					outVertices[vertexCount++] = { lowerRight, { 1.0f, 0.24f } };

					outVertices[vertexCount++] = { lowerLeft, { 0.0f, 0.24f } };
					outVertices[vertexCount++] = { topLeft, { 0.0f, 1.0f } };
					outVertices[vertexCount++] = { lowerRight, { 1.0f, 0.24f } };
					outVertices[vertexCount++] = { lowerRight, { 1.0f, 0.24f } };
					outVertices[vertexCount++] = { topLeft, { 0.0f, 1.0f } };
					outVertices[vertexCount++] = { topRight, { 1.0f, 1.0f } };
				}

				return vertexCount;
			}
		};
	}

	WeaponEffectRenderer::~WeaponEffectRenderer()
	{
		Shutdown();
	}

	bool WeaponEffectRenderer::Initialize(ID3D11Device* device)
	{
		if (!device)
			return false;

		return CreateShaders(device) && CreateStates(device) && CreateTextures(device);
	}

	void WeaponEffectRenderer::Shutdown()
	{
		if (m_AlphaSRV) { m_AlphaSRV->Release(); m_AlphaSRV = nullptr; }
		if (m_NoiseSRV) { m_NoiseSRV->Release(); m_NoiseSRV = nullptr; }
		if (m_RasterizerState) { m_RasterizerState->Release(); m_RasterizerState = nullptr; }
		if (m_DepthState) { m_DepthState->Release(); m_DepthState = nullptr; }
		if (m_BodyBlend) { m_BodyBlend->Release(); m_BodyBlend = nullptr; }
		if (m_AdditiveBlend) { m_AdditiveBlend->Release(); m_AdditiveBlend = nullptr; }
		if (m_Sampler) { m_Sampler->Release(); m_Sampler = nullptr; }
		if (m_ConstantBuffer) { m_ConstantBuffer->Release(); m_ConstantBuffer = nullptr; }
		if (m_VertexBuffer) { m_VertexBuffer->Release(); m_VertexBuffer = nullptr; }
		if (m_InputLayout) { m_InputLayout->Release(); m_InputLayout = nullptr; }
		if (m_PS) { m_PS->Release(); m_PS = nullptr; }
		if (m_VS) { m_VS->Release(); m_VS = nullptr; }
	}

	bool WeaponEffectRenderer::CreateShaders(ID3D11Device* device)
	{
		ID3DBlob* vsBlob = nullptr;
		ID3DBlob* psBlob = nullptr;
		ID3DBlob* errorBlob = nullptr;

		HRESULT hr = D3DCompile(kWeaponEffectHLSL, strlen(kWeaponEffectHLSL), nullptr, nullptr, nullptr,
			"VSMain", "vs_5_0", 0, 0, &vsBlob, &errorBlob);
		if (FAILED(hr))
		{
			if (errorBlob)
				errorBlob->Release();
			return false;
		}
		if (errorBlob)
		{
			errorBlob->Release();
			errorBlob = nullptr;
		}

		hr = D3DCompile(kWeaponEffectHLSL, strlen(kWeaponEffectHLSL), nullptr, nullptr, nullptr,
			"PSMain", "ps_5_0", 0, 0, &psBlob, &errorBlob);
		if (FAILED(hr))
		{
			if (vsBlob) vsBlob->Release();
			if (errorBlob) errorBlob->Release();
			return false;
		}
		if (errorBlob)
		{
			errorBlob->Release();
			errorBlob = nullptr;
		}

		hr = device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &m_VS);
		if (FAILED(hr))
		{
			vsBlob->Release();
			psBlob->Release();
			return false;
		}

		hr = device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &m_PS);
		if (FAILED(hr))
		{
			vsBlob->Release();
			psBlob->Release();
			return false;
		}

		D3D11_INPUT_ELEMENT_DESC layout[] =
		{
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 }
		};
		hr = device->CreateInputLayout(layout, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &m_InputLayout);
		vsBlob->Release();
		psBlob->Release();
		if (FAILED(hr))
			return false;

		D3D11_BUFFER_DESC vbDesc{};
		vbDesc.Usage = D3D11_USAGE_DYNAMIC;
		vbDesc.ByteWidth = sizeof(FlameVertex) * kMaxFlameVertices;
		vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		vbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		hr = device->CreateBuffer(&vbDesc, nullptr, &m_VertexBuffer);
		if (FAILED(hr))
			return false;

		D3D11_BUFFER_DESC cbDesc{};
		cbDesc.Usage = D3D11_USAGE_DEFAULT;
		cbDesc.ByteWidth = sizeof(CBWeaponEffect);
		cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		hr = device->CreateBuffer(&cbDesc, nullptr, &m_ConstantBuffer);
		return SUCCEEDED(hr);
	}

	bool WeaponEffectRenderer::CreateStates(ID3D11Device* device)
	{
		D3D11_SAMPLER_DESC samplerDesc{};
		samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
		samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
		samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
		if (FAILED(device->CreateSamplerState(&samplerDesc, &m_Sampler)))
			return false;

		D3D11_BLEND_DESC blendDesc{};
		blendDesc.RenderTarget[0].BlendEnable = TRUE;
		blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
		blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
		blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
		blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
		blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
		blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
		blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
		if (FAILED(device->CreateBlendState(&blendDesc, &m_AdditiveBlend)))
			return false;

		D3D11_BLEND_DESC bodyBlendDesc{};
		bodyBlendDesc.RenderTarget[0].BlendEnable = TRUE;
		bodyBlendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
		bodyBlendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
		bodyBlendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
		bodyBlendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
		bodyBlendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
		bodyBlendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
		bodyBlendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
		if (FAILED(device->CreateBlendState(&bodyBlendDesc, &m_BodyBlend)))
			return false;

		D3D11_DEPTH_STENCIL_DESC depthDesc{};
		depthDesc.DepthEnable = TRUE;
		depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
		depthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
		if (FAILED(device->CreateDepthStencilState(&depthDesc, &m_DepthState)))
			return false;

		D3D11_RASTERIZER_DESC rasterDesc{};
		rasterDesc.FillMode = D3D11_FILL_SOLID;
		rasterDesc.CullMode = D3D11_CULL_NONE;
		rasterDesc.DepthClipEnable = TRUE;
		return SUCCEEDED(device->CreateRasterizerState(&rasterDesc, &m_RasterizerState));
	}

	bool WeaponEffectRenderer::CreateTextures(ID3D11Device* device)
	{
		constexpr int noiseSize = 128;
		std::vector<unsigned char> noisePixels(noiseSize * noiseSize);
		uint32_t state = 0x1F123BB5u;
		for (int y = 0; y < noiseSize; ++y)
		{
			for (int x = 0; x < noiseSize; ++x)
			{
				state = state * 1664525u + 1013904223u;
				const float random01 = static_cast<float>((state >> 8) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
				const float wave = 0.5f + 0.5f * sinf(x * 0.12f + y * 0.08f);
				const float value = random01 * 0.35f + wave * 0.65f;
				noisePixels[y * noiseSize + x] = static_cast<unsigned char>(value * 255.0f);
			}
		}

		D3D11_TEXTURE2D_DESC texDesc{};
		texDesc.Width = noiseSize;
		texDesc.Height = noiseSize;
		texDesc.MipLevels = 1;
		texDesc.ArraySize = 1;
		texDesc.Format = DXGI_FORMAT_R8_UNORM;
		texDesc.SampleDesc.Count = 1;
		texDesc.Usage = D3D11_USAGE_IMMUTABLE;
		texDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA noiseData{};
		noiseData.pSysMem = noisePixels.data();
		noiseData.SysMemPitch = noiseSize;

		ID3D11Texture2D* noiseTexture = nullptr;
		if (FAILED(device->CreateTexture2D(&texDesc, &noiseData, &noiseTexture)))
			return false;
		if (FAILED(device->CreateShaderResourceView(noiseTexture, nullptr, &m_NoiseSRV)))
		{
			noiseTexture->Release();
			return false;
		}
		noiseTexture->Release();

		constexpr int alphaWidth = 64;
		constexpr int alphaHeight = 256;
		std::vector<unsigned char> alphaPixels(alphaWidth * alphaHeight);
		for (int y = 0; y < alphaHeight; ++y)
		{
			for (int x = 0; x < alphaWidth; ++x)
			{
				const float u = static_cast<float>(x) / static_cast<float>(alphaWidth - 1);
				const float v = static_cast<float>(y) / static_cast<float>(alphaHeight - 1);
				const float vertical = Saturate(1.0f - v);
				const float sway = sinf(v * 8.2f + sinf(v * 19.0f) * 0.45f) * 0.075f;
				const float centerLine = 0.5f + sway;
				const float dist = fabsf(u - centerLine) * 2.0f;
				const float bodyWidth = Saturate(0.88f - v * 0.64f + sinf(v * kPi) * 0.28f);
				const float tongueA = 0.5f + 0.5f * sinf(u * 25.13274f + v * 14.8f);
				const float tongueB = 0.5f + 0.5f * sinf(u * 56.54866f - v * 24.1f + 1.7f);
				const float tongueC = 0.5f + 0.5f * sinf((u + v * 0.33f) * 81.68140f + 0.9f);
				const float tongueMask = Saturate(((tongueA * 0.45f + tongueB * 0.35f + tongueC * 0.20f) - 0.36f) * 2.35f);
				const float silhouette = Saturate((bodyWidth * (0.78f + tongueMask * 0.30f) - dist) * 4.2f);
				const float sideSoft = powf(silhouette, 0.74f);
				const float topBreak = Saturate(noisePixels[((y * 37 + x * 17) & (noiseSize - 1))] / 255.0f + vertical * 0.92f + tongueMask * 0.58f - v * 0.42f);
				const float rootMass = Saturate(1.0f - fabsf(v - 0.28f) * 1.10f);
				const float rootNoise = noisePixels[((y * 29 + x * 43 + 11) & (noiseSize - 1))] / 255.0f;
				const float rootFeather = Saturate(v * 5.25f + rootNoise * 1.15f + tongueMask * 0.34f - 0.46f);
				const float value = Saturate(sideSoft * powf(vertical, 0.28f) * topBreak * rootFeather * (0.42f + rootMass * 0.58f));
				alphaPixels[y * alphaWidth + x] = static_cast<unsigned char>(value * 255.0f);
			}
		}

		texDesc.Width = alphaWidth;
		texDesc.Height = alphaHeight;
		D3D11_SUBRESOURCE_DATA alphaData{};
		alphaData.pSysMem = alphaPixels.data();
		alphaData.SysMemPitch = alphaWidth;

		ID3D11Texture2D* alphaTexture = nullptr;
		if (FAILED(device->CreateTexture2D(&texDesc, &alphaData, &alphaTexture)))
			return false;
		if (FAILED(device->CreateShaderResourceView(alphaTexture, nullptr, &m_AlphaSRV)))
		{
			alphaTexture->Release();
			return false;
		}
		alphaTexture->Release();

		return true;
	}

	void WeaponEffectRenderer::Render(ID3D11DeviceContext* context,
		const std::vector<WeaponEffectRenderInstance>& instances,
		const XMMATRIX& view,
		const XMMATRIX& proj,
		const XMFLOAT3& cameraPos,
		float timeSeconds)
	{
		if (!context || instances.empty() || !m_VS || !m_PS || !m_VertexBuffer)
			return;

		UINT stride = sizeof(FlameVertex);
		UINT offset = 0;
		const float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

		context->IASetInputLayout(m_InputLayout);
		context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		context->IASetVertexBuffers(0, 1, &m_VertexBuffer, &stride, &offset);
		context->VSSetShader(m_VS, nullptr, 0);
		context->PSSetShader(m_PS, nullptr, 0);
		context->VSSetConstantBuffers(0, 1, &m_ConstantBuffer);
		context->PSSetConstantBuffers(0, 1, &m_ConstantBuffer);
		context->PSSetSamplers(0, 1, &m_Sampler);
		ID3D11ShaderResourceView* srvs[2] = { m_NoiseSRV, m_AlphaSRV };
		context->PSSetShaderResources(0, 2, srvs);
		context->OMSetBlendState(m_AdditiveBlend, blendFactor, 0xFFFFFFFFu);
		context->OMSetDepthStencilState(m_DepthState, 0);
		context->RSSetState(m_RasterizerState);

		const XMMATRIX viewProj = XMMatrixTranspose(view * proj);

		auto submitVertices = [&](const FlameVertex* vertices,
			int vertexCount,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				if (vertexCount <= 0)
					return;

				D3D11_MAPPED_SUBRESOURCE mapped{};
				if (FAILED(context->Map(m_VertexBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
					return;
				memcpy(mapped.pData, vertices, sizeof(FlameVertex) * vertexCount);
				context->Unmap(m_VertexBuffer, 0);

				const bool electricEffect = instance.EffectKind == WeaponEffectKind::Electric;
				const bool additiveEnergyLayer = (layerKind > 6.5f && layerKind < 7.5f) ||
					(layerKind > 8.5f && layerKind < 10.5f) ||
					(electricEffect && layerKind > 11.5f && layerKind < 15.5f) ||
					(electricEffect && layerKind > 17.5f && layerKind < 18.5f) ||
					(electricEffect && layerKind > 18.5f && layerKind < 20.5f) ||
					(electricEffect && layerKind > 20.5f && layerKind < 26.5f) ||
					(layerKind > 15.5f && layerKind < 16.6f);
				const bool alphaBodyLayer = layerKind > 2.5f && !additiveEnergyLayer;
				context->OMSetBlendState(alphaBodyLayer && m_BodyBlend ? m_BodyBlend : m_AdditiveBlend,
					blendFactor,
					0xFFFFFFFFu);

				CBWeaponEffect cb{};
				XMStoreFloat4x4(&cb.ViewProj, viewProj);
				cb.ColorHot = instance.ColorHot;
				cb.ColorMid = instance.ColorMid;
				cb.ColorSmokeDark = instance.ColorSmokeDark;
				const bool coreLayer = layerKind > 1.5f && layerKind < 2.5f;
				const bool bodyLayer = layerKind > 2.5f;
				float effectiveLayerAlpha = layerAlpha;
				float effectiveBrightnessScale = brightnessScale;
				const float shaderTime = electricEffect ? timeSeconds * 0.24f : timeSeconds;
				cb.Params0 = {
					shaderTime + phase * 0.17f,
					instance.Intensity * intensityScale,
					coreLayer ? instance.NoiseStrength * 0.22f : instance.NoiseStrength,
					layerKind
				};
				cb.Params1 = {
					coreLayer ? instance.NoiseScrollSpeed1 * 0.35f : instance.NoiseScrollSpeed1,
					coreLayer ? instance.NoiseScrollSpeed2 * 0.55f : instance.NoiseScrollSpeed2,
					distanceFade,
					(coreLayer ? instance.CoreBrightness : (bodyLayer ? instance.OuterBrightness : instance.OuterBrightness)) * effectiveBrightnessScale
				};
				cb.Params2 = {
					instance.FlameAlpha,
					effectiveLayerAlpha,
					static_cast<float>(static_cast<int>(instance.EffectKind)),
					0.0f
				};

				context->UpdateSubresource(m_ConstantBuffer, 0, nullptr, &cb, 0, 0);
				context->Draw(static_cast<UINT>(vertexCount), 0);
			};

		auto drawEngulfingSheet = [&](const XMFLOAT3& base,
			const XMFLOAT3& tip,
			const XMFLOAT3& bladeDir,
			const XMFLOAT3& sheetRight,
			const XMFLOAT3& sheetDepth,
			float outerWidth,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BladeFlamePlumeRenderer::BuildEngulfingSheet(base,
					tip,
					bladeDir,
					sheetRight,
					sheetDepth,
					outerWidth,
					phase,
					timeSeconds,
					vertices.data());
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawMmoSheet = [&](const XMFLOAT3& base,
			const XMFLOAT3& tip,
			const XMFLOAT3& bladeDir,
			const XMFLOAT3& heightDir,
			const XMFLOAT3& depthDir,
			float outerWidth,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BladeFlamePlumeRenderer::BuildMmoSheet(base,
					tip,
					bladeDir,
					heightDir,
					depthDir,
					outerWidth,
					phase,
					timeSeconds,
					vertices.data());
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawVolumeShell = [&](const XMFLOAT3& base,
			const XMFLOAT3& tip,
			const XMFLOAT3& bladeDir,
			const XMFLOAT3& sideDir,
			const XMFLOAT3& depthDir,
			float outerWidth,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BladeFlamePlumeRenderer::BuildVolumeShell(base,
					tip,
					bladeDir,
					sideDir,
					depthDir,
					outerWidth,
					phase,
					timeSeconds,
					vertices.data());
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawMassSheet = [&](const XMFLOAT3& base,
			const XMFLOAT3& tip,
			const XMFLOAT3& bladeDir,
			const XMFLOAT3& flowDir,
			const XMFLOAT3& sideDir,
			const XMFLOAT3& viewDir,
			float outerWidth,
			float flameHeight,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BladeFlamePlumeRenderer::BuildMassSheet(base,
					tip,
					bladeDir,
					flowDir,
					sideDir,
					viewDir,
					outerWidth,
					flameHeight,
					phase,
					timeSeconds,
					vertices.data());
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawKoTongue = [&](const XMFLOAT3& base,
			const XMFLOAT3& tip,
			const XMFLOAT3& bladeDir,
			const XMFLOAT3& flameDir,
			const XMFLOAT3& depthDir,
			float width,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BladeFlamePlumeRenderer::BuildFlameTongueSheet(base,
					tip,
					bladeDir,
					flameDir,
					depthDir,
					width,
					phase,
					timeSeconds,
					vertices.data());
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					8.6f,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawHotCore = [&](const XMFLOAT3& base,
			const XMFLOAT3& tip,
			const XMFLOAT3& sideDir,
			float coreWidth,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float phase,
			float intensityScale = 0.10f,
			float brightnessScale = 0.30f,
			float layerAlpha = 0.18f,
			float layerKind = 2.0f)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BuildHotCoreRibbonVertices(base,
					tip,
					sideDir,
					coreWidth,
					vertices.data());
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawLightningStream = [&](const XMFLOAT3& base,
			const XMFLOAT3& tip,
			const XMFLOAT3& streamDir,
			const XMFLOAT3& sideDir,
			const XMFLOAT3& depthDir,
			float lengthMultiplier,
			float jitterAmplitude,
			float forkSeed,
			float ribbonHalfWidth,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase,
			std::array<XMFLOAT3, kLightningStreamSegments + 1>* outJoints = nullptr,
			bool angularPattern = false)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BuildLightningStreamRibbonVertices(base,
					tip,
					streamDir,
					sideDir,
					depthDir,
					lengthMultiplier,
					jitterAmplitude,
					forkSeed,
					ribbonHalfWidth,
					timeSeconds,
					vertices.data(),
					outJoints,
					angularPattern);
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawLightningFork = [&](const XMFLOAT3& branchRoot,
			const XMFLOAT3& parentDir,
			const XMFLOAT3& forkDir,
			const XMFLOAT3& sideDir,
			const XMFLOAT3& depthDir,
			float forkLength,
			float jitterAmplitude,
			float forkSeed,
			float ribbonHalfWidth,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase,
			bool angularPattern = false)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BuildLightningForkRibbonVertices(branchRoot,
					parentDir,
					forkDir,
					sideDir,
					depthDir,
					forkLength,
					jitterAmplitude,
					forkSeed,
					ribbonHalfWidth,
					timeSeconds,
					vertices.data(),
					angularPattern);
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawLightningBolt = [&](const XMFLOAT3& origin,
			const XMFLOAT3& direction,
			const XMFLOAT3& spreadDir,
			const XMFLOAT3& depthDir,
			float boltLength,
			float displacementScale,
			float forkSeed,
			float ribbonHalfWidth,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase,
			std::array<XMFLOAT3, kLightningBoltSegments + 1>* outCenterLine = nullptr)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BuildLightningBoltPolylineVertices(origin,
					direction,
					spreadDir,
					depthDir,
					boltLength,
					displacementScale,
					forkSeed,
					ribbonHalfWidth,
					timeSeconds,
					vertices.data(),
					outCenterLine);
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawLightningBoltPath = [&](const std::array<XMFLOAT3, kLightningBoltSegments + 1>& centerLine,
			const XMFLOAT3& spreadDir,
			const XMFLOAT3& depthDir,
			float forkSeed,
			float ribbonHalfWidth,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BuildLightningCenterLineVertices(centerLine,
					spreadDir,
					depthDir,
					forkSeed,
					ribbonHalfWidth,
					timeSeconds,
					vertices.data());
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawSideJet = [&](const XMFLOAT3& origin,
			const XMFLOAT3& direction,
			const XMFLOAT3& spreadDir,
			const XMFLOAT3& depthDir,
			float length,
			float width,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BladeFlamePlumeRenderer::BuildSideJetSheet(origin,
					direction,
					spreadDir,
					depthDir,
					length,
					width,
					phase,
					timeSeconds,
					vertices.data());
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawElectricSparks = [&](const XMFLOAT3& origin,
			const XMFLOAT3& bladeDir,
			const XMFLOAT3& spreadDir,
			const XMFLOAT3& rollDir,
			float axisLength,
			float spreadRadius,
			float seed,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BuildElectricSparkCardVertices(origin,
					bladeDir,
					spreadDir,
					rollDir,
					axisLength,
					spreadRadius,
					timeSeconds,
					seed,
					vertices.data());
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					20.0f,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawElectricGlowCard = [&](const XMFLOAT3& center,
			const XMFLOAT3& bladeDir,
			const XMFLOAT3& upDir,
			float axisLength,
			float height,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BuildElectricGlowCardVertices(center,
					bladeDir,
					upDir,
					axisLength,
					height,
					vertices.data());
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		auto drawKoCloud = [&](const XMFLOAT3& base,
			const XMFLOAT3& bladeDir,
			const XMFLOAT3& upDir,
			const XMFLOAT3& depthDir,
			float axisLength,
			float width,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				std::array<FlameVertex, kMaxFlameVertices> vertices{};
				const int vertexCount = BladeFlamePlumeRenderer::BuildFlameCloudCards(base,
					bladeDir,
					upDir,
					depthDir,
					axisLength,
					width,
					phase,
					timeSeconds,
					vertices.data());
				submitVertices(vertices.data(),
					vertexCount,
					instance,
					distanceFade,
					10.6f,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};

		WeaponEffects::WeaponEffectDrawApi drawApi{};
		drawApi.DrawEngulfingSheet = drawEngulfingSheet;
		drawApi.DrawMmoSheet = drawMmoSheet;
		drawApi.DrawVolumeShell = drawVolumeShell;
		drawApi.DrawHotCore = drawHotCore;
		drawApi.DrawLightningStream = [&](const XMFLOAT3& base,
			const XMFLOAT3& tip,
			const XMFLOAT3& streamDir,
			const XMFLOAT3& sideDir,
			const XMFLOAT3& depthDir,
			float lengthMultiplier,
			float jitterAmplitude,
			float forkSeed,
			float ribbonHalfWidth,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase)
			{
				drawLightningStream(base,
					tip,
					streamDir,
					sideDir,
					depthDir,
					lengthMultiplier,
					jitterAmplitude,
					forkSeed,
					ribbonHalfWidth,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase);
			};
		drawApi.DrawLightningBolt = [&](const XMFLOAT3& origin,
			const XMFLOAT3& direction,
			const XMFLOAT3& spreadDir,
			const XMFLOAT3& depthDir,
			float boltLength,
			float displacementScale,
			float forkSeed,
			float ribbonHalfWidth,
			const WeaponEffectRenderInstance& instance,
			float distanceFade,
			float layerKind,
			float intensityScale,
			float brightnessScale,
			float layerAlpha,
			float phase,
			WeaponEffects::LightningBoltCenterLine* outCenterLine)
			{
				drawLightningBolt(origin,
					direction,
					spreadDir,
					depthDir,
					boltLength,
					displacementScale,
					forkSeed,
					ribbonHalfWidth,
					instance,
					distanceFade,
					layerKind,
					intensityScale,
					brightnessScale,
					layerAlpha,
					phase,
					outCenterLine);
			};
		drawApi.DrawLightningBoltPath = drawLightningBoltPath;
		drawApi.DrawSideJet = drawSideJet;
		drawApi.DrawElectricSparks = drawElectricSparks;
		drawApi.DrawElectricGlowCard = drawElectricGlowCard;

		for (const auto& instance : instances)
		{
			const XMFLOAT3 bladeVector = Sub(instance.Tip, instance.Base);
			const float bladeLength = Length(bladeVector);
			if (bladeLength <= 0.0001f)
				continue;

			const XMFLOAT3 bladeDir = Normalize(bladeVector);
			const float flameLength = std::clamp(instance.FlameLength, 0.35f, 1.06f);
			const XMFLOAT3 effectTip = Add(instance.Base, Mul(bladeDir, bladeLength * flameLength));
			const XMFLOAT3 bladeMid = Mul(Add(instance.Base, effectTip), 0.5f);

			XMFLOAT3 cameraDir = Normalize(Sub(cameraPos, bladeMid));
			const float distanceFade = 1.0f;

			float requestedOuterWidth = instance.OuterWidth * instance.OuterWidthScale;
			if (!std::isfinite(requestedOuterWidth))
				requestedOuterWidth = 1.0f;
			const float outerWidth = std::clamp(requestedOuterWidth, 0.015f, bladeLength * 0.60f);
			const float coreWidth = (std::max)(0.008f, instance.CoreWidth * instance.CoreWidthScale);

			const XMFLOAT3 stableSideDir = ProjectOntoBladePlane({ 0.0f, 1.0f, 0.0f }, bladeDir, cameraDir);
			XMFLOAT3 stableDepthDir = Normalize(Cross(stableSideDir, bladeDir));
			if (Length(stableDepthDir) <= 0.0001f)
				stableDepthDir = ProjectOntoBladePlane({ 1.0f, 0.0f, 0.0f }, bladeDir, cameraDir);
			const XMFLOAT3 viewSheetDepth = ProjectOntoBladePlane(cameraDir, bladeDir, stableDepthDir);
			const XMFLOAT3 diagonalFillA = Normalize(Add(stableSideDir, stableDepthDir));
			const XMFLOAT3 diagonalFillB = Normalize(Sub(stableSideDir, stableDepthDir));
			const int effectKind = std::clamp(static_cast<int>(instance.EffectKind), 0, 3);
			const WeaponEffects::WeaponEffectRenderContext effectContext{
				instance,
				drawApi,
				effectTip,
				bladeDir,
				cameraDir,
				stableSideDir,
				stableDepthDir,
				viewSheetDepth,
				diagonalFillA,
				diagonalFillB,
				bladeLength,
				outerWidth,
				coreWidth,
				distanceFade
			};

			switch (static_cast<WeaponEffectKind>(effectKind))
			{
			case WeaponEffectKind::Ice:
				WeaponEffects::GetGlacierWeaponEffect().Render(effectContext);
				break;
			case WeaponEffectKind::Electric:
				WeaponEffects::GetLightningWeaponEffect().Render(effectContext);
				break;
			case WeaponEffectKind::Fire:
			case WeaponEffectKind::TestFlame:
			default:
				WeaponEffects::GetFlameWeaponEffect().Render(effectContext);
				break;
			}
		}

		ID3D11ShaderResourceView* nullSrvs[2] = { nullptr, nullptr };
		context->PSSetShaderResources(0, 2, nullSrvs);
	}
}
