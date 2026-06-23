#include "Homec/Engine/CitizenSystem.h"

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
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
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

    bool HasPathSegment(const fs::path& path, const std::string& segment)
    {
        const std::string target = ToLowerAscii(segment);
        for (const auto& part : path)
        {
            if (ToLowerAscii(part.string()) == target)
                return true;
        }
        return false;
    }

    std::string RelativeGeneric(const fs::path& file, const fs::path& root)
    {
        std::error_code ec;
        fs::path rel = fs::relative(file, root, ec);
        if (ec)
            rel = file.filename();
        return rel.generic_string();
    }

    bool ContainsAnyKeyword(const std::string& text, const std::vector<std::string>& keywords)
    {
        const std::string lower = ToLowerAscii(text);
        for (const auto& keyword : keywords)
        {
            if (lower.find(ToLowerAscii(keyword)) != std::string::npos)
                return true;
        }
        return false;
    }

    float DistanceSqXZ(const XMFLOAT3& a, const XMFLOAT3& b)
    {
        const float dx = a.x - b.x;
        const float dz = a.z - b.z;
        return dx * dx + dz * dz;
    }

    std::filesystem::path CitizenRootPath(Homec::Renderer::DX11Renderer* renderer)
    {
        if (!renderer)
            return {};
        return fs::path(renderer->GetAssetsPath()) / "Models" / "citizens";
    }

    std::filesystem::path ModelsRootPath(Homec::Renderer::DX11Renderer* renderer)
    {
        if (!renderer)
            return {};
        return fs::path(renderer->GetAssetsPath()) / "Models";
    }

    std::filesystem::path JoinCitizenPath(Homec::Renderer::DX11Renderer* renderer,
                                          const std::string& relativePath)
    {
        if (relativePath.empty())
            return {};
        return CitizenRootPath(renderer) / fs::path(relativePath);
    }

    std::filesystem::path JoinAnimalPath(Homec::Renderer::DX11Renderer* renderer,
                                         const std::string& relativePath)
    {
        if (relativePath.empty())
            return {};

        const fs::path modelsRoot = ModelsRootPath(renderer);
        const fs::path direct = modelsRoot / fs::path(relativePath);
        if (fs::exists(direct))
            return direct;

        return modelsRoot / "animals" / fs::path(relativePath);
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
}

CitizenSystem::CitizenSystem()
    : m_Rng(1337u)
{
}

CitizenSystem::~CitizenSystem()
{
    Clear();
}

void CitizenSystem::SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene)
{
    m_Renderer = renderer;
    m_Scene = scene;
    m_CachedTerrainEntity = nullptr;
    m_CachedTerrainTransform = nullptr;
    m_CachedTerrain = nullptr;
}

bool CitizenSystem::ScanAssets()
{
    m_ModelCatalog.clear();
    m_AnimalModelCatalog.clear();
    m_AnimationCatalog.clear();

    const fs::path root = CitizenRootPath(m_Renderer);
    std::error_code ec;
    if (!root.empty() && fs::exists(root, ec))
    {
        for (const auto& entry : fs::recursive_directory_iterator(root, ec))
        {
            if (ec)
                break;
            if (!entry.is_regular_file() || !IsFbxFile(entry.path()))
                continue;

            CitizenAssetInfo info;
            info.RelativePath = RelativeGeneric(entry.path(), root);
            info.DisplayName = entry.path().stem().string();

            if (HasPathSegment(entry.path().lexically_relative(root), "animations"))
                m_AnimationCatalog.push_back(std::move(info));
            else
                m_ModelCatalog.push_back(std::move(info));
        }
    }

    const fs::path modelsRoot = ModelsRootPath(m_Renderer);
    auto scanAnimalRoot = [&](const fs::path& animalRoot)
    {
        std::error_code animalEc;
        if (animalRoot.empty() || !fs::exists(animalRoot, animalEc))
            return;

        for (const auto& entry : fs::recursive_directory_iterator(animalRoot, animalEc))
        {
            if (animalEc)
                break;
            if (!entry.is_regular_file() || !IsFbxFile(entry.path()))
                continue;
            if (HasPathSegment(entry.path().lexically_relative(animalRoot), "animations"))
                continue;

            CitizenAssetInfo info;
            info.RelativePath = RelativeGeneric(entry.path(), modelsRoot);
            info.DisplayName = entry.path().stem().string();
            const std::string animalFolder = ToLowerAscii(animalRoot.filename().string());
            if (animalFolder == "cats" || animalFolder == "cat")
                info.DisplayName = "cat/" + info.DisplayName;
            else
            {
                const fs::path rel = entry.path().lexically_relative(animalRoot);
                if (rel.has_parent_path() && rel.begin() != rel.end())
                    info.DisplayName = rel.begin()->string() + "/" + info.DisplayName;
            }

            const bool alreadyListed = std::any_of(m_AnimalModelCatalog.begin(), m_AnimalModelCatalog.end(),
                [&](const CitizenAssetInfo& existing)
                {
                    return ToLowerAscii(existing.RelativePath) == ToLowerAscii(info.RelativePath);
                });
            if (alreadyListed)
                continue;

            m_AnimalModelCatalog.push_back(std::move(info));
        }
    };

    scanAnimalRoot(modelsRoot / "animals");
    scanAnimalRoot(modelsRoot / "cats");
    scanAnimalRoot(modelsRoot / "cat");

    auto byName = [](const CitizenAssetInfo& a, const CitizenAssetInfo& b)
    {
        return ToLowerAscii(a.DisplayName) < ToLowerAscii(b.DisplayName);
    };
    std::sort(m_ModelCatalog.begin(), m_ModelCatalog.end(), byName);
    std::sort(m_AnimalModelCatalog.begin(), m_AnimalModelCatalog.end(), byName);
    std::sort(m_AnimationCatalog.begin(), m_AnimationCatalog.end(), byName);

    m_LastStatus = "Citizen assets: " + std::to_string(m_ModelCatalog.size()) +
        " model, " + std::to_string(m_AnimationCatalog.size()) + " animation, " +
        std::to_string(m_AnimalModelCatalog.size()) + " animal model.";
    OutputDebugStringA(("[CitizenSystem] " + m_LastStatus + "\n").c_str());
    return !m_ModelCatalog.empty() || !m_AnimalModelCatalog.empty();
}

std::string CitizenSystem::FindAnimationByKeywords(const std::vector<std::string>& keywords) const
{
    for (const auto& anim : m_AnimationCatalog)
    {
        if (ContainsAnyKeyword(anim.DisplayName + " " + anim.RelativePath, keywords))
            return anim.RelativePath;
    }
    return {};
}

CitizenData CitizenSystem::MakeDefaultCitizen(const std::string& modelFile,
                                              const XMFLOAT3& position) const
{
    CitizenData data;
    data.ModelFile = modelFile;
    data.Name = fs::path(modelFile).stem().string();
    if (data.Name.empty())
        data.Name = "Citizen";

    data.IdleAnim = FindAnimationByKeywords({ "idle" });
    data.WalkAnim = FindAnimationByKeywords({ "walk", "walking" });

    for (const auto& anim : m_AnimationCatalog)
    {
        if (ContainsAnyKeyword(anim.DisplayName + " " + anim.RelativePath,
            { "talk", "talking", "angry", "annoyed", "bashful", "head shake" }))
        {
            data.SocialAnims.push_back(anim.RelativePath);
        }
    }

    data.Position = position;
    data.Waypoints.push_back(position);
    return data;
}

CitizenData CitizenSystem::MakeDefaultAnimal(const std::string& modelFile,
                                             const XMFLOAT3& position) const
{
    CitizenData data;
    data.IsAnimal = true;
    data.Name = fs::path(modelFile).stem().string();
    if (data.Name.empty())
        data.Name = "Animal";

    data.ModelFile = modelFile;
    data.IdleAnim.clear();
    data.WalkAnim.clear();
    data.SocialAnims.clear();
    data.Position = position;
    data.Waypoints.push_back(position);
    data.Scale = 0.006f;
    data.WalkSpeed = 1.15f;
    data.CanMove = true;
    data.LoopPath = true;
    data.AllowSocial = false;
    return data;
}

