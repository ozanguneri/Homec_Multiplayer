#pragma once

#include <DirectXMath.h>
#include <random>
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

    struct CitizenAssetInfo
    {
        std::string DisplayName;
        std::string RelativePath;
    };

    struct CitizenRoamArea
    {
        DirectX::XMFLOAT3 Center = { 0.0f, 0.0f, 0.0f };
        float Radius = 4.0f;
    };

    struct CitizenRoamPath
    {
        int From = -1;
        int To = -1;
    };

    struct CitizenData
    {
        std::string Name = "Citizen";
        std::string ModelFile;
        std::string IdleAnim;
        std::string WalkAnim;
        std::vector<std::string> SocialAnims;
        std::vector<DirectX::XMFLOAT3> Waypoints;
        DirectX::XMFLOAT3 Position = { 0.0f, 0.0f, 0.0f };
        float RotationDegrees = 0.0f;
        float Scale = 0.02f;
        float WalkSpeed = 1.35f;
        bool CanMove = true;
        bool LoopPath = true;
        bool AllowSocial = true;
        bool IsAnimal = false;
    };

    class HOMEC_ENGINE_API CitizenSystem
    {
    public:
        CitizenSystem();
        ~CitizenSystem();

        void SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene);

        bool ScanAssets();
        const std::vector<CitizenAssetInfo>& GetModelCatalog() const { return m_ModelCatalog; }
        const std::vector<CitizenAssetInfo>& GetAnimalModelCatalog() const { return m_AnimalModelCatalog; }
        const std::vector<CitizenAssetInfo>& GetAnimationCatalog() const { return m_AnimationCatalog; }

        CitizenData MakeDefaultCitizen(const std::string& modelFile,
                                        const DirectX::XMFLOAT3& position) const;
        CitizenData MakeDefaultAnimal(const std::string& modelFile,
                                      const DirectX::XMFLOAT3& position) const;

        bool LoadFromJSON(const std::string& jsonPath);
        bool SaveToJSON(const std::string& jsonPath) const;
        bool LoadAnimalsFromJSON(const std::string& jsonPath);
        bool SaveAnimalsToJSON(const std::string& jsonPath) const;
        void Clear();

        int AddCitizen(const CitizenData& data);
        void RemoveCitizen(int index);
        void Update(float deltaTime);

        int GetCount() const { return static_cast<int>(m_Citizens.size()); }
        int GetHumanCount() const;
        int GetAnimalCount() const;
        const CitizenData* GetData(int index) const;
        CitizenData* GetMutableData(int index);
        Entity* GetEntity(int index) const;
        bool IsAnimal(int index) const;
        DirectX::XMFLOAT3 GetPosition(int index) const;
        bool GetDebugTargetPoint(int index, DirectX::XMFLOAT3& outPoint) const;
        bool GetDebugRoamGoalPoint(int index, DirectX::XMFLOAT3& outPoint) const;
        bool GetDebugRoamRoute(int index, std::vector<DirectX::XMFLOAT3>& outRoute) const;
        int GetDebugSocialTargetIndex(int index) const;
        const std::vector<DirectX::XMFLOAT3>& GetRoamPoints() const { return m_RoamPoints; }
        int GetRoamPointCount() const { return static_cast<int>(m_RoamPoints.size()); }
        const std::vector<CitizenRoamArea>& GetRoamAreas() const { return m_RoamAreas; }
        int GetRoamAreaCount() const { return static_cast<int>(m_RoamAreas.size()); }
        const std::vector<CitizenRoamPath>& GetRoamPaths() const { return m_RoamPaths; }
        int GetRoamPathCount() const { return static_cast<int>(m_RoamPaths.size()); }
        const std::vector<CitizenRoamArea>& GetAnimalRoamAreas() const { return m_AnimalRoamAreas; }
        int GetAnimalRoamAreaCount() const { return static_cast<int>(m_AnimalRoamAreas.size()); }

        void ApplyDataToEntity(int index);
        void SetCitizenPosition(int index, const DirectX::XMFLOAT3& position);
        void AddWaypoint(int index, const DirectX::XMFLOAT3& point);
        void RemoveLastWaypoint(int index);
        void AddRoamPoint(const DirectX::XMFLOAT3& point);
        void RemoveLastRoamPoint();
        void ClearRoamPoints();
        int AddRoamLocation(const DirectX::XMFLOAT3& center, float radius);
        void AddRoamArea(const DirectX::XMFLOAT3& center, float radius);
        void RemoveLastRoamArea();
        void ClearRoamAreas();
        int RemoveRoamAreasInBrush(const DirectX::XMFLOAT3& center, float radius);
        int FindRoamLocationAt(const DirectX::XMFLOAT3& point) const;
        void MoveRoamLocation(int index, const DirectX::XMFLOAT3& center);
        void MoveRoamPath(int index, const DirectX::XMFLOAT3& midpoint);
        bool AddRoamPath(int from, int to);
        void RemoveLastRoamPath();
        void ClearRoamPaths();
        int AddAnimalRoamLocation(const DirectX::XMFLOAT3& center, float radius);
        void RemoveLastAnimalRoamArea();
        void ClearAnimalRoamAreas();
        int FindAnimalRoamLocationAt(const DirectX::XMFLOAT3& point) const;
        void MoveAnimalRoamLocation(int index, const DirectX::XMFLOAT3& center);

        void SetSimulationEnabled(bool enabled) { m_SimulationEnabled = enabled; }
        bool IsSimulationEnabled() const { return m_SimulationEnabled; }

        const std::string& GetLastStatus() const { return m_LastStatus; }

    private:
        struct CitizenInstance
        {
            CitizenData Data;
            Entity* Ent = nullptr;
            TransformComponent* Transform = nullptr;
            Homec::Renderer::Model* Model = nullptr;
            std::vector<std::string> SocialClipNames;
            int TargetWaypoint = -1;
            DirectX::XMFLOAT3 TargetPoint = { 0.0f, 0.0f, 0.0f };
            DirectX::XMFLOAT3 RoamGoalPoint = { 0.0f, 0.0f, 0.0f };
            std::vector<DirectX::XMFLOAT3> RoamRoute;
            size_t RoamRouteIndex = 0;
            bool HasTargetPoint = false;
            bool HasRoamGoal = false;
            float WaitTimer = 0.0f;
            float SocialScanTimer = 0.0f;
            float InteractionTimer = 0.0f;
            float InteractionCooldown = 0.0f;
            int PartnerIndex = -1;
            int SocialApproachIndex = -1;
            float BlockedTimer = 0.0f;
            std::string ActiveSocialClip;
        };

        bool LoadModel(CitizenInstance& citizen);
        void SpawnCitizen(int index);
        void DespawnCitizen(int index);
        void SetCitizenClip(CitizenInstance& citizen, const std::string& clip, float playback = 1.0f);
        bool TryGetTerrainHeight(float worldX, float worldZ, float& outY) const;
        bool EnsureTerrainCache() const;
        std::string FindAnimationByKeywords(const std::vector<std::string>& keywords) const;
        const std::vector<DirectX::XMFLOAT3>* GetRoamPointsForCitizen(const CitizenInstance& citizen) const;
        int PickRandomRoamPoint(CitizenInstance& citizen, const DirectX::XMFLOAT3& from, int previousIndex);
        bool PickRandomRoamTarget(CitizenInstance& citizen, const DirectX::XMFLOAT3& from, DirectX::XMFLOAT3& outTarget);
        bool IsInsideRoamPaint(const DirectX::XMFLOAT3& point) const;
        bool IsSegmentInsideRoamPaint(const DirectX::XMFLOAT3& from, const DirectX::XMFLOAT3& to) const;
        int FindPaintSeedArea(const DirectX::XMFLOAT3& from) const;
        void CollectConnectedRoamAreas(int seedIndex, std::vector<int>& outIndices) const;
        bool SampleRoamAreaPoint(int areaIndex, DirectX::XMFLOAT3& outPoint, float radiusScale = 1.0f);
        bool PickPaintedRoamGoal(const DirectX::XMFLOAT3& from, DirectX::XMFLOAT3& outGoal, std::vector<DirectX::XMFLOAT3>& outRoute);
        bool PickPaintedStepToward(const DirectX::XMFLOAT3& from, const DirectX::XMFLOAT3& goal, DirectX::XMFLOAT3& outTarget);
        bool PickPaintedRoamTarget(CitizenInstance& citizen, const DirectX::XMFLOAT3& from, DirectX::XMFLOAT3& outTarget);
        bool PickPathNetworkRoamGoal(const DirectX::XMFLOAT3& from, DirectX::XMFLOAT3& outGoal, std::vector<DirectX::XMFLOAT3>& outRoute);
        bool PickPathNetworkRoamTarget(CitizenInstance& citizen, const DirectX::XMFLOAT3& from, DirectX::XMFLOAT3& outTarget);
        bool SampleAnimalRoamAreaPoint(int areaIndex, DirectX::XMFLOAT3& outPoint, float radiusScale = 1.0f);
        bool PickAnimalRoamTarget(CitizenInstance& citizen, const DirectX::XMFLOAT3& from, DirectX::XMFLOAT3& outTarget);
        void InvalidateRoamTargets();
        int FindNearbySocialCandidate(int index, float radius) const;
        void BeginSocialApproach(int index, int partnerIndex);
        bool ComputeSocialApproachTarget(int index, int partnerIndex, DirectX::XMFLOAT3& outTarget) const;
        void StartInteraction(int a, int b);
        void UpdateInteractionFacing(int index);
        bool IsTooCloseToAnotherCitizen(int index, float radius) const;
        void ClearActors(bool animals);

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        Scene* m_Scene = nullptr;
        mutable Entity* m_CachedTerrainEntity = nullptr;
        mutable TransformComponent* m_CachedTerrainTransform = nullptr;
        mutable Homec::Renderer::Terrain* m_CachedTerrain = nullptr;
        bool m_SimulationEnabled = true;
        std::vector<CitizenAssetInfo> m_ModelCatalog;
        std::vector<CitizenAssetInfo> m_AnimalModelCatalog;
        std::vector<CitizenAssetInfo> m_AnimationCatalog;
        std::vector<DirectX::XMFLOAT3> m_RoamPoints;
        std::vector<CitizenRoamArea> m_RoamAreas;
        std::vector<CitizenRoamPath> m_RoamPaths;
        std::vector<CitizenRoamArea> m_AnimalRoamAreas;
        std::vector<CitizenInstance> m_Citizens;
        mutable std::string m_LastStatus;
        std::mt19937 m_Rng;
    };
}
