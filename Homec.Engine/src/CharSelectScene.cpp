#include "Homec/Engine/CharSelectScene.h"
#include "Homec/Engine/Scene.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/CameraComponent.h"
#include "Homec/Engine/CharacterData.h"
#include "Homec/Engine/Input.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Terrain.h"
#include "Homec/Renderer/Model.h"
#include "Homec/Renderer/Material.h"

#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <unordered_map>

using namespace Homec::Engine;
using namespace Homec::Renderer;
using namespace DirectX;
using json = nlohmann::json;

namespace
{
    std::string ToLowerCopy(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return value;
    }

    std::string CharacterAssetFolderName(const std::string& modelFolder)
    {
        const std::string lower = ToLowerCopy(modelFolder);
        if (lower == "warrior") return "Warrior";
        if (lower == "hunter") return "Hunter";
        if (lower == "mage") return "Mage";
        if (lower == "priest") return "Priest";
        return "Hunter";
    }

    std::string ResolveCharacterBaseFilePath(const std::string& assetsPath,
                                             const std::string& modelFolder,
                                             const std::string& fileName)
    {
        const std::filesystem::path assetsRoot(assetsPath);
        const std::filesystem::path direct =
            assetsRoot / "Characters" / CharacterAssetFolderName(modelFolder) / "Base" / fileName;
        if (std::filesystem::exists(direct))
            return direct.string();

        const std::filesystem::path legacy =
            assetsRoot / "Models" / ToLowerCopy(modelFolder) / fileName;
        if (std::filesystem::exists(legacy))
            return legacy.string();

        return direct.string();
    }

    bool ShouldForceVegetationNoCull(const std::string& vegType)
    {
        return ToLowerCopy(vegType) == "grass";
    }

    std::filesystem::path ResolveTerrainLayerTexturePath(const std::filesystem::path& mapDir,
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

    std::string TerrainLayerFileFromJson(const json& entry)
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

    void LoadTerrainLayerTextures(const json& terrainData,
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
                OutputDebugStringA(("[CharSelect] Terrain layer texture yuklenemedi: "
                    + resolved.string() + "\n").c_str());
                continue;
            }

            terrain->SetLayerTextureName(layer, resolved.filename().string());
            if (entry.is_object() && entry.contains("tile") && entry["tile"].is_number())
                terrain->SetLayerTextureTile(layer, entry["tile"].get<float>());
        }
    }
}

// Dizin agacini yukari tarayarak Homec.Renderer/assets klasorunu bul
static std::string FindAssetsPathA()
{
    auto dir = std::filesystem::current_path();
    for (int i = 0; i < 6; i++)
    {
        auto candidate = dir / "Homec.Renderer" / "assets";
        if (std::filesystem::exists(candidate))
            return candidate.string();
        auto parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }

    wchar_t exePath[MAX_PATH];
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    dir = std::filesystem::path(exePath).parent_path();
    for (int i = 0; i < 6; i++)
    {
        auto candidate = dir / "Homec.Renderer" / "assets";
        if (std::filesystem::exists(candidate))
            return candidate.string();
        auto parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }

    return (std::filesystem::current_path().parent_path() / "Homec.Renderer" / "assets").string();
}

// ==================== Lifecycle ====================

CharSelectScene::~CharSelectScene()
{
    Shutdown();
}

bool CharSelectScene::Initialize(DX11Renderer* renderer,
                                   int viewportW, int viewportH,
                                   const std::string& mapName)
{
    m_Renderer  = renderer;
    m_ViewportW = viewportW;
    m_ViewportH = viewportH;

    m_AssetsPath = FindAssetsPathA();
    m_MapDir     = m_AssetsPath + "/Maps/" + mapName;
    m_MapName    = mapName;

    OutputDebugStringA(("[CharSelect] Assets path: " + m_AssetsPath + "\n").c_str());
    OutputDebugStringA(("[CharSelect] Map dir: " + m_MapDir + "\n").c_str());
    OutputDebugStringA(("[CharSelect] Map name: " + mapName + "\n").c_str());

    if (!std::filesystem::exists(m_MapDir))
    {
        OutputDebugStringA(("[CharSelect] ERROR: Map directory does not exist: " + m_MapDir + "\n").c_str());
        return false;
    }

    if (!LoadMapJson(m_MapDir))
    {
        OutputDebugStringA(("[CharSelect] ERROR: map.json yuklenemedi at: " + m_MapDir + "/map.json\n").c_str());
        return false;
    }

    if (!LoadSlotJson(m_MapDir))
        OutputDebugStringA("[CharSelect] charSlots.json bulunamadi, varsayilan slotlar kullanilacak.\n");

    BuildScene();

    // Kamerayi varsayilan pozisyona ayarla
    m_CamCurrentPos    = m_CamConfig.DefaultPos;
    m_CamCurrentLookAt = m_CamConfig.DefaultLookAt;
    m_CamTargetPos     = m_CamConfig.DefaultPos;
    m_CamTargetLookAt  = m_CamConfig.DefaultLookAt;
    m_Focusing = false;
    m_FocusSlot = -1;

    // Tum slotlara preview hunter modeli yerlestir
    SpawnPreviewModels();

    // Create per-slot SelectionCircle instances
    m_SelectionCircles.resize(m_Slots.size());
    for (size_t i = 0; i < m_Slots.size(); i++)
    {
        m_SelectionCircles[i].SetRenderer(m_Renderer);
        m_SelectionCircles[i].SetViewport(m_ViewportW, m_ViewportH);
        m_SelectionCircles[i].SetWorldPosition(m_Slots[i].Position);

        // Sync circle settings from HoverSettings
        SelectionCircleSettings cs;
        cs.Color          = m_HoverSettings.HighlightColor;
        cs.Radius         = m_HoverSettings.CircleRadius;
        cs.PulseSpeed     = m_HoverSettings.CirclePulseSpeed;
        cs.PulseAmplitude = m_HoverSettings.CirclePulseAmp;
        cs.RotationSpeed  = m_HoverSettings.CircleRotSpeed;
        cs.GlowLayers     = m_HoverSettings.CircleGlowLayers;
        cs.RingCount      = m_HoverSettings.CircleRingCount;
        m_SelectionCircles[i].SetSettings(cs);
    }

    OutputDebugStringA("[CharSelect] Sahne hazir.\n");
    return true;
}

void CharSelectScene::Shutdown()
{
    ClearSlotEntities();

    // Vegetation temizligi
    for (auto* ent : m_VegetationEntities)
    {
        if (ent && m_Scene)
            m_Scene->RemoveEntity(ent);
    }
    for (auto* mdl : m_VegetationModels)
        delete mdl;
    m_VegetationEntities.clear();
    m_VegetationModels.clear();

    if (m_Scene)
    {
        m_Scene->Clear();
        delete m_Scene;
        m_Scene = nullptr;
    }

    if (m_Terrain)
    {
        delete m_Terrain;
        m_Terrain = nullptr;
    }

    m_CameraEntity  = nullptr;
    m_TerrainEntity = nullptr;
    m_Camera        = nullptr;
    m_Slots.clear();
    m_SelectionCircles.clear();
}

// ==================== JSON Loading ====================

