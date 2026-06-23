#include "Homec/Engine/WeaponFlameComponent.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/WeaponAttachmentComponent.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include <Windows.h>

using namespace DirectX;
using namespace Homec::Engine;

namespace
{
    XMFLOAT3 MatrixTranslation(const XMFLOAT4X4& matrix)
    {
        return { matrix._41, matrix._42, matrix._43 };
    }

    float Length(const XMFLOAT3& v)
    {
        return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
    }

    XMFLOAT3 Normalize(const XMFLOAT3& v)
    {
        const float len = Length(v);
        if (len <= 0.00001f)
            return { 0.0f, 1.0f, 0.0f };
        return { v.x / len, v.y / len, v.z / len };
    }

    XMFLOAT3 Add(const XMFLOAT3& a, const XMFLOAT3& b)
    {
        return { a.x + b.x, a.y + b.y, a.z + b.z };
    }

    XMFLOAT3 Sub(const XMFLOAT3& a, const XMFLOAT3& b)
    {
        return { a.x - b.x, a.y - b.y, a.z - b.z };
    }

    XMFLOAT3 Mul(const XMFLOAT3& v, float scalar)
    {
        return { v.x * scalar, v.y * scalar, v.z * scalar };
    }

    XMFLOAT3 Lerp(const XMFLOAT3& a, const XMFLOAT3& b, float t)
    {
        return {
            a.x + (b.x - a.x) * t,
            a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t
        };
    }

    XMFLOAT3 Cross(const XMFLOAT3& a, const XMFLOAT3& b)
    {
        return {
            a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x
        };
    }

    float Distance(const XMFLOAT3& a, const XMFLOAT3& b)
    {
        return Length(Sub(a, b));
    }

    float Saturate(float value)
    {
        return (std::max)(0.0f, (std::min)(1.0f, value));
    }

    XMFLOAT3 BuildBladePerpendicular(const XMFLOAT3& bladeDir)
    {
        XMFLOAT3 side = Cross(bladeDir, { 0.0f, 1.0f, 0.0f });
        if (Length(side) <= 0.0001f)
            side = Cross(bladeDir, { 0.0f, 0.0f, 1.0f });
        return Normalize(side);
    }
}

int WeaponFlameComponent::ClampWeaponEffectPreset(int presetIndex)
{
    return std::clamp(presetIndex, WeaponEffectPresetNone, WeaponEffectPresetCount - 1);
}

const wchar_t* WeaponFlameComponent::GetWeaponEffectPresetName(int presetIndex)
{
    switch (ClampWeaponEffectPreset(presetIndex))
    {
    case WeaponEffectPresetFire:
        return L"fire";
    case WeaponEffectPresetTestFlame:
        return L"test_flame";
    case WeaponEffectPresetGlacier:
        return L"glacier";
    case WeaponEffectPresetLightning:
        return L"lightning";
    default:
        return L"none";
    }
}

