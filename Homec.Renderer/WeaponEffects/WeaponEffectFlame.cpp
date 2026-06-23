#include "Homec/Renderer/WeaponEffects/WeaponEffect.h"

namespace Homec::Renderer::WeaponEffects
{
    namespace
    {
        class FlameWeaponEffect final : public WeaponEffect
        {
        public:
            void Render(const WeaponEffectRenderContext& context) const override
            {
                if (context.Instance.EffectKind == WeaponEffectKind::TestFlame)
                {
                    RenderTestFlame(context);
                    return;
                }

                RenderFire(context);
            }

        private:
            static void RenderTestFlame(const WeaponEffectRenderContext& context)
            {
                const auto& instance = context.Instance;
                const auto& draw = context.Draw;
                const DirectX::XMFLOAT3& bladeDir = context.BladeDir;
                const DirectX::XMFLOAT3& effectTip = context.EffectTip;
                const float outerWidth = context.OuterWidth;
                const float coreWidth = context.CoreWidth;
                const float distanceFade = context.DistanceFade;

                const bool hasEffectUp = Length(instance.EffectUp) > 0.0001f;
                const DirectX::XMFLOAT3 plumeSide = hasEffectUp
                    ? ProjectOntoBladePlane(instance.EffectUp, bladeDir, context.StableSideDir)
                    : context.StableSideDir;
                DirectX::XMFLOAT3 plumeDepth = hasEffectUp ? Normalize(Cross(plumeSide, bladeDir)) : context.ViewSheetDepth;
                if (Length(plumeDepth) <= 0.0001f)
                    plumeDepth = context.StableDepthDir;
                const float flameAxisLength = Length(Sub(effectTip, instance.Base));

                auto flameTongueDir = [&](float lift, float depth)
                    {
                        return Normalize(Add(Add(bladeDir, Mul(plumeSide, lift * 0.10f)), Mul(plumeDepth, depth * 0.35f)));
                    };

                draw.DrawSideJet(Add(instance.Base, Add(Mul(plumeSide, -outerWidth * 0.070f), Mul(plumeDepth, outerWidth * 0.020f))),
                    bladeDir,
                    plumeSide,
                    plumeDepth,
                    flameAxisLength * 0.96f,
                    outerWidth * 0.34f,
                    instance,
                    distanceFade,
                    11.6f,
                    1.04f,
                    1.86f,
                    0.82f,
                    10.9f);
                draw.DrawSideJet(Add(instance.Base, Add(Mul(plumeSide, outerWidth * 0.010f), Mul(plumeDepth, -outerWidth * 0.030f))),
                    bladeDir,
                    plumeSide,
                    Mul(plumeDepth, -1.0f),
                    flameAxisLength * 0.92f,
                    outerWidth * 0.24f,
                    instance,
                    distanceFade,
                    11.6f,
                    0.82f,
                    1.52f,
                    0.52f,
                    12.1f);
                draw.DrawSideJet(Add(instance.Base, Mul(plumeSide, outerWidth * 0.025f)),
                    flameTongueDir(0.42f, 0.00f),
                    Normalize(Add(plumeSide, Mul(plumeDepth, 0.16f))),
                    plumeDepth,
                    flameAxisLength * 0.72f,
                    outerWidth * 0.18f,
                    instance,
                    distanceFade,
                    11.6f,
                    1.04f,
                    1.82f,
                    0.86f,
                    2.2f);
                draw.DrawSideJet(Add(instance.Base, Add(Mul(bladeDir, flameAxisLength * 0.12f), Mul(plumeSide, outerWidth * 0.040f))),
                    flameTongueDir(0.70f, -0.04f),
                    Normalize(Add(plumeSide, Mul(plumeDepth, -0.20f))),
                    Mul(plumeDepth, -1.0f),
                    flameAxisLength * 0.58f,
                    outerWidth * 0.16f,
                    instance,
                    distanceFade,
                    11.6f,
                    0.94f,
                    1.76f,
                    0.78f,
                    5.7f);
                draw.DrawSideJet(Add(instance.Base, Add(Mul(bladeDir, flameAxisLength * 0.40f), Mul(plumeSide, outerWidth * 0.030f))),
                    flameTongueDir(0.26f, 0.05f),
                    Normalize(Add(plumeSide, Mul(plumeDepth, 0.22f))),
                    plumeDepth,
                    flameAxisLength * 0.40f,
                    outerWidth * 0.12f,
                    instance,
                    distanceFade,
                    11.6f,
                    0.64f,
                    1.42f,
                    0.56f,
                    9.1f);
                draw.DrawSideJet(Add(instance.Base, Add(Mul(bladeDir, flameAxisLength * 0.04f), Mul(plumeSide, outerWidth * 0.050f))),
                    flameTongueDir(0.82f, 0.07f),
                    Normalize(Add(plumeSide, Mul(plumeDepth, 0.10f))),
                    plumeDepth,
                    flameAxisLength * 0.44f,
                    outerWidth * 0.13f,
                    instance,
                    distanceFade,
                    11.6f,
                    0.82f,
                    1.70f,
                    0.68f,
                    7.4f);

                draw.DrawHotCore(instance.Base,
                    Add(instance.Base, Mul(bladeDir, flameAxisLength * 0.78f)),
                    plumeSide,
                    coreWidth * 4.6f,
                    instance,
                    distanceFade,
                    8.2f,
                    0.22f,
                    1.45f,
                    0.24f,
                    2.0f);
                draw.DrawHotCore(Add(instance.Base, Add(Mul(plumeSide, outerWidth * 0.025f), Mul(plumeDepth, outerWidth * 0.045f))),
                    Add(instance.Base, Add(Mul(bladeDir, flameAxisLength * 0.64f), Mul(plumeSide, outerWidth * 0.030f))),
                    plumeDepth,
                    coreWidth * 1.55f,
                    instance,
                    distanceFade,
                    9.4f,
                    0.10f,
                    0.80f,
                    0.12f,
                    2.0f);
                draw.DrawHotCore(Add(instance.Base, Mul(plumeDepth, outerWidth * 0.05f)),
                    Add(instance.Base, Mul(bladeDir, flameAxisLength * 0.94f)),
                    plumeDepth,
                    coreWidth * 3.4f,
                    instance,
                    distanceFade,
                    10.7f,
                    0.38f,
                    2.20f,
                    0.32f,
                    2.0f);
                draw.DrawHotCore(Add(instance.Base, Mul(plumeSide, outerWidth * 0.010f)),
                    Add(instance.Base, Mul(bladeDir, flameAxisLength * 0.88f)),
                    plumeDepth,
                    coreWidth * 2.30f,
                    instance,
                    distanceFade,
                    11.8f,
                    0.28f,
                    1.60f,
                    0.24f,
                    2.0f);
                draw.DrawHotCore(Add(instance.Base, Mul(plumeSide, outerWidth * 0.015f)),
                    Add(instance.Base, Mul(bladeDir, flameAxisLength * 0.96f)),
                    plumeSide,
                    coreWidth * 2.15f,
                    instance,
                    distanceFade,
                    15.9f,
                    0.72f,
                    2.32f,
                    0.56f,
                    16.8f);

                draw.DrawSideJet(Add(instance.Base, Add(Mul(bladeDir, flameAxisLength * 0.18f), Mul(plumeDepth, outerWidth * 0.16f))),
                    flameTongueDir(0.44f, 0.08f),
                    Normalize(Add(plumeDepth, Mul(plumeSide, 0.18f))),
                    plumeSide,
                    flameAxisLength * 0.52f,
                    outerWidth * 0.20f,
                    instance,
                    distanceFade,
                    15.9f,
                    0.80f,
                    1.82f,
                    0.52f,
                    16.6f);
                draw.DrawSideJet(Add(instance.Base, Add(Mul(bladeDir, flameAxisLength * 0.30f), Mul(plumeDepth, -outerWidth * 0.14f))),
                    flameTongueDir(0.38f, -0.06f),
                    Normalize(Add(Mul(plumeDepth, -1.0f), Mul(plumeSide, -0.14f))),
                    Mul(plumeSide, -1.0f),
                    flameAxisLength * 0.48f,
                    outerWidth * 0.18f,
                    instance,
                    distanceFade,
                    15.9f,
                    0.74f,
                    1.70f,
                    0.48f,
                    17.4f);
            }