bool CharSelectScene::LoadMapJson(const std::string& mapDir)
{
    std::string path = mapDir + "/map.json";
    std::ifstream file(path);
    if (!file.is_open()) return false;

    try
    {
        json j;
        file >> j;

        // Terrain parametreleri
        // (terrain entity BuildScene'de olusturulacak)

        // Lighting
        if (j.contains("lighting"))
        {
            // Lighting BuildScene'de scene'e uygulanacak
        }

        // Camera
        if (j.contains("camera"))
        {
            auto& cam = j["camera"];
            if (cam.contains("position") && cam["position"].is_array() && cam["position"].size() >= 3)
            {
                m_CamConfig.DefaultPos = {
                    cam["position"][0].get<float>(),
                    cam["position"][1].get<float>(),
                    cam["position"][2].get<float>()
                };
            }
            if (cam.contains("lookAt") && cam["lookAt"].is_array() && cam["lookAt"].size() >= 3)
            {
                m_CamConfig.DefaultLookAt = {
                    cam["lookAt"][0].get<float>(),
                    cam["lookAt"][1].get<float>(),
                    cam["lookAt"][2].get<float>()
                };
            }
        }
    }
    catch (...)
    {
        return false;
    }

    return true;
}

bool CharSelectScene::LoadSlotJson(const std::string& mapDir)
{
    std::string path = mapDir + "/charSlots.json";
    std::ifstream file(path);
    if (!file.is_open())
    {
        // Varsayilan 3 slot
        m_Slots.resize(MAX_CHARACTERS_PER_SERVER);
        m_Slots[0].Index = 0; m_Slots[0].Position = { -4.0f, 55.0f, 0.0f };
        m_Slots[1].Index = 1; m_Slots[1].Position = {  0.0f, 55.0f, 0.0f };
        m_Slots[2].Index = 2; m_Slots[2].Position = {  4.0f, 55.0f, 0.0f };

        // Varsayilan 3 kamera noktasi
        m_CameraSpots.resize(3);
        m_CameraSpots[0] = { { 0.f, 65.f, -18.f }, { 0.f, 55.f, 0.f } };   // Genel bakis
        m_CameraSpots[1] = { { 5.f, 60.f, -15.f }, { 0.f, 55.f, 0.f } };   // Karakter olusturma
        m_CameraSpots[2] = { {-5.f, 60.f, -15.f }, { 0.f, 55.f, 0.f } };   // Yedek
        return false;
    }

    try
    {
        json j;
        file >> j;

        // Slot pozisyonlari
        if (j.contains("slots") && j["slots"].is_array())
        {
            m_Slots.clear();
            for (auto& s : j["slots"])
            {
                CharSlot slot;
                slot.Index = s.value("index", (int)m_Slots.size());
                if (s.contains("position") && s["position"].is_array() && s["position"].size() >= 3)
                {
                    slot.Position = {
                        s["position"][0].get<float>(),
                        s["position"][1].get<float>(),
                        s["position"][2].get<float>()
                    };
                }
                slot.Rotation = s.value("rotation", 0.0f);
                slot.Scale    = s.value("scale", 0.02f);
                m_Slots.push_back(slot);
            }
        }

        // Focus kamera parametreleri
        if (j.contains("focusCamera"))
        {
            auto& fc = j["focusCamera"];
            m_CamConfig.FocusDistance = fc.value("distance", 4.0f);
            m_CamConfig.FocusHeight  = fc.value("height", 1.5f);
            m_CamConfig.LerpSpeed    = fc.value("lerpSpeed", 3.0f);
        }

        // Default kamera (charSlots.json override)
        if (j.contains("defaultCamera"))
        {
            auto& dc = j["defaultCamera"];
            if (dc.contains("position") && dc["position"].is_array() && dc["position"].size() >= 3)
            {
                m_CamConfig.DefaultPos = {
                    dc["position"][0].get<float>(),
                    dc["position"][1].get<float>(),
                    dc["position"][2].get<float>()
                };
            }
            if (dc.contains("lookAt") && dc["lookAt"].is_array() && dc["lookAt"].size() >= 3)
            {
                m_CamConfig.DefaultLookAt = {
                    dc["lookAt"][0].get<float>(),
                    dc["lookAt"][1].get<float>(),
                    dc["lookAt"][2].get<float>()
                };
            }
        }

        // Kamera noktalari (3 adet)
        if (j.contains("cameraSpots") && j["cameraSpots"].is_array())
        {
            m_CameraSpots.clear();
            for (auto& cs : j["cameraSpots"])
            {
                CameraSpot spot;
                if (cs.contains("position") && cs["position"].is_array() && cs["position"].size() >= 3)
                {
                    spot.Position = {
                        cs["position"][0].get<float>(),
                        cs["position"][1].get<float>(),
                        cs["position"][2].get<float>()
                    };
                }
                if (cs.contains("lookAt") && cs["lookAt"].is_array() && cs["lookAt"].size() >= 3)
                {
                    spot.LookAt = {
                        cs["lookAt"][0].get<float>(),
                        cs["lookAt"][1].get<float>(),
                        cs["lookAt"][2].get<float>()
                    };
                }
                m_CameraSpots.push_back(spot);
            }
        }
    }
    catch (...)
    {
        return false;
    }

    // Kamera noktalari yuklenmemisse varsayilan degerler ata
    if (m_CameraSpots.empty())
    {
        m_CameraSpots.resize(3);
        m_CameraSpots[0] = { m_CamConfig.DefaultPos, m_CamConfig.DefaultLookAt };
        m_CameraSpots[1] = { { m_CamConfig.DefaultPos.x + 5.f, m_CamConfig.DefaultPos.y - 5.f, m_CamConfig.DefaultPos.z + 3.f }, m_CamConfig.DefaultLookAt };
        m_CameraSpots[2] = { { m_CamConfig.DefaultPos.x - 5.f, m_CamConfig.DefaultPos.y - 5.f, m_CamConfig.DefaultPos.z + 3.f }, m_CamConfig.DefaultLookAt };
    }

    return true;
}

// ==================== Scene Building ====================

