#include "Effects/CharacterEffectPaintSerializer.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

namespace Homec::Animation::Effects
{
    namespace
    {
        using json = nlohmann::json;

        json ToJson(const EffectVec2& value)
        {
            return json::array({ value.x, value.y });
        }

        json ToJson(const EffectVec3& value)
        {
            return json::array({ value.x, value.y, value.z });
        }

        json ToJson(const EffectColor& value)
        {
            return json::array({ value.r, value.g, value.b, value.a });
        }

        EffectVec2 ReadVec2(const json& value, EffectVec2 fallback = {})
        {
            if (value.is_array() && value.size() >= 2)
                return { value[0].get<float>(), value[1].get<float>() };
            return fallback;
        }

        EffectVec3 ReadVec3(const json& value, EffectVec3 fallback = {})
        {
            if (value.is_array() && value.size() >= 3)
                return { value[0].get<float>(), value[1].get<float>(), value[2].get<float>() };
            return fallback;
        }

        EffectColor ReadColor(const json& value, EffectColor fallback = {})
        {
            if (value.is_array() && value.size() >= 4)
                return { value[0].get<float>(), value[1].get<float>(), value[2].get<float>(), value[3].get<float>() };
            return fallback;
        }

        json LayerToJson(const EffectPaintLayer& layer)
        {
            json root;
            root["layerName"] = layer.layerName;
            root["layerType"] = ToString(layer.layerType);
            root["enabled"] = layer.enabled;
            root["visible"] = layer.visible;
            root["attachBoneName"] = layer.attachBoneName;
            root["localPosition"] = ToJson(layer.localPosition);
            root["localRotation"] = ToJson(layer.localRotation);
            root["localScale"] = ToJson(layer.localScale);
            root["material"] = layer.material;
            root["texture"] = layer.texture;
            root["mesh"] = layer.mesh;
            root["blendMode"] = layer.blendMode;
            root["depthTest"] = layer.depthTest;
            root["depthWrite"] = layer.depthWrite;
            root["sortingOrder"] = layer.sortingOrder;
            root["brushWidth"] = layer.brushWidth;
            root["brushDepth"] = layer.brushDepth;
            root["color"] = ToJson(layer.color);
            root["ribbonEnabled"] = layer.ribbonEnabled;
            root["ribbonWidth"] = layer.ribbonWidth;
            root["ribbonCoreWidth"] = layer.ribbonCoreWidth;
            root["ribbonColor"] = ToJson(layer.ribbonColor);
            root["ribbonCoreColor"] = ToJson(layer.ribbonCoreColor);

            root["paintPoints"] = json::array();
            for (const EffectVec2& point : layer.paintPoints)
                root["paintPoints"].push_back(ToJson(point));
            root["paintPoints3D"] = json::array();
            for (const EffectVec3& point : layer.paintPoints3D)
                root["paintPoints3D"].push_back(ToJson(point));
            root["particles"] = json::array();
            for (const EffectPaintParticle& particle : layer.particles)
            {
                json particleRoot;
                particleRoot["position"] = ToJson(particle.position);
                particleRoot["radius"] = particle.radius;
                particleRoot["color"] = ToJson(particle.color);
                particleRoot["alpha"] = particle.alpha;
                particleRoot["enabled"] = particle.enabled;
                particleRoot["solid"] = particle.solid;
                root["particles"].push_back(particleRoot);
            }

            root["maxParticles"] = layer.maxParticles;
            root["spawnRate"] = layer.spawnRate;
            root["burstCount"] = layer.burstCount;
            root["particleLifetime"] = layer.particleLifetime;
            root["startSize"] = layer.startSize;
            root["endSize"] = layer.endSize;
            root["velocity"] = ToJson(layer.velocity);
            root["randomVelocity"] = ToJson(layer.randomVelocity);
            root["gravity"] = layer.gravity;
            root["drag"] = layer.drag;
            root["noiseEnabled"] = layer.noiseEnabled;
            root["turbulenceStrength"] = layer.turbulenceStrength;
            root["turbulenceFrequency"] = layer.turbulenceFrequency;
            root["rotation"] = layer.rotation;
            root["rotationSpeed"] = layer.rotationSpeed;
            root["scaleOverTimeEnabled"] = layer.scaleOverTimeEnabled;
            root["colorOverTimeEnabled"] = layer.colorOverTimeEnabled;
            root["alphaOverTimeEnabled"] = layer.alphaOverTimeEnabled;
            root["looping"] = layer.looping;
            root["playOnStart"] = layer.playOnStart;
            root["startPaused"] = layer.startPaused;

            root["meshAnimationEnabled"] = layer.meshAnimationEnabled;
            root["scalePulseEnabled"] = layer.scalePulseEnabled;
            root["uvScrollEnabled"] = layer.uvScrollEnabled;
            root["uvScrollSpeed"] = ToJson(layer.uvScrollSpeed);

            root["emitEnabled"] = layer.emitEnabled;
            root["emitOnAttackOnly"] = layer.emitOnAttackOnly;
            root["manualEmit"] = layer.manualEmit;
            root["trailDuration"] = layer.trailDuration;

            root["lightEnabled"] = layer.lightEnabled;
            root["lightIntensity"] = layer.lightIntensity;
            root["lightRange"] = layer.lightRange;
            root["flickerEnabled"] = layer.flickerEnabled;
            root["flickerSpeed"] = layer.flickerSpeed;
            root["flickerAmount"] = layer.flickerAmount;
            return root;
        }

