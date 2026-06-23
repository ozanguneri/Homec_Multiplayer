#include "Homec/Engine/NpcSystem.h"

#include "Homec/Engine/Entity.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/Scene.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Model.h"
#include "Homec/Renderer/Terrain.h"

#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

using namespace Homec::Engine;
using namespace DirectX;

namespace
{
    namespace fs = std::filesystem;

    std::string ToLowerAscii(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }

    bool IsFbxFile(const fs::path& path)
    {
        return ToLowerAscii(path.extension().string()) == ".fbx";
    }

    bool LooksLikeIdle(const fs::path& path)
    {
        const std::string stem = ToLowerAscii(path.stem().string());
        return stem.find("idle") != std::string::npos;
    }

    bool LooksLikeTPose(const fs::path& path)
    {
        const std::string stem = ToLowerAscii(path.stem().string());
        return stem.find("t-pose") != std::string::npos ||
               stem.find("t_pose") != std::string::npos ||
               stem.find("tpose") != std::string::npos;
    }

    bool LooksLikeAnimation(const fs::path& path)
    {
        const std::string stem = ToLowerAscii(path.stem().string());
        static const char* keywords[] = {
            "idle", "walk", "walking", "run", "running",
            "attack", "death", "die", "hit", "talk", "cast"
        };
        for (const char* keyword : keywords)
        {
            if (stem.find(keyword) != std::string::npos)
                return true;
        }
        return false;
    }

    fs::path NpcRootPath(Homec::Renderer::DX11Renderer* renderer)
    {
        if (!renderer)
            return {};
        return fs::path(renderer->GetAssetsPath()) / "Models" / "npcs";
    }

    fs::path JoinNpcPath(Homec::Renderer::DX11Renderer* renderer,
                         const std::string& modelDir,
                         const std::string& fileName)
    {
        if (modelDir.empty() || fileName.empty())
            return {};
        return NpcRootPath(renderer) / fs::path(modelDir) / fs::path(fileName);
    }

    nlohmann::json Vec3ToJson(const XMFLOAT3& v)
    {
        return nlohmann::json::array({ v.x, v.y, v.z });
    }

    XMFLOAT3 JsonToVec3(const nlohmann::json& j, const XMFLOAT3& fallback = { 0.0f, 0.0f, 0.0f })
    {
        if (!j.is_array() || j.size() < 3)
            return fallback;
        return {
            j[0].get<float>(),
            j[1].get<float>(),
            j[2].get<float>()
        };
    }

    XMFLOAT3 DefaultModelRotationOffset(const std::string& modelDir, const std::string& modelFile)
    {
        const std::string key = ToLowerAscii(modelDir + "/" + modelFile);
        if (key.find("blacksmith") != std::string::npos)
            return { -90.0f, 0.0f, 0.0f };
        return { 0.0f, 0.0f, 0.0f };
    }

    void ApplyModelRotationOffset(RenderComponent* rc, const XMFLOAT3& degrees)
    {
        if (!rc)
            return;
        rc->SetVisualRotationOffset({
            XMConvertToRadians(degrees.x),
            XMConvertToRadians(degrees.y),
            XMConvertToRadians(degrees.z)
        });
    }
}

NpcSystem::~NpcSystem()
{
    Clear();
}

void NpcSystem::SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene)
{
    m_Renderer = renderer;
    m_Scene = scene;
    m_CachedTerrainEntity = nullptr;
    m_CachedTerrainTransform = nullptr;
    m_CachedTerrain = nullptr;
}

