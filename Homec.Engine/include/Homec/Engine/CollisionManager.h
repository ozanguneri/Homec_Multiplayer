#pragma once
#include <vector>
#include <cstdint>
#include <unordered_map>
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

        // Spatial grid for broad-phase acceleration
        static constexpr float GRID_CELL_SIZE = 10.0f;
        struct GridCell { std::vector<int> Indices; };
        std::unordered_map<uint64_t, GridCell> m_Grid;
        void BuildGrid();
        static uint64_t CellKey(int cx, int cz);
    };
}
