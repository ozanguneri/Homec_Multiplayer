#pragma once

#include <DirectXMath.h>
#include <string>
#include <vector>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    class DX11Renderer;
    class Model;
    class Terrain;
}

namespace Homec::Engine
{
    class Entity;
    class Scene;
    class TransformComponent;

    struct NpcAssetInfo
    {
        std::string DisplayName;
        std::string ModelDir;
        std::string ModelFile;
        std::string IdleAnim;
    };

    struct NpcData
    {
        std::string Name = "Npc";
        std::string ModelDir;
        std::string ModelFile;
        std::string IdleAnim = "Idle.fbx";
        DirectX::XMFLOAT3 Position = { 0.0f, 0.0f, 0.0f };
        DirectX::XMFLOAT3 ModelRotationOffset = { 0.0f, 0.0f, 0.0f };
        float RotationDegrees = 0.0f;
        float Scale = 0.02f;
    };

    class HOMEC_ENGINE_API NpcSystem
    {
    public:
        NpcSystem() = default;
        ~NpcSystem();

        void SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene);

        bool ScanAssets();
        const std::vector<NpcAssetInfo>& GetModelCatalog() const { return m_ModelCatalog; }

        NpcData MakeDefaultNpc(const NpcAssetInfo& asset,
                               const DirectX::XMFLOAT3& position) const;

        bool LoadFromJSON(const std::string& jsonPath);
        bool SaveToJSON(const std::string& jsonPath) const;
        void Clear();

        int AddNpc(const NpcData& data);
        void RemoveNpc(int index);
        void Update(float deltaTime);

        int GetCount() const { return static_cast<int>(m_Npcs.size()); }
        const NpcData* GetData(int index) const;
        NpcData* GetMutableData(int index);
        Entity* GetEntity(int index) const;
        DirectX::XMFLOAT3 GetPosition(int index) const;

        void ApplyDataToEntity(int index);
        void SetNpcPosition(int index, const DirectX::XMFLOAT3& position);

        const std::string& GetLastStatus() const { return m_LastStatus; }

    private:
        struct NpcInstance
        {
            NpcData Data;
            Entity* Ent = nullptr;
            TransformComponent* Transform = nullptr;
            Homec::Renderer::Model* Model = nullptr;
        };

        bool LoadModel(NpcInstance& npc);
        void SpawnNpc(int index);
        void DespawnNpc(int index);
        bool TryGetTerrainHeight(float worldX, float worldZ, float& outY) const;
        bool EnsureTerrainCache() const;

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        Scene* m_Scene = nullptr;
        mutable Entity* m_CachedTerrainEntity = nullptr;
        mutable TransformComponent* m_CachedTerrainTransform = nullptr;
        mutable Homec::Renderer::Terrain* m_CachedTerrain = nullptr;
        std::vector<NpcAssetInfo> m_ModelCatalog;
        std::vector<NpcInstance> m_Npcs;
        mutable std::string m_LastStatus;
    };
}
