#include "Homec/Renderer/WeaponEffects/WeaponEffect.h"

#include <algorithm>

namespace Homec::Renderer::WeaponEffects
{
    namespace
    {
        class LightningWeaponEffect final : public WeaponEffect
        {
        public:
            void Render(const WeaponEffectRenderContext& context) const override
            {
                const auto& instance = context.Instance;
                const auto& draw = context.Draw;
                const DirectX::XMFLOAT3& bladeDir = context.BladeDir;
                const DirectX::XMFLOAT3& effectTip = context.EffectTip;
                const DirectX::XMFLOAT3& cameraDir = context.CameraDir;
                const float bladeLength = context.BladeLength;
                const float outerWidth = context.OuterWidth;
                const float coreWidth = context.CoreWidth;
                const float distanceFade = context.DistanceFade;

                const ElectricFrame electricFrame = ResolveElectricFrame(instance, bladeDir, context.StableSideDir, context.StableDepthDir);
                const DirectX::XMFLOAT3 effectBase = instance.Base;
                const float electricAxisLength = Length(Sub(effectTip, effectBase));
                DirectX::XMFLOAT3 electricScreenLift = Normalize(Cross(cameraDir, bladeDir));
                if (Length(electricScreenLift) <= 0.0001f)
                    electricScreenLift = context.StableSideDir;
                if (Dot(electricScreenLift, context.StableSideDir) < 0.0f)
                    electricScreenLift = Mul(electricScreenLift, -1.0f);
                const DirectX::XMFLOAT3 burstCenter = Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 0.30f),
                    Mul(cameraDir, outerWidth * 0.36f)));
                constexpr float kElectricLightningLengthBoost = 1.50f;
                auto markedRootT = [](float rootT)
                    {
                        return (std::max)(0.0f, rootT - 0.16f);
                    };

                auto makeOuterBoltDir = [&](float forwardWeight, float liftWeight, float spreadWeight)
                    {
                        DirectX::XMFLOAT3 dir = Add(Mul(bladeDir, forwardWeight),
                            Add(Mul(electricScreenLift, liftWeight), Mul(electricFrame.Spread, spreadWeight)));
                        if (Length(dir) <= 0.0001f)
                            dir = bladeDir;
                        return Normalize(dir);
                    };

