#include "Homec/Engine/MapManager.h"
#include "Homec/Engine/Scene.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/CameraComponent.h"
#include "Homec/Engine/LightComponent.h"
#include "Homec/Engine/ColliderComponent.h"
#include "Homec/Engine/RigidbodyComponent.h"
#include "Homec/Engine/AnimationComponent.h"
#include "Homec/Engine/AudioSystem.h"
#include "Homec/Engine/AudioComponent.h"
#include "Homec/Engine/PortalComponent.h"
#include "Homec/Engine/CharacterAnimatorComponent.h"
#include "Homec/Engine/PlayerController.h"
#include "Homec/Engine/WeaponAttachmentComponent.h"
#include "Homec/Engine/WeaponFlameComponent.h"
#include "Homec/Engine/ModularCharacterComponent.h"
#include "Homec/Renderer/Mesh.h"
#include "Homec/Renderer/Model.h"
#include "Homec/Renderer/Material.h"
#include "Homec/Renderer/Terrain.h"
#include "Homec/Renderer/DX11Renderer.h"

#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <utility>
#include <vector>

using json = nlohmann::json;
using namespace DirectX;
using namespace Homec::Engine;
using namespace Homec::Renderer;

// JSON'dan XMFLOAT3 oku (3 elemanli dizi)
static XMFLOAT3 ReadFloat3(const json& arr)
{
    return { arr[0].get<float>(), arr[1].get<float>(), arr[2].get<float>() };
}

namespace
{
    constexpr int kBaseLoadSteps = 10; // locate, parse, lighting, terrain, camera, ground, bgm, weather, grass zones, vegetation

    static std::string ToLowerCopy(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return value;
    }

    static RenderCategory InferRenderCategory(const std::string& entName,
                                              const std::string& entTag,
                                              const std::string& modelFile)
    {
        const std::string lowerName  = ToLowerCopy(entName);
        const std::string lowerTag   = ToLowerCopy(entTag);
        const std::string lowerModel = ToLowerCopy(modelFile);

        if (lowerTag == "player" || lowerName == "player")
            return RenderCategory::Player;

        const bool looksLikeBuilding =
            lowerName.find("castle")   != std::string::npos ||
            lowerName.find("palace")   != std::string::npos ||
            lowerName.find("tower")    != std::string::npos ||
            lowerName.find("house")    != std::string::npos ||
            lowerName.find("building") != std::string::npos ||
            lowerModel.find("/castle/")   != std::string::npos ||
            lowerModel.find("\\castle\\") != std::string::npos ||
            lowerModel.find("/buildings/")   != std::string::npos ||
            lowerModel.find("\\buildings\\") != std::string::npos ||
            lowerModel.find("/houses/")   != std::string::npos ||
            lowerModel.find("\\houses\\") != std::string::npos ||
            lowerModel.find("/towers/")   != std::string::npos ||
            lowerModel.find("\\towers\\") != std::string::npos;

        if (looksLikeBuilding)
            return RenderCategory::Building;

        return RenderCategory::Generic;
    }

    static bool ShouldForceVegetationNoCull(const std::string& vegType)
    {
        return ToLowerCopy(vegType) == "grass";
    }

    static std::pair<float, float> DefaultLODDistances(RenderCategory category)
    {
        switch (category)
        {
        case RenderCategory::Building:  return { 120.0f, 180.0f };
        case RenderCategory::Tree:      return { 90.0f, 180.0f };
        case RenderCategory::Bush:      return { 70.0f, 140.0f };
        case RenderCategory::Rock:      return { 100.0f, 200.0f };
        case RenderCategory::Grass:     return { 40.0f, 80.0f };
        case RenderCategory::SmallProp: return { 90.0f, 180.0f };
        case RenderCategory::Generic:
        default:                        return { 100.0f, 200.0f };
        }
    }

    static Model* LoadCachedModel(const std::string& modelPath,
                                  ID3D11Device* device,
                                  std::unordered_map<std::string, Model*>& modelCache,
                                  bool staticModel)
    {
        auto foundModel = modelCache.find(modelPath);
        if (foundModel != modelCache.end())
            return foundModel->second;

        auto* loadedModel = new Model();
        if (!loadedModel->LoadFromFile(modelPath, device, staticModel))
        {
            delete loadedModel;
            return nullptr;
        }

        modelCache.emplace(modelPath, loadedModel);
        return loadedModel;
    }

    static bool TryFindSiblingLODPath(const std::filesystem::path& basePath,
                                      int level,
                                      std::filesystem::path& outPath)
    {
        const std::filesystem::path parent = basePath.parent_path();
        const std::string stem = basePath.stem().string();
        const std::string ext = basePath.extension().string();
        const std::vector<std::string> suffixes = (level <= 1)
            ? std::vector<std::string>{ "_lod1", "_LOD1", "_low", "_Low" }
            : std::vector<std::string>{ "_lod2", "_LOD2", "_billboard", "_impostor" };

        for (const auto& suffix : suffixes)
        {
            const std::filesystem::path candidate = parent / (stem + suffix + ext);
            if (std::filesystem::exists(candidate))
            {
                outPath = candidate;
                return true;
            }
        }
        return false;
    }

    static void ConfigureRenderLODs(RenderComponent* renderable,
                                    const std::filesystem::path& basePath,
                                    ID3D11Device* device,
                                    std::unordered_map<std::string, Model*>& modelCache,
                                    RenderCategory category,
                                    const json* placement = nullptr,
                                    const std::filesystem::path* assetRoot = nullptr)
    {
        if (!renderable || !device)
            return;

        const auto distances = DefaultLODDistances(category);
        const float lod1Distance = placement && placement->contains("lod1Distance")
            ? placement->at("lod1Distance").get<float>() : distances.first;
        const float lod2Distance = placement && placement->contains("lod2Distance")
            ? placement->at("lod2Distance").get<float>() : distances.second;
        auto resolveLODPath = [&](const std::string& value)
        {
            const std::filesystem::path ref(value);
            if (ref.is_absolute())
                return ref;

            const std::filesystem::path siblingPath = basePath.parent_path() / ref;
            if (!assetRoot || std::filesystem::exists(siblingPath))
                return siblingPath;

            return *assetRoot / ref;
        };

        auto loadLOD = [&](int level, const std::filesystem::path& lodPath)
        {
            if (!std::filesystem::exists(lodPath))
                return;

            Model* lodModel = LoadCachedModel(lodPath.string(), device, modelCache, true);
            if (!lodModel)
                return;

            renderable->SetLODModel(level, lodModel, level <= 1 ? lod1Distance : lod2Distance);
        };

        if (placement)
        {
            if (placement->contains("lod1") && placement->at("lod1").is_string())
                loadLOD(1, resolveLODPath(placement->at("lod1").get<std::string>()));
            if (placement->contains("lod2") && placement->at("lod2").is_string())
                loadLOD(2, resolveLODPath(placement->at("lod2").get<std::string>()));
        }

        std::filesystem::path lodPath;
        if (TryFindSiblingLODPath(basePath, 1, lodPath))
            loadLOD(1, lodPath);
        if (TryFindSiblingLODPath(basePath, 2, lodPath))
            loadLOD(2, lodPath);
    }
    static std::string CharacterAssetFolderName(const std::string& name)
    {
        const std::string lower = ToLowerCopy(name);
        if (lower == "warrior") return "Warrior";
        if (lower == "hunter") return "Hunter";
        if (lower == "mage") return "Mage";
        if (lower == "priest") return "Priest";
        return "";
    }