bool NpcSystem::ScanAssets()
{
    m_ModelCatalog.clear();

    const fs::path root = NpcRootPath(m_Renderer);
    std::error_code ec;
    if (root.empty() || !fs::exists(root, ec))
    {
        m_LastStatus = "Models/npcs folder not found.";
        return false;
    }

    for (const auto& dirEntry : fs::directory_iterator(root, ec))
    {
        if (ec)
            break;
        if (!dirEntry.is_directory())
            continue;

        std::vector<fs::path> fbxFiles;
        fs::path idleFile;
        fs::path tPoseFile;
        for (const auto& fileEntry : fs::directory_iterator(dirEntry.path(), ec))
        {
            if (ec)
                break;
            if (!fileEntry.is_regular_file() || !IsFbxFile(fileEntry.path()))
                continue;

            fbxFiles.push_back(fileEntry.path().filename());
            if (idleFile.empty() && LooksLikeIdle(fileEntry.path()))
                idleFile = fileEntry.path().filename();
            if (tPoseFile.empty() && LooksLikeTPose(fileEntry.path()))
                tPoseFile = fileEntry.path().filename();
        }

        if (fbxFiles.empty())
            continue;

        std::sort(fbxFiles.begin(), fbxFiles.end(),
            [](const fs::path& a, const fs::path& b)
            {
                return ToLowerAscii(a.generic_string()) < ToLowerAscii(b.generic_string());
            });

        fs::path modelFile;
        if (!tPoseFile.empty())
        {
            modelFile = tPoseFile;
        }
        else
        {
            for (const auto& file : fbxFiles)
            {
                if (!LooksLikeAnimation(file))
                {
                    modelFile = file;
                    break;
                }
            }
        }
        if (modelFile.empty())
        {
            for (const auto& file : fbxFiles)
            {
                if (!LooksLikeIdle(file))
                {
                    modelFile = file;
                    break;
                }
            }
        }
        if (modelFile.empty())
            modelFile = fbxFiles.front();

        NpcAssetInfo info;
        info.ModelDir = dirEntry.path().filename().string();
        info.ModelFile = modelFile.string();
        info.IdleAnim = idleFile.empty() ? std::string("Idle.fbx") : idleFile.string();
        info.DisplayName = info.ModelDir;
        if (info.DisplayName.empty())
            info.DisplayName = fs::path(info.ModelFile).stem().string();
        m_ModelCatalog.push_back(std::move(info));
    }

    std::sort(m_ModelCatalog.begin(), m_ModelCatalog.end(),
        [](const NpcAssetInfo& a, const NpcAssetInfo& b)
        {
            return ToLowerAscii(a.DisplayName) < ToLowerAscii(b.DisplayName);
        });

    m_LastStatus = "Npc assets: " + std::to_string(m_ModelCatalog.size()) + " model.";
    OutputDebugStringA(("[NpcSystem] " + m_LastStatus + "\n").c_str());
    return !m_ModelCatalog.empty();
}

NpcData NpcSystem::MakeDefaultNpc(const NpcAssetInfo& asset,
                                  const XMFLOAT3& position) const
{
    NpcData data;
    data.Name = asset.DisplayName.empty() ? fs::path(asset.ModelFile).stem().string() : asset.DisplayName;
    if (data.Name.empty())
        data.Name = "Npc";
    data.ModelDir = asset.ModelDir;
    data.ModelFile = asset.ModelFile;
    data.IdleAnim = asset.IdleAnim;
    data.Position = position;
    data.ModelRotationOffset = DefaultModelRotationOffset(data.ModelDir, data.ModelFile);
    return data;
}

bool NpcSystem::LoadFromJSON(const std::string& jsonPath)
{
    Clear();
    if (m_ModelCatalog.empty())
        ScanAssets();

    std::ifstream ifs(jsonPath);
    if (!ifs.is_open())
    {
        m_LastStatus = "npcs.json not found. Use the Npc tab to add NPCs.";
        return false;
    }

    try
    {
        nlohmann::json root;
        ifs >> root;
        ifs.close();

        const auto npcs = root.value("npcs", nlohmann::json::array());
        for (const auto& item : npcs)
        {
            if (!item.is_object())
                continue;

            NpcData data;
            data.Name = item.value("name", "Npc");
            data.ModelDir = item.value("model_dir", "");
            data.ModelFile = item.value("model_file", "");
            data.IdleAnim = item.value("idle_anim", "Idle.fbx");
            data.RotationDegrees = item.value("rotation", 0.0f);
            data.Scale = std::clamp(item.value("scale", 0.02f), 0.001f, 1.0f);
            if (item.contains("position"))
                data.Position = JsonToVec3(item["position"]);

            const bool hasRotationOffset =
                item.contains("model_rotation_x") || item.contains("modelRotationX") ||
                item.contains("model_rotation_y") || item.contains("modelRotationY") ||
                item.contains("model_rotation_z") || item.contains("modelRotationZ");
            data.ModelRotationOffset = hasRotationOffset
                ? XMFLOAT3{
                    item.value("model_rotation_x", item.value("modelRotationX", 0.0f)),
                    item.value("model_rotation_y", item.value("modelRotationY", 0.0f)),
                    item.value("model_rotation_z", item.value("modelRotationZ", 0.0f))
                }
                : DefaultModelRotationOffset(data.ModelDir, data.ModelFile);

            AddNpc(data);
        }

        m_LastStatus = "Loaded " + std::to_string(GetCount()) + " NPCs.";
        OutputDebugStringA(("[NpcSystem] " + m_LastStatus + "\n").c_str());
        return true;
    }
    catch (const std::exception& e)
    {
        m_LastStatus = std::string("npcs.json parse error: ") + e.what();
        OutputDebugStringA(("[NpcSystem] " + m_LastStatus + "\n").c_str());
        return false;
    }
}

