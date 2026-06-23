#include "Homec/Engine/ColliderComponent.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/Entity.h"
#include <algorithm>
#include <cfloat>

using namespace Homec::Engine;
using namespace DirectX;

// ---------------------------------------------------------------------------
// SubCollider — world-space AABB
// ---------------------------------------------------------------------------
void SubCollider::GetWorldBounds(const XMFLOAT3& entityPos,
                                 XMFLOAT3& outMin, XMFLOAT3& outMax) const
{
    if (Shape == ColliderShape::Capsule)
    {
        float cx = entityPos.x + Offset.x;
        float cy = entityPos.y + Offset.y;
        float cz = entityPos.z + Offset.z;
        outMin = { cx - CapsuleRadius, cy, cz - CapsuleRadius };
        outMax = { cx + CapsuleRadius, cy + CapsuleHeight, cz + CapsuleRadius };
    }
    else
    {
        float cx = entityPos.x + Offset.x;
        float cy = entityPos.y + Offset.y;
        float cz = entityPos.z + Offset.z;
        outMin = { cx - HalfExtents.x, cy - HalfExtents.y, cz - HalfExtents.z };
        outMax = { cx + HalfExtents.x, cy + HalfExtents.y, cz + HalfExtents.z };
    }
}

// ---------------------------------------------------------------------------
// ColliderComponent — compound union or legacy single shape
// ---------------------------------------------------------------------------
void ColliderComponent::GetWorldBounds(XMFLOAT3& outMin, XMFLOAT3& outMax) const
{
    XMFLOAT3 pos = { 0, 0, 0 };
    if (auto* owner = GetOwner())
    {
        if (auto* t = owner->GetComponent<TransformComponent>())
            pos = t->Position;
    }

    if (!SubColliders.empty())
    {
        // Compound: union of all sub-collider AABBs
        float uMin[3] = {  FLT_MAX,  FLT_MAX,  FLT_MAX };
        float uMax[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

        for (auto& sc : SubColliders)
        {
            XMFLOAT3 mn, mx;
            sc.GetWorldBounds(pos, mn, mx);
            uMin[0] = (std::min)(uMin[0], mn.x);
            uMin[1] = (std::min)(uMin[1], mn.y);
            uMin[2] = (std::min)(uMin[2], mn.z);
            uMax[0] = (std::max)(uMax[0], mx.x);
            uMax[1] = (std::max)(uMax[1], mx.y);
            uMax[2] = (std::max)(uMax[2], mx.z);
        }

        outMin = { uMin[0], uMin[1], uMin[2] };
        outMax = { uMax[0], uMax[1], uMax[2] };
        return;
    }

    // Legacy single-shape path
    if (Shape == ColliderShape::Capsule)
    {
        outMin = { pos.x - CapsuleRadius, pos.y, pos.z - CapsuleRadius };
        outMax = { pos.x + CapsuleRadius, pos.y + CapsuleHeight, pos.z + CapsuleRadius };
    }
    else
    {
        float cx = pos.x + CenterOffset.x;
        float cy = pos.y + CenterOffset.y;
        float cz = pos.z + CenterOffset.z;
        outMin = { cx - HalfExtents.x, cy - HalfExtents.y, cz - HalfExtents.z };
        outMax = { cx + HalfExtents.x, cy + HalfExtents.y, cz + HalfExtents.z };
    }
}

void ColliderComponent::GetWorldCapsule(XMFLOAT3& outSegBot, XMFLOAT3& outSegTop, float& outRadius) const
{
    XMFLOAT3 pos = { 0, 0, 0 };
    if (auto* owner = GetOwner())
    {
        if (auto* t = owner->GetComponent<TransformComponent>())
            pos = t->Position;
    }

    outRadius = CapsuleRadius;
    outSegBot = { pos.x, pos.y + CapsuleRadius, pos.z };
    outSegTop = { pos.x, pos.y + CapsuleHeight - CapsuleRadius, pos.z };
}

// ---------------------------------------------------------------------------
// Helper: add a box sub-collider
// ---------------------------------------------------------------------------
SubCollider& ColliderComponent::AddBox(const XMFLOAT3& halfExtents,
                                       const XMFLOAT3& offset,
                                       bool walkable, bool blocks)
{
    SubCollider sc;
    sc.Shape          = ColliderShape::AABB;
    sc.HalfExtents    = halfExtents;
    sc.Offset         = offset;
    sc.IsWalkable     = walkable;
    sc.BlocksMovement = blocks;
    sc.LayerMask      = CollisionLayer::Environment;
    SubColliders.push_back(sc);
    return SubColliders.back();
}

// ---------------------------------------------------------------------------
// Helper: add a capsule sub-collider
// ---------------------------------------------------------------------------
SubCollider& ColliderComponent::AddCapsule(float radius, float height,
                                           const XMFLOAT3& offset,
                                           bool walkable, bool blocks)
{
    SubCollider sc;
    sc.Shape          = ColliderShape::Capsule;
    sc.CapsuleRadius  = radius;
    sc.CapsuleHeight  = height;
    sc.Offset         = offset;
    sc.IsWalkable     = walkable;
    sc.BlocksMovement = blocks;
    sc.LayerMask      = CollisionLayer::Environment;
    SubColliders.push_back(sc);
    return SubColliders.back();
}