void CharSelectScene::BuildScene()
{
    m_Scene = new Scene();
    m_Scene->SetViewportSize(m_ViewportW, m_ViewportH);

    // Lighting (map.json'dan okunabilir, simdilik varsayilan)
    std::string mapJsonPath = m_MapDir + "/map.json";
    std::ifstream mf(mapJsonPath);
    if (mf.is_open())
    {
        try
        {
            json j;
            mf >> j;

            if (j.contains("lighting"))
            {
                auto& lit = j["lighting"];
                if (lit.contains("ambient") && lit["ambient"].is_array() && lit["ambient"].size() >= 3)
                    m_Scene->SetAmbientColor({ lit["ambient"][0].get<float>(), lit["ambient"][1].get<float>(), lit["ambient"][2].get<float>() });
                if (lit.contains("directional"))
                {
                    auto& dir = lit["directional"];
                    if (dir.contains("direction") && dir["direction"].is_array() && dir["direction"].size() >= 3)
                        m_Scene->SetDirLightDir({ dir["direction"][0].get<float>(), dir["direction"][1].get<float>(), dir["direction"][2].get<float>() });
                    if (dir.contains("color") && dir["color"].is_array() && dir["color"].size() >= 3)
                        m_Scene->SetDirLightColor({ dir["color"][0].get<float>(), dir["color"][1].get<float>(), dir["color"][2].get<float>() });
                }
            }

            // Sky / Weather
            if (j.contains("weather"))
            {
                auto& sky = j["weather"];
                if (sky.contains("skyZenithColor") && sky["skyZenithColor"].is_array())
                    m_Scene->SetSkyZenithColor({ sky["skyZenithColor"][0].get<float>(), sky["skyZenithColor"][1].get<float>(), sky["skyZenithColor"][2].get<float>() });
                if (sky.contains("skyHorizonColor") && sky["skyHorizonColor"].is_array())
                    m_Scene->SetSkyHorizonColor({ sky["skyHorizonColor"][0].get<float>(), sky["skyHorizonColor"][1].get<float>(), sky["skyHorizonColor"][2].get<float>() });
                if (sky.contains("sunColor") && sky["sunColor"].is_array())
                    m_Scene->SetSunColor({ sky["sunColor"][0].get<float>(), sky["sunColor"][1].get<float>(), sky["sunColor"][2].get<float>() },
                                          sky.value("sunIntensity", 1.5f));
                m_Scene->SetSunSize(sky.value("sunSize", 0.05f));
                m_Scene->SetCloudDensity(sky.value("cloudDensity", 0.25f));
                m_Scene->SetCloudSpeed(sky.value("cloudSpeed", 0.01f));
                m_Scene->SetCloudScale(sky.value("cloudScale", 3.0f));
                if (sky.contains("cloudColor") && sky["cloudColor"].is_array())
                    m_Scene->SetCloudColor({ sky["cloudColor"][0].get<float>(), sky["cloudColor"][1].get<float>(), sky["cloudColor"][2].get<float>() });
                if (sky.contains("fogStart"))
                    m_Scene->SetFogStart(sky["fogStart"].get<float>());
                if (sky.contains("fogEnd"))
                    m_Scene->SetFogEnd(sky["fogEnd"].get<float>());
                if (sky.contains("fogColor") && sky["fogColor"].is_array())
                    m_Scene->SetFogColor({ sky["fogColor"][0].get<float>(), sky["fogColor"][1].get<float>(), sky["fogColor"][2].get<float>() });
            }

            // Terrain
            if (j.contains("terrain"))
            {
                auto& terr = j["terrain"];
                std::string hmFile = terr.value("heightmap", "");
                float hScale = terr.value("heightScale", 50.0f);
                float wScale = terr.value("worldScale", 1.0f);

                OutputDebugStringA(("[CharSelect] Loading map from: " + m_MapDir + "\n").c_str());

                if (!hmFile.empty())
                {
                    std::filesystem::path mapDirFs(m_MapDir);
                    std::wstring hmPath = (mapDirFs / hmFile).wstring();

                    OutputDebugStringA(("[CharSelect] Heightmap path: " + (mapDirFs / hmFile).string() + "\n").c_str());

                    if (!std::filesystem::exists(hmPath))
                    {
                        OutputDebugStringA("[CharSelect] ERROR: Heightmap file does not exist!\n");
                    }

                    m_Terrain = new Terrain();
                    if (m_Terrain->LoadFromHeightmap(hmPath, m_Renderer->GetDevice(), hScale, wScale))
                    {
                        m_TerrainEntity = new Entity("CharSelectTerrain");
                        auto* tf = m_TerrainEntity->AddComponent<TransformComponent>();

                        if (terr.contains("position") && terr["position"].is_array() && terr["position"].size() >= 3)
                        {
                            tf->Position = {
                                terr["position"][0].get<float>(),
                                terr["position"][1].get<float>(),
                                terr["position"][2].get<float>()
                            };
                        }

                        // Load terrain material and textures (matching MapManager behavior)
                        auto* terrainMaterial = new Material();
                        std::wstring terrainTexPath = (mapDirFs / terr.value("texture", "terrain_tex.png")).wstring();
                        terrainMaterial->LoadTexture(terrainTexPath, m_Renderer->GetDevice(), m_Renderer->GetContext());

                        if (terr.contains("roughnessMap"))
                        {
                            std::wstring path = (mapDirFs / terr["roughnessMap"].get<std::string>()).wstring();
                            terrainMaterial->LoadRoughnessMap(path, m_Renderer->GetDevice(), m_Renderer->GetContext());
                        }
                        if (terr.contains("colormap"))
                        {
                            std::wstring path = (mapDirFs / terr["colormap"].get<std::string>()).wstring();
                            terrainMaterial->LoadColormapTexture(path, m_Renderer->GetDevice(), m_Renderer->GetContext());
                        }
                        if (terr.contains("splatmap"))
                        {
                            std::wstring path = (mapDirFs / terr["splatmap"].get<std::string>()).wstring();
                            terrainMaterial->LoadSplatmap(path, m_Renderer->GetDevice(), m_Renderer->GetContext());
                        }
                        if (terr.contains("displacementMap"))
                        {
                            std::wstring path = (mapDirFs / terr["displacementMap"].get<std::string>()).wstring();
                            terrainMaterial->LoadDisplacementMap(path, m_Renderer->GetDevice(), m_Renderer->GetContext());
                        }
                        LoadTerrainLayerTextures(terr, mapDirFs, m_Terrain,
                                                  m_Renderer->GetDevice(), m_Renderer->GetContext());

                        auto* rc = m_TerrainEntity->AddComponent<RenderComponent>();
                        rc->SetTerrain(m_Terrain);
                        rc->SetMaterial(terrainMaterial);
                        m_Scene->AddEntity(m_TerrainEntity);

                        OutputDebugStringA("[CharSelect] Terrain yuklendi (material + textures).\n");
                    }
                    else
                    {
                        delete m_Terrain;
                        m_Terrain = nullptr;
                        OutputDebugStringA("[CharSelect] ERROR: Heightmap yuklenemedi!\n");
                    }
                }
                else
                {
                    OutputDebugStringA("[CharSelect] ERROR: No heightmap specified in map.json!\n");
                }
            }
            else
            {
                OutputDebugStringA("[CharSelect] ERROR: No terrain section in map.json!\n");
            }
        }
        catch (const std::exception& e)
        {
            OutputDebugStringA(("[CharSelect] map.json parse hatasi: " + std::string(e.what()) + "\n").c_str());
        }
    }

    // Camera entity
    m_CameraEntity = new Entity("CharSelectCamera");
    auto* camTf = m_CameraEntity->AddComponent<TransformComponent>();
    camTf->Position = m_CamConfig.DefaultPos;

    m_Camera = m_CameraEntity->AddComponent<CameraComponent>();
    m_Camera->SetProjection((float)m_ViewportW, (float)m_ViewportH);
    m_Camera->UseOrbitLookAt = true;
    m_Camera->OrbitCenter = m_CamConfig.DefaultLookAt;

    m_Scene->AddEntity(m_CameraEntity);
    m_Scene->SetMainCamera(m_Camera);

    // CharSelect sahnesi icin view distance'i artir (varsayilan 100 yetersiz)
    m_Scene->SetViewDistance(500.0f);

    // Vegetation yukleme
    LoadVegetation();
}

// ==================== Vegetation ====================

void CharSelectScene::LoadVegetation()
{
    if (!m_Renderer || !m_Scene) return;

    std::filesystem::path mapDirFs(m_MapDir);
    auto vegFile = mapDirFs / "vegetation.json";
    if (!std::filesystem::exists(vegFile))
    {
        OutputDebugStringA("[CharSelect] vegetation.json bulunamadi, vegetation yuklenmeyecek.\n");
        return;
    }

    std::ifstream ifs(vegFile);
    if (!ifs.is_open()) return;

    try
    {
        json vegData;
        ifs >> vegData;
        ifs.close();

        if (!vegData.contains("placements"))
            return;

        std::filesystem::path objDir = std::filesystem::path(m_AssetsPath) / "Objects";
        std::unordered_map<std::string, Model*> modelCache;
        int count = 0;

        for (auto& p : vegData["placements"])
        {
            std::string modelRel = p.value("model", "");
            if (modelRel.empty()) continue;

            auto modelPath = (objDir / modelRel).string();
            Model* model = nullptr;
            auto foundModel = modelCache.find(modelPath);
            if (foundModel != modelCache.end())
            {
                model = foundModel->second;
            }
            else
            {
                auto* loadedModel = new Model();
                if (!loadedModel->LoadFromFile(modelPath, m_Renderer->GetDevice(), true))
                {
                    delete loadedModel;
                    continue;
                }

                model = loadedModel;
                modelCache.emplace(modelPath, model);
                m_VegetationModels.push_back(model);
            }

            std::string entName = "CharSelectVeg_" + std::to_string(count);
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
            rc->SetNoCull(ShouldForceVegetationNoCull(p.value("type", "")));

            m_Scene->AddEntity(entity);
            m_VegetationEntities.push_back(entity);
            count++;
        }

        OutputDebugStringA(("[CharSelect] " + std::to_string(count) +
            " vegetation objesi yuklendi.\n").c_str());
    }
    catch (const std::exception& e)
    {
        OutputDebugStringA(("[CharSelect] vegetation.json parse hatasi: " +
            std::string(e.what()) + "\n").c_str());
    }
}