bool CitizenSystem::LoadFromJSON(const std::string& jsonPath)
{
    Clear();
    if (m_ModelCatalog.empty() && m_AnimalModelCatalog.empty())
        ScanAssets();

    std::ifstream ifs(jsonPath);
    if (!ifs.is_open())
    {
        m_LastStatus = "citizens.json not found. Use the editor to add citizens.";
        return false;
    }

    try
    {
        nlohmann::json root;
        ifs >> root;
        ifs.close();

        m_SimulationEnabled = root.value("simulation_enabled", m_SimulationEnabled);
        const bool hasRootRoamPoints = root.contains("roam_points") && root["roam_points"].is_array();
        if (hasRootRoamPoints)
        {
            for (const auto& point : root["roam_points"])
                m_RoamPoints.push_back(JsonToVec3(point));
        }
        const auto loadRoamAreaArray = [&](const nlohmann::json& areasJson)
        {
            for (const auto& areaJson : areasJson)
            {
                if (!areaJson.is_object())
                    continue;

                CitizenRoamArea area;
                if (areaJson.contains("center"))
                    area.Center = JsonToVec3(areaJson["center"]);
                area.Radius = std::clamp(areaJson.value("radius", area.Radius), 0.5f, 80.0f);
                m_RoamAreas.push_back(area);
            }
        };

        if (root.contains("roam_locations") && root["roam_locations"].is_array())
            loadRoamAreaArray(root["roam_locations"]);
        else if (root.contains("roam_areas") && root["roam_areas"].is_array())
            loadRoamAreaArray(root["roam_areas"]);

        if (root.contains("roam_paths") && root["roam_paths"].is_array())
        {
            for (const auto& pathJson : root["roam_paths"])
            {
                CitizenRoamPath path;
                if (pathJson.is_object())
                {
                    path.From = pathJson.value("from", -1);
                    path.To = pathJson.value("to", -1);
                }
                else if (pathJson.is_array() && pathJson.size() >= 2)
                {
                    path.From = pathJson[0].get<int>();
                    path.To = pathJson[1].get<int>();
                }

                if (path.From >= 0 && path.To >= 0 &&
                    path.From < static_cast<int>(m_RoamAreas.size()) &&
                    path.To < static_cast<int>(m_RoamAreas.size()) &&
                    path.From != path.To)
                {
                    const bool duplicate = std::any_of(m_RoamPaths.begin(), m_RoamPaths.end(),
                        [&](const CitizenRoamPath& existing)
                        {
                            return (existing.From == path.From && existing.To == path.To) ||
                                   (existing.From == path.To && existing.To == path.From);
                        });
                    if (!duplicate)
                        m_RoamPaths.push_back(path);
                }
            }
        }

        std::vector<XMFLOAT3> legacyRoamPoints;
        int loadedCitizens = 0;
        const auto loadActorArray = [&](const nlohmann::json& actors)
        {
            if (!actors.is_array())
                return;

            for (const auto& c : actors)
            {
                if (!c.is_object())
                    continue;

                const std::string kind = c.value("kind", "");
                const bool isAnimal =
                    c.value("animal", c.value("is_animal", false)) ||
                    ToLowerAscii(kind) == "animal" ||
                    ToLowerAscii(kind) == "cat";
                if (isAnimal)
                    continue;

                CitizenData data;
                data.IsAnimal = false;
                data.Name = c.value("name", "Citizen");
                data.ModelFile = c.value("model", c.value("model_file", ""));
                data.IdleAnim = c.value("idle_anim", "");
                data.WalkAnim = c.value("walk_anim", "");
                data.RotationDegrees = c.value("rotation", 0.0f);
                data.Scale = c.value("scale", 0.02f);
                data.WalkSpeed = c.value("speed", 1.35f);
                data.CanMove = c.value("can_move", c.value("move_enabled", c.value("move", c.value("loop", true))));
                data.LoopPath = c.value("loop", true);
                data.AllowSocial = c.value("social", true);

                if (data.ModelFile.empty() && !m_ModelCatalog.empty())
                    data.ModelFile = m_ModelCatalog.front().RelativePath;

                if (data.IdleAnim.empty())
                    data.IdleAnim = FindAnimationByKeywords({ "idle" });
                if (data.WalkAnim.empty())
                    data.WalkAnim = FindAnimationByKeywords({ "walk", "walking" });

                const bool hasPosition = c.contains("position");
                if (hasPosition)
                    data.Position = JsonToVec3(c["position"], data.Position);

                if (c.contains("social_anims") && c["social_anims"].is_array())
                {
                    for (const auto& anim : c["social_anims"])
                        if (anim.is_string())
                            data.SocialAnims.push_back(anim.get<std::string>());
                }
                if (data.SocialAnims.empty())
                {
                    for (const auto& anim : m_AnimationCatalog)
                    {
                        if (ContainsAnyKeyword(anim.DisplayName + " " + anim.RelativePath,
                            { "talk", "talking", "angry", "annoyed", "bashful", "head shake" }))
                        {
                            data.SocialAnims.push_back(anim.RelativePath);
                        }
                    }
                }

                if (c.contains("waypoints") && c["waypoints"].is_array())
                {
                    for (const auto& wp : c["waypoints"])
                        data.Waypoints.push_back(JsonToVec3(wp, data.Position));
                }

                if (data.Waypoints.empty())
                    data.Waypoints.push_back(data.Position);
                else if (!hasPosition)
                    data.Position = data.Waypoints.front();

                if (!hasRootRoamPoints && data.Waypoints.size() > 1)
                {
                    for (const auto& wp : data.Waypoints)
                        legacyRoamPoints.push_back(wp);
                }

                const int added = AddCitizen(data);
                if (added >= 0)
                    ++loadedCitizens;
            }
        };

        loadActorArray(root.value("citizens", nlohmann::json::array()));

        if (m_RoamPoints.empty() && !legacyRoamPoints.empty())
            m_RoamPoints = std::move(legacyRoamPoints);

        m_LastStatus = "Loaded " + std::to_string(loadedCitizens) + " citizens, " +
            std::to_string(m_RoamAreas.size()) + " roam locations, " +
            std::to_string(m_RoamPaths.size()) + " roam paths, " +
            std::to_string(m_RoamPoints.size()) + " legacy roam points.";
        OutputDebugStringA(("[CitizenSystem] " + m_LastStatus + "\n").c_str());
        return true;
    }
    catch (const std::exception& e)
    {
        m_LastStatus = std::string("citizens.json parse error: ") + e.what();
        OutputDebugStringA(("[CitizenSystem] " + m_LastStatus + "\n").c_str());
        return false;
    }
}

bool CitizenSystem::SaveToJSON(const std::string& jsonPath) const
{
    try
    {
        fs::create_directories(fs::path(jsonPath).parent_path());

        nlohmann::json root;
        root["version"] = 1;
        root["simulation_enabled"] = m_SimulationEnabled;
        root["roam_locations"] = nlohmann::json::array();
        for (const auto& area : m_RoamAreas)
        {
            nlohmann::json areaJson;
            areaJson["center"] = Vec3ToJson(area.Center);
            areaJson["radius"] = area.Radius;
            root["roam_locations"].push_back(std::move(areaJson));
        }
        root["roam_paths"] = nlohmann::json::array();
        for (const auto& path : m_RoamPaths)
        {
            nlohmann::json pathJson;
            pathJson["from"] = path.From;
            pathJson["to"] = path.To;
            root["roam_paths"].push_back(std::move(pathJson));
        }
        root["roam_points"] = nlohmann::json::array();
        for (const auto& point : m_RoamPoints)
            root["roam_points"].push_back(Vec3ToJson(point));
        root["citizens"] = nlohmann::json::array();

        for (const auto& citizen : m_Citizens)
        {
            const auto& data = citizen.Data;
            if (data.IsAnimal)
                continue;

            nlohmann::json obj;
            obj["kind"] = "citizen";
            obj["name"] = data.Name;
            obj["model"] = data.ModelFile;
            obj["idle_anim"] = data.IdleAnim;
            obj["walk_anim"] = data.WalkAnim;
            obj["social_anims"] = data.SocialAnims;
            obj["position"] = Vec3ToJson(data.Position);
            obj["rotation"] = data.RotationDegrees;
            obj["scale"] = data.Scale;
            obj["speed"] = data.WalkSpeed;
            obj["can_move"] = data.CanMove;
            obj["loop"] = data.LoopPath;
            obj["social"] = data.AllowSocial;
            obj["waypoints"] = nlohmann::json::array();
            for (const auto& wp : data.Waypoints)
                obj["waypoints"].push_back(Vec3ToJson(wp));
            root["citizens"].push_back(std::move(obj));
        }

        std::ofstream ofs(jsonPath, std::ios::trunc);
        if (!ofs.is_open())
        {
            m_LastStatus = "Could not open citizens.json for writing.";
            return false;
        }
        ofs << root.dump(2);
        ofs.close();

        m_LastStatus = "Saved " + std::to_string(GetHumanCount()) + " citizens, " +
            std::to_string(m_RoamAreas.size()) + " roam locations, " +
            std::to_string(m_RoamPaths.size()) + " roam paths, " +
            std::to_string(m_RoamPoints.size()) + " legacy roam points.";
        OutputDebugStringA(("[CitizenSystem] " + m_LastStatus + "\n").c_str());
        return true;
    }
    catch (const std::exception& e)
    {
        m_LastStatus = std::string("Save failed: ") + e.what();
        OutputDebugStringA(("[CitizenSystem] " + m_LastStatus + "\n").c_str());
        return false;
    }
}

bool CitizenSystem::LoadAnimalsFromJSON(const std::string& jsonPath)
{
    ClearActors(true);
    m_AnimalRoamAreas.clear();
    if (m_ModelCatalog.empty() && m_AnimalModelCatalog.empty())
        ScanAssets();

    std::ifstream ifs(jsonPath);
    if (!ifs.is_open())
    {
        m_LastStatus = "animals.json not found. Use the Animals tab to add animals.";
        return false;
    }

    try
    {
        nlohmann::json root;
        ifs >> root;
        ifs.close();

        const nlohmann::json animals = root.is_array()
            ? root
            : root.value("animals", nlohmann::json::array());

        auto loadAnimalAreaArray = [&](const nlohmann::json& areasJson)
        {
            if (!areasJson.is_array())
                return;

            for (const auto& a : areasJson)
            {
                if (!a.is_object())
                    continue;

                CitizenRoamArea area;
                area.Center = JsonToVec3(a.value("center", nlohmann::json::array()), area.Center);
                area.Radius = std::clamp(a.value("radius", 4.0f), 0.5f, 80.0f);

                float y = area.Center.y;
                if (TryGetTerrainHeight(area.Center.x, area.Center.z, y))
                    area.Center.y = y;

                m_AnimalRoamAreas.push_back(area);
            }
        };

        if (!root.is_array())
        {
            if (root.contains("animal_locations"))
                loadAnimalAreaArray(root["animal_locations"]);
            else if (root.contains("animal_roam_locations"))
                loadAnimalAreaArray(root["animal_roam_locations"]);
            else if (root.contains("locations"))
                loadAnimalAreaArray(root["locations"]);
        }

        int loadedAnimals = 0;
        if (animals.is_array())
        {
            for (const auto& c : animals)
            {
                if (!c.is_object())
                    continue;

                CitizenData data;
                data.IsAnimal = true;
                data.Name = c.value("name", "Animal");
                data.ModelFile = c.value("model", c.value("model_file", ""));
                data.IdleAnim = c.value("idle_anim", "");
                data.WalkAnim = c.value("walk_anim", "");
                data.RotationDegrees = c.value("rotation", 0.0f);
                data.Scale = c.value("scale", 0.006f);
                data.WalkSpeed = c.value("speed", 1.15f);
                data.CanMove = c.value("can_move", c.value("move_enabled", c.value("move", true)));
                data.LoopPath = c.value("loop", true);
                data.AllowSocial = false;

                if (data.ModelFile.empty() && !m_AnimalModelCatalog.empty())
                    data.ModelFile = m_AnimalModelCatalog.front().RelativePath;

                const bool hasPosition = c.contains("position");
                if (hasPosition)
                    data.Position = JsonToVec3(c["position"], data.Position);

                if (c.contains("waypoints") && c["waypoints"].is_array())
                {
                    for (const auto& wp : c["waypoints"])
                        data.Waypoints.push_back(JsonToVec3(wp, data.Position));
                }

                if (data.Waypoints.empty())
                    data.Waypoints.push_back(data.Position);
                else if (!hasPosition)
                    data.Position = data.Waypoints.front();

                if (AddCitizen(data) >= 0)
                    ++loadedAnimals;
            }
        }

        const std::string fileName = fs::path(jsonPath).filename().string();
        m_LastStatus = "Loaded " + std::to_string(loadedAnimals) + " animals and " +
            std::to_string(m_AnimalRoamAreas.size()) + " animal locations from " + fileName + ".";
        OutputDebugStringA(("[CitizenSystem] " + m_LastStatus + "\n").c_str());
        return true;
    }
    catch (const std::exception& e)
    {
        m_LastStatus = std::string("animals.json parse error: ") + e.what();
        OutputDebugStringA(("[CitizenSystem] " + m_LastStatus + "\n").c_str());
        return false;
    }
}