bool NpcSystem::SaveToJSON(const std::string& jsonPath) const
{
    try
    {
        nlohmann::json root;
        root["npcs"] = nlohmann::json::array();

        for (const auto& npc : m_Npcs)
        {
            const auto& data = npc.Data;
            nlohmann::json obj;
            obj["name"] = data.Name;
            obj["model_dir"] = data.ModelDir;
            obj["model_file"] = data.ModelFile;
            obj["idle_anim"] = data.IdleAnim;
            obj["position"] = Vec3ToJson(data.Position);
            obj["model_rotation_x"] = data.ModelRotationOffset.x;
            obj["model_rotation_y"] = data.ModelRotationOffset.y;
            obj["model_rotation_z"] = data.ModelRotationOffset.z;
            obj["rotation"] = data.RotationDegrees;
            obj["scale"] = data.Scale;
            root["npcs"].push_back(std::move(obj));
        }

        std::ofstream ofs(jsonPath);
        if (!ofs.is_open())
        {
            m_LastStatus = "Could not open npcs.json for writing.";
            return false;
        }

        ofs << root.dump(2);
        ofs.close();
        m_LastStatus = "Saved " + std::to_string(GetCount()) + " NPCs.";
        OutputDebugStringA(("[NpcSystem] " + m_LastStatus + "\n").c_str());
        return true;
    }
    catch (const std::exception& e)
    {
        m_LastStatus = std::string("npcs.json save error: ") + e.what();
        OutputDebugStringA(("[NpcSystem] " + m_LastStatus + "\n").c_str());
        return false;
    }
}

void NpcSystem::Clear()
{
    for (auto& npc : m_Npcs)
    {
        if (npc.Ent)
        {
            if (m_Scene)
                m_Scene->RemoveEntity(npc.Ent);
            else
            {
                npc.Ent->DestroyAllComponents();
                delete npc.Ent;
            }
            npc.Ent = nullptr;
            npc.Transform = nullptr;
        }
        delete npc.Model;
        npc.Model = nullptr;
    }
    m_Npcs.clear();
}

bool NpcSystem::LoadModel(NpcInstance& npc)
{
    if (!m_Renderer || npc.Data.ModelDir.empty() || npc.Data.ModelFile.empty())
        return false;

    const fs::path modelPath = JoinNpcPath(m_Renderer, npc.Data.ModelDir, npc.Data.ModelFile);
    if (!fs::exists(modelPath))
    {
        m_LastStatus = "Npc model not found: " + modelPath.string();
        OutputDebugStringA(("[NpcSystem] " + m_LastStatus + "\n").c_str());
        return false;
    }

    auto* model = new Homec::Renderer::Model();
    if (!model->LoadFromFile(modelPath.string(), m_Renderer->GetDevice()))
    {
        delete model;
        m_LastStatus = "Npc model failed to load: " + modelPath.string();
        OutputDebugStringA(("[NpcSystem] " + m_LastStatus + "\n").c_str());
        return false;
    }

    const fs::path idlePath = JoinNpcPath(m_Renderer, npc.Data.ModelDir, npc.Data.IdleAnim);
    if (!idlePath.empty() && fs::exists(idlePath))
        model->LoadAnimFromFile(idlePath.string(), "idle");

    if (model->HasClip("idle"))
        model->SetActiveClip("idle");
    else if (model->HasClip("default"))
        model->SetActiveClip("default");
    model->SetPaused(false);
    model->SetPlaybackSpeed(1.0f);

    npc.Model = model;
    return true;
}

int NpcSystem::AddNpc(const NpcData& data)
{
    NpcInstance npc;
    npc.Data = data;
    if (npc.Data.Name.empty())
        npc.Data.Name = "Npc";
    npc.Data.Scale = std::clamp(npc.Data.Scale, 0.001f, 1.0f);

    float y = npc.Data.Position.y;
    if (TryGetTerrainHeight(npc.Data.Position.x, npc.Data.Position.z, y))
        npc.Data.Position.y = y;

    if (!LoadModel(npc))
        return -1;

    const int index = static_cast<int>(m_Npcs.size());
    m_Npcs.push_back(std::move(npc));
    SpawnNpc(index);
    return index;
}

void NpcSystem::RemoveNpc(int index)
{
    if (index < 0 || index >= static_cast<int>(m_Npcs.size()))
        return;

    DespawnNpc(index);
    delete m_Npcs[index].Model;
    m_Npcs.erase(m_Npcs.begin() + index);
}