// ==================== Preview Models ====================

void CharSelectScene::SpawnPreviewModels()
{
    if (!m_Renderer || !m_Scene) return;

    // Onceki slot entity'lerini temizle
    ClearSlotEntities();

    std::string modelFolder = "hunter";
    std::string modelPath = ResolveCharacterBaseFilePath(m_AssetsPath, modelFolder, "T-Pose.fbx");
    std::string idlePath  = ResolveCharacterBaseFilePath(m_AssetsPath, modelFolder, "Idle.fbx");

    for (int i = 0; i < (int)m_Slots.size(); i++)
    {
        auto& slot = m_Slots[i];

        auto* model = new Model();
        if (!model->LoadFromFile(modelPath, m_Renderer->GetDevice()))
        {
            delete model;
            OutputDebugStringA(("[CharSelect] Preview model yuklenemedi slot " + std::to_string(i) + ": " + modelPath + "\n").c_str());
            continue;
        }

        model->LoadAnimFromFile(idlePath, "idle");
        model->SetActiveClip("idle");

        slot.SlotModel = model;

        std::string entName = "PreviewSlot_" + std::to_string(i);
        slot.SlotEntity = new Entity(entName);

        auto* tf = slot.SlotEntity->AddComponent<TransformComponent>();
        tf->Position = slot.Position;
        tf->Rotation = { 0.0f, slot.Rotation, 0.0f };
        tf->Scale    = { slot.Scale, slot.Scale, slot.Scale };

        auto* rc = slot.SlotEntity->AddComponent<RenderComponent>();
        rc->SetModel(model);

        m_Scene->AddEntity(slot.SlotEntity);

        OutputDebugStringA(("[CharSelect] Preview hunter slot " + std::to_string(i) +
            " pos=(" + std::to_string(slot.Position.x) + "," +
            std::to_string(slot.Position.y) + "," +
            std::to_string(slot.Position.z) + ") rot=" + std::to_string(slot.Rotation) + "\n").c_str());
    }
}

// ==================== Character Slot Management ====================

void CharSelectScene::SetCharacters(const std::vector<CharacterInfo>& characters)
{
    ClearSlotEntities();

    int count = (int)characters.size();
    if (count > (int)m_Slots.size()) count = (int)m_Slots.size();

    for (int i = 0; i < count; i++)
        SpawnCharacterAtSlot(i, characters[i]);
}

void CharSelectScene::SpawnCharacterAtSlot(int slotIndex, const CharacterInfo& info)
{
    if (slotIndex < 0 || slotIndex >= (int)m_Slots.size()) return;
    if (!m_Renderer || !m_Scene) return;

    auto& slot = m_Slots[slotIndex];

    // Model yolu belirle
    std::string modelFolder;
    switch (info.charClass)
    {
    case CharacterClass::Warrior: modelFolder = "warrior"; break;
    case CharacterClass::Hunter:  modelFolder = "hunter"; break;
    case CharacterClass::Priest:  modelFolder = "priest"; break;
    case CharacterClass::Mage:    modelFolder = "mage"; break;
    default:                      modelFolder = "hunter"; break;
    }

    std::string modelPath = ResolveCharacterBaseFilePath(m_AssetsPath, modelFolder, "T-Pose.fbx");
    std::string idlePath  = ResolveCharacterBaseFilePath(m_AssetsPath, modelFolder, "Idle.fbx");

    auto* model = new Model();
    if (!model->LoadFromFile(modelPath, m_Renderer->GetDevice()))
    {
        delete model;
        OutputDebugStringA(("[CharSelect] Slot model yuklenemedi: " + modelPath + "\n").c_str());
        return;
    }

    model->LoadAnimFromFile(idlePath, "idle");
    model->SetActiveClip("idle");

    slot.SlotModel = model;

    // Entity olustur
    std::string entName = "CharSlot_" + std::to_string(slotIndex);
    slot.SlotEntity = new Entity(entName);

    auto* tf = slot.SlotEntity->AddComponent<TransformComponent>();
    tf->Position = slot.Position;
    tf->Rotation = { 0.0f, slot.Rotation, 0.0f };
    tf->Scale    = { slot.Scale, slot.Scale, slot.Scale };

    auto* rc = slot.SlotEntity->AddComponent<RenderComponent>();
    rc->SetModel(model);

    m_Scene->AddEntity(slot.SlotEntity);
}

void CharSelectScene::ClearSlotEntities()
{
    for (auto& slot : m_Slots)
    {
        if (slot.SlotEntity && m_Scene)
            m_Scene->RemoveEntity(slot.SlotEntity);

        delete slot.SlotModel;
        slot.SlotModel  = nullptr;
        slot.SlotEntity = nullptr;
    }
}

// ==================== Update ====================

void CharSelectScene::Update(float deltaTime)
{
    if (!m_Scene || !m_Camera || !m_CameraEntity) return;

    m_TotalTime += deltaTime;

    // Kamera smooth lerp
    float lerpFactor = 1.0f - expf(-m_CamConfig.LerpSpeed * deltaTime);

    m_CamCurrentPos.x += (m_CamTargetPos.x - m_CamCurrentPos.x) * lerpFactor;
    m_CamCurrentPos.y += (m_CamTargetPos.y - m_CamCurrentPos.y) * lerpFactor;
    m_CamCurrentPos.z += (m_CamTargetPos.z - m_CamCurrentPos.z) * lerpFactor;

    m_CamCurrentLookAt.x += (m_CamTargetLookAt.x - m_CamCurrentLookAt.x) * lerpFactor;
    m_CamCurrentLookAt.y += (m_CamTargetLookAt.y - m_CamCurrentLookAt.y) * lerpFactor;
    m_CamCurrentLookAt.z += (m_CamTargetLookAt.z - m_CamCurrentLookAt.z) * lerpFactor;

    auto* camTf = m_CameraEntity->GetComponent<TransformComponent>();
    if (camTf)
        camTf->Position = m_CamCurrentPos;

    m_Camera->OrbitCenter = m_CamCurrentLookAt;

    // Rotate ALL characters to always face camera (Y-axis only, direct set)
    // Apply subtle scale boost based on hoverAmount
    for (auto& slot : m_Slots)
    {
        if (slot.SlotEntity)
        {
            auto* tf = slot.SlotEntity->GetComponent<TransformComponent>();
            if (tf)
            {
                float toX = m_CamCurrentPos.x - slot.Position.x;
                float toZ = m_CamCurrentPos.z - slot.Position.z;
                float targetYaw = atan2f(toX, toZ);
                tf->Rotation.y = targetYaw;

                // Scale boost: base scale * (1 + boost * hoverAmount)
                float scaleMultiplier = 1.0f + m_HoverSettings.MaxScaleBoost * slot.HoverAmount;
                float s = slot.Scale * scaleMultiplier;
                tf->Scale = { s, s, s };
            }

            // Push hover params to RenderComponent
            auto* rc = slot.SlotEntity->GetComponent<RenderComponent>();
            if (rc)
            {
                rc->SetHoverAmount(slot.HoverAmount * m_HoverSettings.EffectIntensity);
                rc->SetHoverColor(m_HoverSettings.HighlightColor.x,
                                  m_HoverSettings.HighlightColor.y,
                                  m_HoverSettings.HighlightColor.z);
                rc->SetHoverTime(m_TotalTime);
            }
        }
    }

    // Animasyonlari guncelle
    for (auto& slot : m_Slots)
    {
        if (slot.SlotModel)
            slot.SlotModel->UpdateAnimation(deltaTime, m_Renderer->GetContext());
    }

    m_Scene->Update(deltaTime);
}

