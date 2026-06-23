#include "Homec/Renderer/WeaponEffects/WeaponEffect.h"

namespace Homec::Renderer::WeaponEffects
{
    namespace
    {
        class GlacierWeaponEffect final : public WeaponEffect
        {
        public:
            void Render(const WeaponEffectRenderContext& context) const override
            {
                const auto& instance = context.Instance;
                const auto& draw = context.Draw;
                const DirectX::XMFLOAT3& effectTip = context.EffectTip;
                const DirectX::XMFLOAT3& bladeDir = context.BladeDir;
                const DirectX::XMFLOAT3& stableSideDir = context.StableSideDir;
                const DirectX::XMFLOAT3& stableDepthDir = context.StableDepthDir;
                const DirectX::XMFLOAT3& diagonalFillA = context.DiagonalFillA;
                const DirectX::XMFLOAT3& diagonalFillB = context.DiagonalFillB;
                const float outerWidth = context.OuterWidth;
                const float coreWidth = context.CoreWidth;
                const float distanceFade = context.DistanceFade;

                draw.DrawVolumeShell(instance.Base, effectTip, bladeDir, stableSideDir, stableDepthDir,
                    outerWidth * 0.54f, instance, distanceFade,
                    8.0f, 0.72f, 0.82f, 0.88f, 1.1f);
                draw.DrawVolumeShell(instance.Base, effectTip, bladeDir, diagonalFillA, diagonalFillB,
                    outerWidth * 0.44f, instance, distanceFade,
                    8.0f, 0.56f, 0.66f, 0.62f, 3.3f);
                draw.DrawMmoSheet(instance.Base, effectTip, bladeDir, stableSideDir, stableDepthDir,
                    outerWidth * 0.42f, instance, distanceFade,
                    5.0f, 0.46f, 0.64f, 0.48f, 5.6f);
                draw.DrawMmoSheet(instance.Base, effectTip, bladeDir, stableDepthDir, stableSideDir,
                    outerWidth * 0.34f, instance, distanceFade,
                    5.0f, 0.34f, 0.52f, 0.34f, 7.0f);
                draw.DrawEngulfingSheet(instance.Base, effectTip, bladeDir, stableDepthDir, stableSideDir,
                    outerWidth * 0.28f, instance, distanceFade,
                    8.0f, 0.30f, 0.46f, 0.22f, 8.8f);
                draw.DrawHotCore(instance.Base, effectTip, stableDepthDir, coreWidth * 1.90f,
                    instance, distanceFade, 10.1f, 0.10f, 0.30f, 0.18f, 2.0f);
                draw.DrawHotCore(instance.Base, effectTip, stableSideDir, coreWidth * 1.55f,
                    instance, distanceFade, 11.4f, 0.10f, 0.30f, 0.18f, 2.0f);
            }
        };

        const GlacierWeaponEffect kGlacierEffect;
    }

    const WeaponEffect& GetGlacierWeaponEffect()
    {
        return kGlacierEffect;
    }
}
