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
#include "Homec/Renderer/Mesh.h"
#include "Homec/Renderer/Model.h"
#include "Homec/Renderer/Material.h"
#include "Homec/Renderer/Terrain.h"

#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <algorithm>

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

    std::string mapName;
    std::string mapNameStr;
    std::filesystem::path assetsPath;
    std::filesystem::path mapDir;
    std::filesystem::path mapFile;
    json mapData;

    size_t lightsIndex = 0;
    size_t entitiesIndex = 0;
    size_t portalsIndex = 0;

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
    cam->SetProjection(1600, 900);

    scene->AddEntity(cameraEntity);
    scene->SetMainCamera(cam);
}

static void LoadTerrain(const json& mapData,
                        const std::filesystem::path& mapDir,
                        Scene* scene,
                        ID3D11Device* device,
                        ID3D11DeviceContext* context)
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
        if (td.contains("walkmask"))
        {
            std::wstring wmPath = (mapDir / td["walkmask"].get<std::string>()).wstring();
            terrain->LoadWalkMask(wmPath);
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
                               ID3D11DeviceContext* context)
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
        auto modelPath = (assetsPath / "Models" / modelFile).string();

        auto* model = new Model();
        if (model->LoadFromFile(modelPath, device))
        {
            renderable = entity->AddComponent<RenderComponent>();

            if (ed.contains("idleClip") || ed.contains("runClip"))
            {
                // Yeni yapi: tek mesh + dis animasyon klipleri (hunter.fbx + idle.fbx + run.fbx)
                if (ed.contains("idleClip"))
                {
                    auto idlePath = (assetsPath / "Models" / ed["idleClip"].get<std::string>()).string();
                    model->LoadAnimFromFile(idlePath, "idle");
                }
                if (ed.contains("runClip"))
                {
                    auto runPath = (assetsPath / "Models" / ed["runClip"].get<std::string>()).string();
                    model->LoadAnimFromFile(runPath, "run");
                }
                model->SetActiveClip("idle");
                renderable->SetModel(model);

                auto* animator = entity->AddComponent<CharacterAnimatorComponent>();
                animator->SetModel(model, "idle", "run");
            }
            else
            {
                renderable->SetModel(model);
            }

            hasRenderable = true;
        }
        else
        {
            OutputDebugStringA(("[MapManager] Model yuklenemedi: " + modelFile + "\n").c_str());
            delete model;
        }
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
        XMFLOAT3 scale = transform->Scale;

        if (model->HasColliderNodes())
        {
            // Use collider nodes extracted from FBX "col_" naming convention
            auto* collider = entity->AddComponent<ColliderComponent>();

            for (const auto& cn : model->GetColliderNodes())
            {
                XMFLOAT3 scaledHalf = {
                    cn.HalfExtents.x * scale.x,
                    cn.HalfExtents.y * scale.y,
                    cn.HalfExtents.z * scale.z
                };
                XMFLOAT3 scaledOffset = {
                    cn.Offset.x * scale.x,
                    cn.Offset.y * scale.y,
                    cn.Offset.z * scale.z
                };

                if (scaledHalf.x < 0.001f || scaledHalf.y < 0.001f || scaledHalf.z < 0.001f)
                    continue;

                auto& sub = collider->AddBox(scaledHalf, scaledOffset,
                                             cn.IsWalkable, cn.BlocksMovement);

                if (cn.IsTrigger)
                    sub.LayerMask = CollisionLayer::Trigger;

                OutputDebugStringA((
                    "[MapManager] FBX collider node: " + entName + " / " + cn.Name +
                    " half=(" + std::to_string(scaledHalf.x) + "," +
                    std::to_string(scaledHalf.y) + "," +
                    std::to_string(scaledHalf.z) + ")" +
                    " offset=(" + std::to_string(scaledOffset.x) + "," +
                    std::to_string(scaledOffset.y) + "," +
                    std::to_string(scaledOffset.z) + ")" +
                    (cn.IsWalkable ? " [walkable]" : "") +
                    (cn.IsTrigger  ? " [trigger]"  : "") +
                    (cn.BlocksMovement ? " [blocking]" : "") + "\n"
                ).c_str());
            }

            // Static rigidbody so ResolveAll also recognizes this entity
            if (!collider->SubColliders.empty())
            {
                auto* rb = entity->AddComponent<RigidbodyComponent>();
                rb->IsStatic = true;
            }

            OutputDebugStringA((
                "[MapManager] FBX collider nodes: " + entName +
                " (" + std::to_string(collider->SubColliders.size()) + " sub-colliders from " +
                std::to_string(model->GetColliderNodes().size()) + " col_ nodes)\n"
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
        int count = 0;

        for (auto& p : vegData["placements"])
        {
            std::string modelRel = p.value("model", "");
            if (modelRel.empty()) continue;

            auto modelPath = (objDir / modelRel).string();

            auto* model = new Model();
            if (!model->LoadFromFile(modelPath, device, true))
            {
                delete model;
                continue;
            }

            std::string entName = "Veg_loaded_" + std::to_string(count);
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
            rc->SetNoCull(true);

            // Grass haric tum vegetation tipleri icin UCX_/col_ collider nodes
            std::string vegType = p.value("type", "");
            if (vegType != "grass" && model->HasColliderNodes())
            {
                auto* col = entity->AddComponent<ColliderComponent>();

                for (const auto& cn : model->GetColliderNodes())
                {
                    XMFLOAT3 scaledHalf = {
                        cn.HalfExtents.x * scale,
                        cn.HalfExtents.y * scale,
                        cn.HalfExtents.z * scale
                    };
                    XMFLOAT3 scaledOffset = {
                        cn.Offset.x * scale,
                        cn.Offset.y * scale,
                        cn.Offset.z * scale
                    };

                    if (scaledHalf.x < 0.001f || scaledHalf.y < 0.001f || scaledHalf.z < 0.001f)
                        continue;

                    auto& sub = col->AddBox(scaledHalf, scaledOffset,
                                            cn.IsWalkable, cn.BlocksMovement);

                    if (cn.IsTrigger)
                        sub.LayerMask = CollisionLayer::Trigger;
                }

                if (!col->SubColliders.empty())
                {
                    auto* rb = entity->AddComponent<RigidbodyComponent>();
                    rb->IsStatic   = true;
                    rb->UseGravity = false;

                    OutputDebugStringA((
                        "[MapManager] Veg FBX collider: " + entName +
                        " (" + std::to_string(col->SubColliders.size()) + " sub-colliders from " +
                        std::to_string(model->GetColliderNodes().size()) + " collider nodes, type=" + vegType + ")\n"
                    ).c_str());
                }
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
        LoadTerrain(state.mapData, state.mapDir, state.scene, state.device, state.context);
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

                LoadEntityFromJson(ed, state.assetsPath, state.scene, state.device, state.context);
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