// ==================== Hover Detection ====================

void CharSelectScene::UpdateHover(int mouseX, int mouseY, float deltaTime)
{
    // Ray cast to find closest slot under cursor
    int hitSlot = HitTestSlot(mouseX, mouseY);
    m_HoveredSlot = hitSlot;

    // Smooth lerp hoverAmount for all slots
    float speed = m_HoverSettings.LerpSpeed;
    for (int i = 0; i < (int)m_Slots.size(); i++)
    {
        float target = (i == m_HoveredSlot) ? 1.0f : 0.0f;
        float& current = m_Slots[i].HoverAmount;

        // Smooth interpolation: current = lerp(current, target, 1 - exp(-speed * dt))
        float factor = 1.0f - expf(-speed * deltaTime);
        current += (target - current) * factor;

        // Snap to target when very close (avoid lingering micro-values)
        if (fabsf(current - target) < 0.005f)
            current = target;

        // Sync selection circle state
        if (i < (int)m_SelectionCircles.size())
        {
            m_SelectionCircles[i].SetIntensity(current);
            m_SelectionCircles[i].SetWorldPosition(m_Slots[i].Position);
            m_SelectionCircles[i].Update(deltaTime);
        }
    }
}

void CharSelectScene::Draw()
{
    if (!m_Scene || !m_Camera || !m_Renderer) return;

    XMMATRIX view = m_Camera->GetView();
    XMMATRIX proj = m_Camera->GetProjection();
    m_Scene->Draw(*m_Renderer, view, proj);

    // Draw hover overlay effects (ground circle + light beam) via D2D
    DrawHoverEffects();
}

// ==================== Hover Visual Effects (D2D Overlay) ====================

// Project 3D world point to 2D screen coordinates
static XMFLOAT2 WorldToScreen2D(const XMFLOAT3& worldPos,
                                 const XMMATRIX& viewProj,
                                 int vpW, int vpH)
{
    XMVECTOR pos = XMLoadFloat3(&worldPos);
    XMVECTOR projected = XMVector3TransformCoord(pos, viewProj);
    XMFLOAT3 ndc;
    XMStoreFloat3(&ndc, projected);
    return {
        (ndc.x * 0.5f + 0.5f) * (float)vpW,
        (-ndc.y * 0.5f + 0.5f) * (float)vpH
    };
}

void CharSelectScene::DrawHoverEffects()
{
    if (!m_Renderer || !m_Camera) return;

    XMMATRIX view = m_Camera->GetView();
    XMMATRIX proj = m_Camera->GetProjection();
    XMMATRIX viewProj = view * proj;

    bool anyHover = false;
    for (auto& slot : m_Slots)
    {
        if (slot.HoverAmount > 0.01f)
        {
            anyHover = true;
            break;
        }
    }
    if (!anyHover) return;

    m_Renderer->BeginUI();

    for (auto& slot : m_Slots)
    {
        float h = slot.HoverAmount;
        if (h < 0.01f) continue;
        if (!slot.SlotEntity) continue;

        float cr = m_HoverSettings.HighlightColor.x;
        float cg = m_HoverSettings.HighlightColor.y;
        float cb = m_HoverSettings.HighlightColor.z;

        // --- GROUND CIRCLE (delegated to reusable SelectionCircle) ---
        // (drawn in batch after beam, below this loop)

        // --- VOLUMETRIC LIGHT BEAM (wide cone from above) ---
        if (m_HoverSettings.EnableBeam)
        {
            XMFLOAT3 beamBottom3D = {
                slot.Position.x,
                slot.Position.y + 0.5f,
                slot.Position.z
            };
            XMFLOAT3 beamTop3D = {
                slot.Position.x,
                slot.Position.y + m_HoverSettings.BeamHeight,
                slot.Position.z
            };

            XMFLOAT2 screenBottom = WorldToScreen2D(beamBottom3D, viewProj, m_ViewportW, m_ViewportH);
            XMFLOAT2 screenTop = WorldToScreen2D(beamTop3D, viewProj, m_ViewportW, m_ViewportH);

            float beamScreenH = sqrtf(
                (screenTop.x - screenBottom.x) * (screenTop.x - screenBottom.x) +
                (screenTop.y - screenBottom.y) * (screenTop.y - screenBottom.y));

            if (beamScreenH > 5.0f && beamScreenH < 1000.0f)
            {
                float pulse = 0.75f + 0.25f * sinf(m_TotalTime * m_HoverSettings.BeamPulseSpeed);

                // Screen-space proportional widths — consistent regardless of screen position
                float topR = m_HoverSettings.BeamTopRadius;
                float botR = m_HoverSettings.BeamBottomRadius;
                float topScreenW = beamScreenH * (2.0f * topR / m_HoverSettings.BeamHeight);
                float botScreenW = beamScreenH * (2.0f * botR / m_HoverSettings.BeamHeight);

                // Beam direction in screen space
                float bdx = screenTop.x - screenBottom.x;
                float bdy = screenTop.y - screenBottom.y;
                float blen = sqrtf(bdx * bdx + bdy * bdy);

                if (blen > 0.001f)
                {
                    float perpX = -bdy / blen;
                    float perpY = bdx / blen;

                    // Wide vertical strips forming the cone body (overlapping for smooth fill)
                    int strips = m_HoverSettings.BeamSliceCount;
                    float baseAlpha = h * 0.065f * pulse;

                    for (int s = 0; s < strips; s++)
                    {
                        float t = (float)s / (float)(strips - 1);
                        float normalized = t - 0.5f;

                        // Gaussian edge falloff (wider bell for smoother blend)
                        float edgeFade = expf(-5.0f * normalized * normalized);

                        // Per-strip shimmer
                        float shimmer = 1.0f - m_HoverSettings.BeamShimmerAmp +
                            m_HoverSettings.BeamShimmerAmp *
                            sinf(m_TotalTime * m_HoverSettings.BeamShimmerSpeed + (float)s * 0.5f);

                        float stripAlpha = baseAlpha * edgeFade * shimmer;
                        if (stripAlpha < 0.002f) continue;

                        float offsetTop = normalized * topScreenW;
                        float offsetBot = normalized * botScreenW;

                        // Wide thickness so strips overlap for continuous fill
                        float thickness = 20.0f * edgeFade + 3.0f;

                        float wb = edgeFade * 0.3f;
                        float lr = cr + (1.0f - cr) * wb;
                        float lg = cg + (1.0f - cg) * wb;
                        float lb = cb + (1.0f - cb) * wb;

                        m_Renderer->DrawLineUI(
                            screenBottom.x + perpX * offsetBot,
                            screenBottom.y + perpY * offsetBot,
                            screenTop.x + perpX * offsetTop,
                            screenTop.y + perpY * offsetTop,
                            lr, lg, lb, stripAlpha, thickness);
                    }

                    // Soft central core (subtle, not sharp)
                    float coreAlpha = h * 0.08f * pulse;
                    m_Renderer->DrawLineUI(
                        screenBottom.x, screenBottom.y,
                        screenTop.x, screenTop.y,
                        1.0f, 1.0f, 0.9f, coreAlpha, 7.0f);
                }

                // Horizontal glow ellipses at several heights for volumetric feel
                float beamTopY = beamTop3D.y;
                float beamBotY = beamBottom3D.y;
                for (int e = 0; e < 8; e++)
                {
                    float et = (float)e / 7.0f;
                    float sliceY = beamTopY + (beamBotY - beamTopY) * et;
                    float sliceR = topR + (botR - topR) * et;

                    XMFLOAT3 sc = { slot.Position.x, sliceY, slot.Position.z };
                    XMFLOAT2 sc2d = WorldToScreen2D(sc, viewProj, m_ViewportW, m_ViewportH);

                    // Proportional radius — matches beam strip widths
                    float sliceScreenR = beamScreenH * (sliceR / m_HoverSettings.BeamHeight);
                    if (sliceScreenR < 2.0f) continue;

                    // Vertical fade: dim at top & bottom, peak in upper-middle
                    float vFade;
                    if (et < 0.2f) vFade = et / 0.2f;
                    else if (et > 0.8f) vFade = (1.0f - et) / 0.2f;
                    else vFade = 1.0f;

                    float sliceAlpha = h * 0.04f * pulse * vFade;
                    m_Renderer->DrawFilledEllipseUI(sc2d.x, sc2d.y,
                        sliceScreenR, sliceScreenR * 0.25f,
                        cr, cg, cb, sliceAlpha);
                }

                // Floating particles inside the beam (subtle)
                int particleCount = 8;
                for (int p = 0; p < particleCount; p++)
                {
                    float phase = (float)p * 2.31f;
                    float particleT = fmodf(m_TotalTime * 0.3f + phase * 0.37f, 1.0f);
                    float py = beamTopY + (beamBotY - beamTopY) * particleT;
                    float pLocalR = topR + (botR - topR) * particleT;
                    float px = slot.Position.x + sinf(m_TotalTime * 1.5f + phase) * pLocalR * 0.5f;
                    float pz = slot.Position.z + cosf(m_TotalTime * 1.3f + phase * 1.7f) * pLocalR * 0.5f;

                    XMFLOAT2 pp = WorldToScreen2D({ px, py, pz }, viewProj, m_ViewportW, m_ViewportH);
                    float pAlpha = h * 0.12f * pulse * sinf(particleT * 3.14159f);
                    float pSize = 2.0f + sinf(m_TotalTime * 3.0f + phase) * 1.0f;
                    if (pAlpha > 0.005f)
                        m_Renderer->DrawFilledEllipseUI(pp.x, pp.y, pSize, pSize,
                            1.0f, 1.0f, 0.9f, pAlpha);
                }
            }
        }
    }

    m_Renderer->EndUI();

    // Draw ground selection circles via reusable component (batched)
    if (m_HoverSettings.EnableCircle && !m_SelectionCircles.empty())
    {
        XMMATRIX viewProj2 = m_Camera->GetView() * m_Camera->GetProjection();
        SelectionCircle::DrawBatch(m_Renderer, viewProj2,
            m_SelectionCircles.data(), (int)m_SelectionCircles.size());
    }
}