bool CitizenSystem::SaveAnimalsToJSON(const std::string& jsonPath) const
{
    try
    {
        fs::create_directories(fs::path(jsonPath).parent_path());

        nlohmann::json root;
        root["version"] = 1;
        root["animal_locations"] = nlohmann::json::array();
        for (const auto& area : m_AnimalRoamAreas)
        {
            nlohmann::json obj;
            obj["center"] = Vec3ToJson(area.Center);
            obj["radius"] = area.Radius;
            root["animal_locations"].push_back(std::move(obj));
        }

        root["animals"] = nlohmann::json::array();

        for (const auto& citizen : m_Citizens)
        {
            const auto& data = citizen.Data;
            if (!data.IsAnimal)
                continue;

            nlohmann::json obj;
            obj["kind"] = "animal";
            obj["name"] = data.Name;
            obj["model"] = data.ModelFile;
            obj["idle_anim"] = data.IdleAnim;
            obj["walk_anim"] = data.WalkAnim;
            obj["position"] = Vec3ToJson(data.Position);
            obj["rotation"] = data.RotationDegrees;
            obj["scale"] = data.Scale;
            obj["speed"] = data.WalkSpeed;
            obj["can_move"] = data.CanMove;
            obj["loop"] = data.LoopPath;
            obj["waypoints"] = nlohmann::json::array();
            for (const auto& wp : data.Waypoints)
                obj["waypoints"].push_back(Vec3ToJson(wp));
            root["animals"].push_back(std::move(obj));
        }

        std::ofstream ofs(jsonPath, std::ios::trunc);
        if (!ofs.is_open())
        {
            m_LastStatus = "Could not open animals.json for writing.";
            return false;
        }
        ofs << root.dump(2);
        ofs.close();

        const std::string fileName = fs::path(jsonPath).filename().string();
        m_LastStatus = "Saved " + std::to_string(GetAnimalCount()) + " animals and " +
            std::to_string(m_AnimalRoamAreas.size()) + " animal locations to " + fileName + ".";
        OutputDebugStringA(("[CitizenSystem] " + m_LastStatus + "\n").c_str());
        return true;
    }
    catch (const std::exception& e)
    {
        m_LastStatus = std::string("Save animals failed: ") + e.what();
        OutputDebugStringA(("[CitizenSystem] " + m_LastStatus + "\n").c_str());
        return false;
    }
}

void CitizenSystem::Clear()
{
    for (auto& citizen : m_Citizens)
    {
        if (citizen.Ent)
        {
            if (m_Scene)
                m_Scene->RemoveEntity(citizen.Ent);
            else
            {
                citizen.Ent->DestroyAllComponents();
                delete citizen.Ent;
            }
            citizen.Ent = nullptr;
            citizen.Transform = nullptr;
        }
        delete citizen.Model;
        citizen.Model = nullptr;
    }
    m_Citizens.clear();
    m_RoamPoints.clear();
    m_RoamAreas.clear();
    m_RoamPaths.clear();
    m_AnimalRoamAreas.clear();
}

void CitizenSystem::ClearActors(bool animals)
{
    for (int i = static_cast<int>(m_Citizens.size()) - 1; i >= 0; --i)
    {
        if (m_Citizens[i].Data.IsAnimal != animals)
            continue;

        DespawnCitizen(i);
        delete m_Citizens[i].Model;
        m_Citizens.erase(m_Citizens.begin() + i);
    }
}

bool CitizenSystem::LoadModel(CitizenInstance& citizen)
{
    if (!m_Renderer || citizen.Data.ModelFile.empty())
        return false;

    const fs::path modelPath = citizen.Data.IsAnimal
        ? JoinAnimalPath(m_Renderer, citizen.Data.ModelFile)
        : JoinCitizenPath(m_Renderer, citizen.Data.ModelFile);
    if (!fs::exists(modelPath))
    {
        m_LastStatus = std::string(citizen.Data.IsAnimal ? "Animal" : "Citizen") +
            " model not found: " + modelPath.string();
        OutputDebugStringA(("[CitizenSystem] " + m_LastStatus + "\n").c_str());
        return false;
    }

    auto* model = new Homec::Renderer::Model();
    if (!model->LoadFromFile(modelPath.string(), m_Renderer->GetDevice()))
    {
        delete model;
        m_LastStatus = std::string(citizen.Data.IsAnimal ? "Animal" : "Citizen") +
            " model failed to load: " + modelPath.string();
        OutputDebugStringA(("[CitizenSystem] " + m_LastStatus + "\n").c_str());
        return false;
    }

    auto loadClip = [&](const std::string& relPath, const std::string& clipName) -> bool
    {
        if (relPath.empty())
            return false;
        const fs::path path = citizen.Data.IsAnimal
            ? JoinAnimalPath(m_Renderer, relPath)
            : JoinCitizenPath(m_Renderer, relPath);
        if (!fs::exists(path))
            return false;
        return model->LoadAnimFromFile(path.string(), clipName);
    };

    bool idleLoaded = loadClip(citizen.Data.IdleAnim, "idle");
    bool walkLoaded = loadClip(citizen.Data.WalkAnim, "walk");
    if (!walkLoaded && idleLoaded)
        walkLoaded = loadClip(citizen.Data.IdleAnim, "walk");

    citizen.SocialClipNames.clear();
    int socialIdx = 0;
    for (const auto& relAnim : citizen.Data.SocialAnims)
    {
        const std::string clipName = "social_" + std::to_string(socialIdx++);
        if (loadClip(relAnim, clipName))
            citizen.SocialClipNames.push_back(clipName);
    }

    if (model->HasClip("idle"))
        model->SetActiveClip("idle");
    else if (model->HasClip("default"))
        model->SetActiveClip("default");
    else if (model->HasClip("walk"))
        model->SetActiveClip("walk");

    citizen.Model = model;
    return true;
}

int CitizenSystem::AddCitizen(const CitizenData& data)
{
    CitizenInstance citizen;
    citizen.Data = data;
    if (citizen.Data.Waypoints.empty())
        citizen.Data.Waypoints.push_back(citizen.Data.Position);
    if (citizen.Data.WalkSpeed < 0.05f)
        citizen.Data.WalkSpeed = 0.05f;
    if (citizen.Data.Scale < 0.001f)
        citizen.Data.Scale = 0.001f;
    std::uniform_real_distribution<float> initialSocialScanDist(0.0f, 1.0f);
    citizen.SocialScanTimer = initialSocialScanDist(m_Rng);

    if (!LoadModel(citizen))
        return -1;

    int index = static_cast<int>(m_Citizens.size());
    m_Citizens.push_back(std::move(citizen));
    SpawnCitizen(index);
    return index;
}

void CitizenSystem::RemoveCitizen(int index)
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return;
    DespawnCitizen(index);
    delete m_Citizens[index].Model;
    m_Citizens.erase(m_Citizens.begin() + index);
}

void CitizenSystem::SpawnCitizen(int index)
{
    if (!m_Scene || index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return;

    auto& citizen = m_Citizens[index];
    if (citizen.Ent)
        return;

    const bool animal = citizen.Data.IsAnimal;
    citizen.Ent = new Entity(
        std::string(animal ? "Animal_" : "Citizen_") + std::to_string(index),
        animal ? "Animal" : "Citizen");

    citizen.Transform = citizen.Ent->AddComponent<TransformComponent>();
    citizen.Transform->Position = citizen.Data.Position;
    citizen.Transform->Rotation.y = citizen.Data.RotationDegrees * (XM_PI / 180.0f);
    citizen.Transform->Scale = { citizen.Data.Scale, citizen.Data.Scale, citizen.Data.Scale };

    auto* rc = citizen.Ent->AddComponent<RenderComponent>();
    rc->SetModel(citizen.Model);
    rc->SetCategory(RenderCategory::Citizen);

    m_Scene->AddEntity(citizen.Ent);
}

void CitizenSystem::DespawnCitizen(int index)
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return;

    auto& citizen = m_Citizens[index];
    if (citizen.Ent && m_Scene)
        m_Scene->RemoveEntity(citizen.Ent);
    else if (citizen.Ent)
    {
        citizen.Ent->DestroyAllComponents();
        delete citizen.Ent;
    }
    citizen.Ent = nullptr;
    citizen.Transform = nullptr;
}

const CitizenData* CitizenSystem::GetData(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return nullptr;
    return &m_Citizens[index].Data;
}

CitizenData* CitizenSystem::GetMutableData(int index)
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return nullptr;
    return &m_Citizens[index].Data;
}

Entity* CitizenSystem::GetEntity(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return nullptr;
    return m_Citizens[index].Ent;
}

int CitizenSystem::GetHumanCount() const
{
    int count = 0;
    for (const auto& citizen : m_Citizens)
        if (!citizen.Data.IsAnimal)
            ++count;
    return count;
}

int CitizenSystem::GetAnimalCount() const
{
    int count = 0;
    for (const auto& citizen : m_Citizens)
        if (citizen.Data.IsAnimal)
            ++count;
    return count;
}

bool CitizenSystem::IsAnimal(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return false;
    return m_Citizens[index].Data.IsAnimal;
}

XMFLOAT3 CitizenSystem::GetPosition(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return {};

    const auto& citizen = m_Citizens[index];
    if (citizen.Transform)
        return citizen.Transform->Position;
    return citizen.Data.Position;
}

bool CitizenSystem::GetDebugTargetPoint(int index, XMFLOAT3& outPoint) const
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return false;
    const auto& citizen = m_Citizens[index];
    if (!citizen.HasTargetPoint)
        return false;
    outPoint = citizen.TargetPoint;
    return true;
}

bool CitizenSystem::GetDebugRoamGoalPoint(int index, XMFLOAT3& outPoint) const
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return false;
    const auto& citizen = m_Citizens[index];
    if (!citizen.HasRoamGoal)
        return false;
    outPoint = citizen.RoamGoalPoint;
    return true;
}

bool CitizenSystem::GetDebugRoamRoute(int index, std::vector<XMFLOAT3>& outRoute) const
{
    outRoute.clear();
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return false;

    const auto& citizen = m_Citizens[index];
    if (!citizen.HasRoamGoal)
        return false;

    for (size_t i = citizen.RoamRouteIndex; i < citizen.RoamRoute.size(); ++i)
        outRoute.push_back(citizen.RoamRoute[i]);

    if (outRoute.empty() || DistanceSqXZ(outRoute.back(), citizen.RoamGoalPoint) > 2.0f * 2.0f)
        outRoute.push_back(citizen.RoamGoalPoint);

    return !outRoute.empty();
}

int CitizenSystem::GetDebugSocialTargetIndex(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return -1;
    const auto& citizen = m_Citizens[index];
    if (citizen.PartnerIndex >= 0)
        return citizen.PartnerIndex;
    return citizen.SocialApproachIndex;
}

void CitizenSystem::ApplyDataToEntity(int index)
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return;

    auto& citizen = m_Citizens[index];
    if (!citizen.Ent)
        return;

    if (auto* tf = citizen.Transform)
    {
        tf->Position = citizen.Data.Position;
        tf->Rotation.y = citizen.Data.RotationDegrees * (XM_PI / 180.0f);
        tf->Scale = { citizen.Data.Scale, citizen.Data.Scale, citizen.Data.Scale };
    }
}