        EffectPaintLayer LayerFromJson(const json& root, int index)
        {
            EffectPaintLayer layer = CreateNeutralLayer(
                EffectLayerPaintTypeFromString(root.value("layerType", "ParticleEmitter")),
                index);

            layer.layerName = root.value("layerName", layer.layerName);
            layer.enabled = root.value("enabled", layer.enabled);
            layer.visible = root.value("visible", layer.visible);
            layer.attachBoneName = root.value("attachBoneName", layer.attachBoneName);
            if (root.contains("localPosition")) layer.localPosition = ReadVec3(root["localPosition"], layer.localPosition);
            if (root.contains("localRotation")) layer.localRotation = ReadVec3(root["localRotation"], layer.localRotation);
            if (root.contains("localScale")) layer.localScale = ReadVec3(root["localScale"], layer.localScale);
            layer.material = root.value("material", layer.material);
            layer.texture = root.value("texture", layer.texture);
            layer.mesh = root.value("mesh", layer.mesh);
            layer.blendMode = root.value("blendMode", layer.blendMode);
            layer.depthTest = root.value("depthTest", layer.depthTest);
            layer.depthWrite = root.value("depthWrite", layer.depthWrite);
            layer.sortingOrder = root.value("sortingOrder", layer.sortingOrder);
            layer.brushWidth = root.value("brushWidth", layer.brushWidth);
            layer.brushDepth = root.value("brushDepth", layer.brushDepth);
            if (root.contains("color")) layer.color = ReadColor(root["color"], layer.color);
            layer.ribbonEnabled = root.value("ribbonEnabled", layer.ribbonEnabled);
            layer.ribbonWidth = root.value("ribbonWidth", layer.ribbonWidth);
            layer.ribbonCoreWidth = root.value("ribbonCoreWidth", layer.ribbonCoreWidth);
            if (root.contains("ribbonColor")) layer.ribbonColor = ReadColor(root["ribbonColor"], layer.ribbonColor);
            if (root.contains("ribbonCoreColor")) layer.ribbonCoreColor = ReadColor(root["ribbonCoreColor"], layer.ribbonCoreColor);

            layer.paintPoints.clear();
            if (root.contains("paintPoints") && root["paintPoints"].is_array())
            {
                for (const json& point : root["paintPoints"])
                    layer.paintPoints.push_back(ReadVec2(point));
            }

            layer.paintPoints3D.clear();
            if (root.contains("paintPoints3D") && root["paintPoints3D"].is_array())
            {
                for (const json& point : root["paintPoints3D"])
                    layer.paintPoints3D.push_back(ReadVec3(point));
            }
            else
            {
                for (EffectVec2 point : layer.paintPoints)
                    layer.paintPoints3D.push_back({ point.x * 2.0f - 1.0f, 1.0f - point.y * 2.0f, 0.0f });
            }

            layer.particles.clear();
            if (root.contains("particles") && root["particles"].is_array())
            {
                for (const json& particleRoot : root["particles"])
                {
                    EffectPaintParticle particle;
                    if (particleRoot.contains("position"))
                        particle.position = ReadVec3(particleRoot["position"]);
                    particle.radius = particleRoot.value("radius", particle.radius);
                    if (particleRoot.contains("color"))
                        particle.color = ReadColor(particleRoot["color"], particle.color);
                    particle.alpha = particleRoot.value("alpha", particle.alpha);
                    particle.enabled = particleRoot.value("enabled", particle.enabled);
                    particle.solid = particleRoot.value("solid", particle.solid);
                    layer.particles.push_back(particle);
                }
            }

            layer.maxParticles = root.value("maxParticles", layer.maxParticles);
            layer.spawnRate = root.value("spawnRate", layer.spawnRate);
            layer.burstCount = root.value("burstCount", layer.burstCount);
            layer.particleLifetime = root.value("particleLifetime", layer.particleLifetime);
            layer.startSize = root.value("startSize", layer.startSize);
            layer.endSize = root.value("endSize", layer.endSize);
            if (root.contains("velocity")) layer.velocity = ReadVec3(root["velocity"], layer.velocity);
            if (root.contains("randomVelocity")) layer.randomVelocity = ReadVec3(root["randomVelocity"], layer.randomVelocity);
            layer.gravity = root.value("gravity", layer.gravity);
            layer.drag = root.value("drag", layer.drag);
            layer.noiseEnabled = root.value("noiseEnabled", layer.noiseEnabled);
            layer.turbulenceStrength = root.value("turbulenceStrength", layer.turbulenceStrength);
            layer.turbulenceFrequency = root.value("turbulenceFrequency", layer.turbulenceFrequency);
            layer.rotation = root.value("rotation", layer.rotation);
            layer.rotationSpeed = root.value("rotationSpeed", layer.rotationSpeed);
            layer.scaleOverTimeEnabled = root.value("scaleOverTimeEnabled", layer.scaleOverTimeEnabled);
            layer.colorOverTimeEnabled = root.value("colorOverTimeEnabled", layer.colorOverTimeEnabled);
            layer.alphaOverTimeEnabled = root.value("alphaOverTimeEnabled", layer.alphaOverTimeEnabled);
            layer.looping = root.value("looping", layer.looping);
            layer.playOnStart = root.value("playOnStart", layer.playOnStart);
            layer.startPaused = root.value("startPaused", layer.startPaused);

            layer.meshAnimationEnabled = root.value("meshAnimationEnabled", layer.meshAnimationEnabled);
            layer.scalePulseEnabled = root.value("scalePulseEnabled", layer.scalePulseEnabled);
            layer.uvScrollEnabled = root.value("uvScrollEnabled", layer.uvScrollEnabled);
            if (root.contains("uvScrollSpeed")) layer.uvScrollSpeed = ReadVec2(root["uvScrollSpeed"], layer.uvScrollSpeed);

            layer.emitEnabled = root.value("emitEnabled", layer.emitEnabled);
            layer.emitOnAttackOnly = root.value("emitOnAttackOnly", layer.emitOnAttackOnly);
            layer.manualEmit = root.value("manualEmit", layer.manualEmit);
            layer.trailDuration = root.value("trailDuration", layer.trailDuration);

            layer.lightEnabled = root.value("lightEnabled", layer.lightEnabled);
            layer.lightIntensity = root.value("lightIntensity", layer.lightIntensity);
            layer.lightRange = root.value("lightRange", layer.lightRange);
            layer.flickerEnabled = root.value("flickerEnabled", layer.flickerEnabled);
            layer.flickerSpeed = root.value("flickerSpeed", layer.flickerSpeed);
            layer.flickerAmount = root.value("flickerAmount", layer.flickerAmount);
            return layer;
        }
    }