    static std::filesystem::path ResolveMapAssetPath(const std::filesystem::path& assetsPath,
                                                     const std::string& relativePath)
    {
        const std::filesystem::path relative(relativePath);
        if (relative.is_absolute())
            return relative;

        const std::filesystem::path direct = assetsPath / relative;
        if (std::filesystem::exists(direct))
            return direct;

        std::string normalized = relativePath;
        std::replace(normalized.begin(), normalized.end(), '\\', '/');
        const size_t slash = normalized.find('/');
        if (slash != std::string::npos)
        {
            const std::string jobFolder = CharacterAssetFolderName(normalized.substr(0, slash));
            if (!jobFolder.empty())
            {
                const std::filesystem::path migrated =
                    assetsPath / "Characters" / jobFolder / "Base" / std::filesystem::path(normalized.substr(slash + 1));
                if (std::filesystem::exists(migrated))
                    return migrated;
            }
        }

        const std::filesystem::path legacy = assetsPath / "Models" / relative;
        if (std::filesystem::exists(legacy))
            return legacy;

        return direct;
    }

    static std::filesystem::path ResolveTerrainLayerTexturePath(const std::filesystem::path& mapDir,
                                                                const std::string& texturePath)
    {
        const std::filesystem::path requested(texturePath);
        if (requested.is_absolute())
            return requested;

        const std::filesystem::path direct = mapDir / requested;
        if (std::filesystem::exists(direct))
            return direct;

        const std::filesystem::path assetsRoot = mapDir.parent_path().parent_path();
        const std::filesystem::path assetRelative = assetsRoot / requested;
        if (std::filesystem::exists(assetRelative))
            return assetRelative;

        const std::filesystem::path ground = assetsRoot / "Textures" / "Ground" / requested.filename();
        if (std::filesystem::exists(ground))
            return ground;

        const std::filesystem::path floor = assetsRoot / "Textures" / "FloorTiles" / requested.filename();
        if (std::filesystem::exists(floor))
            return floor;

        return ground;
    }

    static std::string TerrainLayerFileFromJson(const json& entry)
    {
        if (entry.is_string())
            return entry.get<std::string>();
        if (!entry.is_object())
            return {};
        if (entry.contains("file") && entry["file"].is_string())
            return entry["file"].get<std::string>();
        if (entry.contains("texture") && entry["texture"].is_string())
            return entry["texture"].get<std::string>();
        if (entry.contains("path") && entry["path"].is_string())
            return entry["path"].get<std::string>();
        return {};
    }

    static void LoadTerrainLayerTextures(const json& terrainData,
                                         const std::filesystem::path& mapDir,
                                         Terrain* terrain,
                                         ID3D11Device* device,
                                         ID3D11DeviceContext* context)
    {
        if (!terrain || !device || !terrainData.contains("layerTextures") ||
            !terrainData["layerTextures"].is_array())
        {
            return;
        }

        const auto& layerTextures = terrainData["layerTextures"];
        const int maxEntries = std::min<int>(static_cast<int>(layerTextures.size()), Terrain::kSplatLayers);
        for (int i = 0; i < maxEntries; ++i)
        {
            const auto& entry = layerTextures[i];
            int layer = i;
            if (entry.is_object() && entry.contains("layer") && entry["layer"].is_number_integer())
                layer = entry["layer"].get<int>();
            if (layer < 0 || layer >= Terrain::kSplatLayers)
                continue;

            const std::string file = TerrainLayerFileFromJson(entry);
            if (file.empty())
                continue;

            const std::filesystem::path resolved = ResolveTerrainLayerTexturePath(mapDir, file);
            if (!terrain->LoadLayerTexture(layer, resolved.wstring(), device, context))
            {
                OutputDebugStringA(("[MapManager] Terrain layer texture yuklenemedi: "
                    + resolved.string() + "\n").c_str());
                continue;
            }

            terrain->SetLayerTextureName(layer, resolved.filename().string());
            if (entry.is_object() && entry.contains("tile") && entry["tile"].is_number())
                terrain->SetLayerTextureTile(layer, entry["tile"].get<float>());
            OutputDebugStringA(("[MapManager] Terrain layer texture yuklendi: layer "
                + std::to_string(layer) + " -> " + resolved.filename().string() + "\n").c_str());
        }
    }

    static bool AttachImportedModelColliders(Entity* entity,
                                             const std::string& entName,
                                             Model* model,
                                             bool makeStaticRigidbody = true,
                                             float localYawOffsetRadians = 0.0f)
    {
        if (!entity || !model || !model->HasColliderNodes())
            return false;

        auto* collider = entity->AddComponent<ColliderComponent>();

        for (const auto& cn : model->GetColliderNodes())
        {
            const bool hasMeshGeometry = cn.Vertices.size() >= 3 && cn.Indices.size() >= 3;
            const bool useMeshCollider = hasMeshGeometry && (cn.IsUCX || cn.IsConvex);

            if (useMeshCollider)
            {
                if (cn.IsUCX && !cn.NameMatched)
                {
                    OutputDebugStringA(("[MapManager][Warning] UCX target did not match a render submesh name; attaching to model entity fallback: " +
                        entName + " / " + cn.Name + " -> " + cn.TargetRenderMeshName + "\n").c_str());
                }

                auto& sub = collider->AddConvexMesh(
                    cn.Vertices, cn.Indices,
                    cn.IsWalkable, cn.BlocksMovement,
                    cn.IsUCX, cn.IsConvex);
                sub.LocalRotationOffset.y = localYawOffsetRadians;

                if (cn.IsTrigger)
                    sub.LayerMask = CollisionLayer::Trigger;

                OutputDebugStringA((
                    "[MapManager] FBX mesh collider: " + entName + " / " + cn.Name +
                    " verts=" + std::to_string(cn.Vertices.size()) +
                    " tris=" + std::to_string(cn.Indices.size() / 3) +
                    (cn.IsUCX ? " [ucx]" : " [mesh]") +
                    (cn.IsConvex ? " [convex]" : " [needs-split]") +
                    (cn.IsWalkable ? " [walkable]" : "") +
                    (cn.IsTrigger  ? " [trigger]"  : "") +
                    (cn.BlocksMovement ? " [blocking]" : "") + "\n"
                ).c_str());
                continue;
            }

            if (cn.HalfExtents.x < 0.001f || cn.HalfExtents.y < 0.001f || cn.HalfExtents.z < 0.001f)
                continue;

            auto& sub = collider->AddBox(cn.HalfExtents, cn.Offset,
                                         cn.IsWalkable, cn.BlocksMovement);
            sub.LocalRotationOffset.y = localYawOffsetRadians;
            if (cn.IsTrigger)
                sub.LayerMask = CollisionLayer::Trigger;
        }

        if (collider->SubColliders.empty())
        {
            entity->RemoveComponent(collider);
            return false;
        }

        if (makeStaticRigidbody && !entity->HasComponent<RigidbodyComponent>())
        {
            auto* rb = entity->AddComponent<RigidbodyComponent>();
            rb->IsStatic = true;
            rb->UseGravity = false;
        }

        return true;
    }
}