void CitizenSystem::SetCitizenPosition(int index, const XMFLOAT3& position)
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return;

    auto& citizen = m_Citizens[index];
    citizen.Data.Position = position;
    float y = citizen.Data.Position.y;
    if (TryGetTerrainHeight(citizen.Data.Position.x, citizen.Data.Position.z, y))
        citizen.Data.Position.y = y;

    if (citizen.Transform)
    {
        citizen.Transform->Position = citizen.Data.Position;
    }

    citizen.HasTargetPoint = false;
    citizen.HasRoamGoal = false;
    citizen.RoamRoute.clear();
    citizen.RoamRouteIndex = 0;
    citizen.WaitTimer = 0.0f;
    citizen.SocialApproachIndex = -1;
    citizen.PartnerIndex = -1;
}

void CitizenSystem::AddWaypoint(int index, const XMFLOAT3& point)
{
    if (auto* data = GetMutableData(index))
    {
        data->Waypoints.push_back(point);
        if (data->Waypoints.size() == 1)
            data->Position = point;
    }
}

void CitizenSystem::RemoveLastWaypoint(int index)
{
    auto* data = GetMutableData(index);
    if (!data || data->Waypoints.empty())
        return;
    data->Waypoints.pop_back();
    if (data->Waypoints.empty())
        data->Waypoints.push_back(data->Position);
}

void CitizenSystem::AddRoamPoint(const XMFLOAT3& point)
{
    m_RoamPoints.push_back(point);
    InvalidateRoamTargets();
}

void CitizenSystem::RemoveLastRoamPoint()
{
    if (m_RoamPoints.empty())
        return;

    m_RoamPoints.pop_back();
    InvalidateRoamTargets();
}

void CitizenSystem::ClearRoamPoints()
{
    m_RoamPoints.clear();
    InvalidateRoamTargets();
}

void CitizenSystem::InvalidateRoamTargets()
{
    for (auto& citizen : m_Citizens)
    {
        citizen.TargetWaypoint = -1;
        citizen.HasTargetPoint = false;
        citizen.HasRoamGoal = false;
        citizen.RoamRoute.clear();
        citizen.RoamRouteIndex = 0;
        citizen.SocialApproachIndex = -1;
        citizen.BlockedTimer = 0.0f;
    }
}

int CitizenSystem::AddRoamLocation(const XMFLOAT3& center, float radius)
{
    CitizenRoamArea area;
    area.Center = center;
    area.Radius = std::clamp(radius, 0.5f, 80.0f);

    float y = area.Center.y;
    if (TryGetTerrainHeight(area.Center.x, area.Center.z, y))
        area.Center.y = y;

    m_RoamAreas.push_back(area);
    InvalidateRoamTargets();
    return static_cast<int>(m_RoamAreas.size()) - 1;
}

void CitizenSystem::AddRoamArea(const XMFLOAT3& center, float radius)
{
    AddRoamLocation(center, radius);
}

void CitizenSystem::RemoveLastRoamArea()
{
    if (m_RoamAreas.empty())
        return;

    m_RoamAreas.pop_back();
    const int removedIndex = static_cast<int>(m_RoamAreas.size());
    m_RoamPaths.erase(
        std::remove_if(m_RoamPaths.begin(), m_RoamPaths.end(),
            [&](const CitizenRoamPath& path)
            {
                return path.From == removedIndex || path.To == removedIndex;
            }),
        m_RoamPaths.end());
    InvalidateRoamTargets();
}

void CitizenSystem::ClearRoamAreas()
{
    m_RoamAreas.clear();
    m_RoamPaths.clear();
    InvalidateRoamTargets();
}

int CitizenSystem::RemoveRoamAreasInBrush(const XMFLOAT3& center, float radius)
{
    if (m_RoamAreas.empty())
        return 0;

    const float brushRadius = (std::max)(0.25f, radius);
    std::vector<int> remap(m_RoamAreas.size(), -1);
    std::vector<CitizenRoamArea> kept;
    kept.reserve(m_RoamAreas.size());
    int removed = 0;
    for (int i = 0; i < static_cast<int>(m_RoamAreas.size()); ++i)
    {
        const auto& area = m_RoamAreas[i];
        const float soften = (std::min)(area.Radius * 0.35f, 1.25f);
        const float removeRadius = brushRadius + soften;
        if (DistanceSqXZ(center, area.Center) <= removeRadius * removeRadius)
        {
            ++removed;
            continue;
        }

        remap[i] = static_cast<int>(kept.size());
        kept.push_back(area);
    }

    if (removed <= 0)
        return 0;

    std::vector<CitizenRoamPath> keptPaths;
    keptPaths.reserve(m_RoamPaths.size());
    for (const auto& path : m_RoamPaths)
    {
        if (path.From < 0 || path.To < 0 ||
            path.From >= static_cast<int>(remap.size()) ||
            path.To >= static_cast<int>(remap.size()))
        {
            continue;
        }

        const int from = remap[path.From];
        const int to = remap[path.To];
        if (from < 0 || to < 0 || from == to)
            continue;
        keptPaths.push_back({ from, to });
    }

    m_RoamAreas = std::move(kept);
    m_RoamPaths = std::move(keptPaths);
    InvalidateRoamTargets();
    return removed;
}

int CitizenSystem::FindRoamLocationAt(const XMFLOAT3& point) const
{
    int best = -1;
    float bestDistSq = (std::numeric_limits<float>::max)();
    for (int i = 0; i < static_cast<int>(m_RoamAreas.size()); ++i)
    {
        const auto& area = m_RoamAreas[i];
        const float selectRadius = (std::max)(area.Radius, 2.0f);
        const float dSq = DistanceSqXZ(point, area.Center);
        if (dSq <= selectRadius * selectRadius && dSq < bestDistSq)
        {
            best = i;
            bestDistSq = dSq;
        }
    }
    return best;
}

void CitizenSystem::MoveRoamLocation(int index, const XMFLOAT3& center)
{
    if (index < 0 || index >= static_cast<int>(m_RoamAreas.size()))
        return;

    auto& area = m_RoamAreas[index];
    area.Center = center;
    float y = area.Center.y;
    if (TryGetTerrainHeight(area.Center.x, area.Center.z, y))
        area.Center.y = y;
    InvalidateRoamTargets();
}

void CitizenSystem::MoveRoamPath(int index, const XMFLOAT3& midpoint)
{
    if (index < 0 || index >= static_cast<int>(m_RoamPaths.size()))
        return;

    const auto& path = m_RoamPaths[index];
    if (path.From < 0 || path.To < 0 ||
        path.From >= static_cast<int>(m_RoamAreas.size()) ||
        path.To >= static_cast<int>(m_RoamAreas.size()))
    {
        return;
    }

    const XMFLOAT3 a = m_RoamAreas[path.From].Center;
    const XMFLOAT3 b = m_RoamAreas[path.To].Center;
    const XMFLOAT3 currentMid = {
        (a.x + b.x) * 0.5f,
        (a.y + b.y) * 0.5f,
        (a.z + b.z) * 0.5f
    };
    const float dx = midpoint.x - currentMid.x;
    const float dz = midpoint.z - currentMid.z;

    MoveRoamLocation(path.From, { a.x + dx, a.y, a.z + dz });
    MoveRoamLocation(path.To, { b.x + dx, b.y, b.z + dz });
}

bool CitizenSystem::AddRoamPath(int from, int to)
{
    if (from < 0 || to < 0 ||
        from >= static_cast<int>(m_RoamAreas.size()) ||
        to >= static_cast<int>(m_RoamAreas.size()) ||
        from == to)
    {
        return false;
    }

    for (const auto& path : m_RoamPaths)
    {
        if ((path.From == from && path.To == to) || (path.From == to && path.To == from))
            return false;
    }

    m_RoamPaths.push_back({ from, to });
    InvalidateRoamTargets();
    return true;
}

void CitizenSystem::RemoveLastRoamPath()
{
    if (m_RoamPaths.empty())
        return;
    m_RoamPaths.pop_back();
    InvalidateRoamTargets();
}

void CitizenSystem::ClearRoamPaths()
{
    if (m_RoamPaths.empty())
        return;
    m_RoamPaths.clear();
    InvalidateRoamTargets();
}

int CitizenSystem::AddAnimalRoamLocation(const XMFLOAT3& center, float radius)
{
    CitizenRoamArea area;
    area.Center = center;
    area.Radius = std::clamp(radius, 0.5f, 80.0f);

    float y = area.Center.y;
    if (TryGetTerrainHeight(area.Center.x, area.Center.z, y))
        area.Center.y = y;

    m_AnimalRoamAreas.push_back(area);
    InvalidateRoamTargets();
    return static_cast<int>(m_AnimalRoamAreas.size()) - 1;
}

void CitizenSystem::RemoveLastAnimalRoamArea()
{
    if (m_AnimalRoamAreas.empty())
        return;

    m_AnimalRoamAreas.pop_back();
    InvalidateRoamTargets();
}

void CitizenSystem::ClearAnimalRoamAreas()
{
    if (m_AnimalRoamAreas.empty())
        return;

    m_AnimalRoamAreas.clear();
    InvalidateRoamTargets();
}

int CitizenSystem::FindAnimalRoamLocationAt(const XMFLOAT3& point) const
{
    int best = -1;
    float bestDistSq = (std::numeric_limits<float>::max)();
    for (int i = 0; i < static_cast<int>(m_AnimalRoamAreas.size()); ++i)
    {
        const auto& area = m_AnimalRoamAreas[i];
        const float selectRadius = (std::max)(area.Radius, 2.0f);
        const float dSq = DistanceSqXZ(point, area.Center);
        if (dSq <= selectRadius * selectRadius && dSq < bestDistSq)
        {
            best = i;
            bestDistSq = dSq;
        }
    }
    return best;
}

void CitizenSystem::MoveAnimalRoamLocation(int index, const XMFLOAT3& center)
{
    if (index < 0 || index >= static_cast<int>(m_AnimalRoamAreas.size()))
        return;

    auto& area = m_AnimalRoamAreas[index];
    area.Center = center;
    float y = area.Center.y;
    if (TryGetTerrainHeight(area.Center.x, area.Center.z, y))
        area.Center.y = y;
    InvalidateRoamTargets();
}

