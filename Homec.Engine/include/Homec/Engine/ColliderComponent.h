#pragma once
#include "Component.h"
#include <DirectXMath.h>
#include <vector>
#include <cstdint>

namespace Homec::Engine
{
    // -----------------------------------------------------------------------
    // Collision layers (bitmask)
    // -----------------------------------------------------------------------
    namespace CollisionLayer
    {
        constexpr uint32_t None        = 0;
        constexpr uint32_t Player      = 1 << 0;
        constexpr uint32_t Environment = 1 << 1;
        constexpr uint32_t Trigger     = 1 << 2;
        constexpr uint32_t All         = 0xFFFFFFFF;
    }

    // -----------------------------------------------------------------------
    // Collider shape types
    // -----------------------------------------------------------------------
    enum class ColliderShape
    {
        AABB,
        Capsule
    };

    // -----------------------------------------------------------------------
    // Sub-collider: one primitive inside a compound collider
    // -----------------------------------------------------------------------
    struct SubCollider
    {
        ColliderShape Shape = ColliderShape::AABB;

        // AABB parameters (local space)
        DirectX::XMFLOAT3 HalfExtents = { 0.5f, 0.5f, 0.5f };
        DirectX::XMFLOAT3 Offset      = { 0.0f, 0.0f, 0.0f };

        // Capsule parameters
        float CapsuleRadius = 0.3f;
        float CapsuleHeight = 1.8f;

        // Flags
        bool IsWalkable     = false;
        bool BlocksMovement = true;

        // Layer mask for this sub-collider
        uint32_t LayerMask = CollisionLayer::Environment;

        // Compute world AABB for this sub-collider given entity world position
        void GetWorldBounds(const DirectX::XMFLOAT3& entityPos,
                            DirectX::XMFLOAT3& outMin,
                            DirectX::XMFLOAT3& outMax) const;
    };

    // -----------------------------------------------------------------------
    // ColliderComponent — supports single shape OR compound (multiple sub-colliders)
    // -----------------------------------------------------------------------
    class ColliderComponent : public Component
    {
    public:
        ColliderComponent() = default;

        // --- Legacy single-shape fields (used when SubColliders is empty) ---
        ColliderShape Shape = ColliderShape::AABB;

        DirectX::XMFLOAT3 HalfExtents  = { 0.5f, 0.5f, 0.5f };
        DirectX::XMFLOAT3 CenterOffset = { 0.0f, 0.0f, 0.0f };

        float CapsuleRadius = 0.3f;
        float CapsuleHeight = 1.8f;

        bool IsWalkable     = false;
        bool BlocksMovement = true;
        uint32_t LayerMask  = CollisionLayer::Environment;

        // --- Compound collider support ---
        std::vector<SubCollider> SubColliders;

        bool IsCompound() const { return !SubColliders.empty(); }

        // Helper: add a box sub-collider
        SubCollider& AddBox(const DirectX::XMFLOAT3& halfExtents,
                            const DirectX::XMFLOAT3& offset,
                            bool walkable = false,
                            bool blocks   = true);

        // Helper: add a capsule sub-collider
        SubCollider& AddCapsule(float radius, float height,
                                const DirectX::XMFLOAT3& offset,
                                bool walkable = false,
                                bool blocks   = true);

        // World AABB that encloses ALL sub-colliders (or legacy shape)
        void GetWorldBounds(DirectX::XMFLOAT3& outMin, DirectX::XMFLOAT3& outMax) const;

        // World capsule segment (only valid for legacy Capsule shape, not compound)
        void GetWorldCapsule(DirectX::XMFLOAT3& outSegBot, DirectX::XMFLOAT3& outSegTop, float& outRadius) const;
    };
}
