#pragma once

#include "Component.h"
#include <DirectXMath.h>
#include <vector>

namespace Homec::Renderer
{
    class Model;
}

namespace Homec::Engine
{
    class WeaponFlameComponent : public Component
    {
    public:
        struct WeaponFlameSettings
        {
            bool Enabled = false;
            int EffectKind = 0;
            float CoreWidth = 0.036f;
            float OuterWidth = 0.300f;
            float FlameHeight = 1.180f;
            float FlameAlpha = 0.960f;
            float Intensity = 7.20f;
            float FlameLength = 1.05f;
            float CoreWidthScale = 1.00f;
            float OuterWidthScale = 1.00f;
            float CoreBrightness = 3.90f;
            float OuterBrightness = 3.55f;
            float OuterLift = 0.14f;
            float TipLift = 0.34f;
            float ParticleSpawnRate = 0.0f;
            float SparkSpawnRate = 1.0f;
            float ParticleLifetime = 0.18f;
            float SparkLifetime = 0.30f;
            float TrailLifetime = 0.0f;
            float TrailMinVelocity = 999.0f;
            float NoiseStrength = 0.30f;
            float NoiseScrollSpeed1 = 0.92f;
            float NoiseScrollSpeed2 = 2.70f;
            DirectX::XMFLOAT4 ColorHot = { 1.000f, 0.925f, 0.106f, 0.98f };
            DirectX::XMFLOAT4 ColorMid = { 0.831f, 0.349f, 0.075f, 0.92f };
            DirectX::XMFLOAT4 ColorSmokeDark = { 0.310f, 0.094f, 0.067f, 0.64f };
            DirectX::XMFLOAT4 SparkColor = { 1.0f, 0.925f, 0.106f, 0.45f };
        };

        struct EdgeParticle
        {
            DirectX::XMFLOAT3 Position{};
            DirectX::XMFLOAT3 Velocity{};
            float Age = 0.0f;
            float Lifetime = 0.25f;
            float Size = 0.05f;
            float Rotation = 0.0f;
        };

        struct TipSpark
        {
            DirectX::XMFLOAT3 Position{};
            DirectX::XMFLOAT3 Velocity{};
            float Age = 0.0f;
            float Lifetime = 0.35f;
            float Size = 0.03f;
        };

        struct TrailSample
        {
            DirectX::XMFLOAT3 Base{};
            DirectX::XMFLOAT3 Tip{};
            float Age = 0.0f;
            float Strength = 0.0f;
        };

        WeaponFlameSettings& Settings() { return m_Settings; }
        const WeaponFlameSettings& Settings() const { return m_Settings; }

        static constexpr int WeaponEffectPresetNone = 0;
        static constexpr int WeaponEffectPresetFire = 1;
        static constexpr int WeaponEffectPresetTestFlame = 2;
        static constexpr int WeaponEffectPresetGlacier = 3;
        static constexpr int WeaponEffectPresetLightning = 4;
        static constexpr int WeaponEffectPresetCount = 5;

        static int ClampWeaponEffectPreset(int presetIndex);
        static const wchar_t* GetWeaponEffectPresetName(int presetIndex);
        void ApplyWeaponEffectPreset(int presetIndex);

        void SetEnabled(bool enabled) { m_Settings.Enabled = enabled; }
        bool IsEnabled() const { return m_Settings.Enabled; }

        void SetIntensity(float intensity) { m_Settings.Intensity = intensity > 0.1f ? intensity : 0.1f; }
        float GetIntensity() const { return m_Settings.Intensity; }

        void SetThickness(float thickness) { m_Settings.OuterWidth = thickness > 0.01f ? thickness : 0.01f; }
        float GetThickness() const { return m_Settings.OuterWidth; }

        void SetOuterColor(const DirectX::XMFLOAT4& color) { m_Settings.ColorMid = color; }
        const DirectX::XMFLOAT4& GetOuterColor() const { return m_Settings.ColorMid; }

        void SetCoreColor(const DirectX::XMFLOAT4& color) { m_Settings.ColorHot = color; }
        const DirectX::XMFLOAT4& GetCoreColor() const { return m_Settings.ColorHot; }

        void SetTipColor(const DirectX::XMFLOAT4& color) { m_Settings.ColorSmokeDark = color; }
        const DirectX::XMFLOAT4& GetTipColor() const { return m_Settings.ColorSmokeDark; }

        void SetSparkColor(const DirectX::XMFLOAT4& color) { m_Settings.SparkColor = color; }
        const DirectX::XMFLOAT4& GetSparkColor() const { return m_Settings.SparkColor; }

        bool ResolveAnchorWorldPosition(DirectX::XMFLOAT3& outWorld);
        bool ResolveFlameSegmentWorldPositions(DirectX::XMFLOAT3& outBaseWorld,
                                               DirectX::XMFLOAT3& outTipWorld);
        const std::vector<EdgeParticle>& GetEdgeParticles() const { return m_EdgeParticles; }
        const std::vector<TipSpark>& GetTipSparks() const { return m_TipSparks; }
        const std::vector<TrailSample>& GetTrailSamples() const { return m_TrailSamples; }
        float GetCurrentBladeVelocity() const { return m_CurrentBladeVelocity; }
        void Update(float deltaTime) override;

    private:
        WeaponFlameSettings m_Settings{};
        std::vector<EdgeParticle> m_EdgeParticles;
        std::vector<TipSpark> m_TipSparks;
        std::vector<TrailSample> m_TrailSamples;
        DirectX::XMFLOAT3 m_LastBase{};
        DirectX::XMFLOAT3 m_LastTip{};
        float m_ParticleSpawnAccumulator = 0.0f;
        float m_SparkSpawnAccumulator = 0.0f;
        float m_CurrentBladeVelocity = 0.0f;
        bool m_HasLastSegment = false;
        bool m_HasLoggedMissingSockets = false;
        unsigned int m_RandomState = 0x12345678u;
    };
}