void CitizenSystem::SetCitizenClip(CitizenInstance& citizen, const std::string& clip, float playback)
{
    if (!citizen.Model)
        return;

    std::string resolved = clip;
    if (!citizen.Model->HasClip(resolved))
    {
        if (clip == "walk" && citizen.Model->HasClip("run"))
            resolved = "run";
        else if (citizen.Model->HasClip("idle"))
            resolved = "idle";
        else if (citizen.Model->HasClip("default"))
            resolved = "default";
        else
            return;
    }

    if (citizen.Model->GetActiveClipName() != resolved)
        citizen.Model->SetActiveClip(resolved);
    const bool pauseDefaultIdle = citizen.Data.IsAnimal &&
        clip == "idle" &&
        resolved == "default" &&
        !citizen.Model->HasClip("idle");
    citizen.Model->SetPaused(pauseDefaultIdle);
    if (!pauseDefaultIdle)
        citizen.Model->SetPlaybackSpeed(playback);
}

bool CitizenSystem::TryGetTerrainHeight(float worldX, float worldZ, float& outY) const
{
    if (!EnsureTerrainCache())
        return false;

    const float offX = m_CachedTerrainTransform ? m_CachedTerrainTransform->Position.x : 0.0f;
    const float offY = m_CachedTerrainTransform ? m_CachedTerrainTransform->Position.y : 0.0f;
    const float offZ = m_CachedTerrainTransform ? m_CachedTerrainTransform->Position.z : 0.0f;
    outY = m_CachedTerrain->GetHeightAtWorld(worldX - offX, worldZ - offZ) + offY;
    return true;
}

bool CitizenSystem::EnsureTerrainCache() const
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

bool CitizenSystem::IsTooCloseToAnotherCitizen(int index, float radius) const
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return false;

    const XMFLOAT3 pos = GetPosition(index);
    const float rSq = radius * radius;
    for (int i = 0; i < static_cast<int>(m_Citizens.size()); ++i)
    {
        if (i == index)
            continue;
        if (m_Citizens[i].InteractionTimer > 0.0f)
            continue;
        if (DistanceSqXZ(pos, GetPosition(i)) < rSq)
            return true;
    }
    return false;
}

const std::vector<XMFLOAT3>* CitizenSystem::GetRoamPointsForCitizen(const CitizenInstance& citizen) const
{
    if (m_RoamPoints.size() >= 2)
        return &m_RoamPoints;
    if (citizen.Data.Waypoints.size() >= 2)
        return &citizen.Data.Waypoints;
    return nullptr;
}

int CitizenSystem::PickRandomRoamPoint(CitizenInstance& citizen, const XMFLOAT3& from, int previousIndex)
{
    const auto* points = GetRoamPointsForCitizen(citizen);
    if (!points || points->empty())
        return -1;
    if (points->size() == 1)
        return 0;

    std::uniform_int_distribution<int> dist(0, static_cast<int>(points->size()) - 1);
    int fallback = -1;
    float fallbackDist = -1.0f;
    const float minDesiredSq = 18.0f * 18.0f;
    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const int candidate = dist(m_Rng);
        const float dSq = DistanceSqXZ(from, (*points)[candidate]);
        if (candidate != previousIndex && dSq >= minDesiredSq)
            return candidate;
        if (dSq > fallbackDist)
        {
            fallbackDist = dSq;
            fallback = candidate;
        }
    }
    return fallback;
}

bool CitizenSystem::IsInsideRoamPaint(const XMFLOAT3& point) const
{
    for (const auto& area : m_RoamAreas)
    {
        const float radius = (std::max)(0.5f, area.Radius);
        if (DistanceSqXZ(point, area.Center) <= radius * radius)
            return true;
    }
    return false;
}

bool CitizenSystem::IsSegmentInsideRoamPaint(const XMFLOAT3& from, const XMFLOAT3& to) const
{
    const float dx = to.x - from.x;
    const float dz = to.z - from.z;
    const float dist = std::sqrt(dx * dx + dz * dz);
    const int steps = (std::max)(2, static_cast<int>(std::ceil(dist / 0.75f)));
    for (int i = 1; i <= steps; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        XMFLOAT3 sample = {
            from.x + dx * t,
            from.y,
            from.z + dz * t
        };
        if (!IsInsideRoamPaint(sample))
            return false;
    }
    return true;
}

int CitizenSystem::FindPaintSeedArea(const XMFLOAT3& from) const
{
    int containing = -1;
    float containingCenterDist = (std::numeric_limits<float>::max)();
    int nearest = -1;
    float nearestScore = (std::numeric_limits<float>::max)();

    for (int i = 0; i < static_cast<int>(m_RoamAreas.size()); ++i)
    {
        const auto& area = m_RoamAreas[i];
        const float radius = (std::max)(0.5f, area.Radius);
        const float dSq = DistanceSqXZ(from, area.Center);
        const float d = std::sqrt(dSq);
        if (dSq <= radius * radius && dSq < containingCenterDist)
        {
            containingCenterDist = dSq;
            containing = i;
        }

        const float score = (std::max)(0.0f, d - radius);
        if (score < nearestScore)
        {
            nearestScore = score;
            nearest = i;
        }
    }

    return containing >= 0 ? containing : nearest;
}

void CitizenSystem::CollectConnectedRoamAreas(int seedIndex, std::vector<int>& outIndices) const
{
    outIndices.clear();
    if (seedIndex < 0 || seedIndex >= static_cast<int>(m_RoamAreas.size()))
        return;

    std::vector<unsigned char> visited(m_RoamAreas.size(), 0);
    std::vector<int> stack;
    stack.push_back(seedIndex);
    visited[seedIndex] = 1;

    while (!stack.empty())
    {
        const int current = stack.back();
        stack.pop_back();
        outIndices.push_back(current);

        const auto& a = m_RoamAreas[current];
        for (int i = 0; i < static_cast<int>(m_RoamAreas.size()); ++i)
        {
            if (visited[i])
                continue;

            const auto& b = m_RoamAreas[i];
            const float touchRadius = (a.Radius + b.Radius) * 1.08f + 0.25f;
            if (DistanceSqXZ(a.Center, b.Center) <= touchRadius * touchRadius)
            {
                visited[i] = 1;
                stack.push_back(i);
            }
        }
    }
}

bool CitizenSystem::SampleRoamAreaPoint(int areaIndex, XMFLOAT3& outPoint, float radiusScale)
{
    if (areaIndex < 0 || areaIndex >= static_cast<int>(m_RoamAreas.size()))
        return false;

    std::uniform_real_distribution<float> unitDist(0.0f, 1.0f);
    std::uniform_real_distribution<float> angleDist(0.0f, XM_PI * 2.0f);

    const auto& area = m_RoamAreas[areaIndex];
    const float radius = (std::max)(0.5f, area.Radius) * std::clamp(radiusScale, 0.05f, 1.0f);
    const float sampleRadius = std::sqrt(unitDist(m_Rng)) * radius;
    const float angle = angleDist(m_Rng);
    outPoint = {
        area.Center.x + static_cast<float>(std::cos(angle)) * sampleRadius,
        area.Center.y,
        area.Center.z + static_cast<float>(std::sin(angle)) * sampleRadius
    };
    return true;
}

bool CitizenSystem::PickPaintedRoamGoal(const XMFLOAT3& from, XMFLOAT3& outGoal, std::vector<XMFLOAT3>& outRoute)
{
    outRoute.clear();

    const int seed = FindPaintSeedArea(from);
    if (seed < 0)
        return false;

    std::vector<int> component;
    CollectConnectedRoamAreas(seed, component);
    if (component.empty())
        return false;

    std::uniform_int_distribution<int> areaDist(0, static_cast<int>(component.size()) - 1);

    auto withTerrainHeight = [&](XMFLOAT3 candidate) -> XMFLOAT3
    {
        float y = candidate.y;
        if (TryGetTerrainHeight(candidate.x, candidate.z, y))
            candidate.y = y;
        return candidate;
    };

    const float inf = (std::numeric_limits<float>::max)();
    std::vector<float> routeDistance(m_RoamAreas.size(), inf);
    std::vector<int> previous(m_RoamAreas.size(), -1);
    std::vector<unsigned char> visited(m_RoamAreas.size(), 0);
    routeDistance[seed] = 0.0f;

    for (size_t step = 0; step < component.size(); ++step)
    {
        int current = -1;
        float bestDistance = inf;
        for (int areaIndex : component)
        {
            if (!visited[areaIndex] && routeDistance[areaIndex] < bestDistance)
            {
                current = areaIndex;
                bestDistance = routeDistance[areaIndex];
            }
        }

        if (current < 0)
            break;

        visited[current] = 1;
        const auto& a = m_RoamAreas[current];
        for (int next : component)
        {
            if (visited[next])
                continue;

            const auto& b = m_RoamAreas[next];
            const float touchRadius = (a.Radius + b.Radius) * 1.08f + 0.25f;
            const float centerDistanceSq = DistanceSqXZ(a.Center, b.Center);
            if (centerDistanceSq > touchRadius * touchRadius)
                continue;

            const float candidateDistance = routeDistance[current] + std::sqrt(centerDistanceSq);
            if (candidateDistance < routeDistance[next])
            {
                routeDistance[next] = candidateDistance;
                previous[next] = current;
            }
        }
    }

    const float startOffset = std::sqrt(DistanceSqXZ(from, m_RoamAreas[seed].Center));
    std::uniform_real_distribution<float> preferredTravelDist(140.0f, 400.0f);
    const float minTravel = 70.0f;
    const float maxTravel = 400.0f;
    const float preferredTravel = preferredTravelDist(m_Rng);
    const float minDirectDistance = 16.0f;
    XMFLOAT3 fallback = m_RoamAreas[seed].Center;
    int fallbackArea = seed;
    float fallbackTravel = -1.0f;
    float fallbackDirect = -1.0f;
    XMFLOAT3 bestMedium = fallback;
    int bestArea = seed;
    float bestMediumScore = (std::numeric_limits<float>::max)();
    bool hasMedium = false;

    for (int attempt = 0; attempt < 320; ++attempt)
    {
        const int areaIndex = component[areaDist(m_Rng)];
        XMFLOAT3 candidate;
        if (!SampleRoamAreaPoint(areaIndex, candidate))
            continue;

        const float dSq = DistanceSqXZ(from, candidate);
        const float directDistance = std::sqrt(dSq);
        float travelDistance = directDistance;
        if (routeDistance[areaIndex] < inf)
        {
            travelDistance = startOffset + routeDistance[areaIndex] +
                std::sqrt(DistanceSqXZ(candidate, m_RoamAreas[areaIndex].Center));
            if (areaIndex == seed && IsSegmentInsideRoamPaint(from, candidate))
                travelDistance = directDistance;
        }

        if (travelDistance > fallbackTravel ||
            (std::fabs(travelDistance - fallbackTravel) <= 0.01f && directDistance > fallbackDirect))
        {
            fallbackTravel = travelDistance;
            fallbackDirect = directDistance;
            fallback = candidate;
            fallbackArea = areaIndex;
        }

        if (travelDistance >= minTravel && travelDistance <= maxTravel &&
            directDistance >= minDirectDistance && IsInsideRoamPaint(candidate))
        {
            const float score = std::fabs(travelDistance - preferredTravel) +
                std::fabs(directDistance - 48.0f) * 0.12f;
            if (score < bestMediumScore)
            {
                bestMediumScore = score;
                bestMedium = candidate;
                bestArea = areaIndex;
                hasMedium = true;
            }
        }
    }

    outGoal = withTerrainHeight(hasMedium ? bestMedium : fallback);
    const int selectedArea = hasMedium ? bestArea : fallbackArea;

    std::vector<int> reversedAreas;
    int current = selectedArea;
    while (current >= 0 && current != seed)
    {
        reversedAreas.push_back(current);
        current = previous[current];
    }

    for (auto it = reversedAreas.rbegin(); it != reversedAreas.rend(); ++it)
    {
        XMFLOAT3 routePoint = withTerrainHeight(m_RoamAreas[*it].Center);
        if (DistanceSqXZ(from, routePoint) > 2.0f * 2.0f)
            outRoute.push_back(routePoint);
    }

    if (outRoute.empty() || DistanceSqXZ(outRoute.back(), outGoal) > 0.5f * 0.5f)
        outRoute.push_back(outGoal);

    return true;
}