struct MapManager::LoadState
{
    enum class Stage
    {
        LocateFiles,
        ReadJson,
        Lighting,
        Terrain,
        Camera,
        GroundCollider,
        Lights,
        Entities,
        Portals,
        Bgm,
        Weather,
        Vegetation,
        Done
    };

    Stage stage = Stage::LocateFiles;

    Scene* scene = nullptr;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    Homec::Renderer::DX11Renderer* renderer = nullptr;

    std::string mapName;
    std::string mapNameStr;
    std::filesystem::path assetsPath;
    std::filesystem::path mapDir;
    std::filesystem::path mapFile;
    json mapData;

    size_t lightsIndex = 0;
    size_t entitiesIndex = 0;
    size_t portalsIndex = 0;
    std::unordered_map<std::string, Model*> staticModelCache;

    int totalWork = 1;
    int completedWork = 0;

    std::string status;
    std::string error;
    bool failed = false;
};

static void LoadLighting(const json& mapData, Scene* scene)
{
    if (mapData.contains("lighting"))
    {
        auto& ld = mapData["lighting"];

        if (ld.contains("ambient"))
            scene->SetAmbientColor(ReadFloat3(ld["ambient"]));

        if (ld.contains("directional"))
        {
            auto& dir = ld["directional"];
            if (dir.contains("direction"))
                scene->SetDirLightDir(ReadFloat3(dir["direction"]));
            if (dir.contains("color"))
                scene->SetDirLightColor(ReadFloat3(dir["color"]));
        }

        OutputDebugStringA("[MapManager] Lighting ayarlari yuklendi.\n");
    }
}

static void LoadCamera(const json& mapData, Scene* scene)
{
    Entity* cameraEntity = new Entity("MainCamera", "Camera");
    auto* camTransform = cameraEntity->AddComponent<TransformComponent>();

    if (mapData.contains("spawnPoint"))
        camTransform->Position = ReadFloat3(mapData["spawnPoint"]);
    else
        camTransform->Position = { 0.0f, 12.0f, -5.0f };

    camTransform->Rotation.x = 0.101884f; // oyun ici Y tusu ile kaydedilen baslangic pitch acisi

    auto* cam = cameraEntity->AddComponent<CameraComponent>();

    scene->AddEntity(cameraEntity);
    scene->SetMainCamera(cam);
}

static void LoadTerrain(const json& mapData,
const std::filesystem::path& mapDir,
Scene* scene,
ID3D11Device* device,
ID3D11DeviceContext* context,
Homec::Renderer::DX11Renderer* renderer)
{
    if (!mapData.contains("terrain"))
        return;

    auto& td = mapData["terrain"];

    Entity* terrainEntity = new Entity("Terrain", "Static");

    auto* terrainTransform = terrainEntity->AddComponent<TransformComponent>();
    if (td.contains("position"))
        terrainTransform->Position = ReadFloat3(td["position"]);

    auto* terrain = new Terrain();
    std::wstring hmPath = (mapDir / td.value("heightmap", "heightmap.png")).wstring();

    float hScale = td.value("heightScale", 8.0f);
    float wScale = td.value("worldScale", 0.5f);

    if (terrain->LoadFromHeightmap(hmPath, device, hScale, wScale))
    {
        // Editor-authored MMO mechanics: water level + steepness mask.
        // Use a far-negative sentinel so maps without "waterLevel" keep water disabled.
        terrain->SetWaterLevel (td.value("waterLevel",  -1.0e9f));
        terrain->SetMaxSlopeDeg(td.value("maxSlopeDeg", 45.0f));

        if (td.contains("watermask"))
        {
            std::wstring waterMaskPath = (mapDir / td["watermask"].get<std::string>()).wstring();
            terrain->LoadWaterMask(waterMaskPath, device);
        }

        // ----- Rastertek tut. 31 water tuning (editor-authored) -----
        // TerrainEditor "WATER SETTINGS" panelinde ayarlanip ExportMapPack ile
        // map.json'a yazilan 3 anahtari renderer'a uygula. Eski map'lerde
        // anahtarlar yoksa renderer kendi defaultlarinda kalir (Medium /
        // 0.01 / 0.60 = WaterShaderParams::Defaults). Renderer null gelirse
        // (test / headless) bu pass tamamen atlanir, oyun mantigi bozulmaz.
        if (renderer)
        {
            // Quality: case-sensitive string -> enum. Eksik ya da bilinmeyen
            // deger gelirse Medium (default) kullan + log bas.
            if (td.contains("waterRTTQuality") && td["waterRTTQuality"].is_string())
            {
                const std::string qs = td["waterRTTQuality"].get<std::string>();
                Homec::Renderer::WaterRTTQuality q = Homec::Renderer::WaterRTTQuality::Medium;
                if      (qs == "Low")    q = Homec::Renderer::WaterRTTQuality::Low;
                else if (qs == "Medium") q = Homec::Renderer::WaterRTTQuality::Medium;
                else if (qs == "High")   q = Homec::Renderer::WaterRTTQuality::High;
                else
                {
                    OutputDebugStringA(("[MapManager] Invalid WaterRTTQuality '" + qs +
                        "' in map.json, fallback to Medium\n").c_str());
                }
                renderer->SetWaterRTTQuality(q);
            }

            // RefRefrParams: clamp [0..1] yapan setter zaten DX11Renderer
            // tarafinda var, burada sadece JSON'dan oku.
            const float scale = td.value("waterReflRefrScale", -1.0f);
            const float lerp  = td.value("waterReflLerp",      -1.0f);
            if (scale >= 0.0f || lerp >= 0.0f)
            {
                // Eksik olan tarafi mevcut renderer degerinden tamamla, boylece
                // sadece bir slider yazan eski map'ler digerini sifirlamasin.
                auto cur = renderer->GetWaterRefRefrParams();
                renderer->SetWaterRefRefrParams(
                    (scale >= 0.0f) ? scale : cur.x,
                    (lerp  >= 0.0f) ? lerp  : cur.y);
            }
        }

        if (td.contains("walkmask"))
        {
            std::wstring wmPath = (mapDir / td["walkmask"].get<std::string>()).wstring();
            terrain->LoadWalkMask(wmPath);
        }
        if (td.contains("digmask"))
        {
            std::wstring dmPath = (mapDir / td["digmask"].get<std::string>()).wstring();
            terrain->LoadDigMask(dmPath);
        }
        if (td.contains("resourceMap"))
        {
            std::wstring rmPath = (mapDir / td["resourceMap"].get<std::string>()).wstring();
            terrain->LoadResourceMap(rmPath);
        }

        auto* terrainMaterial = new Material();
        std::wstring terrainTexPath = (mapDir / td.value("texture", "terrain_tex.png")).wstring();
        terrainMaterial->LoadTexture(terrainTexPath, device, context);

        if (td.contains("roughnessMap"))
        {
            std::wstring path = (mapDir / td["roughnessMap"].get<std::string>()).wstring();
            terrainMaterial->LoadRoughnessMap(path, device, context);
        }
        if (td.contains("colormap"))
        {
            std::wstring path = (mapDir / td["colormap"].get<std::string>()).wstring();
            terrainMaterial->LoadColormapTexture(path, device, context);
        }
        if (td.contains("splatmap"))
        {
            std::wstring path = (mapDir / td["splatmap"].get<std::string>()).wstring();
            terrainMaterial->LoadSplatmap(path, device, context);
        }
        LoadTerrainLayerTextures(td, mapDir, terrain, device, context);
        if (td.contains("displacementMap"))
        {
            std::wstring path = (mapDir / td["displacementMap"].get<std::string>()).wstring();
            terrainMaterial->LoadDisplacementMap(path, device, context);
        }

        auto* terrainRenderable = terrainEntity->AddComponent<RenderComponent>();
        terrainRenderable->SetTerrain(terrain);
        terrainRenderable->SetMaterial(terrainMaterial);

        scene->AddEntity(terrainEntity);
    }
    else
    {
        OutputDebugStringA("[MapManager] Terrain yuklenemedi!\n");
        delete terrain;
        delete terrainEntity;
    }
}