                auto drawOuterBolt = [&](float rootT,
                    float liftOffset,
                    float spreadOffset,
                    float forwardWeight,
                    float liftWeight,
                    float spreadWeight,
                    float lengthScale,
                    float displacementScale,
                    float widthScale,
                    float seed,
                    float phase,
                    bool branchUp,
                    bool branchDown)
                    {
                        const DirectX::XMFLOAT3 root = Add(effectBase,
                            Add(Mul(bladeDir, electricAxisLength * markedRootT(rootT)),
                                Add(Mul(electricScreenLift, outerWidth * liftOffset),
                                    Add(Mul(electricFrame.Spread, outerWidth * spreadOffset),
                                        Mul(cameraDir, outerWidth * 0.36f)))));
                        const DirectX::XMFLOAT3 dir = makeOuterBoltDir(forwardWeight, liftWeight, spreadWeight);
                        LightningBoltCenterLine center{};

                        draw.DrawLightningBolt(root,
                            dir,
                            electricScreenLift,
                            electricFrame.Spread,
                            bladeLength * lengthScale * kElectricLightningLengthBoost,
                            displacementScale,
                            seed,
                            outerWidth * 0.052f * widthScale,
                            instance,
                            distanceFade,
                            13.6f,
                            0.88f,
                            2.42f,
                            0.68f,
                            phase,
                            &center);

                        draw.DrawLightningBoltPath(center,
                            electricScreenLift,
                            electricFrame.Spread,
                            seed + 19.0f,
                            coreWidth * 0.050f * widthScale,
                            instance,
                            distanceFade,
                            12.6f,
                            0.22f,
                            0.70f,
                            0.12f,
                            phase + 0.35f);

                        auto drawBranch = [&](int parentJoint, float liftSign, float branchSeed, float branchPhase)
                            {
                                const int jointIndex = std::clamp(parentJoint, 2, kWeaponEffectLightningBoltSegments - 2);
                                const DirectX::XMFLOAT3 parentDir = Normalize(Sub(center[static_cast<size_t>(jointIndex + 1)],
                                    center[static_cast<size_t>(jointIndex - 1)]));
                                DirectX::XMFLOAT3 branchDir = Add(Mul(bladeDir, 1.04f),
                                    Add(Mul(parentDir, 0.32f),
                                        Add(Mul(electricScreenLift, liftSign * (0.045f + Hash01(branchSeed) * 0.045f)),
                                            Mul(electricFrame.Spread, (Hash01(branchSeed + 5.0f) - 0.5f) * 0.14f))));
                                if (Length(branchDir) <= 0.0001f)
                                    branchDir = parentDir;
                                branchDir = Normalize(branchDir);

                                LightningBoltCenterLine branchCenter{};
                                draw.DrawLightningBolt(center[static_cast<size_t>(jointIndex)],
                                    branchDir,
                                    electricScreenLift,
                                    electricFrame.Spread,
                                    bladeLength * (0.12f + Hash01(branchSeed + 2.0f) * 0.12f) * kElectricLightningLengthBoost,
                                    displacementScale * 0.42f,
                                    branchSeed,
                                    outerWidth * 0.034f * widthScale,
                                    instance,
                                    distanceFade,
                                    13.6f,
                                    0.58f,
                                    1.92f,
                                    0.40f,
                                    branchPhase,
                                    &branchCenter);
                                draw.DrawLightningBoltPath(branchCenter,
                                    electricScreenLift,
                                    electricFrame.Spread,
                                    branchSeed + 11.0f,
                                    coreWidth * 0.036f * widthScale,
                                    instance,
                                    distanceFade,
                                    12.6f,
                                    0.18f,
                                    0.64f,
                                    0.08f,
                                    branchPhase + 0.25f);
                            };

                        if (branchUp)
                            drawBranch(14, 1.0f, seed + 71.0f, phase + 1.4f);
                        if (branchDown)
                            drawBranch(16, -1.0f, seed + 97.0f, phase + 2.0f);
                    };

                drawOuterBolt(0.18f,  0.02f, -0.02f, 1.02f,  0.08f, -0.06f, 0.42f, 0.24f, 0.90f, 191.0f, 28.0f, false, false);
                drawOuterBolt(0.20f, -0.02f,  0.03f, 1.02f, -0.08f,  0.07f, 0.40f, 0.24f, 0.86f, 203.0f, 29.0f, false, false);
                drawOuterBolt(0.25f,  0.04f, -0.03f, 1.08f,  0.10f, -0.08f, 0.54f, 0.22f, 1.02f, 211.0f, 30.0f, true, false);
                drawOuterBolt(0.27f, -0.04f,  0.04f, 1.08f, -0.10f,  0.10f, 0.52f, 0.22f, 0.96f, 229.0f, 32.0f, false, true);
                drawOuterBolt(0.34f,  0.05f,  0.02f, 1.18f,  0.08f, -0.12f, 0.60f, 0.20f, 0.94f, 241.0f, 33.0f, true, false);
                drawOuterBolt(0.36f,  0.03f,  0.02f, 1.20f,  0.06f, -0.12f, 0.56f, 0.19f, 0.88f, 247.0f, 34.0f, true, false);
                drawOuterBolt(0.40f, -0.03f, -0.02f, 1.18f, -0.06f,  0.12f, 0.52f, 0.19f, 0.84f, 263.0f, 36.0f, false, true);
                drawOuterBolt(0.46f, -0.05f, -0.01f, 1.24f, -0.08f,  0.12f, 0.58f, 0.18f, 0.80f, 277.0f, 37.0f, false, true);

