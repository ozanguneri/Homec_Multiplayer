#include "Homec/Engine/ColliderComponent.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/Entity.h"
#include <algorithm>
#include <cfloat>
#include <cmath>

using namespace Homec::Engine;
using namespace DirectX;

namespace
{
    static XMMATRIX BuildColliderWorldMatrix(const TransformComponent* transform)
    {
        if (!transform)
            return XMMatrixIdentity();
        return transform->GetWorldMatrix();
    }

    static XMFLOAT3 RotateLocalPoint(const XMFLOAT3& local, const XMFLOAT3& rotation)
    {
        const XMMATRIX rot = XMMatrixRotationRollPitchYaw(rotation.x, rotation.y, rotation.z);
        XMFLOAT3 out{};
        XMStoreFloat3(&out, XMVector3TransformCoord(XMLoadFloat3(&local), rot));
        return out;
    }

    static XMFLOAT3 TransformPoint(const XMFLOAT3& local, const XMMATRIX& world)
    {
        XMFLOAT3 out{};
        XMStoreFloat3(&out, XMVector3TransformCoord(XMLoadFloat3(&local), world));
        return out;
    }

    static void ExpandBoundsByPoint(const XMFLOAT3& p, XMFLOAT3& ioMin, XMFLOAT3& ioMax)
    {
        ioMin.x = (std::min)(ioMin.x, p.x);
        ioMin.y = (std::min)(ioMin.y, p.y);
        ioMin.z = (std::min)(ioMin.z, p.z);
        ioMax.x = (std::max)(ioMax.x, p.x);
        ioMax.y = (std::max)(ioMax.y, p.y);
        ioMax.z = (std::max)(ioMax.z, p.z);
    }
}

// ---------------------------------------------------------------------------
// SubCollider — world-space AABB
// ---------------------------------------------------------------------------
void SubCollider::GetWorldBounds(const TransformComponent* transform,
                                 XMFLOAT3& outMin, XMFLOAT3& outMax) const
{
    if (Shape == ColliderShape::Capsule)
    {
        const XMMATRIX world = BuildColliderWorldMatrix(transform);
        const XMFLOAT3 localBase = RotateLocalPoint(Offset, LocalRotationOffset);
        const XMFLOAT3 base = TransformPoint(localBase, world);

        float radiusScale = 1.0f;
        float heightScale = 1.0f;
        if (transform)
        {
            radiusScale = (std::max)(std::abs(transform->Scale.x), std::abs(transform->Scale.z));
            heightScale = std::abs(transform->Scale.y);
        }

        const float worldRadius = CapsuleRadius * radiusScale;
        const float worldHeight = CapsuleHeight * heightScale;
        outMin = { base.x - worldRadius, base.y, base.z - worldRadius };
        outMax = { base.x + worldRadius, base.y + worldHeight, base.z + worldRadius };
    }
    else if (Shape == ColliderShape::ConvexMesh && !ConvexVertices.empty())
    {
        std::vector<XMFLOAT3> worldVerts;
        std::vector<uint32_t> worldIndices;
        if (GetWorldTriangles(transform, worldVerts, worldIndices) && !worldVerts.empty())
        {
            outMin = {  FLT_MAX,  FLT_MAX,  FLT_MAX };
            outMax = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
            for (const auto& p : worldVerts)
                ExpandBoundsByPoint(p, outMin, outMax);
        }
        else
        {
            outMin = { 0, 0, 0 };
            outMax = { 0, 0, 0 };
        }
    }
    else
    {
        const XMMATRIX world = BuildColliderWorldMatrix(transform);
        const XMFLOAT3 localCorners[8] = {
            { Offset.x - HalfExtents.x, Offset.y - HalfExtents.y, Offset.z - HalfExtents.z },
            { Offset.x + HalfExtents.x, Offset.y - HalfExtents.y, Offset.z - HalfExtents.z },
            { Offset.x + HalfExtents.x, Offset.y - HalfExtents.y, Offset.z + HalfExtents.z },
            { Offset.x - HalfExtents.x, Offset.y - HalfExtents.y, Offset.z + HalfExtents.z },
            { Offset.x - HalfExtents.x, Offset.y + HalfExtents.y, Offset.z - HalfExtents.z },
            { Offset.x + HalfExtents.x, Offset.y + HalfExtents.y, Offset.z - HalfExtents.z },
            { Offset.x + HalfExtents.x, Offset.y + HalfExtents.y, Offset.z + HalfExtents.z },
            { Offset.x - HalfExtents.x, Offset.y + HalfExtents.y, Offset.z + HalfExtents.z }
        };

        outMin = {  FLT_MAX,  FLT_MAX,  FLT_MAX };
        outMax = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
        for (const auto& corner : localCorners)
        {
            const XMFLOAT3 rotatedCorner = RotateLocalPoint(corner, LocalRotationOffset);
            const XMFLOAT3 worldCorner = TransformPoint(rotatedCorner, world);
            ExpandBoundsByPoint(worldCorner, outMin, outMax);
        }
    }
}

