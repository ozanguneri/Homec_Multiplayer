#include "Effects/CharacterEffectPaintData.h"

#include <iomanip>
#include <sstream>

namespace Homec::Animation::Effects
{
    const char* ToString(EffectLayerPaintType type)
    {
        switch (type)
        {
        case EffectLayerPaintType::ParticleEmitter: return "ParticleEmitter";
        case EffectLayerPaintType::Mesh: return "Mesh";
        case EffectLayerPaintType::Sprite: return "Sprite";
        case EffectLayerPaintType::Trail: return "Trail";
        case EffectLayerPaintType::Glow: return "Glow";
        case EffectLayerPaintType::AttachmentPoint: return "AttachmentPoint";
        default: return "ParticleEmitter";
        }
    }

    const char* ToString(EffectPaintBrushShape shape)
    {
        switch (shape)
        {
        case EffectPaintBrushShape::Sphere: return "Sphere";
        default: return "Sphere";
        }
    }

    EffectLayerPaintType EffectLayerPaintTypeFromString(const std::string& value)
    {
        if (value == "Mesh") return EffectLayerPaintType::Mesh;
        if (value == "Sprite") return EffectLayerPaintType::Sprite;
        if (value == "Trail") return EffectLayerPaintType::Trail;
        if (value == "Glow") return EffectLayerPaintType::Glow;
        if (value == "AttachmentPoint") return EffectLayerPaintType::AttachmentPoint;
        return EffectLayerPaintType::ParticleEmitter;
    }

    EffectPaintBrushShape EffectPaintBrushShapeFromString(const std::string& value)
    {
        if (value == "Sphere") return EffectPaintBrushShape::Sphere;
        return EffectPaintBrushShape::Sphere;
    }

    CharacterEffectPaintConfig CreateNeutralEffectConfig()
    {
        CharacterEffectPaintConfig config;
        config.layers.clear();
        return config;
    }

    EffectPaintLayer CreateNeutralLayer(EffectLayerPaintType type, int layerIndex)
    {
        EffectPaintLayer layer;
        layer.layerType = type;

        std::ostringstream name;
        name << "Layer_" << std::setw(2) << std::setfill('0') << layerIndex;
        layer.layerName = name.str();

        layer.enabled = false;
        layer.visible = true;
        layer.localScale = { 1.0f, 1.0f, 1.0f };
        layer.maxParticles = 0;
        layer.spawnRate = 0.0f;
        layer.burstCount = 0;
        layer.velocity = {};
        layer.randomVelocity = {};
        layer.gravity = 0.0f;
        layer.drag = 0.0f;
        layer.noiseEnabled = false;
        layer.turbulenceStrength = 0.0f;
        layer.turbulenceFrequency = 0.0f;
        layer.rotationSpeed = 0.0f;
        layer.scaleOverTimeEnabled = false;
        layer.colorOverTimeEnabled = false;
        layer.alphaOverTimeEnabled = false;
        layer.looping = false;
        layer.playOnStart = false;
        layer.startPaused = true;
        layer.meshAnimationEnabled = false;
        layer.scalePulseEnabled = false;
        layer.uvScrollEnabled = false;
        layer.uvScrollSpeed = {};
        layer.emitEnabled = false;
        layer.emitOnAttackOnly = false;
        layer.manualEmit = false;
        layer.trailDuration = 0.0f;
        layer.lightEnabled = false;
        layer.lightIntensity = 0.0f;
        layer.lightRange = 0.0f;
        layer.flickerEnabled = false;
        layer.flickerSpeed = 0.0f;
        layer.flickerAmount = 0.0f;
        return layer;
    }

    const std::vector<EffectPaintBrushPreset>& GetDefaultSphereBrushPresets()
    {
        static const std::vector<EffectPaintBrushPreset> presets = {
            {
                "sphere_magenta_solid",
                "Sphere Magenta Solid",
                EffectPaintBrushShape::Sphere,
                EffectLayerPaintType::ParticleEmitter,
                0.070f,
                0.060f,
                1.0f,
                { 0.92f, 0.06f, 0.58f, 0.88f },
                { 0.92f, 0.06f, 0.58f, 0.88f },
                1.0f,
                false,
                true,
                0,
                0.0f,
                0.35f,
                0.55f
            },
            {
                "sphere_magenta_sparkle",
                "Sphere Magenta Beam Particles",
                EffectPaintBrushShape::Sphere,
                EffectLayerPaintType::ParticleEmitter,
                0.065f,
                0.055f,
                0.85f,
                { 0.95f, 0.08f, 0.62f, 0.72f },
                { 1.0f, 0.58f, 0.96f, 0.62f },
                1.0f,
                false,
                true,
                5,
                0.105f,
                0.30f,
                0.46f
            },
            {
                "sphere_pink_blade_ribbon",
                "Sphere Pink Blade Ribbon",
                EffectPaintBrushShape::Sphere,
                EffectLayerPaintType::Trail,
                0.082f,
                0.040f,
                0.78f,
                { 0.58f, 0.02f, 0.36f, 0.72f },
                { 1.0f, 0.46f, 0.95f, 0.96f },
                0.38f,
                true,
                false,
                3,
                0.060f,
                0.24f,
                0.50f
            },
            {
                "sphere_magenta_soft",
                "Sphere Magenta Soft",
                EffectPaintBrushShape::Sphere,
                EffectLayerPaintType::ParticleEmitter,
                0.090f,
                0.052f,
                0.55f,
                { 0.42f, 0.02f, 0.28f, 0.58f },
                { 1.0f, 0.68f, 0.98f, 0.82f },
                0.34f,
                true,
                false,
                0,
                0.0f,
                0.35f,
                0.55f
            },
            {
                "sphere_magenta_core",
                "Sphere Magenta Core",
                EffectPaintBrushShape::Sphere,
                EffectLayerPaintType::ParticleEmitter,
                0.055f,
                0.038f,
                0.90f,
                { 0.70f, 0.04f, 0.45f, 0.72f },
                { 1.0f, 0.82f, 1.0f, 0.96f },
                0.42f,
                true,
                false,
                0,
                0.0f,
                0.35f,
                0.55f
            },
            {
                "sphere_purple_shadow",
                "Sphere Purple Shadow",
                EffectPaintBrushShape::Sphere,
                EffectLayerPaintType::ParticleEmitter,
                0.110f,
                0.065f,
                0.45f,
                { 0.26f, 0.00f, 0.18f, 0.68f },
                { 0.92f, 0.42f, 0.82f, 0.58f },
                0.30f,
                false,
                false,
                0,
                0.0f,
                0.35f,
                0.55f
            },
            {
                "sphere_white_pin",
                "Sphere White Pin",
                EffectPaintBrushShape::Sphere,
                EffectLayerPaintType::AttachmentPoint,
                0.030f,
                0.095f,
                1.0f,
                { 1.0f, 0.92f, 1.0f, 1.0f },
                { 1.0f, 1.0f, 1.0f, 1.0f },
                0.55f,
                false,
                false,
                0,
                0.0f,
                0.35f,
                0.55f
            }
        };
        return presets;
    }
}