bool CitizenSystem::PickPaintedStepToward(const XMFLOAT3& from, const XMFLOAT3& goal, XMFLOAT3& outTarget)
{
    if (!IsInsideRoamPaint(from))
    {
        outTarget = goal;
        return true;
    }

    if (IsSegmentInsideRoamPaint(from, goal))
    {
        outTarget = goal;
        return true;
    }

    const float dx = goal.x - from.x;
    const float dz = goal.z - from.z;
    const float dist = std::sqrt(dx * dx + dz * dz);
    if (dist <= 0.001f)
        return false;

    const float nx = dx / dist;
    const float nz = dz / dist;
    const float maxStep = (std::min)(dist, 4.0f);
    for (int i = 0; i < 6; ++i)
    {
        const float step = maxStep * (1.0f - 0.12f * static_cast<float>(i));
        XMFLOAT3 candidate = {
            from.x + nx * step,
            from.y,
            from.z + nz * step
        };

        if (IsInsideRoamPaint(candidate) && IsSegmentInsideRoamPaint(from, candidate))
        {
            float y = candidate.y;
            if (TryGetTerrainHeight(candidate.x, candidate.z, y))
                candidate.y = y;
            outTarget = candidate;
            return true;
        }
    }

    std::uniform_real_distribution<float> unitDist(0.0f, 1.0f);
    std::uniform_real_distribution<float> angleDist(0.0f, XM_PI * 2.0f);
    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const float angle = angleDist(m_Rng);
        const float sampleRadius = 1.0f + unitDist(m_Rng) * 3.0f;
        XMFLOAT3 candidate = {
            from.x + static_cast<float>(std::cos(angle)) * sampleRadius,
            from.y,
            from.z + static_cast<float>(std::sin(angle)) * sampleRadius
        };
        if (IsInsideRoamPaint(candidate) && IsSegmentInsideRoamPaint(from, candidate))
        {
            float y = candidate.y;
            if (TryGetTerrainHeight(candidate.x, candidate.z, y))
                candidate.y = y;
            outTarget = candidate;
            return true;
        }
    }

    return false;
}

bool CitizenSystem::PickPathNetworkRoamGoal(const XMFLOAT3& from, XMFLOAT3& outGoal, std::vector<XMFLOAT3>& outRoute)
{
    outRoute.clear();
    const int nodeCount = static_cast<int>(m_RoamAreas.size());
    if (nodeCount < 2 || m_RoamPaths.empty())
        return false;

    const int seed = FindPaintSeedArea(from);
    if (seed < 0 || seed >= nodeCount)
        return false;

    auto withTerrainHeight = [&](XMFLOAT3 candidate) -> XMFLOAT3
    {
        float y = candidate.y;
        if (TryGetTerrainHeight(candidate.x, candidate.z, y))
            candidate.y = y;
        return candidate;
    };

    const float inf = (std::numeric_limits<float>::max)();
    std::vector<float> distance(nodeCount, inf);
    std::vector<int> previous(nodeCount, -1);
    std::vector<unsigned char> visited(nodeCount, 0);
    distance[seed] = 0.0f;

    for (int step = 0; step < nodeCount; ++step)
    {
        int current = -1;
        float best = inf;
        for (int i = 0; i < nodeCount; ++i)
        {
            if (!visited[i] && distance[i] < best)
            {
                best = distance[i];
                current = i;
            }
        }

        if (current < 0)
            break;

        visited[current] = 1;
        for (const auto& path : m_RoamPaths)
        {
            int next = -1;
            if (path.From == current)
                next = path.To;
            else if (path.To == current)
                next = path.From;

            if (next < 0 || next >= nodeCount || visited[next])
                continue;

            const float edgeLength = std::sqrt(DistanceSqXZ(m_RoamAreas[current].Center, m_RoamAreas[next].Center));
            const float candidateDistance = distance[current] + edgeLength;
            if (candidateDistance < distance[next])
            {
                distance[next] = candidateDistance;
                previous[next] = current;
            }
        }
    }

    std::uniform_real_distribution<float> preferredTravelDist(140.0f, 400.0f);
    const float preferredTravel = preferredTravelDist(m_Rng);
    const float minTravel = 90.0f;
    const float maxTravel = 400.0f;
    const float startOffset = std::sqrt(DistanceSqXZ(from, m_RoamAreas[seed].Center));
    auto locationCrowdPenalty = [&](int areaIndex) -> float
    {
        if (areaIndex < 0 || areaIndex >= nodeCount)
            return 0.0f;

        const auto& area = m_RoamAreas[areaIndex];
        const float radius = (std::max)(area.Radius, 2.0f);
        int crowd = 0;
        for (const auto& other : m_Citizens)
        {
            if (other.HasRoamGoal && DistanceSqXZ(other.RoamGoalPoint, area.Center) <= radius * radius)
            {
                ++crowd;
                continue;
            }

            if ((other.WaitTimer > 0.0f || other.InteractionTimer > 0.0f) &&
                DistanceSqXZ(other.Data.Position, area.Center) <= radius * radius)
            {
                ++crowd;
            }
        }
        return static_cast<float>(crowd) * 95.0f;
    };

    int selected = -1;
    int fallback = -1;
    float bestScore = (std::numeric_limits<float>::max)();
    float fallbackScore = (std::numeric_limits<float>::max)();

    for (int i = 0; i < nodeCount; ++i)
    {
        if (i == seed || distance[i] >= inf)
            continue;

        const float travel = startOffset + distance[i];
        const float crowdPenalty = locationCrowdPenalty(i);
        const float farFallbackScore = -travel + crowdPenalty;
        if (farFallbackScore < fallbackScore)
        {
            fallbackScore = farFallbackScore;
            fallback = i;
        }

        if (travel < minTravel || travel > maxTravel)
            continue;

        const float score = std::fabs(travel - preferredTravel) + crowdPenalty;
        if (score < bestScore)
        {
            bestScore = score;
            selected = i;
        }
    }

    if (selected < 0)
        selected = fallback;
    if (selected < 0)
        return false;

    if (!SampleRoamAreaPoint(selected, outGoal, 0.82f))
        outGoal = m_RoamAreas[selected].Center;
    outGoal = withTerrainHeight(outGoal);

    if (!IsInsideRoamPaint(from) || DistanceSqXZ(from, m_RoamAreas[seed].Center) > m_RoamAreas[seed].Radius * m_RoamAreas[seed].Radius)
    {
        XMFLOAT3 seedPoint;
        if (!SampleRoamAreaPoint(seed, seedPoint, 0.42f))
            seedPoint = m_RoamAreas[seed].Center;
        outRoute.push_back(withTerrainHeight(seedPoint));
    }

    std::vector<int> reversed;
    int current = selected;
    while (current >= 0 && current != seed)
    {
        reversed.push_back(current);
        current = previous[current];
    }

    for (auto it = reversed.rbegin(); it != reversed.rend(); ++it)
    {
        XMFLOAT3 routePoint;
        if (!SampleRoamAreaPoint(*it, routePoint, 0.42f))
            routePoint = m_RoamAreas[*it].Center;
        routePoint = withTerrainHeight(routePoint);
        if (outRoute.empty() || DistanceSqXZ(outRoute.back(), routePoint) > 2.0f * 2.0f)
            outRoute.push_back(routePoint);
    }

    if (outRoute.empty() || DistanceSqXZ(outRoute.back(), outGoal) > 0.5f * 0.5f)
        outRoute.push_back(outGoal);

    return !outRoute.empty();
}

bool CitizenSystem::PickPathNetworkRoamTarget(CitizenInstance& citizen, const XMFLOAT3& from, XMFLOAT3& outTarget)
{
    if (!citizen.HasRoamGoal ||
        DistanceSqXZ(from, citizen.RoamGoalPoint) <= 0.75f * 0.75f ||
        citizen.RoamRoute.empty())
    {
        if (!PickPathNetworkRoamGoal(from, citizen.RoamGoalPoint, citizen.RoamRoute))
            return false;
        citizen.HasRoamGoal = true;
        citizen.RoamRouteIndex = 0;
    }

    while (citizen.RoamRouteIndex < citizen.RoamRoute.size() &&
        DistanceSqXZ(from, citizen.RoamRoute[citizen.RoamRouteIndex]) <= 1.25f * 1.25f)
    {
        ++citizen.RoamRouteIndex;
    }

    if (citizen.RoamRouteIndex >= citizen.RoamRoute.size())
    {
        citizen.HasRoamGoal = false;
        citizen.RoamRoute.clear();
        citizen.RoamRouteIndex = 0;
        if (!PickPathNetworkRoamGoal(from, citizen.RoamGoalPoint, citizen.RoamRoute) ||
            citizen.RoamRoute.empty())
        {
            return false;
        }
        citizen.HasRoamGoal = true;
        citizen.RoamRouteIndex = 0;
        outTarget = citizen.RoamRoute.front();
        return true;
    }

    outTarget = citizen.RoamRoute[citizen.RoamRouteIndex];
    return true;
}

