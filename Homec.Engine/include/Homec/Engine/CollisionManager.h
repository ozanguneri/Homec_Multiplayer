#pragma once
#include <vector>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <DirectXMath.h>

namespace Homec::Engine
{
    class Entity;
    class ColliderComponent;
    class TransformComponent;
    class RigidbodyComponent;

    struct CollisionHit
    {
        bool Hit = false;
        DirectX::XMFLOAT3 Normal = { 0, 0, 0 };
        float Penetration = 0.0f;
        Entity* Other = nullptr;

        // Compound collider info
        int  SubColliderIndex = -1;
        bool IsWalkable       = false;
        bool BlocksMovement   = true;
    };

    struct PhysBody
    {
        Entity* entity = nullptr;
        TransformComponent* transform = nullptr;
        ColliderComponent* collider = nullptr;
        RigidbodyComponent* rb = nullptr;
    };

    class CollisionManager
    {
    public:
        void GatherColliders(const std::vector<Entity*>& entities);
        void InvalidateCache();

        // Resolve all AABB vs AABB / capsule vs AABB collisions
        void ResolveAll();

        // Test a capsule at the given base position against all world AABBs
        // layerMask: only test sub-colliders whose LayerMask overlaps this value
        std::vector<CollisionHit> TestCapsuleVsWorld(
            const DirectX::XMFLOAT3& capsulePos, float capsuleHeight, float capsuleRadius,
            Entity* ignore = nullptr,
            uint32_t layerMask = 0xFFFFFFFF) const;

        // Move a capsule with iterative sliding collision response
        // Only colliders with BlocksMovement=true are considered
        DirectX::XMFLOAT3 MoveCapsuleWithSliding(
            const DirectX::XMFLOAT3& startPos,
            const DirectX::XMFLOAT3& desiredMove,
            float capsuleHeight, float capsuleRadius,
            Entity* ignore = nullptr,
            int maxIterations = 4) const;

        // Raycast downward for ground detection.  Returns true if hit.
        // outWalkable: set to true if the hit surface is flagged walkable
        bool RaycastDown(const DirectX::XMFLOAT3& origin, float maxDist,
                         float& outDist, DirectX::XMFLOAT3& outNormal,
                         Entity* ignore = nullptr,
                         bool* outWalkable = nullptr) const;

        // Find the highest walkable collider surface Y at the given XZ. Probes
        // each candidate sub-collider from a point well above its world AABB so
        // that a capsule penetrating the volume still recovers the top surface
        // (instead of accidentally locking onto the bottom face from inside).
        // searchRadius inflates the XZ AABB check by that amount on each side
        // — callers should pass the capsule radius so the player can step
        // across small XZ gaps between adjacent walkable colliders (e.g. the
        // joint between a staircase walkable and the platform walkable on top
        // of a castle).
        // Returns true when at least one upward-facing walkable face is found.
        bool FindWalkableSurfaceY(float worldX, float worldZ,
                                  float& outSurfaceY,
                                  DirectX::XMFLOAT3& outNormal,
                                  Entity* ignore = nullptr,
                                  float upNormalThreshold = 0.05f,
                                  float searchRadius = 0.0f) const;

        // Step-over attempt: try stepping up by stepHeight, moving forward, then settling down
        bool TryStepOver(const DirectX::XMFLOAT3& currentPos,
                         const DirectX::XMFLOAT3& moveDir, float moveDist,
                         float capsuleHeight, float capsuleRadius,
                         float maxStepHeight,
                         DirectX::XMFLOAT3& outPos,
                         Entity* ignore = nullptr) const;

        const std::vector<PhysBody>& GetBodies() const { return m_Bodies; }

        // --- Static geometry tests ---
        static CollisionHit TestCapsuleVsAABB(
            float capX, float capZ, float capBaseY,
            float capHeight, float capRadius,
            const DirectX::XMFLOAT3& aabbMin, const DirectX::XMFLOAT3& aabbMax);

        static bool RayVsAABB(
            const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& dir,
            const DirectX::XMFLOAT3& aabbMin, const DirectX::XMFLOAT3& aabbMax,
            float& outT, DirectX::XMFLOAT3& outNormal);

    private:
        std::vector<PhysBody> m_Bodies;
        std::vector<PhysBody> m_StaticBodies;
        std::vector<PhysBody> m_DynamicBodies;
        bool m_CacheDirty = true;

        // Spatial grid for broad-phase acceleration
        static constexpr float GRID_CELL_SIZE = 10.0f;
        struct GridCell { std::vector<int> Indices; };
        std::unordered_map<uint64_t, GridCell> m_Grid;
        std::unordered_map<uint64_t, GridCell> m_StaticGrid;
        std::vector<uint64_t> m_DynamicGridTouchedCells;
        std::unordered_set<uint64_t> m_DynamicGridTouchedSet;
        void BuildGrid();
        void BuildStaticGrid();
        void RebuildBodyCache(const std::vector<Entity*>& entities);
        void AddBodyToGrid(int bodyIndex, std::unordered_map<uint64_t, GridCell>& grid);
        void AddDynamicBodyToGrid(int bodyIndex);
        void RestoreDynamicGridCells();
        static uint64_t CellKey(int cx, int cz);
    };
}