bool SubCollider::GetWorldTriangles(const TransformComponent* transform,
                                    std::vector<XMFLOAT3>& outVertices,
                                    std::vector<uint32_t>& outIndices) const
{
    outVertices.clear();
    outIndices.clear();

    if (Shape == ColliderShape::ConvexMesh)
    {
        if (ConvexVertices.empty() || ConvexIndices.empty())
            return false;

        const XMMATRIX world = BuildColliderWorldMatrix(transform);
        outVertices.reserve(ConvexVertices.size());
        for (const auto& v : ConvexVertices)
        {
            const XMFLOAT3 rotated = RotateLocalPoint(v, LocalRotationOffset);
            outVertices.push_back(TransformPoint(rotated, world));
        }

        outIndices = ConvexIndices;
        return true;
    }

    if (Shape == ColliderShape::AABB)
    {
        const XMMATRIX world = BuildColliderWorldMatrix(transform);
        static const uint32_t kBoxIndices[] = {
            0, 1, 2, 0, 2, 3,
            4, 6, 5, 4, 7, 6,
            0, 4, 5, 0, 5, 1,
            3, 2, 6, 3, 6, 7,
            0, 3, 7, 0, 7, 4,
            1, 5, 6, 1, 6, 2
        };

        const XMFLOAT3 localCorners[8] = {
            { Offset.x - HalfExtents.x, Offset.y - HalfExtents.y, Offset.z - HalfExtents.z },
            { Offset.x + HalfExtents.x, Offset.y - HalfExtents.y, Offset.z - HalfExtents.z },
            { Offset.x + HalfExtents.x, Offset.y - HalfExtents.y, Offset.z + HalfExtents.z },
            { Offset.x - HalfExtents.x, Offset.y - HalfExtents.y, Offset.z + HalfExtents.z },
            { Offset.x - HalfExtents.x, Offset.y + HalfExtents.y, Offset.z - HalfExtents.z },
            { Offset.x + HalfExtents.x, Offset.y + HalfExtents.y, Offset.z - HalfExtents.z },
            { Offset.x + HalfExtents.x, Offset.y + HalfExtents.y, Offset.z + HalfExtents.z },
            { Offset.x - HalfExtents.x, Offset.y + HalfExtents.y, Offset.z + HalfExtents.z }
        };

        outVertices.reserve(8);
        for (const auto& corner : localCorners)
        {
            const XMFLOAT3 rotatedCorner = RotateLocalPoint(corner, LocalRotationOffset);
            outVertices.push_back(TransformPoint(rotatedCorner, world));
        }

        outIndices.assign(std::begin(kBoxIndices), std::end(kBoxIndices));
        return true;
    }

    return false;
}