void NpcSystem::SpawnNpc(int index)
{
    if (!m_Scene || index < 0 || index >= static_cast<int>(m_Npcs.size()))
        return;

    auto& npc = m_Npcs[index];
    if (npc.Ent)
        return;

    npc.Ent = new Entity("Npc_" + std::to_string(index), "Npc");
    npc.Transform = npc.Ent->AddComponent<TransformComponent>();
    npc.Transform->Position = npc.Data.Position;
    npc.Transform->Rotation.y = npc.Data.RotationDegrees * (XM_PI / 180.0f);
    npc.Transform->Scale = { npc.Data.Scale, npc.Data.Scale, npc.Data.Scale };

    auto* rc = npc.Ent->AddComponent<RenderComponent>();
    rc->SetModel(npc.Model);
    rc->SetCategory(RenderCategory::Npc);
    ApplyModelRotationOffset(rc, npc.Data.ModelRotationOffset);

    m_Scene->AddEntity(npc.Ent);
}

void NpcSystem::DespawnNpc(int index)
{
    if (index < 0 || index >= static_cast<int>(m_Npcs.size()))
        return;

    auto& npc = m_Npcs[index];
    if (npc.Ent && m_Scene)
        m_Scene->RemoveEntity(npc.Ent);
    else if (npc.Ent)
    {
        npc.Ent->DestroyAllComponents();
        delete npc.Ent;
    }
    npc.Ent = nullptr;
    npc.Transform = nullptr;
}

void NpcSystem::Update(float /*deltaTime*/)
{
    for (auto& npc : m_Npcs)
    {
        if (!npc.Model)
            continue;

        if (npc.Model->HasClip("idle") && npc.Model->GetActiveClipName() != "idle")
            npc.Model->SetActiveClip("idle");
        npc.Model->SetPaused(false);
        npc.Model->SetPlaybackSpeed(1.0f);
    }
}

const NpcData* NpcSystem::GetData(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_Npcs.size()))
        return nullptr;
    return &m_Npcs[index].Data;
}

NpcData* NpcSystem::GetMutableData(int index)
{
    if (index < 0 || index >= static_cast<int>(m_Npcs.size()))
        return nullptr;
    return &m_Npcs[index].Data;
}

Entity* NpcSystem::GetEntity(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_Npcs.size()))
        return nullptr;
    return m_Npcs[index].Ent;
}

XMFLOAT3 NpcSystem::GetPosition(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_Npcs.size()))
        return {};
    const auto& npc = m_Npcs[index];
    return npc.Transform ? npc.Transform->Position : npc.Data.Position;
}

void NpcSystem::ApplyDataToEntity(int index)
{
    if (index < 0 || index >= static_cast<int>(m_Npcs.size()))
        return;

    auto& npc = m_Npcs[index];
    if (!npc.Transform)
        return;

    npc.Transform->Position = npc.Data.Position;
    npc.Transform->Rotation.y = npc.Data.RotationDegrees * (XM_PI / 180.0f);
    npc.Transform->Scale = { npc.Data.Scale, npc.Data.Scale, npc.Data.Scale };

    if (npc.Ent)
        ApplyModelRotationOffset(npc.Ent->GetComponent<RenderComponent>(), npc.Data.ModelRotationOffset);
}

void NpcSystem::SetNpcPosition(int index, const XMFLOAT3& position)
{
    if (index < 0 || index >= static_cast<int>(m_Npcs.size()))
        return;

    auto& npc = m_Npcs[index];
    npc.Data.Position = position;
    float y = npc.Data.Position.y;
    if (TryGetTerrainHeight(npc.Data.Position.x, npc.Data.Position.z, y))
        npc.Data.Position.y = y;

    if (npc.Transform)
        npc.Transform->Position = npc.Data.Position;
}

bool NpcSystem::TryGetTerrainHeight(float worldX, float worldZ, float& outY) const
{
    if (!EnsureTerrainCache())
        return false;

    const float offX = m_CachedTerrainTransform ? m_CachedTerrainTransform->Position.x : 0.0f;
    const float offY = m_CachedTerrainTransform ? m_CachedTerrainTransform->Position.y : 0.0f;
    const float offZ = m_CachedTerrainTransform ? m_CachedTerrainTransform->Position.z : 0.0f;
    outY = m_CachedTerrain->GetHeightAtWorld(worldX - offX, worldZ - offZ) + offY;
    return true;
}

bool NpcSystem::EnsureTerrainCache() const
{
    if (!m_Scene)
        return false;

    if (!m_CachedTerrainEntity || !m_CachedTerrain)
    {
        m_CachedTerrainEntity = m_Scene->FindEntityByName("Terrain");
        auto* terrainRC = m_CachedTerrainEntity ? m_CachedTerrainEntity->GetComponent<RenderComponent>() : nullptr;
        m_CachedTerrain = terrainRC ? terrainRC->GetTerrain() : nullptr;
        m_CachedTerrainTransform = m_CachedTerrainEntity
            ? m_CachedTerrainEntity->GetComponent<TransformComponent>()
            : nullptr;
    }

    return m_CachedTerrain != nullptr;
}