static void LoadGroundCollider(const json& mapData, Scene* scene)
{
    if (!mapData.contains("groundCollider"))
        return;

    auto& gc = mapData["groundCollider"];

    Entity* ground = new Entity("Ground", "Static");

    auto* groundTransform = ground->AddComponent<TransformComponent>();
    if (gc.contains("position"))
        groundTransform->Position = ReadFloat3(gc["position"]);

    auto* groundCollider = ground->AddComponent<ColliderComponent>();
    if (gc.contains("halfExtents"))
        groundCollider->HalfExtents = ReadFloat3(gc["halfExtents"]);
    groundCollider->IsWalkable     = true;
    groundCollider->BlocksMovement = true;

    auto* groundRb = ground->AddComponent<RigidbodyComponent>();
    groundRb->IsStatic = true;

    scene->AddEntity(ground);
}

static void LoadLightEntity(const json& ld, Scene* scene)
{
    std::string lightName = ld.value("name", "Light");
    Entity* lightEntity = new Entity(lightName, "Light");

    auto* lightTransform = lightEntity->AddComponent<TransformComponent>();
    if (ld.contains("position"))
        lightTransform->Position = ReadFloat3(ld["position"]);

    auto* light = lightEntity->AddComponent<LightComponent>();
    std::string typeStr = ld.value("type", "point");

    if (typeStr == "point")
        light->Type = LightType::Point;
    else if (typeStr == "spot")
        light->Type = LightType::Spot;

    if (ld.contains("color"))
        light->Color = ReadFloat3(ld["color"]);

    light->Intensity = ld.value("intensity", 1.0f);
    light->Range     = ld.value("range", 15.0f);

    if (typeStr == "spot")
    {
        if (ld.contains("direction"))
            light->Direction = ReadFloat3(ld["direction"]);
        light->InnerAngleDeg = ld.value("innerAngle", 15.0f);
        light->OuterAngleDeg = ld.value("outerAngle", 30.0f);
    }

    if (ld.contains("animation"))
    {
        auto& ad = ld["animation"];
        auto* anim = lightEntity->AddComponent<AnimationComponent>();

        std::string animType = ad.value("type", "None");
        if (animType == "Path")
        {
            anim->Type = AnimationType::Path;
            anim->PathSpeed = ad.value("speed", 2.0f);
            anim->LoopPath = ad.value("loop", true);

            if (ad.contains("waypoints"))
            {
                for (auto& wp : ad["waypoints"])
                    anim->Waypoints.push_back(ReadFloat3(wp));
            }
        }
    }

    scene->AddEntity(lightEntity);
}