// ---------------------------------------------------------------------------
// ColliderComponent — compound union or legacy single shape
// ---------------------------------------------------------------------------
void ColliderComponent::GetWorldBounds(XMFLOAT3& outMin, XMFLOAT3& outMax) const
{
    TransformComponent* transform = nullptr;
    if (auto* owner = GetOwner())
    {
        transform = owner->GetComponent<TransformComponent>();
    }

    if (!SubColliders.empty())
    {
        // Compound: union of all sub-collider AABBs
        float uMin[3] = {  FLT_MAX,  FLT_MAX,  FLT_MAX };
        float uMax[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

        for (auto& sc : SubColliders)
        {
            XMFLOAT3 mn, mx;
            sc.GetWorldBounds(transform, mn, mx);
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
        const XMMATRIX world = BuildColliderWorldMatrix(transform);
        const XMFLOAT3 base = TransformPoint(CenterOffset, world);

        float radiusScale = 1.0f;
        float heightScale = 1.0f;
        if (transform)
        {
            radiusScale = (std::max)(std::abs(transform->Scale.x), std::abs(transform->Scale.z));
            heightScale = std::abs(transform->Scale.y);
        }

        outMin = { base.x - CapsuleRadius * radiusScale, base.y, base.z - CapsuleRadius * radiusScale };
        outMax = { base.x + CapsuleRadius * radiusScale, base.y + CapsuleHeight * heightScale, base.z + CapsuleRadius * radiusScale };
    }
    else
    {
        const XMMATRIX world = BuildColliderWorldMatrix(transform);
        const XMFLOAT3 localCorners[8] = {
            { CenterOffset.x - HalfExtents.x, CenterOffset.y - HalfExtents.y, CenterOffset.z - HalfExtents.z },
            { CenterOffset.x + HalfExtents.x, CenterOffset.y - HalfExtents.y, CenterOffset.z - HalfExtents.z },
            { CenterOffset.x + HalfExtents.x, CenterOffset.y - HalfExtents.y, CenterOffset.z + HalfExtents.z },
            { CenterOffset.x - HalfExtents.x, CenterOffset.y - HalfExtents.y, CenterOffset.z + HalfExtents.z },
            { CenterOffset.x - HalfExtents.x, CenterOffset.y + HalfExtents.y, CenterOffset.z - HalfExtents.z },
            { CenterOffset.x + HalfExtents.x, CenterOffset.y + HalfExtents.y, CenterOffset.z - HalfExtents.z },
            { CenterOffset.x + HalfExtents.x, CenterOffset.y + HalfExtents.y, CenterOffset.z + HalfExtents.z },
            { CenterOffset.x - HalfExtents.x, CenterOffset.y + HalfExtents.y, CenterOffset.z + HalfExtents.z }
        };

        outMin = {  FLT_MAX,  FLT_MAX,  FLT_MAX };
        outMax = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
        for (const auto& corner : localCorners)
        {
            const XMFLOAT3 worldCorner = TransformPoint(corner, world);
            ExpandBoundsByPoint(worldCorner, outMin, outMax);
        }
    }
}

void ColliderComponent::GetWorldCapsule(XMFLOAT3& outSegBot, XMFLOAT3& outSegTop, float& outRadius) const
{
    TransformComponent* transform = nullptr;
    if (auto* owner = GetOwner())
    {
        transform = owner->GetComponent<TransformComponent>();
    }

    const XMMATRIX world = BuildColliderWorldMatrix(transform);
    const XMFLOAT3 base = TransformPoint(CenterOffset, world);

    float radiusScale = 1.0f;
    float heightScale = 1.0f;
    if (transform)
    {
        radiusScale = (std::max)(std::abs(transform->Scale.x), std::abs(transform->Scale.z));
        heightScale = std::abs(transform->Scale.y);
    }

    outRadius = CapsuleRadius * radiusScale;
    outSegBot = { base.x, base.y + outRadius, base.z };
    outSegTop = { base.x, base.y + CapsuleHeight * heightScale - outRadius, base.z };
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

SubCollider& ColliderComponent::AddConvexMesh(const std::vector<XMFLOAT3>& vertices,
                                              const std::vector<uint32_t>& indices,
                                              bool walkable, bool blocks,
                                              bool sourceWasUCX,
                                              bool isValidatedConvex)
{
    SubCollider sc;
    sc.Shape               = ColliderShape::ConvexMesh;
    sc.ConvexVertices      = vertices;
    sc.ConvexIndices       = indices;
    sc.ConvexSourceWasUCX  = sourceWasUCX;
    sc.ConvexIsValidated   = isValidatedConvex;
    sc.IsWalkable          = walkable;
    sc.BlocksMovement      = blocks;
    sc.LayerMask           = CollisionLayer::Environment;
    SubColliders.push_back(std::move(sc));
    return SubColliders.back();
}