// ==================== Camera Control ====================

void CharSelectScene::FocusOnSlot(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= (int)m_Slots.size()) return;

    const auto& slot = m_Slots[slotIndex];

    // Look at character chest level (slot position + height offset)
    XMFLOAT3 slotCenter = {
        slot.Position.x,
        slot.Position.y + m_CamConfig.FocusHeight * 0.6f,
        slot.Position.z
    };
    m_CamTargetLookAt = slotCenter;

    // Compute direction from slot back toward default camera (zoom-only: no side rotation)
    float dx = m_CamConfig.DefaultPos.x - slotCenter.x;
    float dy = m_CamConfig.DefaultPos.y - slotCenter.y;
    float dz = m_CamConfig.DefaultPos.z - slotCenter.z;
    float len = sqrtf(dx * dx + dy * dy + dz * dz);
    if (len > 0.001f) { dx /= len; dy /= len; dz /= len; }
    else { dx = 0.0f; dy = 0.0f; dz = -1.0f; }

    // Place camera at fixed distance — far enough to show full character body
    float focusDist = m_CamConfig.FocusDistance * 2.0f;
    if (focusDist < 7.0f) focusDist = 7.0f;
    if (focusDist > 10.0f) focusDist = 10.0f;
    m_CamTargetPos = {
        slotCenter.x + dx * focusDist,
        slotCenter.y + dy * focusDist + 0.5f,
        slotCenter.z + dz * focusDist
    };

    m_Focusing  = true;
    m_FocusSlot = slotIndex;
}

void CharSelectScene::ResetCamera()
{
    m_CamTargetPos    = m_CamConfig.DefaultPos;
    m_CamTargetLookAt = m_CamConfig.DefaultLookAt;

    // No need to restore rotations — characters always face camera in Update()

    m_Focusing  = false;
    m_FocusSlot = -1;
}

void CharSelectScene::FocusOnCameraSpot(int spotIndex)
{
    if (spotIndex < 0 || spotIndex >= (int)m_CameraSpots.size()) return;

    const auto& spot = m_CameraSpots[spotIndex];
    m_CamTargetPos    = spot.Position;
    m_CamTargetLookAt = spot.LookAt;
    m_Focusing  = true;
    m_FocusSlot = -1;
}

// ==================== Hit Test ====================

int CharSelectScene::HitTestSlot(int mouseX, int mouseY) const
{
    if (!m_Camera || !m_CameraEntity) return -1;

    // NDC'ye cevir
    float ndcX = (2.0f * mouseX / m_ViewportW) - 1.0f;
    float ndcY = 1.0f - (2.0f * mouseY / m_ViewportH);

    XMMATRIX view = m_Camera->GetView();
    XMMATRIX proj = m_Camera->GetProjection();
    XMMATRIX invVP = XMMatrixInverse(nullptr, view * proj);

    XMVECTOR nearPt = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invVP);
    XMVECTOR farPt  = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invVP);
    XMVECTOR rayDir = XMVector3Normalize(farPt - nearPt);

    float bestDist = FLT_MAX;
    int   bestSlot = -1;

    for (int i = 0; i < (int)m_Slots.size(); i++)
    {
        const auto& slot = m_Slots[i];
        if (!slot.SlotEntity) continue;

        // Basit kure testi (slot pozisyonu etrafinda yaklasik 1.5 birimlik yari cap)
        XMVECTOR center = XMLoadFloat3(&slot.Position);
        center = XMVectorSetY(center, XMVectorGetY(center) + 1.0f); // merkezi biraz yukari

        XMVECTOR oc = nearPt - center;
        float radius = 1.5f;

        float a = XMVectorGetX(XMVector3Dot(rayDir, rayDir));
        float b = 2.0f * XMVectorGetX(XMVector3Dot(oc, rayDir));
        float c = XMVectorGetX(XMVector3Dot(oc, oc)) - radius * radius;
        float disc = b * b - 4 * a * c;

        if (disc >= 0.0f)
        {
            float t = (-b - sqrtf(disc)) / (2.0f * a);
            if (t > 0.0f && t < bestDist)
            {
                bestDist = t;
                bestSlot = i;
            }
        }
    }

    return bestSlot;
}

// ==================== Admin Mode ====================

void CharSelectScene::AdminMoveSlot(int slotIndex, const XMFLOAT3& newPos)
{
    if (slotIndex < 0 || slotIndex >= (int)m_Slots.size()) return;

    m_Slots[slotIndex].Position = newPos;

    if (m_Slots[slotIndex].SlotEntity)
    {
        auto* tf = m_Slots[slotIndex].SlotEntity->GetComponent<TransformComponent>();
        if (tf) tf->Position = newPos;
    }
}