static void LoadEntityFromJson(const json& ed,
                               const std::filesystem::path& assetsPath,
                               Scene* scene,
                               ID3D11Device* device,
                               ID3D11DeviceContext* context,
                               std::unordered_map<std::string, Model*>& staticModelCache)
{
    std::string entName = ed.value("name", "Entity");
    std::string entTag  = ed.value("tag", "");
    Entity* entity = new Entity(entName, entTag);

    auto* transform = entity->AddComponent<TransformComponent>();
    if (ed.contains("position"))
        transform->Position = ReadFloat3(ed["position"]);
    if (ed.contains("rotation"))
        transform->Rotation = ReadFloat3(ed["rotation"]);
    if (ed.contains("scale"))
    {
        auto& s = ed["scale"];
        if (s.is_number())
        {
            float v = s.get<float>();
            transform->Scale = { v, v, v };
        }
        else
            transform->Scale = ReadFloat3(s);
    }

    bool hasRenderable = false;
    RenderComponent* renderable = nullptr;
    std::filesystem::path loadedModelPath;
    bool staticModelEntity = false;

    if (ed.contains("mesh"))
    {
        std::string meshType = ed["mesh"].get<std::string>();
        if (meshType == "cube")
        {
            auto* mesh = new Mesh();
            mesh->InitializeCube(device);

            renderable = entity->AddComponent<RenderComponent>();
            renderable->SetMesh(mesh);
            hasRenderable = true;
        }
    }
    else if (ed.contains("model"))
    {
        std::string modelFile = ed["model"].get<std::string>();
        loadedModelPath = ResolveMapAssetPath(assetsPath, modelFile);
        auto modelPath = loadedModelPath.string();
        const bool hasExternalAnimation =
            ed.contains("idleClip") || ed.contains("runClip") || ed.contains("backwardClip");

        Model* model = nullptr;
        if (hasExternalAnimation)
        {
            auto* loadedModel = new Model();
            if (loadedModel->LoadFromFile(modelPath, device))
                model = loadedModel;
            else
                delete loadedModel;
        }
        else
        {
            model = LoadCachedModel(modelPath, device, staticModelCache, true);
        }

        if (model)
        {
            renderable = entity->AddComponent<RenderComponent>();

            if (hasExternalAnimation)
            {
                // Yeni yapi: tek mesh + dis animasyon klipleri.
                if (ed.contains("idleClip"))
                {
                    auto idlePath = ResolveMapAssetPath(assetsPath, ed["idleClip"].get<std::string>()).string();
                    model->LoadAnimFromFile(idlePath, "idle");
                }
                if (ed.contains("runClip"))
                {
                    auto runPath = ResolveMapAssetPath(assetsPath, ed["runClip"].get<std::string>()).string();
                    model->LoadAnimFromFile(runPath, "run");
                }
                if (ed.contains("backwardClip"))
                {
                    auto backPath = ResolveMapAssetPath(assetsPath, ed["backwardClip"].get<std::string>()).string();
                    model->LoadAnimFromFile(backPath, "backward");
                }
                model->SetActiveClip("idle");
                renderable->SetModel(model);

                auto* animator = entity->AddComponent<CharacterAnimatorComponent>();
                animator->SetModel(model, "idle", "run", "backward");

                if (entTag == "Player" || entName == "Player")
                {
                    auto* modular = entity->AddComponent<ModularCharacterComponent>();
                    modular->SetBaseModelReference(model);
                    modular->SetAnimationSources(
                        ed.contains("idleClip") ? ResolveMapAssetPath(assetsPath, ed["idleClip"].get<std::string>()).string() : "",
                        ed.contains("runClip") ? ResolveMapAssetPath(assetsPath, ed["runClip"].get<std::string>()).string() : "",
                        ed.contains("backwardClip") ? ResolveMapAssetPath(assetsPath, ed["backwardClip"].get<std::string>()).string() : "");
                }
            }
            else
            {
                renderable->SetModel(model);
                staticModelEntity = true;
            }

            hasRenderable = true;
        }
        else
        {
            OutputDebugStringA(("[MapManager] Model yuklenemedi: " + modelFile + "\n").c_str());
        }
    }

    if (renderable)
    {
        const RenderCategory category = InferRenderCategory(entName, entTag, ed.value("model", ""));
        renderable->SetCategory(category);
        if (staticModelEntity && !loadedModelPath.empty())
            ConfigureRenderLODs(renderable, loadedModelPath, device, staticModelCache, category, &ed, &assetsPath);
    }

    if (hasRenderable && ed.contains("texture"))
    {
        std::string texFile = ed["texture"].get<std::string>();
        auto texPath = (assetsPath / "Textures" / texFile).wstring();

        auto* material = new Material();
        material->LoadTexture(texPath, device, context);
        renderable->SetMaterial(material);
    }

    if (ed.contains("collider"))
    {
        auto& cd = ed["collider"];
        auto* collider = entity->AddComponent<ColliderComponent>();

        if (cd.contains("compound"))
        {
            // Compound collider: array of sub-colliders
            for (auto& sc : cd["compound"])
            {
                std::string shape = sc.value("shape", "AABB");
                bool walkable = sc.value("walkable", false);
                bool blocks   = sc.value("blocksMovement", true);

                if (shape == "Capsule")
                {
                    float radius = sc.value("radius", 0.35f);
                    float height = sc.value("height", 1.8f);
                    XMFLOAT3 offset = { 0, 0, 0 };
                    if (sc.contains("offset"))
                        offset = ReadFloat3(sc["offset"]);

                    auto& sub = collider->AddCapsule(radius, height, offset, walkable, blocks);

                    if (sc.contains("layer"))
                    {
                        std::string layer = sc["layer"].get<std::string>();
                        if (layer == "Trigger")
                            sub.LayerMask = CollisionLayer::Trigger;
                        else if (layer == "Player")
                            sub.LayerMask = CollisionLayer::Player;
                        else
                            sub.LayerMask = CollisionLayer::Environment;
                    }
                }
                else
                {
                    XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f };
                    XMFLOAT3 offset = { 0, 0, 0 };
                    if (sc.contains("halfExtents"))
                        halfExtents = ReadFloat3(sc["halfExtents"]);
                    if (sc.contains("offset"))
                        offset = ReadFloat3(sc["offset"]);

                    auto& sub = collider->AddBox(halfExtents, offset, walkable, blocks);

                    if (sc.contains("layer"))
                    {
                        std::string layer = sc["layer"].get<std::string>();
                        if (layer == "Trigger")
                            sub.LayerMask = CollisionLayer::Trigger;
                        else if (layer == "Player")
                            sub.LayerMask = CollisionLayer::Player;
                        else
                            sub.LayerMask = CollisionLayer::Environment;
                    }
                }
            }

            OutputDebugStringA(("[MapManager] Compound collider: " + entName +
                " (" + std::to_string(collider->SubColliders.size()) + " sub-colliders)\n").c_str());
        }
        else
        {
            // Legacy single-shape collider
            std::string shape = cd.value("shape", "AABB");
            if (shape == "Capsule")
            {
                collider->Shape        = ColliderShape::Capsule;
                collider->CapsuleRadius = cd.value("radius", 0.35f);
                collider->CapsuleHeight = cd.value("height", 1.8f);
            }
            else
            {
                collider->Shape = ColliderShape::AABB;
                if (cd.contains("halfExtents"))
                    collider->HalfExtents = ReadFloat3(cd["halfExtents"]);
            }

            collider->IsWalkable     = cd.value("walkable", false);
            collider->BlocksMovement = cd.value("blocksMovement", true);

            if (cd.contains("layer"))
            {
                std::string layer = cd["layer"].get<std::string>();
                if (layer == "Trigger")
                    collider->LayerMask = CollisionLayer::Trigger;
                else if (layer == "Player")
                    collider->LayerMask = CollisionLayer::Player;
                else
                    collider->LayerMask = CollisionLayer::Environment;
            }
        }
    }
    else if (hasRenderable && renderable && renderable->GetModel())
    {
        auto* model = renderable->GetModel();
        if (AttachImportedModelColliders(entity, entName, model))
        {
            OutputDebugStringA((
                "[MapManager] FBX collider nodes: " + entName +
                " (" + std::to_string(entity->GetComponent<ColliderComponent>()->SubColliders.size()) + " sub-colliders from " +
                std::to_string(model->GetColliderNodes().size()) + " imported collider nodes)\n"
            ).c_str());
        }
    }

    if (ed.contains("rigidbody"))
    {
        auto& rd = ed["rigidbody"];
        auto* rb = entity->AddComponent<RigidbodyComponent>();
        rb->Mass       = rd.value("mass", 1.0f);
        rb->UseGravity = rd.value("useGravity", false);
        rb->IsStatic   = rd.value("isStatic", false);
    }

    // Auto-attach PlayerController + capsule collider for Player entities
    if (entTag == "Player" || entName == "Player")
    {
        if (!entity->HasComponent<ColliderComponent>())
        {
            auto* collider = entity->AddComponent<ColliderComponent>();
            collider->Shape         = ColliderShape::Capsule;
            collider->CapsuleRadius = 0.35f;
            collider->CapsuleHeight = 1.8f;
        }

        auto* ctrl = entity->AddComponent<PlayerController>();
        auto* col  = entity->GetComponent<ColliderComponent>();
        if (col && col->Shape == ColliderShape::Capsule)
        {
            ctrl->CapsuleRadius = col->CapsuleRadius;
            ctrl->CapsuleHeight = col->CapsuleHeight;
        }

        // Wire the terrain reference + slope limit authored in the editor so
        // PlayerController::MoveAndSlide can gate movement on the walkmask.
        if (auto* terrainEntity = scene->FindEntityByName("Terrain"))
        {
            if (auto* rc = terrainEntity->GetComponent<RenderComponent>())
            {
                if (auto* terrain = rc->GetTerrain())
                {
                    ctrl->TerrainRef    = terrain;
                    ctrl->MaxSlopeAngle = terrain->GetMaxSlopeDeg();
                }
            }
        }

        auto* weaponAttachment = entity->AddComponent<WeaponAttachmentComponent>();
        auto* weaponFlame = entity->AddComponent<WeaponFlameComponent>();
        weaponFlame->SetEnabled(false);
        const auto defaultWeaponPath = assetsPath / "Weapons" / "Swords" / "Sword_01" / "Sword_01.fbx";
        if (std::filesystem::exists(defaultWeaponPath))
        {
            if (!weaponAttachment->LoadWeaponModel(defaultWeaponPath.string(), device))
            {
                OutputDebugStringA(("[MapManager] Weapon model yuklenemedi: " + defaultWeaponPath.string() + "\n").c_str());
            }
        }
    }

    if (ed.contains("animation"))
    {
        auto& ad = ed["animation"];
        auto* anim = entity->AddComponent<AnimationComponent>();

        std::string animType = ad.value("type", "None");
        if (animType == "Rotate")
        {
            anim->Type = AnimationType::Rotate;
            if (ad.contains("rotationSpeed"))
                anim->RotationSpeed = ReadFloat3(ad["rotationSpeed"]);
        }
        else if (animType == "Bob")
        {
            anim->Type = AnimationType::Bob;
            anim->BobAmplitude = ad.value("amplitude", 1.0f);
            anim->BobFrequency = ad.value("frequency", 1.0f);
        }
        else if (animType == "Path")
        {
            anim->Type = AnimationType::Path;
            anim->PathSpeed = ad.value("speed", 2.0f);
            anim->LoopPath  = ad.value("loop", true);
            if (ad.contains("waypoints"))
            {
                for (auto& wp : ad["waypoints"])
                    anim->Waypoints.push_back(ReadFloat3(wp));
            }
        }
    }

    scene->AddEntity(entity);
}

