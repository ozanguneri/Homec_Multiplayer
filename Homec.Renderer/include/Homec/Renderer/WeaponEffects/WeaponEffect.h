#pragma once

#include "Homec/Renderer/WeaponEffectRenderer.h"

#include <DirectXMath.h>
#include <array>
#include <cmath>
#include <functional>

namespace Homec::Renderer::WeaponEffects
{
    constexpr int kWeaponEffectLightningBoltSegments = 64;
    using LightningBoltCenterLine = std::array<DirectX::XMFLOAT3, kWeaponEffectLightningBoltSegments + 1>;

    struct ElectricFrame
    {
        DirectX::XMFLOAT3 Travel{};
        DirectX::XMFLOAT3 Spread{};
        DirectX::XMFLOAT3 Roll{};
    };

    inline float Length(const DirectX::XMFLOAT3& value)
    {
        return sqrtf(value.x * value.x + value.y * value.y + value.z * value.z);
    }

    inline DirectX::XMFLOAT3 Add(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b)
    {
        return { a.x + b.x, a.y + b.y, a.z + b.z };
    }

    inline DirectX::XMFLOAT3 Sub(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b)
    {
        return { a.x - b.x, a.y - b.y, a.z - b.z };
    }

    inline DirectX::XMFLOAT3 Mul(const DirectX::XMFLOAT3& value, float scalar)
    {
        return { value.x * scalar, value.y * scalar, value.z * scalar };
    }