void CharSelectScene::AdminSaveSlots()
{
    std::string path = m_MapDir + "/charSlots.json";

    json j;
    json slotsArr = json::array();
    for (auto& slot : m_Slots)
    {
        json s;
        s["index"]    = slot.Index;
        s["position"] = { slot.Position.x, slot.Position.y, slot.Position.z };
        s["rotation"] = slot.Rotation;
        s["scale"]    = slot.Scale;
        slotsArr.push_back(s);
    }
    j["slots"] = slotsArr;

    json dc;
    dc["position"] = { m_CamConfig.DefaultPos.x, m_CamConfig.DefaultPos.y, m_CamConfig.DefaultPos.z };
    dc["lookAt"]   = { m_CamConfig.DefaultLookAt.x, m_CamConfig.DefaultLookAt.y, m_CamConfig.DefaultLookAt.z };
    j["defaultCamera"] = dc;

    json fc;
    fc["distance"]  = m_CamConfig.FocusDistance;
    fc["height"]    = m_CamConfig.FocusHeight;
    fc["lerpSpeed"] = m_CamConfig.LerpSpeed;
    j["focusCamera"] = fc;

    // Kamera noktalari
    json camSpotsArr = json::array();
    for (auto& spot : m_CameraSpots)
    {
        json cs;
        cs["position"] = { spot.Position.x, spot.Position.y, spot.Position.z };
        cs["lookAt"]   = { spot.LookAt.x,   spot.LookAt.y,   spot.LookAt.z };
        camSpotsArr.push_back(cs);
    }
    j["cameraSpots"] = camSpotsArr;

    std::ofstream out(path);
    if (out.is_open())
    {
        out << j.dump(2);
        OutputDebugStringA("[CharSelect] charSlots.json kaydedildi.\n");
    }
}