static void LoadPortalFromJson(const json& pd, Scene* scene)
{
    std::string portalName = pd.value("name", "Portal");
    Entity* portalEntity = new Entity(portalName, "Portal");

    auto* portalTransform = portalEntity->AddComponent<TransformComponent>();
    if (pd.contains("position"))
        portalTransform->Position = ReadFloat3(pd["position"]);

    auto* portal = portalEntity->AddComponent<PortalComponent>();
    portal->TargetMap = pd.value("targetMap", "");
    portal->Radius    = pd.value("radius", 3.0f);

    if (pd.contains("targetSpawn"))
        portal->TargetSpawn = ReadFloat3(pd["targetSpawn"]);

    if (pd.contains("label"))
    {
        std::string labelStr = pd["label"].get<std::string>();
        portal->Label = std::wstring(labelStr.begin(), labelStr.end());
    }

    scene->AddEntity(portalEntity);
}

static void LoadBgm(const json& mapData, const std::filesystem::path& mapDir,
                    const std::string& mapName, Scene* scene)
{
    if (!mapData.contains("bgm"))
        return;

    auto& bgm = mapData["bgm"];
    std::string bgmFile = bgm.value("file", "");

    if (bgmFile.empty())
        return;

    std::wstring bgmPath = (mapDir / bgmFile).wstring();
    std::string soundKey = "bgm_" + mapName;

    AudioSystem::LoadSound(soundKey, bgmPath);

    Entity* ambientSound = new Entity("AmbientSound", "Audio");
    auto* ambientAudio = ambientSound->AddComponent<AudioComponent>();
    ambientAudio->SoundName = soundKey;
    ambientAudio->IsLooping = bgm.value("loop", true);
    ambientAudio->Volume    = bgm.value("volume", 0.5f);
    ambientAudio->Play();

    scene->AddEntity(ambientSound);
}

static void LoadWeather(const json& mapData, Scene* scene)
{
    if (!mapData.contains("weather"))
        return;

    auto& wd = mapData["weather"];

    if (wd.contains("skyZenithColor"))
        scene->SetSkyZenithColor(ReadFloat3(wd["skyZenithColor"]));
    if (wd.contains("skyHorizonColor"))
        scene->SetSkyHorizonColor(ReadFloat3(wd["skyHorizonColor"]));
    if (wd.contains("sunColor"))
    {
        auto c = ReadFloat3(wd["sunColor"]);
        float intensity = wd.value("sunIntensity", 1.5f);
        scene->SetSunColor(c, intensity);
    }
    if (wd.contains("sunSize"))
        scene->SetSunSize(wd["sunSize"].get<float>());
    if (wd.contains("cloudDensity"))
        scene->SetCloudDensity(wd["cloudDensity"].get<float>());
    if (wd.contains("cloudSpeed"))
        scene->SetCloudSpeed(wd["cloudSpeed"].get<float>());
    if (wd.contains("cloudScale"))
        scene->SetCloudScale(wd["cloudScale"].get<float>());
    if (wd.contains("cloudColor"))
        scene->SetCloudColor(ReadFloat3(wd["cloudColor"]));
    if (wd.contains("fogStart"))
        scene->SetFogStart(wd["fogStart"].get<float>());
    if (wd.contains("fogEnd"))
        scene->SetFogEnd(wd["fogEnd"].get<float>());
    if (wd.contains("fogColor"))
        scene->SetFogColor(ReadFloat3(wd["fogColor"]));

    OutputDebugStringA("[MapManager] Weather ayarlari yuklendi.\n");
}