    bool SaveCharacterEffectPaintConfig(const CharacterEffectPaintConfig& config, const std::string& path, std::string* errorMessage)
    {
        try
        {
            const std::filesystem::path targetPath(path);
            if (!targetPath.parent_path().empty())
                std::filesystem::create_directories(targetPath.parent_path());

            json root;
            root["id"] = config.id;
            root["effectName"] = config.effectName;
            root["displayName"] = config.displayName;
            root["category"] = config.category;
            root["weaponType"] = config.weaponType;
            root["weaponMeshPath"] = config.weaponMeshPath;
            root["enabled"] = config.enabled;
            root["visible"] = config.visible;
            root["targetCharacter"] = config.targetCharacter;
            root["attachBoneName"] = config.attachBoneName;
            root["attachSocketName"] = config.attachSocketName;
            root["localPosition"] = ToJson(config.localPosition);
            root["localRotation"] = ToJson(config.localRotation);
            root["localScale"] = ToJson(config.localScale);
            root["followCharacter"] = config.followCharacter;
            root["useLocalSpace"] = config.useLocalSpace;
            root["useWorldSpace"] = config.useWorldSpace;
            root["tags"] = config.tags;
            root["layers"] = json::array();
            for (const EffectPaintLayer& layer : config.layers)
                root["layers"].push_back(LayerToJson(layer));

            std::ofstream stream(path, std::ios::binary);
            if (!stream.is_open())
            {
                if (errorMessage) *errorMessage = "Could not open file for writing.";
                return false;
            }

            stream << root.dump(2);
            return true;
        }
        catch (const std::exception& ex)
        {
            if (errorMessage) *errorMessage = ex.what();
            return false;
        }
    }