void WeaponFlameComponent::ApplyWeaponEffectPreset(int presetIndex)
{
    auto& settings = Settings();
    const int preset = ClampWeaponEffectPreset(presetIndex);

    if (preset == WeaponEffectPresetNone)
    {
        SetEnabled(false);
        return;
    }

    settings.Enabled = true;
    settings.CoreWidth = 0.036f;
    settings.OuterWidth = 0.420f;
    settings.FlameHeight = 1.180f;
    settings.FlameAlpha = 0.960f;
    settings.Intensity = 7.20f;
    settings.FlameLength = 1.04f;
    settings.CoreWidthScale = 1.00f;
    settings.OuterWidthScale = 1.00f;
    settings.CoreBrightness = 3.90f;
    settings.OuterBrightness = 3.55f;
    settings.OuterLift = 0.14f;
    settings.TipLift = 0.34f;
    settings.ParticleSpawnRate = 0.0f;
    settings.SparkSpawnRate = 1.0f;
    settings.ParticleLifetime = 0.12f;
    settings.SparkLifetime = 0.18f;
    settings.TrailLifetime = 0.0f;
    settings.TrailMinVelocity = 999.0f;
    settings.NoiseStrength = 0.30f;
    settings.NoiseScrollSpeed1 = 0.92f;
    settings.NoiseScrollSpeed2 = 2.70f;

    switch (preset)
    {
    case WeaponEffectPresetFire:
        settings.EffectKind = 0;
        settings.ColorHot = { 1.000f, 0.925f, 0.106f, 0.98f };
        settings.ColorMid = { 0.831f, 0.349f, 0.075f, 0.92f };
        settings.ColorSmokeDark = { 0.310f, 0.094f, 0.067f, 0.64f };
        settings.SparkColor = { 1.0f, 0.925f, 0.106f, 0.45f };
        break;
    case WeaponEffectPresetTestFlame:
        settings.EffectKind = 3;
        settings.ColorHot = { 1.00f, 1.00f, 0.95f, 1.00f };
        settings.ColorMid = { 1.00f, 0.72f, 0.02f, 0.98f };
        settings.ColorSmokeDark = { 1.00f, 0.15f, 0.00f, 0.76f };
        settings.SparkColor = { 1.00f, 0.70f, 0.10f, 0.40f };
        settings.CoreWidth = 0.078f;
        settings.Intensity = 8.78f;
        settings.CoreBrightness = 6.20f;
        settings.OuterBrightness = 5.20f;
        settings.NoiseStrength = 0.34f;
        settings.NoiseScrollSpeed1 = 2.10f;
        settings.NoiseScrollSpeed2 = 6.20f;
        break;
    case WeaponEffectPresetGlacier:
        settings.EffectKind = 1;
        settings.ColorHot = { 0.88f, 0.99f, 1.00f, 1.00f };
        settings.ColorMid = { 0.14f, 0.84f, 1.00f, 0.98f };
        settings.ColorSmokeDark = { 0.00f, 0.30f, 0.95f, 0.76f };
        settings.SparkColor = { 0.48f, 0.92f, 1.00f, 0.40f };
        settings.CoreWidth = 0.078f;
        settings.Intensity = 8.78f;
        settings.CoreBrightness = 6.00f;
        settings.OuterBrightness = 5.00f;
        settings.NoiseStrength = 0.34f;
        settings.NoiseScrollSpeed1 = 2.10f;
        settings.NoiseScrollSpeed2 = 6.20f;
        break;
    case WeaponEffectPresetLightning:
        settings.EffectKind = 2;
        settings.ColorHot = { 0.96f, 0.89f, 0.94f, 0.72f };
        settings.ColorMid = { 0.25f, 0.37f, 0.92f, 0.86f };
        settings.ColorSmokeDark = { 0.25f, 0.21f, 0.67f, 0.44f };
        settings.SparkColor = { 0.91f, 0.50f, 0.89f, 0.55f };
        settings.CoreWidth = 0.044f;
        settings.Intensity = 7.40f;
        settings.FlameHeight = 1.440f;
        settings.FlameAlpha = 0.820f;
        settings.FlameLength = 1.06f;
        settings.CoreBrightness = 3.15f;
        settings.OuterBrightness = 4.35f;
        settings.NoiseStrength = 0.38f;
        settings.NoiseScrollSpeed1 = 0.62f;
        settings.NoiseScrollSpeed2 = 1.38f;
        break;
    default:
        break;
    }
}

bool WeaponFlameComponent::ResolveAnchorWorldPosition(XMFLOAT3& outWorld)
{
    XMFLOAT3 tipWorld{};
    return ResolveFlameSegmentWorldPositions(outWorld, tipWorld);
}

bool WeaponFlameComponent::ResolveFlameSegmentWorldPositions(XMFLOAT3& outBaseWorld,
                                                             XMFLOAT3& outTipWorld)
{
    if (!m_Settings.Enabled)
        return false;

    Entity* owner = GetOwner();
    if (!owner)
        return false;

    auto* weaponAttachment = owner->GetComponent<WeaponAttachmentComponent>();
    if (!weaponAttachment || !weaponAttachment->HasWeaponModel())
        return false;

    WeaponAttachmentComponent::DebugInfo debugInfo;
    if (!weaponAttachment->GetDebugInfo(debugInfo))
        return false;

    if (!debugInfo.HasWeaponFxBase || !debugInfo.HasWeaponFxTip)
    {
        if (!m_HasLoggedMissingSockets)
        {
            std::string log =
                "[WeaponFlame] Missing flame sockets";
            if (!debugInfo.HasWeaponFxBase)
                log += " weapon_fx_base";
            if (!debugInfo.HasWeaponFxTip)
                log += " weapon_fx_tip";
            log += " on entity '" + owner->Name + "'\n";
            OutputDebugStringA(log.c_str());
            m_HasLoggedMissingSockets = true;
        }
        return false;
    }

    m_HasLoggedMissingSockets = false;
    outBaseWorld = MatrixTranslation(debugInfo.WeaponFxBaseWorld);
    outTipWorld = MatrixTranslation(debugInfo.WeaponFxTipWorld);
    return true;
}

