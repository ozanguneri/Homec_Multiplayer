// ============================================================
// Manual Weapon / Bow Effect Attachment System - example only
// This file is intentionally outside Homec.Animation/src, so it is not built.
// It does not create a ready-made fire/glow effect.
// It only documents the neutral, manual config/runtime shape for weapon effects.
// ============================================================

#include <string>
#include <vector>

namespace Homec::Animation::Examples
{
    enum class ManualEffectLayerType
    {
        PointGlow,
        RibbonGlow,
        MeshGlow,
        Particle,
        Trail,
        LightGlow
    };

    enum class ManualBlendMode
    {
        Alpha,
        Additive,
        Multiply,
        Custom
    };

    enum class ManualSimulationSpace
    {
        Local,
        World
    };

    struct ManualVector3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;

        static ManualVector3 Zero() { return {}; }
        static ManualVector3 One() { return { 1.0f, 1.0f, 1.0f }; }
    };

    struct ManualColor
    {
        float r = 1.0f;
        float g = 1.0f;
        float b = 1.0f;
        float a = 1.0f;
    };

    struct ManualTransformSettings
    {
        ManualVector3 localPosition = ManualVector3::Zero();
        ManualVector3 localRotation = ManualVector3::Zero();
        ManualVector3 localScale = ManualVector3::One();
    };

    struct ManualGlowPoint
    {
        std::string pointName = "GlowPoint";
        ManualVector3 localPosition = ManualVector3::Zero();
        ManualVector3 localRotation = ManualVector3::Zero();
        ManualVector3 localScale = ManualVector3::One();
        ManualColor color{};
        float alpha = 0.0f;
        std::string texturePath;
        std::string materialPath;
        ManualBlendMode blendMode = ManualBlendMode::Additive;
        bool visible = false;
    };

    struct ManualRibbonPoint
    {
        std::string pointName = "RibbonPoint";
        ManualVector3 localPosition = ManualVector3::Zero();
        float widthMultiplier = 1.0f;
        float alphaMultiplier = 1.0f;
    };

    struct ManualEffectLayerConfig
    {
        std::string layerName = "Layer";
        ManualEffectLayerType layerType = ManualEffectLayerType::PointGlow;
        bool enabled = false;
        bool visible = false;
        std::string attachBoneName;
        std::string attachSocketName;
        ManualTransformSettings transform{};
        std::string materialPath;
        std::string texturePath;
        ManualBlendMode blendMode = ManualBlendMode::Additive;
        bool depthTest = true;
        bool depthWrite = false;
        int sortingOrder = 0;
        bool animationEnabled = false;
        bool autoUpdate = false;
    };

    struct ManualPointGlowLayerConfig : ManualEffectLayerConfig
    {
        std::vector<ManualGlowPoint> points;
        bool billboardToCamera = false;

        ManualPointGlowLayerConfig()
        {
            layerType = ManualEffectLayerType::PointGlow;
            layerName = "ManualPointGlow";
        }
    };

    struct ManualRibbonGlowLayerConfig : ManualEffectLayerConfig
    {
        std::vector<ManualRibbonPoint> controlPoints;
        float width = 0.0f;
        float alpha = 0.0f;
        ManualColor color{};
        bool uvScrollEnabled = false;
        ManualVector3 uvScrollSpeed = ManualVector3::Zero();
        bool widthAnimationEnabled = false;
        bool alphaAnimationEnabled = false;

        ManualRibbonGlowLayerConfig()
        {
            layerType = ManualEffectLayerType::RibbonGlow;
            layerName = "ManualRibbonGlow";
        }
    };

    struct ManualMeshGlowLayerConfig : ManualEffectLayerConfig
    {
        std::string meshPath;
        ManualColor color{};
        float alpha = 0.0f;
        bool culling = false;
        bool rotationAnimationEnabled = false;
        ManualVector3 rotationSpeed = ManualVector3::Zero();
        bool scalePulseEnabled = false;
        bool uvScrollEnabled = false;
        ManualVector3 uvScrollSpeed = ManualVector3::Zero();

        ManualMeshGlowLayerConfig()
        {
            layerType = ManualEffectLayerType::MeshGlow;
            layerName = "ManualMeshGlow";
        }
    };

    struct ManualParticleLayerConfig : ManualEffectLayerConfig
    {
        float spawnRate = 0.0f;
        int burstCount = 0;
        int maxParticles = 0;
        float particleLifetime = 1.0f;
        float startSize = 0.0f;
        float endSize = 0.0f;
        ManualColor startColor{};
        ManualColor endColor{};
        float startAlpha = 0.0f;
        float endAlpha = 0.0f;
        ManualVector3 velocity = ManualVector3::Zero();
        ManualVector3 randomVelocity = ManualVector3::Zero();
        float gravity = 0.0f;
        float drag = 0.0f;
        bool noiseEnabled = false;
        float noiseStrength = 0.0f;
        float noiseFrequency = 0.0f;
        bool turbulenceEnabled = false;
        float turbulenceStrength = 0.0f;
        float rotation = 0.0f;
        float rotationSpeed = 0.0f;
        float randomRotation = 0.0f;
        bool scaleOverLifetimeEnabled = false;
        bool colorOverLifetimeEnabled = false;
        bool alphaOverLifetimeEnabled = false;
        bool looping = false;
        bool playOnStart = false;
        bool startPaused = true;
        ManualSimulationSpace simulationSpace = ManualSimulationSpace::Local;

        ManualParticleLayerConfig()
        {
            layerType = ManualEffectLayerType::Particle;
            layerName = "ManualParticle";
        }
    };

    struct ManualTrailLayerConfig : ManualEffectLayerConfig
    {
        std::string startBoneName;
        std::string endBoneName;
        ManualVector3 startLocalOffset = ManualVector3::Zero();
        ManualVector3 endLocalOffset = ManualVector3::Zero();
        bool emitEnabled = false;
        bool emitOnAttackOnly = false;
        bool manualEmit = false;
        float trailDuration = 0.0f;
        float width = 0.0f;
        ManualColor color{};
        float alpha = 0.0f;
        bool clearOnStop = true;

        ManualTrailLayerConfig()
        {
            layerType = ManualEffectLayerType::Trail;
            layerName = "ManualTrail";
        }
    };

    struct ManualLightGlowLayerConfig : ManualEffectLayerConfig
    {
        ManualColor color{};
        float intensity = 0.0f;
        float range = 0.0f;
        bool flickerEnabled = false;
        float flickerSpeed = 0.0f;
        float flickerAmount = 0.0f;

        ManualLightGlowLayerConfig()
        {
            layerType = ManualEffectLayerType::LightGlow;
            layerName = "ManualLightGlow";
        }
    };

    struct ManualWeaponEffectConfig
    {
        std::string effectName = "ManualBowEffect";
        std::string targetCharacterId;
        std::string weaponObjectName;
        std::string handBoneName;
        std::string weaponSocketName;
        std::string weaponRootBoneName;
        bool enabled = false;
        bool visible = false;
        bool followWeapon = true;
        bool useLocalSpace = true;
        ManualTransformSettings containerTransform{};
        bool autoGenerateFire = false;
        bool autoGenerateParticles = false;
        bool autoAnimate = false;
        bool autoDistributePoints = false;
        std::vector<ManualEffectLayerConfig> layers;
    };

    class ManualRuntimeEffectLayer
    {
    public:
        virtual ~ManualRuntimeEffectLayer() = default;
        virtual void Create(void* parent, const ManualEffectLayerConfig& inputConfig) { config = inputConfig; }
        virtual void ApplySettings(const ManualEffectLayerConfig& inputConfig) { config = inputConfig; }
        virtual void SetVisible(bool) {}
        virtual void ManualUpdate(float) {}
        virtual void Destroy() {}

    protected:
        void* layerObject = nullptr;
        ManualEffectLayerConfig config{};
    };

    class ManualWeaponEffectAttachmentSystem
    {
    public:
        void Init(void* character, const ManualWeaponEffectConfig& inputConfig)
        {
            targetCharacter = character;
            config = inputConfig;
            runtimeLayers.clear();

            if (!config.enabled)
                return;

            targetWeapon = FindWeaponObject(character, config);
            effectContainer = CreateEffectContainer();
            AttachContainerToWeapon();
            ApplyContainerTransform();
            BuildLayersFromConfig();
            SetVisible(config.visible);
        }

        void ApplyConfig(const ManualWeaponEffectConfig& newConfig)
        {
            config = newConfig;
            ApplyContainerTransform();
            for (ManualRuntimeEffectLayer* layer : runtimeLayers)
                if (layer) layer->Destroy();
            runtimeLayers.clear();
            BuildLayersFromConfig();
        }

        void SetVisible(bool value)
        {
            for (ManualRuntimeEffectLayer* layer : runtimeLayers)
                if (layer) layer->SetVisible(value);
        }

        void PreviewOn() { SetVisible(true); }
        void PreviewOff() { SetVisible(false); }

        void Update(float deltaTime)
        {
            if (!config.followWeapon)
                return;

            for (ManualRuntimeEffectLayer* layer : runtimeLayers)
                if (layer) layer->ManualUpdate(deltaTime);
        }

    private:
        void* FindWeaponObject(void*, const ManualWeaponEffectConfig&) { return nullptr; }
        void* CreateEffectContainer() { return nullptr; }
        void AttachContainerToWeapon() {}
        void ApplyContainerTransform() {}
        void BuildLayersFromConfig() {}

        void* targetCharacter = nullptr;
        void* targetWeapon = nullptr;
        void* effectContainer = nullptr;
        ManualWeaponEffectConfig config{};
        std::vector<ManualRuntimeEffectLayer*> runtimeLayers;
    };
}