static void LoadVegetation(const std::filesystem::path& mapDir,
                           const std::filesystem::path& assetsPath,
                           Scene* scene,
                           ID3D11Device* device)
{
    auto vegFile = mapDir / "vegetation.json";
    if (!std::filesystem::exists(vegFile))
        return;

    std::ifstream ifs(vegFile);
    if (!ifs.is_open())
        return;

    try
    {
        json vegData;
        ifs >> vegData;
        ifs.close();

        if (!vegData.contains("placements"))
            return;

        auto objDir = assetsPath / "Objects";
        std::unordered_map<std::string, Model*> modelCache;
        int count = 0;

        auto& placements = vegData["placements"];
        for (int sourceIndex = 0; sourceIndex < (int)placements.size(); ++sourceIndex)
        {
            auto& p = placements[sourceIndex];
            std::string modelRel = p.value("model", "");
            if (modelRel.empty()) continue;

            auto modelPath = (objDir / modelRel).string();
            Model* model = LoadCachedModel(modelPath, device, modelCache, true);
            if (!model)
                continue;

            std::string entName = "Veg_loaded_" + std::to_string(sourceIndex);
            auto* entity = new Entity(entName, "Vegetation");

            auto* tf = entity->AddComponent<TransformComponent>();
            if (p.contains("position"))
            {
                auto& pos = p["position"];
                tf->Position = { pos[0].get<float>(), pos[1].get<float>(), pos[2].get<float>() };
            }

            float rotDeg = p.value("rotation", 0.0f);
            tf->Rotation.y = rotDeg * (XM_PI / 180.0f);

            float scale = p.value("scale", 1.0f);
            tf->Scale = { scale, scale, scale };

            auto* rc = entity->AddComponent<RenderComponent>();
            rc->SetModel(model);

            // Grass haric tum vegetation tipleri icin UCX_/col_ collider nodes
            std::string vegType = p.value("type", "");
            rc->SetNoCull(ShouldForceVegetationNoCull(vegType));

            // DistanceVisibilityManager kategorisi (mesafe + fade icin):
            // vegetation.json'da "decoration" olarak isaretlenen buyuk
            // yapilar (castle/tower/house vb.) SmallProp gibi 300m'de
            // kesilirse, oyuncu duvarin dibindeyken bile model merkezi uzakta
            // kaldigi icin tum yapi bir anda kaybolabilir. Bu nedenle yol/isim
            // heuristigi ile bina benzeri placement'lari Building'e yukselt.
            RenderCategory category = RenderCategory::Generic;
            if      (vegType == "tree")  category = RenderCategory::Tree;
            else if (vegType == "bush")  category = RenderCategory::Bush;
            else if (vegType == "rock")  category = RenderCategory::Rock;
            else if (vegType == "grass") category = RenderCategory::Grass;
            else                          category = InferRenderCategory(entName, vegType, modelRel);
            rc->SetCategory(category);
            ConfigureRenderLODs(rc, std::filesystem::path(modelPath), device, modelCache, category, &p);

            if (vegType != "grass" && AttachImportedModelColliders(entity, entName, model, true, XM_PI))
            {
                auto* col = entity->GetComponent<ColliderComponent>();
                OutputDebugStringA((
                    "[MapManager] Veg FBX collider: " + entName +
                    " (" + std::to_string(col ? col->SubColliders.size() : 0) + " sub-colliders from " +
                    std::to_string(model->GetColliderNodes().size()) + " collider nodes, type=" + vegType + ")\n"
                ).c_str());
            }

            scene->AddEntity(entity);
            count++;
        }

        OutputDebugStringA(("[MapManager] " + std::to_string(count) +
            " vegetation objesi yuklendi.\n").c_str());
    }
    catch (const json::parse_error& e)
    {
        OutputDebugStringA(("[MapManager] vegetation.json parse hatasi: " +
            std::string(e.what()) + "\n").c_str());
    }
}

// Dizin agacini yukari dogru tarayarak Homec.Renderer/assets klasorunu bul
static std::filesystem::path FindAssetsPath()
{
    // 1) current_path()'ten yukari tara
    auto dir = std::filesystem::current_path();
    for (int i = 0; i < 6; i++)
    {
        auto candidate = dir / "Homec.Renderer" / "assets";
        if (std::filesystem::exists(candidate))
            return candidate;
        auto parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }

    // 2) EXE konumundan yukari tara
    wchar_t exePath[MAX_PATH];
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    dir = std::filesystem::path(exePath).parent_path();
    for (int i = 0; i < 6; i++)
    {
        auto candidate = dir / "Homec.Renderer" / "assets";
        if (std::filesystem::exists(candidate))
            return candidate;
        auto parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }

    // Fallback: eski yontem
    return std::filesystem::current_path().parent_path() / "Homec.Renderer" / "assets";
}

void MapManager::UnloadCurrentMap(Scene* scene)
{
    if (!scene) return;
    scene->Clear();
    AudioSystem::StopAll();
    m_CurrentMap.clear();
}

MapManager::MapManager() = default;

MapManager::~MapManager() = default;

bool MapManager::LoadMap(const std::string& mapName,
                         Scene* scene,
                         ID3D11Device* device,
                         ID3D11DeviceContext* context)
{
    if (!BeginLoadMap(mapName, scene, device, context))
        return false;

    while (IsLoading())
        UpdateLoadMap();

    return WasLastLoadSuccessful();
}

bool MapManager::BeginLoadMap(const std::string& mapName,
                              Scene* scene,
                              ID3D11Device* device,
                              ID3D11DeviceContext* context)
{
    if (!scene || !device || !context)
        return false;

    UnloadCurrentMap(scene);

    m_LoadState = std::make_unique<LoadState>();
    m_LoadState->scene = scene;
    m_LoadState->device = device;
    m_LoadState->context = context;
    m_LoadState->renderer = m_Renderer;
    m_LoadState->mapName = mapName;
    m_LoadState->status = "Harita dosyasi bulunuyor...";
    m_LastLoadSucceeded = false;
    m_LastLoadError.clear();

    return true;
}