    bool LoadCharacterEffectPaintConfig(const std::string& path, CharacterEffectPaintConfig& outConfig, std::string* errorMessage)
    {
        try
        {
            std::ifstream stream(path, std::ios::binary);
            if (!stream.is_open())
            {
                if (errorMessage) *errorMessage = "Could not open file for reading.";
                return false;
            }

            json root;
            stream >> root;

            CharacterEffectPaintConfig config = CreateNeutralEffectConfig();
            config.id = root.value("id", config.id);
            config.effectName = root.value("effectName", config.effectName);
            config.displayName = root.value("displayName", config.displayName);
            config.category = root.value("category", config.category);
            config.weaponType = root.value("weaponType", config.weaponType);
            config.weaponMeshPath = root.value("weaponMeshPath", config.weaponMeshPath);
            config.enabled = root.value("enabled", config.enabled);
            config.visible = root.value("visible", config.visible);
            config.targetCharacter = root.value("targetCharacter", config.targetCharacter);
            config.attachBoneName = root.value("attachBoneName", config.attachBoneName);
            config.attachSocketName = root.value("attachSocketName", config.attachSocketName);
            if (root.contains("localPosition")) config.localPosition = ReadVec3(root["localPosition"], config.localPosition);
            if (root.contains("localRotation")) config.localRotation = ReadVec3(root["localRotation"], config.localRotation);
            if (root.contains("localScale")) config.localScale = ReadVec3(root["localScale"], config.localScale);
            config.followCharacter = root.value("followCharacter", config.followCharacter);
            config.useLocalSpace = root.value("useLocalSpace", config.useLocalSpace);
            config.useWorldSpace = root.value("useWorldSpace", config.useWorldSpace);
            if (root.contains("tags") && root["tags"].is_array())
                config.tags = root["tags"].get<std::vector<std::string>>();

            config.layers.clear();
            if (root.contains("layers") && root["layers"].is_array())
            {
                int index = 1;
                for (const json& layer : root["layers"])
                    config.layers.push_back(LayerFromJson(layer, index++));
            }

            outConfig = std::move(config);
            return true;
        }
        catch (const std::exception& ex)
        {
            if (errorMessage) *errorMessage = ex.what();
            return false;
        }
    }

    std::vector<CharacterEffectPaintSummary> ListCharacterEffectPaintConfigs(const std::string& folder)
    {
        std::vector<CharacterEffectPaintSummary> summaries;
        const std::filesystem::path root(folder);
        if (!std::filesystem::exists(root))
            return summaries;

        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(root))
        {
            if (!entry.is_regular_file() || entry.path().extension() != ".json")
                continue;
            if (entry.path().filename().string().find(".effect.") == std::string::npos)
                continue;

            CharacterEffectPaintConfig config;
            if (!LoadCharacterEffectPaintConfig(entry.path().string(), config))
                continue;

            summaries.push_back({
                config.id,
                config.effectName,
                config.displayName,
                config.category,
                config.weaponType,
                entry.path().string(),
                static_cast<int>(config.layers.size()),
                config.enabled
            });
        }

        return summaries;
    }
}