bool CitizenSystem::PickPaintedRoamTarget(CitizenInstance& citizen, const XMFLOAT3& from, XMFLOAT3& outTarget)
{
    if (!IsInsideRoamPaint(from))
    {
        const int seed = FindPaintSeedArea(from);
        if (seed < 0)
            return false;

        const auto& area = m_RoamAreas[seed];
        const float radius = (std::max)(0.5f, area.Radius);
        float dirX = from.x - area.Center.x;
        float dirZ = from.z - area.Center.z;
        float dirLen = std::sqrt(dirX * dirX + dirZ * dirZ);
        if (dirLen <= 0.001f)
        {
            std::uniform_real_distribution<float> angleDist(0.0f, XM_PI * 2.0f);
            const float angle = angleDist(m_Rng);
            dirX = static_cast<float>(std::cos(angle));
            dirZ = static_cast<float>(std::sin(angle));
            dirLen = 1.0f;
        }

        const float nx = dirX / dirLen;
        const float nz = dirZ / dirLen;
        const float tx = -nz;
        const float tz = nx;
        std::uniform_real_distribution<float> jitterDist(-0.35f, 0.35f);
        const float jitter = jitterDist(m_Rng) * radius;

        XMFLOAT3 entry = {
            area.Center.x + nx * radius * 0.72f + tx * jitter,
            area.Center.y,
            area.Center.z + nz * radius * 0.72f + tz * jitter
        };
        if (!IsInsideRoamPaint(entry))
            entry = area.Center;

        float y = entry.y;
        if (TryGetTerrainHeight(entry.x, entry.z, y))
            entry.y = y;

        citizen.HasRoamGoal = false;
        citizen.RoamRoute.clear();
        citizen.RoamRouteIndex = 0;
        outTarget = entry;
        return true;
    }

    if (!citizen.HasRoamGoal ||
        !IsInsideRoamPaint(citizen.RoamGoalPoint) ||
        DistanceSqXZ(from, citizen.RoamGoalPoint) <= 0.75f * 0.75f)
    {
        if (!PickPaintedRoamGoal(from, citizen.RoamGoalPoint, citizen.RoamRoute))
            return false;
        citizen.HasRoamGoal = true;
        citizen.RoamRouteIndex = 0;
    }

    while (citizen.RoamRouteIndex < citizen.RoamRoute.size() &&
        DistanceSqXZ(from, citizen.RoamRoute[citizen.RoamRouteIndex]) <= 1.25f * 1.25f)
    {
        ++citizen.RoamRouteIndex;
    }

    const XMFLOAT3 routeTarget = citizen.RoamRouteIndex < citizen.RoamRoute.size()
        ? citizen.RoamRoute[citizen.RoamRouteIndex]
        : citizen.RoamGoalPoint;

    if (!PickPaintedStepToward(from, routeTarget, outTarget))
    {
        citizen.HasRoamGoal = false;
        citizen.RoamRoute.clear();
        citizen.RoamRouteIndex = 0;
        if (!PickPaintedRoamGoal(from, citizen.RoamGoalPoint, citizen.RoamRoute))
            return false;
        citizen.HasRoamGoal = true;
        citizen.RoamRouteIndex = 0;
        return PickPaintedStepToward(from, citizen.RoamRoute.empty() ? citizen.RoamGoalPoint : citizen.RoamRoute.front(), outTarget);
    }

    return true;
}

bool CitizenSystem::SampleAnimalRoamAreaPoint(int areaIndex, XMFLOAT3& outPoint, float radiusScale)
{
    if (areaIndex < 0 || areaIndex >= static_cast<int>(m_AnimalRoamAreas.size()))
        return false;

    std::uniform_real_distribution<float> unitDist(0.0f, 1.0f);
    std::uniform_real_distribution<float> angleDist(0.0f, XM_PI * 2.0f);

    const auto& area = m_AnimalRoamAreas[areaIndex];
    const float radius = (std::max)(0.5f, area.Radius) * std::clamp(radiusScale, 0.05f, 1.0f);
    const float sampleRadius = std::sqrt(unitDist(m_Rng)) * radius;
    const float angle = angleDist(m_Rng);
    outPoint = {
        area.Center.x + static_cast<float>(std::cos(angle)) * sampleRadius,
        area.Center.y,
        area.Center.z + static_cast<float>(std::sin(angle)) * sampleRadius
    };

    float y = outPoint.y;
    if (TryGetTerrainHeight(outPoint.x, outPoint.z, y))
        outPoint.y = y;
    return true;
}

bool CitizenSystem::PickAnimalRoamTarget(CitizenInstance& citizen, const XMFLOAT3& from, XMFLOAT3& outTarget)
{
    if (m_AnimalRoamAreas.empty())
        return false;

    if (citizen.HasRoamGoal && DistanceSqXZ(from, citizen.RoamGoalPoint) > 0.45f * 0.45f)
    {
        outTarget = citizen.RoamGoalPoint;
        return true;
    }

    std::uniform_int_distribution<int> areaDist(0, static_cast<int>(m_AnimalRoamAreas.size()) - 1);
    const float minDistance = m_AnimalRoamAreas.size() > 1 ? 3.5f : 0.0f;
    XMFLOAT3 fallback = m_AnimalRoamAreas.front().Center;
    float fallbackDistSq = -1.0f;

    for (int attempt = 0; attempt < 48; ++attempt)
    {
        const int areaIndex = areaDist(m_Rng);
        XMFLOAT3 candidate;
        if (!SampleAnimalRoamAreaPoint(areaIndex, candidate, 0.88f))
            continue;

        const float distSq = DistanceSqXZ(from, candidate);
        if (distSq > fallbackDistSq)
        {
            fallbackDistSq = distSq;
            fallback = candidate;
        }
        if (distSq >= minDistance * minDistance)
        {
            outTarget = candidate;
            citizen.RoamGoalPoint = candidate;
            citizen.RoamRoute.clear();
            citizen.RoamRoute.push_back(candidate);
            citizen.RoamRouteIndex = 0;
            citizen.HasRoamGoal = true;
            citizen.TargetWaypoint = -1;
            return true;
        }
    }

    outTarget = fallback;
    citizen.RoamGoalPoint = fallback;
    citizen.RoamRoute.clear();
    citizen.RoamRoute.push_back(fallback);
    citizen.RoamRouteIndex = 0;
    citizen.HasRoamGoal = true;
    citizen.TargetWaypoint = -1;
    return true;
}

int CitizenSystem::FindNearbySocialCandidate(int index, float radius) const
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return -1;

    const auto& citizen = m_Citizens[index];
    if (citizen.Data.IsAnimal || !citizen.Data.AllowSocial || !citizen.Data.CanMove ||
        citizen.InteractionCooldown > 0.0f || citizen.InteractionTimer > 0.0f ||
        citizen.WaitTimer <= 0.0f || citizen.HasTargetPoint || citizen.PartnerIndex >= 0 || citizen.SocialApproachIndex >= 0)
        return -1;

    const XMFLOAT3 pos = GetPosition(index);
    const float maxSq = radius * radius;
    int bestIndex = -1;
    float bestSq = maxSq;

    for (int i = 0; i < static_cast<int>(m_Citizens.size()); ++i)
    {
        if (i == index)
            continue;

        const auto& other = m_Citizens[i];
        if (other.Data.IsAnimal || !other.Data.AllowSocial || !other.Data.CanMove ||
            other.InteractionTimer > 0.0f || other.InteractionCooldown > 0.0f)
            continue;
        if (other.WaitTimer <= 0.0f || other.HasTargetPoint || other.SocialApproachIndex >= 0 || other.PartnerIndex >= 0)
            continue;
        if (citizen.SocialClipNames.empty() || other.SocialClipNames.empty())
            continue;

        const float dSq = DistanceSqXZ(pos, GetPosition(i));
        if (dSq < bestSq)
        {
            bestSq = dSq;
            bestIndex = i;
        }
    }

    return bestIndex;
}

void CitizenSystem::BeginSocialApproach(int index, int partnerIndex)
{
    if (index < 0 || partnerIndex < 0 ||
        index >= static_cast<int>(m_Citizens.size()) ||
        partnerIndex >= static_cast<int>(m_Citizens.size()) ||
        index == partnerIndex)
    {
        return;
    }

    auto& citizen = m_Citizens[index];
    auto& other = m_Citizens[partnerIndex];
    citizen.SocialApproachIndex = partnerIndex;
    other.SocialApproachIndex = index;
    citizen.HasTargetPoint = false;
    other.HasTargetPoint = false;
    citizen.HasRoamGoal = false;
    other.HasRoamGoal = false;
    citizen.RoamRoute.clear();
    other.RoamRoute.clear();
    citizen.RoamRouteIndex = 0;
    other.RoamRouteIndex = 0;
    citizen.WaitTimer = 0.0f;
    other.WaitTimer = 0.0f;
}

bool CitizenSystem::ComputeSocialApproachTarget(int index, int partnerIndex, XMFLOAT3& outTarget) const
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()) ||
        partnerIndex < 0 || partnerIndex >= static_cast<int>(m_Citizens.size()) ||
        index == partnerIndex)
    {
        return false;
    }

    const XMFLOAT3 pos = GetPosition(index);
    const XMFLOAT3 other = GetPosition(partnerIndex);
    float dx = pos.x - other.x;
    float dz = pos.z - other.z;
    float len = std::sqrt(dx * dx + dz * dz);
    if (len <= 0.001f)
    {
        dx = 1.0f;
        dz = 0.0f;
        len = 1.0f;
    }

    const float desiredDistance = 0.95f;
    outTarget = {
        other.x + (dx / len) * desiredDistance,
        other.y,
        other.z + (dz / len) * desiredDistance
    };

    float y = outTarget.y;
    if (TryGetTerrainHeight(outTarget.x, outTarget.z, y))
        outTarget.y = y;
    return true;
}

bool CitizenSystem::PickRandomRoamTarget(CitizenInstance& citizen, const XMFLOAT3& from, XMFLOAT3& outTarget)
{
    if (citizen.Data.IsAnimal)
        return PickAnimalRoamTarget(citizen, from, outTarget);

    if (!m_RoamAreas.empty())
    {
        if (!m_RoamPaths.empty())
        {
            if (PickPathNetworkRoamTarget(citizen, from, outTarget))
                return true;
        }

        if (!PickPaintedRoamTarget(citizen, from, outTarget))
            return false;
        citizen.TargetWaypoint = -1;
        return true;
    }

    const auto* points = GetRoamPointsForCitizen(citizen);
    const int nextPoint = PickRandomRoamPoint(citizen, from, citizen.TargetWaypoint);
    if (!points || nextPoint < 0 || nextPoint >= static_cast<int>(points->size()))
        return false;

    outTarget = (*points)[nextPoint];
    citizen.TargetWaypoint = nextPoint;
    return true;
}