bool MapManager::UpdateLoadMap()
{
    if (!m_LoadState)
        return true;

    auto& state = *m_LoadState;

    auto failLoad = [&state](const std::string& error)
    {
        state.failed = true;
        state.error = error;
        state.status = error;
        state.stage = LoadState::Stage::Done;
    };

    if (state.failed)
    {
        m_LastLoadSucceeded = false;
        m_LastLoadError = state.error;
        m_LoadState.reset();
        return true;
    }

    switch (state.stage)
    {
    case LoadState::Stage::LocateFiles:
    {
        state.assetsPath = FindAssetsPath();
        state.mapDir = state.assetsPath / "Maps" / state.mapName;
        state.mapFile = state.mapDir / "map.json";

        OutputDebugStringA(("[MapManager] Assets yolu: " + state.assetsPath.string() + "\n").c_str());
        OutputDebugStringA(("[MapManager] map.json yolu: " + state.mapFile.string() + "\n").c_str());

        if (!std::filesystem::exists(state.mapFile))
        {
            failLoad("map.json bulunamadi!");
            break;
        }

        state.completedWork++;
        state.status = "Harita verisi okunuyor...";
        state.stage = LoadState::Stage::ReadJson;
        break;
    }
    case LoadState::Stage::ReadJson:
    {
        std::ifstream ifs(state.mapFile);
        if (!ifs.is_open())
        {
            failLoad("map.json acilamadi!");
            break;
        }

        try
        {
            ifs >> state.mapData;
        }
        catch (const json::parse_error& e)
        {
            failLoad(std::string("JSON parse hatasi: ") + e.what());
            break;
        }
        ifs.close();

        state.mapNameStr = state.mapData.value("name", state.mapName);
        OutputDebugStringA(("[MapManager] Harita yukleniyor: " + state.mapNameStr + "\n").c_str());

        int lightsCount = state.mapData.contains("lights") ? static_cast<int>(state.mapData["lights"].size()) : 0;
        int entitiesCount = state.mapData.contains("entities") ? static_cast<int>(state.mapData["entities"].size()) : 0;
        int portalsCount = state.mapData.contains("portals") ? static_cast<int>(state.mapData["portals"].size()) : 0;

        state.totalWork = kBaseLoadSteps + lightsCount + entitiesCount + portalsCount;
        if (state.totalWork <= 0)
            state.totalWork = 1;

        state.completedWork++;
        state.status = "Isik ayarlari yukleniyor...";
        state.stage = LoadState::Stage::Lighting;
        break;
    }
    case LoadState::Stage::Lighting:
        LoadLighting(state.mapData, state.scene);
        state.completedWork++;
        state.status = "Terrain yukleniyor...";
        state.stage = LoadState::Stage::Terrain;
        break;
    case LoadState::Stage::Terrain:
        LoadTerrain(state.mapData, state.mapDir, state.scene, state.device, state.context, state.renderer);
        state.completedWork++;
        state.status = "Kamera hazirlaniyor...";
        state.stage = LoadState::Stage::Camera;
        break;
    case LoadState::Stage::Camera:
        LoadCamera(state.mapData, state.scene);
        state.completedWork++;
        state.status = "Zemin olusturuluyor...";
        state.stage = LoadState::Stage::GroundCollider;
        break;
    case LoadState::Stage::GroundCollider:
        LoadGroundCollider(state.mapData, state.scene);
        state.completedWork++;
        state.status = "Isiklar yukleniyor...";
        state.stage = LoadState::Stage::Lights;
        break;
    case LoadState::Stage::Lights:
        if (state.mapData.contains("lights"))
        {
            auto& lights = state.mapData["lights"];
            if (state.lightsIndex < lights.size())
            {
                size_t index = state.lightsIndex;
                LoadLightEntity(lights[index], state.scene);
                state.lightsIndex++;
                state.completedWork++;
                state.status = "Isik yukleniyor...";
                break;
            }
        }
        state.status = "Nesneler yukleniyor...";
        state.stage = LoadState::Stage::Entities;
        break;
    case LoadState::Stage::Entities:
        if (state.mapData.contains("entities"))
        {
            auto& entities = state.mapData["entities"];
            if (state.entitiesIndex < entities.size())
            {
                auto& ed = entities[state.entitiesIndex];
                std::string entName = ed.value("name", "Entity");
                std::string entTag = ed.value("tag", "");
                if (entTag == "Player" || entName == "Player")
                    state.status = "Karakter yukleniyor...";
                else
                    state.status = "Nesne yukleniyor: " + entName;

                LoadEntityFromJson(ed, state.assetsPath, state.scene, state.device, state.context, state.staticModelCache);
                state.entitiesIndex++;
                state.completedWork++;
                break;
            }
        }
        state.status = "Portallar yukleniyor...";
        state.stage = LoadState::Stage::Portals;
        break;
    case LoadState::Stage::Portals:
        if (state.mapData.contains("portals"))
        {
            auto& portals = state.mapData["portals"];
            if (state.portalsIndex < portals.size())
            {
                LoadPortalFromJson(portals[state.portalsIndex], state.scene);
                state.portalsIndex++;
                state.completedWork++;
                state.status = "Portal yukleniyor...";
                break;
            }
        }
        state.status = "BGM yukleniyor...";
        state.stage = LoadState::Stage::Bgm;
        break;
    case LoadState::Stage::Bgm:
        LoadBgm(state.mapData, state.mapDir, state.mapName, state.scene);
        state.completedWork++;
        state.status = "Hava ayarlari yapiliyor...";
        state.stage = LoadState::Stage::Weather;
        break;
    case LoadState::Stage::Weather:
        LoadWeather(state.mapData, state.scene);
        state.completedWork++;
        state.status = "Bitki ortami yukleniyor...";
        state.stage = LoadState::Stage::Vegetation;
        break;
    case LoadState::Stage::Vegetation:
        LoadVegetation(state.mapDir, state.assetsPath, state.scene, state.device);
        state.completedWork++;
        state.stage = LoadState::Stage::Done;
        break;
    case LoadState::Stage::Done:
        break;
    }

    if (state.stage == LoadState::Stage::Done)
    {
        if (state.failed)
        {
            m_LastLoadSucceeded = false;
            m_LastLoadError = state.error;
            m_LoadState.reset();
            return true;
        }

        m_CurrentMap = state.mapName;
        m_AssetsPath = state.assetsPath.string();
        m_MapDirPath = state.mapDir.string();
        m_LastLoadSucceeded = true;
        m_LastLoadError.clear();
        OutputDebugStringA(("[MapManager] Harita basariyla yuklendi: " + state.mapNameStr + "\n").c_str());
        m_LoadState.reset();
        return true;
    }

    return false;
}

bool MapManager::IsLoading() const
{
    return m_LoadState != nullptr;
}

float MapManager::GetLoadProgress() const
{
    if (!m_LoadState)
        return 1.0f;

    if (m_LoadState->totalWork <= 0)
        return 0.0f;

    float progress = static_cast<float>(m_LoadState->completedWork) /
        static_cast<float>(m_LoadState->totalWork);
    if (progress < 0.0f) progress = 0.0f;
    if (progress > 1.0f) progress = 1.0f;
    return progress;
}

const std::string& MapManager::GetLoadStatus() const
{
    static const std::string kEmpty;
    if (!m_LoadState)
        return kEmpty;
    return m_LoadState->status;
}

bool MapManager::WasLastLoadSuccessful() const
{
    return m_LastLoadSucceeded;
}

const std::string& MapManager::GetLastLoadError() const
{
    return m_LastLoadError;
}