void WeaponFlameComponent::Update(float deltaTime)
{
    auto ageTrail = [&](float dt)
    {
        for (auto& sample : m_TrailSamples)
            sample.Age += dt;
        m_TrailSamples.erase(
            std::remove_if(m_TrailSamples.begin(), m_TrailSamples.end(),
                [&](const TrailSample& sample)
                {
                    return sample.Age >= m_Settings.TrailLifetime;
                }),
            m_TrailSamples.end());
    };

    auto ageEdgeParticles = [&](float dt)
    {
        for (auto& particle : m_EdgeParticles)
        {
            particle.Age += dt;
            particle.Position = Add(particle.Position, Mul(particle.Velocity, dt));
        }
        m_EdgeParticles.erase(
            std::remove_if(m_EdgeParticles.begin(), m_EdgeParticles.end(),
                [](const EdgeParticle& particle)
                {
                    return particle.Age >= particle.Lifetime;
                }),
            m_EdgeParticles.end());
    };

    auto ageTipSparks = [&](float dt)
    {
        for (auto& spark : m_TipSparks)
        {
            spark.Age += dt;
            spark.Velocity.y -= 1.8f * dt;
            spark.Position = Add(spark.Position, Mul(spark.Velocity, dt));
        }
        m_TipSparks.erase(
            std::remove_if(m_TipSparks.begin(), m_TipSparks.end(),
                [](const TipSpark& spark)
                {
                    return spark.Age >= spark.Lifetime;
                }),
            m_TipSparks.end());
    };

    if (m_Settings.TrailLifetime > 0.0f)
        ageTrail(deltaTime);
    else
        m_TrailSamples.clear();
    ageEdgeParticles(deltaTime);
    ageTipSparks(deltaTime);

    if (!m_Settings.Enabled)
    {
        m_ParticleSpawnAccumulator = 0.0f;
        m_SparkSpawnAccumulator = 0.0f;
        m_CurrentBladeVelocity = 0.0f;
        m_HasLastSegment = false;
        m_EdgeParticles.clear();
        m_TipSparks.clear();
        return;
    }

    XMFLOAT3 baseWorld{};
    XMFLOAT3 tipWorld{};
    if (!ResolveFlameSegmentWorldPositions(baseWorld, tipWorld))
    {
        m_CurrentBladeVelocity = 0.0f;
        m_HasLastSegment = false;
        return;
    }

    const XMFLOAT3 bladeDir = Normalize(Sub(tipWorld, baseWorld));
    const XMFLOAT3 bladeSide = BuildBladePerpendicular(bladeDir);
    const XMFLOAT3 bladeCenter = Lerp(baseWorld, tipWorld, 0.5f);

    if (!m_HasLastSegment || deltaTime <= 0.00001f)
    {
        m_LastBase = baseWorld;
        m_LastTip = tipWorld;
        m_HasLastSegment = true;
        m_CurrentBladeVelocity = 0.0f;
        return;
    }

    const XMFLOAT3 lastCenter = Lerp(m_LastBase, m_LastTip, 0.5f);
    m_CurrentBladeVelocity = Distance(bladeCenter, lastCenter) / deltaTime;

    const float trailStrength = Saturate((m_CurrentBladeVelocity - m_Settings.TrailMinVelocity) /
                                         (m_Settings.TrailMinVelocity * 2.0f + 0.0001f));
    if (m_Settings.TrailLifetime > 0.0f && trailStrength > 0.02f)
    {
        m_TrailSamples.push_back({ baseWorld, tipWorld, 0.0f, trailStrength });
    }

    auto rand01 = [&]() -> float
    {
        m_RandomState = m_RandomState * 1664525u + 1013904223u;
        return static_cast<float>((m_RandomState >> 8) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
    };

    auto randRange = [&](float minValue, float maxValue) -> float
    {
        return minValue + (maxValue - minValue) * rand01();
    };

    m_ParticleSpawnAccumulator += deltaTime * m_Settings.ParticleSpawnRate;
    while (m_ParticleSpawnAccumulator >= 1.0f)
    {
        m_ParticleSpawnAccumulator -= 1.0f;

        const float t = rand01();
        const float sideSign = rand01() > 0.5f ? 1.0f : -1.0f;
        const float offsetAmount = randRange(0.0f, m_Settings.OuterWidth * 0.22f) * sideSign;
        const XMFLOAT3 spawnBase = Lerp(baseWorld, tipWorld, t);
        const XMFLOAT3 outward = Mul(bladeSide, offsetAmount);
        const XMFLOAT3 position = Add(spawnBase, outward);
        const XMFLOAT3 velocity = Add(
            Add(Mul(bladeDir, randRange(0.08f, 0.22f)),
                Mul(bladeSide, randRange(0.05f, 0.18f) * sideSign)),
            { 0.0f, randRange(0.18f, 0.45f), 0.0f });

        m_EdgeParticles.push_back({
            position,
            velocity,
            0.0f,
            randRange(0.12f, 0.25f),
            randRange(0.015f, 0.045f),
            randRange(0.0f, 6.28318f)
        });
    }

    m_SparkSpawnAccumulator += deltaTime * m_Settings.SparkSpawnRate;
    while (m_SparkSpawnAccumulator >= 1.0f)
    {
        m_SparkSpawnAccumulator -= 1.0f;

        const float sideSign = rand01() > 0.5f ? 1.0f : -1.0f;
        const XMFLOAT3 position = Add(tipWorld, Mul(bladeSide, randRange(0.0f, m_Settings.OuterWidth * 0.08f) * sideSign));
        const XMFLOAT3 velocity = Add(
            Add(Mul(bladeDir, randRange(0.20f, 0.85f)),
                Mul(bladeSide, randRange(0.06f, 0.20f) * sideSign)),
            { 0.0f, randRange(0.16f, 0.40f), 0.0f });

        m_TipSparks.push_back({
            position,
            velocity,
            0.0f,
            randRange(0.15f, 0.35f),
            randRange(0.012f, 0.030f)
        });
    }

    m_LastBase = baseWorld;
    m_LastTip = tipWorld;
}