                draw.DrawElectricGlowCard(Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 0.58f),
                    Mul(cameraDir, outerWidth * 0.40f))),
                    bladeDir,
                    electricScreenLift,
                    bladeLength * 1.16f,
                    outerWidth * 0.86f,
                    instance,
                    distanceFade,
                    21.0f,
                    0.50f,
                    0.70f,
                    0.08f,
                    57.8f);
                draw.DrawElectricGlowCard(Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 0.58f),
                    Mul(cameraDir, outerWidth * 0.26f))),
                    bladeDir,
                    electricScreenLift,
                    bladeLength * 1.28f,
                    outerWidth * 0.96f,
                    instance,
                    distanceFade,
                    26.0f,
                    0.88f,
                    0.90f,
                    0.11f,
                    57.9f);
                draw.DrawElectricGlowCard(Add(burstCenter, Add(Mul(bladeDir, bladeLength * 0.22f),
                    Mul(electricScreenLift, outerWidth * 0.34f))),
                    bladeDir,
                    electricScreenLift,
                    bladeLength * 0.82f,
                    outerWidth * 0.62f,
                    instance,
                    distanceFade,
                    26.0f,
                    0.78f,
                    0.88f,
                    0.10f,
                    58.6f);
                draw.DrawElectricGlowCard(Add(burstCenter, Add(Mul(bladeDir, bladeLength * 0.18f),
                    Mul(electricScreenLift, -outerWidth * 0.30f))),
                    bladeDir,
                    electricScreenLift,
                    bladeLength * 0.78f,
                    outerWidth * 0.58f,
                    instance,
                    distanceFade,
                    26.0f,
                    0.74f,
                    0.84f,
                    0.09f,
                    58.9f);

                auto drawCoolBurstBolt = [&](float forwardWeight,
                    float liftWeight,
                    float spreadWeight,
                    float lengthScale,
                    float widthScale,
                    float seed,
                    float phase)
                    {
                        DirectX::XMFLOAT3 rayDir = Add(Mul(bladeDir, forwardWeight),
                            Add(Mul(electricScreenLift, liftWeight), Mul(electricFrame.Spread, spreadWeight)));
                        if (Length(rayDir) <= 0.0001f)
                            rayDir = bladeDir;
                        rayDir = Normalize(rayDir);
                        LightningBoltCenterLine burstBoltCenter{};
                        draw.DrawLightningBolt(burstCenter,
                            rayDir,
                            electricFrame.Spread,
                            electricScreenLift,
                            bladeLength * lengthScale * kElectricLightningLengthBoost,
                            0.30f,
                            seed,
                            outerWidth * 0.036f * widthScale,
                            instance,
                            distanceFade,
                            13.6f,
                            0.78f,
                            2.10f,
                            0.50f,
                            phase,
                            &burstBoltCenter);
                        draw.DrawLightningBoltPath(burstBoltCenter,
                            electricFrame.Spread,
                            electricScreenLift,
                            seed + 13.0f,
                            coreWidth * 0.062f * widthScale,
                            instance,
                            distanceFade,
                            12.6f,
                            0.34f,
                            0.88f,
                            0.16f,
                            phase + 0.25f);
                    };

                drawCoolBurstBolt(0.78f,  0.20f, -0.06f, 0.36f, 1.08f, 431.0f, 80.0f);
                drawCoolBurstBolt(0.76f, -0.18f,  0.06f, 0.34f, 1.00f, 449.0f, 81.0f);
                drawCoolBurstBolt(0.68f,  0.18f,  0.04f, 0.24f, 0.78f, 467.0f, 82.0f);
                drawCoolBurstBolt(0.70f, -0.18f, -0.04f, 0.22f, 0.74f, 487.0f, 83.0f);
                drawCoolBurstBolt(-0.34f, 0.18f,  0.02f, 0.20f, 0.68f, 503.0f, 84.0f);
                drawCoolBurstBolt(1.02f,  0.04f, -0.02f, 0.46f, 0.72f, 521.0f, 85.0f);

                const DirectX::XMFLOAT3 warmRailRoot = Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 0.00f),
                    Mul(cameraDir, outerWidth * 0.42f)));
                const DirectX::XMFLOAT3 warmRailTip = Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 0.78f),
                    Mul(cameraDir, outerWidth * 0.46f)));
                draw.DrawLightningStream(warmRailRoot,
                    warmRailTip,
                    bladeDir,
                    electricFrame.Spread,
                    electricScreenLift,
                    0.96f,
                    0.018f,
                    601.0f,
                    outerWidth * 0.090f,
                    instance,
                    distanceFade,
                    13.6f,
                    0.62f,
                    1.62f,
                    0.36f,
                    86.0f);
                draw.DrawLightningStream(warmRailRoot,
                    Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 0.86f),
                        Mul(cameraDir, outerWidth * 0.48f))),
                    bladeDir,
                    electricFrame.Spread,
                    electricScreenLift,
                    0.92f,
                    0.010f,
                    617.0f,
                    coreWidth * 0.28f,
                    instance,
                    distanceFade,
                    17.0f,
                    0.62f,
                    1.16f,
                    0.42f,
                    87.0f);

                const DirectX::XMFLOAT3 wrapRootA = Add(effectBase, Add(Mul(bladeDir, electricAxisLength * markedRootT(0.30f)),
                    Add(Mul(electricScreenLift, outerWidth * 0.05f), Mul(cameraDir, outerWidth * 0.22f))));
                const DirectX::XMFLOAT3 wrapTipA = Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 1.02f),
                    Add(Mul(electricScreenLift, -outerWidth * 0.05f), Mul(cameraDir, outerWidth * 0.26f))));
                const DirectX::XMFLOAT3 wrapVectorA = Sub(wrapTipA, wrapRootA);
                const DirectX::XMFLOAT3 wrapDirA = Normalize(wrapVectorA);
                const float wrapLengthA = Length(wrapVectorA);
                draw.DrawLightningBolt(wrapRootA,
                    wrapDirA,
                    electricScreenLift,
                    cameraDir,
                    wrapLengthA * 0.62f * kElectricLightningLengthBoost,
                    0.20f,
                    121.0f,
                    outerWidth * 0.022f,
                    instance,
                    distanceFade,
                    13.6f,
                    0.46f,
                    0.92f,
                    0.18f,
                    54.0f,
                    nullptr);
                draw.DrawLightningBolt(wrapRootA,
                    wrapDirA,
                    electricScreenLift,
                    cameraDir,
                    wrapLengthA * 0.46f * kElectricLightningLengthBoost,
                    0.14f,
                    127.0f,
                    coreWidth * 0.046f,
                    instance,
                    distanceFade,
                    12.6f,
                    0.34f,
                    0.62f,
                    0.08f,
                    54.6f,
                    nullptr);

                const DirectX::XMFLOAT3 wrapRootB = Add(effectBase, Add(Mul(bladeDir, electricAxisLength * markedRootT(0.38f)),
                    Add(Mul(electricScreenLift, -outerWidth * 0.06f), Mul(cameraDir, outerWidth * 0.24f))));
                const DirectX::XMFLOAT3 wrapTipB = Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 1.04f),
                    Add(Mul(electricScreenLift, outerWidth * 0.06f), Mul(cameraDir, outerWidth * 0.28f))));
                const DirectX::XMFLOAT3 wrapVectorB = Sub(wrapTipB, wrapRootB);
                const DirectX::XMFLOAT3 wrapDirB = Normalize(wrapVectorB);
                const float wrapLengthB = Length(wrapVectorB);
                draw.DrawLightningBolt(wrapRootB,
                    wrapDirB,
                    electricScreenLift,
                    cameraDir,
                    wrapLengthB * 0.58f * kElectricLightningLengthBoost,
                    0.19f,
                    139.0f,
                    outerWidth * 0.021f,
                    instance,
                    distanceFade,
                    13.6f,
                    0.44f,
                    0.88f,
                    0.16f,
                    56.0f,
                    nullptr);
                draw.DrawLightningBolt(wrapRootB,
                    wrapDirB,
                    electricScreenLift,
                    cameraDir,
                    wrapLengthB * 0.42f * kElectricLightningLengthBoost,
                    0.13f,
                    149.0f,
                    coreWidth * 0.042f,
                    instance,
                    distanceFade,
                    12.6f,
                    0.32f,
                    0.58f,
                    0.08f,
                    56.8f,
                    nullptr);

                draw.DrawElectricGlowCard(Add(effectTip, Mul(cameraDir, outerWidth * 0.36f)),
                    bladeDir,
                    electricScreenLift,
                    outerWidth * 0.72f,
                    outerWidth * 0.72f,
                    instance,
                    distanceFade,
                    24.0f,
                    0.86f,
                    1.02f,
                    0.54f,
                    59.0f);

                draw.DrawElectricGlowCard(Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 0.52f),
                    Add(Mul(cameraDir, outerWidth * 0.24f), Mul(electricScreenLift, outerWidth * 0.04f)))),
                    bladeDir,
                    electricScreenLift,
                    bladeLength * 1.08f,
                    outerWidth * 1.26f,
                    instance,
                    distanceFade,
                    21.0f,
                    0.82f,
                    0.82f,
                    0.13f,
                    50.0f);
                draw.DrawElectricGlowCard(Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 0.60f),
                    Add(Mul(cameraDir, outerWidth * 0.28f), Mul(electricScreenLift, -outerWidth * 0.04f)))),
                    bladeDir,
                    electricScreenLift,
                    bladeLength * 0.86f,
                    outerWidth * 0.84f,
                    instance,
                    distanceFade,
                    21.0f,
                    0.76f,
                    0.82f,
                    0.11f,
                    51.4f);
                draw.DrawElectricGlowCard(Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 0.56f),
                    Mul(cameraDir, outerWidth * 0.16f))),
                    bladeDir,
                    electricScreenLift,
                    bladeLength * 1.22f,
                    outerWidth * 1.62f,
                    instance,
                    distanceFade,
                    21.0f,
                    0.54f,
                    0.64f,
                    0.08f,
                    52.8f);
                draw.DrawSideJet(Add(effectBase, Add(Mul(bladeDir, electricAxisLength * markedRootT(0.14f)),
                    Mul(electricFrame.Roll, outerWidth * 0.08f))),
                    Normalize(Add(Mul(bladeDir, 0.96f), Mul(electricFrame.Travel, 0.08f))),
                    electricFrame.Spread,
                    electricFrame.Roll,
                    bladeLength * 0.80f,
                    outerWidth * 0.48f,
                    instance,
                    distanceFade,
                    19.0f,
                    0.74f,
                    1.54f,
                    0.30f,
                    45.0f);
                draw.DrawSideJet(Add(effectBase, Add(Mul(bladeDir, electricAxisLength * markedRootT(0.32f)),
                    Mul(electricFrame.Spread, outerWidth * 0.08f))),
                    Normalize(Add(Mul(bladeDir, 0.94f), Mul(electricFrame.Travel, 0.10f))),
                    electricFrame.Roll,
                    electricFrame.Spread,
                    bladeLength * 0.58f,
                    outerWidth * 0.40f,
                    instance,
                    distanceFade,
                    19.0f,
                    0.62f,
                    1.36f,
                    0.24f,
                    47.0f);

                draw.DrawElectricSparks(Add(effectBase, Mul(bladeDir, electricAxisLength * markedRootT(0.16f))),
                    bladeDir,
                    electricFrame.Spread,
                    electricFrame.Roll,
                    bladeLength * 0.84f,
                    outerWidth * 0.72f,
                    113.0f,
                    instance,
                    distanceFade,
                    1.12f,
                    1.42f,
                    0.68f,
                    20.0f);

                draw.DrawElectricGlowCard(Add(effectBase, Add(Mul(bladeDir, electricAxisLength * 0.70f),
                    Mul(cameraDir, outerWidth * 0.42f))),
                    bladeDir,
                    electricScreenLift,
                    bladeLength * 0.66f,
                    outerWidth * 0.22f,
                    instance,
                    distanceFade,
                    24.0f,
                    0.92f,
                    1.12f,
                    0.16f,
                    86.0f);

                drawCoolBurstBolt(0.78f,  0.22f, -0.08f, 0.42f, 1.18f, 547.0f, 91.0f);
                drawCoolBurstBolt(0.76f, -0.20f,  0.08f, 0.38f, 1.10f, 563.0f, 92.0f);
                drawCoolBurstBolt(0.70f,  0.20f,  0.04f, 0.28f, 0.86f, 587.0f, 93.0f);
                drawCoolBurstBolt(0.72f, -0.20f, -0.04f, 0.26f, 0.82f, 607.0f, 94.0f);
            }
        };

        const LightningWeaponEffect kLightningEffect;
    }

    const WeaponEffect& GetLightningWeaponEffect()
    {
        return kLightningEffect;
    }
}
