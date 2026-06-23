#pragma once

#include <string>
#include <vector>

namespace Homec::Animation::Effects
{
    enum class EffectLayerPaintType
    {
        ParticleEmitter,
        Mesh,
        Sprite,
        Trail,
        Glow,
        AttachmentPoint
    };

    enum class EffectPaintBrushShape
    {
        Sphere
    };

    struct EffectVec2
    {
        float x = 0.0f;
        float y = 0.0f;
    };

    struct EffectVec3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    struct EffectColor
    {
        float r = 1.0f;
        float g = 1.0f;
        float b = 1.0f;
        float a = 1.0f;
    };

    struct EffectPaintParticle
    {
        EffectVec3 position{};
        float radius = 0.06f;
        EffectColor color{};
        float alpha = 1.0f;
        bool enabled = true;
        bool solid = false;
    };

    struct EffectPaintBrushPreset
    {
        std::string presetId;
        std::string displayName;
        EffectPaintBrushShape shape = EffectPaintBrushShape::Sphere;
        EffectLayerPaintType layerType = EffectLayerPaintType::ParticleEmitter;
        float radius = 0.08f;
        float spacing = 0.055f;
        float hardness = 0.75f;
        EffectColor color{};
        EffectColor coreColor{};
        float coreRadiusScale = 0.35f;
        bool createCoreParticles = true;
        bool solidParticles = false;
        int satelliteCount = 0;
        float satelliteSpread = 0.0f;
        float satelliteRadiusScale = 0.35f;
        float satelliteAlphaScale = 0.55f;
    };

    struct EffectPaintLayer
    {
        std::string layerName = "Layer_01";
        EffectLayerPaintType layerType = EffectLayerPaintType::ParticleEmitter;
        bool enabled = false;
        bool visible = true;
        std::string attachBoneName;
        EffectVec3 localPosition{};
        EffectVec3 localRotation{};
        EffectVec3 localScale{ 1.0f, 1.0f, 1.0f };
        std::string material;
        std::string texture;
        std::string mesh;
        std::string blendMode = "Alpha";
        bool depthTest = true;
        bool depthWrite = false;
        int sortingOrder = 0;

        float brushWidth = 6.0f;
        float brushDepth = 0.0f;
        EffectColor color{};
        bool ribbonEnabled = false;
        float ribbonWidth = 0.14f;
        float ribbonCoreWidth = 0.04f;
        EffectColor ribbonColor{ 0.48f, 0.02f, 0.32f, 0.70f };
        EffectColor ribbonCoreColor{ 1.0f, 0.30f, 0.92f, 0.95f };
        std::vector<EffectVec2> paintPoints;
        std::vector<EffectVec3> paintPoints3D;
        std::vector<EffectPaintParticle> particles;

        int maxParticles = 0;
        float spawnRate = 0.0f;
        int burstCount = 0;
        float particleLifetime = 1.0f;
        float startSize = 1.0f;
        float endSize = 1.0f;
        EffectVec3 velocity{};
        EffectVec3 randomVelocity{};
        float gravity = 0.0f;
        float drag = 0.0f;
        bool noiseEnabled = false;
        float turbulenceStrength = 0.0f;
        float turbulenceFrequency = 0.0f;
        float rotation = 0.0f;
        float rotationSpeed = 0.0f;
        bool scaleOverTimeEnabled = false;
        bool colorOverTimeEnabled = false;
        bool alphaOverTimeEnabled = false;
        bool looping = false;
        bool playOnStart = false;
        bool startPaused = true;

        bool meshAnimationEnabled = false;
        bool scalePulseEnabled = false;
        bool uvScrollEnabled = false;
        EffectVec2 uvScrollSpeed{};

        bool emitEnabled = false;
        bool emitOnAttackOnly = false;
        bool manualEmit = false;
        float trailDuration = 0.0f;

        bool lightEnabled = false;
        float lightIntensity = 0.0f;
        float lightRange = 0.0f;
        bool flickerEnabled = false;
        float flickerSpeed = 0.0f;
        float flickerAmount = 0.0f;
    };

    struct CharacterEffectPaintConfig
    {
        std::string id = "manual_character_effect";
        std::string effectName = "ManualCharacterEffect";
        std::string displayName = "Manual Character Effect";
        std::string category = "Character";
        std::string weaponType = "Sword";
        std::string weaponMeshPath;
        bool enabled = false;
        bool visible = false;
        std::string targetCharacter;
        std::string attachBoneName = "root";
        std::string attachSocketName;
        EffectVec3 localPosition{};
        EffectVec3 localRotation{};
        EffectVec3 localScale{ 1.0f, 1.0f, 1.0f };
        bool followCharacter = true;
        bool useLocalSpace = true;
        bool useWorldSpace = false;
        std::vector<std::string> tags;
        std::vector<EffectPaintLayer> layers;
    };

    struct CharacterEffectPaintSummary
    {
        std::string id;
        std::string effectName;
        std::string displayName;
        std::string category;
        std::string weaponType;
        std::string filePath;
        int layerCount = 0;
        bool enabled = false;
    };

    const char* ToString(EffectLayerPaintType type);
    const char* ToString(EffectPaintBrushShape shape);
    EffectLayerPaintType EffectLayerPaintTypeFromString(const std::string& value);
    EffectPaintBrushShape EffectPaintBrushShapeFromString(const std::string& value);
    CharacterEffectPaintConfig CreateNeutralEffectConfig();
    EffectPaintLayer CreateNeutralLayer(EffectLayerPaintType type, int layerIndex);
    const std::vector<EffectPaintBrushPreset>& GetDefaultSphereBrushPresets();
}