void CitizenSystem::StartInteraction(int a, int b)
{
    if (a < 0 || b < 0 || a >= static_cast<int>(m_Citizens.size()) || b >= static_cast<int>(m_Citizens.size()))
        return;

    auto& ca = m_Citizens[a];
    auto& cb = m_Citizens[b];
    if (!ca.Data.AllowSocial || !cb.Data.AllowSocial)
        return;
    if (ca.SocialClipNames.empty() || cb.SocialClipNames.empty())
        return;

    std::uniform_real_distribution<float> durationDist(5.0f, 60.0f);
    std::uniform_real_distribution<float> cooldownDist(4.0f, 12.0f);
    std::uniform_int_distribution<int> clipA(0, static_cast<int>(ca.SocialClipNames.size()) - 1);
    std::uniform_int_distribution<int> clipB(0, static_cast<int>(cb.SocialClipNames.size()) - 1);

    const float duration = durationDist(m_Rng);
    ca.InteractionTimer = duration;
    cb.InteractionTimer = duration;
    ca.InteractionCooldown = duration + cooldownDist(m_Rng);
    cb.InteractionCooldown = duration + cooldownDist(m_Rng);
    ca.PartnerIndex = b;
    cb.PartnerIndex = a;
    ca.SocialApproachIndex = -1;
    cb.SocialApproachIndex = -1;
    ca.HasTargetPoint = false;
    cb.HasTargetPoint = false;
    ca.HasRoamGoal = false;
    cb.HasRoamGoal = false;
    ca.RoamRoute.clear();
    cb.RoamRoute.clear();
    ca.RoamRouteIndex = 0;
    cb.RoamRouteIndex = 0;
    ca.WaitTimer = 0.0f;
    cb.WaitTimer = 0.0f;
    ca.ActiveSocialClip = ca.SocialClipNames[clipA(m_Rng)];
    cb.ActiveSocialClip = cb.SocialClipNames[clipB(m_Rng)];
    UpdateInteractionFacing(a);
}

void CitizenSystem::UpdateInteractionFacing(int index)
{
    if (index < 0 || index >= static_cast<int>(m_Citizens.size()))
        return;

    auto& citizen = m_Citizens[index];
    if (!citizen.Ent || citizen.PartnerIndex < 0 || citizen.PartnerIndex >= static_cast<int>(m_Citizens.size()))
        return;

    auto& partner = m_Citizens[citizen.PartnerIndex];
    auto* tf = citizen.Transform;
    auto* partnerTf = partner.Transform;
    if (!tf || !partnerTf)
        return;

    const float dx = partnerTf->Position.x - tf->Position.x;
    const float dz = partnerTf->Position.z - tf->Position.z;
    if (dx * dx + dz * dz <= 0.0001f)
        return;

    tf->Rotation.y = std::atan2(dx, dz);
    partnerTf->Rotation.y = std::atan2(-dx, -dz);

    citizen.Data.RotationDegrees = tf->Rotation.y * (180.0f / XM_PI);
    partner.Data.RotationDegrees = partnerTf->Rotation.y * (180.0f / XM_PI);
}

void CitizenSystem::Update(float deltaTime)
{
    if (deltaTime <= 0.0f)
        return;

    for (auto& citizen : m_Citizens)
    {
        if (citizen.InteractionCooldown > 0.0f)
            citizen.InteractionCooldown -= deltaTime;
        if (citizen.SocialScanTimer > 0.0f)
            citizen.SocialScanTimer -= deltaTime;
    }

    std::uniform_real_distribution<float> waitDist(5.0f, 60.0f);
    std::uniform_real_distribution<float> socialScanDist(0.45f, 1.35f);

    for (int i = 0; i < static_cast<int>(m_Citizens.size()); ++i)
    {
        auto& citizen = m_Citizens[i];
        if (!citizen.Ent || !citizen.Transform)
            continue;

        auto* tf = citizen.Transform;

        if (citizen.InteractionTimer > 0.0f)
        {
            citizen.InteractionTimer -= deltaTime;
            UpdateInteractionFacing(i);
            SetCitizenClip(citizen, citizen.ActiveSocialClip.empty() ? "idle" : citizen.ActiveSocialClip, 1.0f);
            if (citizen.InteractionTimer <= 0.0f)
            {
                citizen.PartnerIndex = -1;
                citizen.SocialApproachIndex = -1;
                citizen.ActiveSocialClip.clear();
                citizen.HasTargetPoint = false;
                citizen.HasRoamGoal = false;
                citizen.RoamRoute.clear();
                citizen.RoamRouteIndex = 0;
            }
            citizen.Data.Position = tf->Position;
            citizen.Data.RotationDegrees = tf->Rotation.y * (180.0f / XM_PI);
            continue;
        }

        const auto* roamPoints = GetRoamPointsForCitizen(citizen);
        const bool hasRoamAreas = citizen.Data.IsAnimal ? !m_AnimalRoamAreas.empty() : !m_RoamAreas.empty();
        const bool hasRoamPoints = !citizen.Data.IsAnimal && roamPoints && roamPoints->size() >= 2;
        if (!m_SimulationEnabled || !citizen.Data.CanMove || (!hasRoamAreas && !hasRoamPoints))
        {
            SetCitizenClip(citizen, "idle", 1.0f);
            citizen.Data.Position = tf->Position;
            citizen.HasTargetPoint = false;
            citizen.HasRoamGoal = false;
            citizen.RoamRoute.clear();
            citizen.RoamRouteIndex = 0;
            continue;
        }

        if (citizen.WaitTimer > 0.0f)
        {
            if (citizen.HasRoamGoal || citizen.HasTargetPoint)
            {
                citizen.WaitTimer = 0.0f;
            }
            else
            {
                int socialTarget = -1;
                if (citizen.SocialScanTimer <= 0.0f)
                {
                    citizen.SocialScanTimer = socialScanDist(m_Rng);
                    socialTarget = FindNearbySocialCandidate(i, 7.5f);
                }
                if (socialTarget >= 0)
                {
                    BeginSocialApproach(i, socialTarget);
                    SetCitizenClip(citizen, "idle", 1.0f);
                    citizen.Data.Position = tf->Position;
                    continue;
                }

                citizen.WaitTimer -= deltaTime;
                SetCitizenClip(citizen, "idle", 1.0f);
                citizen.Data.Position = tf->Position;
                continue;
            }
        }

        if (citizen.SocialApproachIndex >= 0)
        {
            const int partner = citizen.SocialApproachIndex;
            bool canApproach = partner >= 0 && partner < static_cast<int>(m_Citizens.size()) &&
                m_Citizens[partner].Data.AllowSocial &&
                m_Citizens[partner].InteractionTimer <= 0.0f &&
                m_Citizens[partner].InteractionCooldown <= 0.0f &&
                citizen.Data.AllowSocial &&
                citizen.InteractionCooldown <= 0.0f;

            if (!canApproach)
            {
                citizen.SocialApproachIndex = -1;
                citizen.HasTargetPoint = false;
            }
            else if (DistanceSqXZ(tf->Position, GetPosition(partner)) <= 1.35f * 1.35f)
            {
                StartInteraction(i, partner);
                citizen.Data.Position = tf->Position;
                SetCitizenClip(citizen, citizen.ActiveSocialClip.empty() ? "idle" : citizen.ActiveSocialClip, 1.0f);
                continue;
            }
            else if (ComputeSocialApproachTarget(i, partner, citizen.TargetPoint))
            {
                citizen.HasTargetPoint = true;
            }
        }

        if (!citizen.HasTargetPoint ||
            (!hasRoamAreas && (citizen.TargetWaypoint < 0 ||
                citizen.TargetWaypoint >= static_cast<int>(roamPoints->size()))))
        {
            if (!PickRandomRoamTarget(citizen, tf->Position, citizen.TargetPoint))
            {
                SetCitizenClip(citizen, "idle", 1.0f);
                citizen.Data.Position = tf->Position;
                continue;
            }
            citizen.HasTargetPoint = true;
        }

        XMFLOAT3 target = citizen.TargetPoint;
        float targetY = target.y;
        if (TryGetTerrainHeight(target.x, target.z, targetY))
            target.y = targetY;

        const float dx = target.x - tf->Position.x;
        const float dz = target.z - tf->Position.z;
        const float distSq = dx * dx + dz * dz;
        const float arrive = 0.18f;

        if (distSq <= arrive * arrive)
        {
            tf->Position = target;
            citizen.Data.Position = tf->Position;
            if (citizen.SocialApproachIndex >= 0)
            {
                const int partner = citizen.SocialApproachIndex;
                if (partner >= 0 && partner < static_cast<int>(m_Citizens.size()))
                    StartInteraction(i, partner);
                citizen.HasTargetPoint = false;
                SetCitizenClip(citizen, citizen.ActiveSocialClip.empty() ? "idle" : citizen.ActiveSocialClip, 1.0f);
                continue;
            }

            const bool reachedRoamGoal = !hasRoamAreas || !citizen.HasRoamGoal ||
                DistanceSqXZ(tf->Position, citizen.RoamGoalPoint) <= 1.25f * 1.25f;

            if (hasRoamAreas && !reachedRoamGoal)
            {
                citizen.HasTargetPoint = false;
                SetCitizenClip(citizen, "idle", 1.0f);
                continue;
            }

            citizen.HasTargetPoint = false;
            if (reachedRoamGoal)
            {
                citizen.HasRoamGoal = false;
                citizen.RoamRoute.clear();
                citizen.RoamRouteIndex = 0;
            }
            citizen.WaitTimer = waitDist(m_Rng);
            SetCitizenClip(citizen, "idle", 1.0f);
            continue;
        }

        const float dist = std::sqrt(distSq);
        const float nx = dx / dist;
        const float nz = dz / dist;
        const float speed = (std::max)(0.05f, citizen.Data.WalkSpeed);
        const float step = (std::min)(speed * deltaTime, dist);
        const XMFLOAT3 previousPos = tf->Position;
        if (citizen.Data.IsAnimal && m_Scene)
        {
            const XMFLOAT3 desiredMove = { nx * step, 0.0f, nz * step };
            tf->Position = m_Scene->GetCollisionManager().MoveCapsuleWithSliding(
                tf->Position, desiredMove, 0.55f, 0.18f, citizen.Ent);

            const float movedSq = DistanceSqXZ(previousPos, tf->Position);
            if (step > 0.02f && movedSq <= 0.01f * 0.01f)
                citizen.BlockedTimer += deltaTime;
            else
                citizen.BlockedTimer = 0.0f;

            if (citizen.BlockedTimer >= 1.25f)
            {
                citizen.BlockedTimer = 0.0f;
                citizen.HasTargetPoint = false;
                citizen.HasRoamGoal = false;
                citizen.RoamRoute.clear();
                citizen.RoamRouteIndex = 0;
                citizen.WaitTimer = 0.35f;
                SetCitizenClip(citizen, "idle", 1.0f);
                citizen.Data.Position = tf->Position;
                continue;
            }
        }
        else
        {
            tf->Position.x += nx * step;
            tf->Position.z += nz * step;
            citizen.BlockedTimer = 0.0f;
        }

        float y = tf->Position.y;
        if (TryGetTerrainHeight(tf->Position.x, tf->Position.z, y))
            tf->Position.y = y;

        tf->Rotation.y = std::atan2(nx, nz);
        citizen.Data.Position = tf->Position;
        citizen.Data.RotationDegrees = tf->Rotation.y * (180.0f / XM_PI);

        float playback = speed / 1.35f;
        if (playback < 0.65f) playback = 0.65f;
        if (playback > 1.45f) playback = 1.45f;
        SetCitizenClip(citizen, "walk", playback);
    }
}