void CharSelectScene::DrawAdminUI(DX11Renderer* renderer, UISystem* ui)
{
    if (!m_AdminMode || !renderer || !ui) return;

    Input::UpdateMouseDelta(Input::OwnerWindow);
    int mx = Input::MouseScreenX;
    int my = Input::MouseScreenY;

    // Baslik
    renderer->DrawFilledRectUI(10.0f, 10.0f, 280.0f, 30.0f, 0.1f, 0.05f, 0.02f, 0.85f);
    ui->DrawTextElement(L"[CharSelect Admin]", 18.0f, 14.0f, 18.0f, 1.0f, 0.8f, 0.2f);

    // Tab butonlari
    float tabY = 48.0f;
    float tabW = 135.0f;
    float tabH = 28.0f;

    // Tab 0: Slots
    {
        bool sel = (m_AdminTab == 0);
        renderer->DrawFilledRectUI(10.0f, tabY, tabW, tabH,
            sel ? 0.15f : 0.06f, sel ? 0.12f : 0.05f, sel ? 0.04f : 0.03f, 0.9f);
        renderer->DrawRectUI(10.0f, tabY, tabW, tabH,
            sel ? 0.9f : 0.4f, sel ? 0.7f : 0.3f, sel ? 0.1f : 0.1f, 0.8f);
        ui->DrawTextElement(L"Slotlar", 30.0f, tabY + 5.0f, 15.0f,
            sel ? 0.95f : 0.6f, sel ? 0.85f : 0.5f, sel ? 0.3f : 0.3f);

        if (Input::MouseLButtonJustPressed &&
            mx >= 10 && mx < (int)(10 + tabW) && my >= (int)tabY && my < (int)(tabY + tabH))
            m_AdminTab = 0;
    }

    // Tab 1: Camera Spots
    {
        bool sel = (m_AdminTab == 1);
        float tx = 10.0f + tabW + 5.0f;
        renderer->DrawFilledRectUI(tx, tabY, tabW, tabH,
            sel ? 0.15f : 0.06f, sel ? 0.12f : 0.05f, sel ? 0.04f : 0.03f, 0.9f);
        renderer->DrawRectUI(tx, tabY, tabW, tabH,
            sel ? 0.9f : 0.4f, sel ? 0.7f : 0.3f, sel ? 0.1f : 0.1f, 0.8f);
        ui->DrawTextElement(L"Kamera", tx + 30.0f, tabY + 5.0f, 15.0f,
            sel ? 0.95f : 0.6f, sel ? 0.85f : 0.5f, sel ? 0.3f : 0.3f);

        if (Input::MouseLButtonJustPressed &&
            mx >= (int)tx && mx < (int)(tx + tabW) && my >= (int)tabY && my < (int)(tabY + tabH))
            m_AdminTab = 1;
    }

    // TAB tuşu ile tab değiştir
    if (Input::TabJustPressed)
        m_AdminTab = (m_AdminTab == 0) ? 1 : 0;

    // Aktif tab altçizgisi
    {
        float activeX = (m_AdminTab == 0) ? 10.0f : (10.0f + tabW + 5.0f);
        renderer->DrawFilledRectUI(activeX, tabY + tabH - 2.0f, tabW, 2.0f, 0.9f, 0.7f, 0.1f, 1.0f);
    }
    // TAB kısayol ipucu
    ui->DrawTextElement(L"[TAB]", 10.0f + 2 * tabW + 12.0f, tabY + 7.0f, 10.0f, 0.5f, 0.5f, 0.4f);

    float y = tabY + tabH + 12.0f;

    // ===== Tab 0: Slot Duzenleme =====
    if (m_AdminTab == 0)
    {
        for (int i = 0; i < (int)m_Slots.size(); i++)
        {
            auto& slot = m_Slots[i];
            bool selected = (i == m_AdminSelectedSlot);

            float bgA = selected ? 0.6f : 0.3f;
            renderer->DrawFilledRectUI(10.0f, y, 280.0f, 78.0f, 0.06f, 0.06f, 0.08f, bgA);

            if (selected)
                renderer->DrawRectUI(10.0f, y, 280.0f, 78.0f, 0.9f, 0.7f, 0.1f, 0.9f);

            std::wstring label = L"Slot " + std::to_wstring(i) + L":";
            ui->DrawTextElement(label, 18.0f, y + 6.0f, 16.0f, 0.9f, 0.85f, 0.5f);

            wchar_t posStr[128];
            swprintf_s(posStr, L"  Pos: %.1f, %.1f, %.1f",
                       slot.Position.x, slot.Position.y, slot.Position.z);
            ui->DrawTextElement(posStr, 18.0f, y + 28.0f, 13.0f, 0.7f, 0.7f, 0.7f);

            wchar_t rotScaleStr[128];
            swprintf_s(rotScaleStr, L"  Rot: %.1f   Scale: %.3f",
                       slot.Rotation, slot.Scale);
            ui->DrawTextElement(rotScaleStr, 18.0f, y + 46.0f, 13.0f, 0.6f, 0.7f, 0.6f);

            if (Input::MouseLButtonJustPressed &&
                mx >= 10 && mx < 290 && my >= (int)y && my < (int)(y + 78))
            {
                m_AdminSelectedSlot = i;
            }

            y += 86.0f;
        }

        if (m_AdminSelectedSlot >= 0 && m_AdminSelectedSlot < (int)m_Slots.size())
        {
            auto& slot = m_Slots[m_AdminSelectedSlot];
            float moveSpeed = 0.2f;
            bool shiftDown = Input::IsKeyDown(VK_SHIFT);

            if (!shiftDown)
            {
                ui->DrawTextElement(L"Arrow Keys: Move XZ", 18.0f, y + 4.0f, 13.0f, 0.5f, 0.8f, 0.5f);
                ui->DrawTextElement(L"PgUp/PgDn: Move Y", 18.0f, y + 20.0f, 13.0f, 0.5f, 0.8f, 0.5f);
                ui->DrawTextElement(L"SHIFT+Left/Right: Rotation", 18.0f, y + 36.0f, 13.0f, 0.5f, 0.7f, 0.8f);
                ui->DrawTextElement(L"SHIFT+Up/Down: Scale", 18.0f, y + 52.0f, 13.0f, 0.5f, 0.7f, 0.8f);

                if (Input::IsKeyDown(VK_LEFT))   slot.Position.x -= moveSpeed;
                if (Input::IsKeyDown(VK_RIGHT))  slot.Position.x += moveSpeed;
                if (Input::IsKeyDown(VK_UP))     slot.Position.z += moveSpeed;
                if (Input::IsKeyDown(VK_DOWN))   slot.Position.z -= moveSpeed;
                if (Input::IsKeyDown(VK_PRIOR))  slot.Position.y += moveSpeed;
                if (Input::IsKeyDown(VK_NEXT))   slot.Position.y -= moveSpeed;
            }
            else
            {
                ui->DrawTextElement(L"SHIFT+Left/Right: Rotation", 18.0f, y + 4.0f, 13.0f, 0.5f, 0.7f, 0.8f);
                ui->DrawTextElement(L"SHIFT+Up/Down: Scale", 18.0f, y + 20.0f, 13.0f, 0.5f, 0.7f, 0.8f);
                ui->DrawTextElement(L"Arrow Keys: Move XZ", 18.0f, y + 36.0f, 13.0f, 0.5f, 0.8f, 0.5f);

                if (Input::IsKeyDown(VK_LEFT))   slot.Rotation -= 2.0f;
                if (Input::IsKeyDown(VK_RIGHT))  slot.Rotation += 2.0f;
                if (Input::IsKeyDown(VK_UP))     slot.Scale += 0.001f;
                if (Input::IsKeyDown(VK_DOWN))   slot.Scale = (std::max)(0.001f, slot.Scale - 0.001f);
            }

            if (slot.SlotEntity)
            {
                auto* tf = slot.SlotEntity->GetComponent<TransformComponent>();
                if (tf)
                {
                    tf->Position = slot.Position;
                    tf->Rotation = { 0.0f, slot.Rotation, 0.0f };
                    tf->Scale    = { slot.Scale, slot.Scale, slot.Scale };
                }
            }

            y += 70.0f;
        }
    }
    // ===== Tab 1: Kamera Noktalari =====
    else if (m_AdminTab == 1)
    {
        const wchar_t* spotNames[] = { L"Genel Bakis", L"Karakter Olusturma", L"Yedek" };

        for (int i = 0; i < (int)m_CameraSpots.size(); i++)
        {
            auto& spot = m_CameraSpots[i];
            bool selected = (i == m_AdminSelectedCamSpot);

            float bgA = selected ? 0.6f : 0.3f;
            renderer->DrawFilledRectUI(10.0f, y, 280.0f, 80.0f, 0.06f, 0.06f, 0.08f, bgA);

            if (selected)
                renderer->DrawRectUI(10.0f, y, 280.0f, 80.0f, 0.2f, 0.6f, 0.9f, 0.9f);

            const wchar_t* name = (i < 3) ? spotNames[i] : L"Spot";
            std::wstring label = L"Cam " + std::to_wstring(i) + L": " + name;
            ui->DrawTextElement(label, 18.0f, y + 6.0f, 15.0f, 0.5f, 0.8f, 0.95f);

            wchar_t posStr[128];
            swprintf_s(posStr, L"  Pos: %.1f, %.1f, %.1f",
                       spot.Position.x, spot.Position.y, spot.Position.z);
            ui->DrawTextElement(posStr, 18.0f, y + 28.0f, 13.0f, 0.7f, 0.7f, 0.7f);

            wchar_t lookStr[128];
            swprintf_s(lookStr, L"  Look: %.1f, %.1f, %.1f",
                       spot.LookAt.x, spot.LookAt.y, spot.LookAt.z);
            ui->DrawTextElement(lookStr, 18.0f, y + 46.0f, 13.0f, 0.6f, 0.7f, 0.6f);

            if (Input::MouseLButtonJustPressed &&
                mx >= 10 && mx < 290 && my >= (int)y && my < (int)(y + 80))
            {
                m_AdminSelectedCamSpot = i;
                FocusOnCameraSpot(i);
            }

            y += 88.0f;
        }

        if (m_AdminSelectedCamSpot >= 0 && m_AdminSelectedCamSpot < (int)m_CameraSpots.size())
        {
            auto& spot = m_CameraSpots[m_AdminSelectedCamSpot];
            float moveSpeed = 0.2f;

            bool shiftDown = Input::IsKeyDown(VK_SHIFT);

            if (!shiftDown)
            {
                ui->DrawTextElement(L"Arrow Keys: Move Pos XZ", 18.0f, y + 4.0f, 13.0f, 0.5f, 0.8f, 0.5f);
                ui->DrawTextElement(L"PgUp/PgDn: Move Pos Y",  18.0f, y + 20.0f, 13.0f, 0.5f, 0.8f, 0.5f);
                ui->DrawTextElement(L"SHIFT+Arrow: Move LookAt", 18.0f, y + 36.0f, 13.0f, 0.5f, 0.7f, 0.8f);

                if (Input::IsKeyDown(VK_LEFT))   spot.Position.x -= moveSpeed;
                if (Input::IsKeyDown(VK_RIGHT))  spot.Position.x += moveSpeed;
                if (Input::IsKeyDown(VK_UP))     spot.Position.z += moveSpeed;
                if (Input::IsKeyDown(VK_DOWN))   spot.Position.z -= moveSpeed;
                if (Input::IsKeyDown(VK_PRIOR))  spot.Position.y += moveSpeed;
                if (Input::IsKeyDown(VK_NEXT))   spot.Position.y -= moveSpeed;
            }
            else
            {
                ui->DrawTextElement(L"SHIFT+Arrow: Move LookAt XZ", 18.0f, y + 4.0f, 13.0f, 0.5f, 0.7f, 0.8f);
                ui->DrawTextElement(L"SHIFT+PgUp/PgDn: LookAt Y",  18.0f, y + 20.0f, 13.0f, 0.5f, 0.7f, 0.8f);
                ui->DrawTextElement(L"Arrow Keys: Move Pos",        18.0f, y + 36.0f, 13.0f, 0.5f, 0.8f, 0.5f);

                if (Input::IsKeyDown(VK_LEFT))   spot.LookAt.x -= moveSpeed;
                if (Input::IsKeyDown(VK_RIGHT))  spot.LookAt.x += moveSpeed;
                if (Input::IsKeyDown(VK_UP))     spot.LookAt.z += moveSpeed;
                if (Input::IsKeyDown(VK_DOWN))   spot.LookAt.z -= moveSpeed;
                if (Input::IsKeyDown(VK_PRIOR))  spot.LookAt.y += moveSpeed;
                if (Input::IsKeyDown(VK_NEXT))   spot.LookAt.y -= moveSpeed;
            }

            // Kamerayi canli onizleme olarak guncelle
            m_CamTargetPos    = spot.Position;
            m_CamTargetLookAt = spot.LookAt;

            y += 56.0f;
        }
    }

    // Kaydet butonu (her iki tab icin ortak)
    y += 10.0f;
    renderer->DrawFilledRectUI(10.0f, y, 130.0f, 35.0f, 0.1f, 0.25f, 0.1f, 0.85f);
    renderer->DrawRectUI(10.0f, y, 130.0f, 35.0f, 0.3f, 0.8f, 0.3f, 0.8f);
    ui->DrawTextElement(L"Kaydet (S)", 22.0f, y + 8.0f, 16.0f, 0.3f, 0.95f, 0.3f);

    if (Input::IsKeyDown('S') && Input::IsKeyDown(VK_CONTROL))
    {
        AdminSaveSlots();
    }
}