            static void RenderFire(const WeaponEffectRenderContext& context)
            {
                const auto& instance = context.Instance;
                const auto& draw = context.Draw;
                const DirectX::XMFLOAT3& bladeDir = context.BladeDir;
                const DirectX::XMFLOAT3& effectTip = context.EffectTip;
                const DirectX::XMFLOAT3& stableSideDir = context.StableSideDir;
                const DirectX::XMFLOAT3& stableDepthDir = context.StableDepthDir;
                const DirectX::XMFLOAT3& diagonalFillA = context.DiagonalFillA;
                const DirectX::XMFLOAT3& diagonalFillB = context.DiagonalFillB;
                const float outerWidth = context.OuterWidth;
                const float coreWidth = context.CoreWidth;
                const float distanceFade = context.DistanceFade;

                draw.DrawVolumeShell(instance.Base, effectTip, bladeDir, stableSideDir, stableDepthDir,
                    outerWidth * 0.64f, instance, distanceFade,
                    6.0f, 0.78f, 0.84f, 0.58f, 8.6f);
                draw.DrawVolumeShell(instance.Base, effectTip, bladeDir, diagonalFillA, diagonalFillB,
                    outerWidth * 0.52f, instance, distanceFade,
                    6.0f, 0.58f, 0.72f, 0.42f, 9.4f);
                draw.DrawVolumeShell(instance.Base, effectTip, bladeDir, stableDepthDir, stableSideDir,
                    outerWidth * 0.72f, instance, distanceFade,
                    5.0f, 0.72f, 0.78f, 0.58f, 7.2f);
                draw.DrawVolumeShell(instance.Base, effectTip, bladeDir, Mul(stableSideDir, -1.0f), stableDepthDir,
                    outerWidth * 0.56f, instance, distanceFade,
                    5.0f, 0.52f, 0.64f, 0.42f, 11.2f);
                draw.DrawEngulfingSheet(instance.Base, effectTip, bladeDir, stableSideDir, stableDepthDir,
                    outerWidth * 0.46f, instance, distanceFade,
                    6.0f, 0.34f, 0.48f, 0.18f, 9.6f);
                draw.DrawEngulfingSheet(instance.Base, effectTip, bladeDir, stableDepthDir, stableSideDir,
                    outerWidth * 0.34f, instance, distanceFade,
                    6.0f, 0.30f, 0.44f, 0.16f, 10.8f);
                draw.DrawEngulfingSheet(instance.Base, effectTip, bladeDir, diagonalFillA, diagonalFillB,
                    outerWidth * 0.42f, instance, distanceFade,
                    6.0f, 0.36f, 0.50f, 0.22f, 12.0f);
                draw.DrawEngulfingSheet(instance.Base, effectTip, bladeDir, diagonalFillB, Mul(diagonalFillA, -1.0f),
                    outerWidth * 0.32f, instance, distanceFade,
                    6.0f, 0.26f, 0.40f, 0.14f, 13.2f);

                draw.DrawMmoSheet(instance.Base, effectTip, bladeDir, stableSideDir, stableDepthDir,
                    outerWidth * 0.58f, instance, distanceFade,
                    5.0f, 0.34f, 0.42f, 0.22f, 2.7f);
                draw.DrawMmoSheet(instance.Base, effectTip, bladeDir, stableDepthDir, stableSideDir,
                    outerWidth * 0.46f, instance, distanceFade,
                    5.0f, 0.26f, 0.36f, 0.18f, 5.2f);
                draw.DrawMmoSheet(instance.Base, effectTip, bladeDir, Mul(stableSideDir, -1.0f), stableDepthDir,
                    outerWidth * 0.40f, instance, distanceFade,
                    5.0f, 0.20f, 0.30f, 0.14f, 4.4f);
                draw.DrawMmoSheet(instance.Base, effectTip, bladeDir, diagonalFillA, diagonalFillB,
                    outerWidth * 0.46f, instance, distanceFade,
                    5.0f, 0.24f, 0.34f, 0.16f, 3.4f);
                draw.DrawMmoSheet(instance.Base, effectTip, bladeDir, diagonalFillB, Mul(diagonalFillA, -1.0f),
                    outerWidth * 0.36f, instance, distanceFade,
                    5.0f, 0.18f, 0.28f, 0.14f, 6.2f);
                draw.DrawMmoSheet(instance.Base, effectTip, bladeDir, stableDepthDir, Mul(stableSideDir, -1.0f),
                    outerWidth * 0.32f, instance, distanceFade,
                    5.0f, 0.16f, 0.24f, 0.12f, 7.1f);

                draw.DrawHotCore(instance.Base, effectTip, stableDepthDir, coreWidth * 1.25f,
                    instance, distanceFade, 8.2f, 0.10f, 0.30f, 0.18f, 2.0f);
                draw.DrawHotCore(instance.Base, effectTip, stableSideDir, coreWidth * 0.95f,
                    instance, distanceFade, 9.0f, 0.10f, 0.30f, 0.18f, 2.0f);
            }
        };

        const FlameWeaponEffect kFlameEffect;
    }

    const WeaponEffect& GetFlameWeaponEffect()
    {
        return kFlameEffect;
    }
}