    inline float Dot(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    inline DirectX::XMFLOAT3 Normalize(const DirectX::XMFLOAT3& value)
    {
        const float len = Length(value);
        if (len <= 0.00001f)
            return { 0.0f, 1.0f, 0.0f };
        return { value.x / len, value.y / len, value.z / len };
    }

    inline DirectX::XMFLOAT3 Cross(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b)
    {
        return {
            a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x
        };
    }

    inline float Frac(float value)
    {
        return value - floorf(value);
    }

    inline float Hash01(float seed)
    {
        return Frac(sinf(seed) * 43758.5453123f);
    }

    inline DirectX::XMFLOAT3 ProjectOntoBladePlane(const DirectX::XMFLOAT3& axis,
        const DirectX::XMFLOAT3& bladeDir,
        const DirectX::XMFLOAT3& fallback)
    {
        DirectX::XMFLOAT3 projected = Sub(axis, Mul(bladeDir, Dot(axis, bladeDir)));
        if (Length(projected) <= 0.0001f)
            projected = Sub(fallback, Mul(bladeDir, Dot(fallback, bladeDir)));
        if (Length(projected) <= 0.0001f)
            projected = Cross(bladeDir, { 1.0f, 0.0f, 0.0f });
        if (Length(projected) <= 0.0001f)
            projected = Cross(bladeDir, { 0.0f, 0.0f, 1.0f });
        return Normalize(projected);
    }

    inline ElectricFrame ResolveElectricFrame(const WeaponEffectRenderInstance& instance,
        const DirectX::XMFLOAT3& bladeDir,
        const DirectX::XMFLOAT3& fallbackSide,
        const DirectX::XMFLOAT3& fallbackDepth)
    {
        ElectricFrame frame{};

        DirectX::XMFLOAT3 travelSource = Length(instance.EffectForward) > 0.0001f
            ? instance.EffectForward
            : Normalize(Add(Mul(fallbackSide, 0.92f), Mul(bladeDir, 0.28f)));
        if (Length(travelSource) <= 0.0001f)
            travelSource = fallbackSide;
        frame.Travel = Normalize(travelSource);

        DirectX::XMFLOAT3 spreadSource = Length(instance.EffectSide) > 0.0001f
            ? instance.EffectSide
            : fallbackSide;
        DirectX::XMFLOAT3 spread = Sub(spreadSource, Mul(frame.Travel, Dot(spreadSource, frame.Travel)));
        if (Length(spread) <= 0.0001f)
            spread = Sub(fallbackSide, Mul(frame.Travel, Dot(fallbackSide, frame.Travel)));
        if (Length(spread) <= 0.0001f)
            spread = Sub(fallbackDepth, Mul(frame.Travel, Dot(fallbackDepth, frame.Travel)));
        if (Length(spread) <= 0.0001f)
            spread = Cross(frame.Travel, bladeDir);
        if (Length(spread) <= 0.0001f)
            spread = Cross(frame.Travel, { 0.0f, 1.0f, 0.0f });
        frame.Spread = Normalize(spread);
        if (Length(instance.EffectSide) > 0.0001f && Dot(frame.Spread, instance.EffectSide) < 0.0f)
            frame.Spread = Mul(frame.Spread, -1.0f);

        DirectX::XMFLOAT3 roll = Cross(frame.Travel, frame.Spread);
        if (Length(roll) <= 0.0001f)
            roll = fallbackDepth;
        frame.Roll = Normalize(roll);

        if (Length(instance.EffectUp) > 0.0001f)
        {
            const DirectX::XMFLOAT3 desiredUp = Sub(instance.EffectUp, Mul(frame.Travel, Dot(instance.EffectUp, frame.Travel)));
            if (Length(desiredUp) > 0.0001f && Dot(frame.Roll, desiredUp) < 0.0f)
            {
                frame.Roll = Mul(frame.Roll, -1.0f);
                frame.Spread = Normalize(Cross(frame.Roll, frame.Travel));
            }
        }

        return frame;
    }

    struct WeaponEffectDrawApi
    {
        std::function<void(const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, float, const WeaponEffectRenderInstance&, float, float, float, float, float, float)> DrawEngulfingSheet;
        std::function<void(const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, float, const WeaponEffectRenderInstance&, float, float, float, float, float, float)> DrawMmoSheet;
        std::function<void(const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, float, const WeaponEffectRenderInstance&, float, float, float, float, float, float)> DrawVolumeShell;
        std::function<void(const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, float, const WeaponEffectRenderInstance&, float, float, float, float, float, float)> DrawHotCore;
        std::function<void(const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, float, float, float, float, const WeaponEffectRenderInstance&, float, float, float, float, float, float)> DrawLightningStream;
        std::function<void(const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, float, float, float, float, const WeaponEffectRenderInstance&, float, float, float, float, float, float, LightningBoltCenterLine*)> DrawLightningBolt;
        std::function<void(const LightningBoltCenterLine&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, float, float, const WeaponEffectRenderInstance&, float, float, float, float, float, float)> DrawLightningBoltPath;
        std::function<void(const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, float, float, const WeaponEffectRenderInstance&, float, float, float, float, float, float)> DrawSideJet;
        std::function<void(const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, float, float, float, const WeaponEffectRenderInstance&, float, float, float, float, float)> DrawElectricSparks;
        std::function<void(const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, float, float, const WeaponEffectRenderInstance&, float, float, float, float, float, float)> DrawElectricGlowCard;
    };

    struct WeaponEffectRenderContext
    {
        const WeaponEffectRenderInstance& Instance;
        const WeaponEffectDrawApi& Draw;
        DirectX::XMFLOAT3 EffectTip{};
        DirectX::XMFLOAT3 BladeDir{};
        DirectX::XMFLOAT3 CameraDir{};
        DirectX::XMFLOAT3 StableSideDir{};
        DirectX::XMFLOAT3 StableDepthDir{};
        DirectX::XMFLOAT3 ViewSheetDepth{};
        DirectX::XMFLOAT3 DiagonalFillA{};
        DirectX::XMFLOAT3 DiagonalFillB{};
        float BladeLength = 0.0f;
        float OuterWidth = 0.0f;
        float CoreWidth = 0.0f;
        float DistanceFade = 1.0f;
    };

    class WeaponEffect
    {
    public:
        virtual ~WeaponEffect() = default;
        virtual void Render(const WeaponEffectRenderContext& context) const = 0;
    };

    const WeaponEffect& GetFlameWeaponEffect();
    const WeaponEffect& GetGlacierWeaponEffect();
    const WeaponEffect& GetLightningWeaponEffect();
}
