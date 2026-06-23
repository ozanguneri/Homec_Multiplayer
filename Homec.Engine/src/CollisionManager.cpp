#include "Homec/Engine/CollisionManager.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/ColliderComponent.h"
#include "Homec/Engine/RigidbodyComponent.h"
#include <algorithm>
#include <cmath>
#include <unordered_set>

using namespace Homec::Engine;
using namespace DirectX;

// Penetration slop: small skin distance to prevent jitter from float imprecision.
// MoveCapsuleWithSliding pushes OUT by pen+slop to keep capsule clear of surfaces.
// ResolveAll skips corrections smaller than slop to avoid oscillating corrections.
static constexpr float COLLISION_SLOP        = 0.005f;
static constexpr float MAX_RESOLVE_VELOCITY  = 80.0f;
static constexpr int   RESOLVE_ITERATIONS    = 3;

// ---------------------------------------------------------------------------
// Spatial grid helpers
// ---------------------------------------------------------------------------
uint64_t CollisionManager::CellKey(int cx, int cz)
{
    return ((uint64_t)(uint32_t)cx << 32) | (uint32_t)cz;
}

void CollisionManager::BuildGrid()
{
    m_Grid.clear();
    for (int i = 0; i < (int)m_Bodies.size(); i++)
    {
        XMFLOAT3 mn, mx;
        m_Bodies[i].collider->GetWorldBounds(mn, mx);

        int minCX = (int)floorf(mn.x / GRID_CELL_SIZE);
        int maxCX = (int)floorf(mx.x / GRID_CELL_SIZE);
        int minCZ = (int)floorf(mn.z / GRID_CELL_SIZE);
        int maxCZ = (int)floorf(mx.z / GRID_CELL_SIZE);

        for (int cx = minCX; cx <= maxCX; cx++)
            for (int cz = minCZ; cz <= maxCZ; cz++)
                m_Grid[CellKey(cx, cz)].Indices.push_back(i);
    }
}

// ---------------------------------------------------------------------------
// Gather
// ---------------------------------------------------------------------------
void CollisionManager::GatherColliders(const std::vector<Entity*>& entities)
{
    m_Bodies.clear();
    for (auto* e : entities)
    {
        if (!e) continue;
        auto* t = e->GetComponent<TransformComponent>();
        auto* c = e->GetComponent<ColliderComponent>();
        if (t && c)
            m_Bodies.push_back({ e, t, c, e->GetComponent<RigidbodyComponent>() });
    }
    BuildGrid();
}

// ---------------------------------------------------------------------------
// Capsule vs AABB  (vertical capsule)
// ---------------------------------------------------------------------------
CollisionHit CollisionManager::TestCapsuleVsAABB(
    float cx, float cz, float baseY,
    float capHeight, float capRadius,
    const XMFLOAT3& mn, const XMFLOAT3& mx)
{
    CollisionHit result;

    float segBot = baseY + capRadius;
    float segTop = baseY + capHeight - capRadius;
    if (segTop < segBot) segTop = segBot;

    // Closest point on vertical segment [segBot..segTop] to the AABB
    float overlapBot = (std::max)(segBot, mn.y);
    float overlapTop = (std::min)(segTop, mx.y);

    float segY, aabbY;
    if (overlapBot <= overlapTop)
    {
        segY  = std::clamp((mn.y + mx.y) * 0.5f, segBot, segTop);
        aabbY = std::clamp(segY, mn.y, mx.y);
    }
    else if (segBot > mx.y)
    {
        segY  = segBot;
        aabbY = mx.y;
    }
    else
    {
        segY  = segTop;
        aabbY = mn.y;
    }

    float closestX = std::clamp(cx, mn.x, mx.x);
    float closestZ = std::clamp(cz, mn.z, mx.z);

    float dx = cx - closestX;
    float dy = segY - aabbY;
    float dz = cz - closestZ;
    float distSq = dx * dx + dy * dy + dz * dz;

    if (distSq >= capRadius * capRadius)
        return result;

    result.Hit = true;
    float dist = std::sqrt(distSq);

    if (dist > 1e-6f)
    {
        float inv = 1.0f / dist;
        result.Normal      = { dx * inv, dy * inv, dz * inv };
        result.Penetration = capRadius - dist;
    }
    else
    {
        // Capsule center inside AABB — find smallest push axis
        float pushes[6] = {
            (cx   - mn.x) + capRadius,   // -X
            (mx.x - cx)   + capRadius,   // +X
            (segY - mn.y)  + capRadius,   // -Y
            (mx.y - segY)  + capRadius,   // +Y
            (cz   - mn.z) + capRadius,   // -Z
            (mx.z - cz)   + capRadius    // +Z
        };
        XMFLOAT3 normals[6] = {
            {-1, 0, 0}, { 1, 0, 0},
            { 0,-1, 0}, { 0, 1, 0},
            { 0, 0,-1}, { 0, 0, 1}
        };

        int best = 0;
        for (int i = 1; i < 6; i++)
            if (pushes[i] < pushes[best]) best = i;

        result.Normal      = normals[best];
        result.Penetration = pushes[best];
    }

    return result;
}

// ---------------------------------------------------------------------------
// Ray vs AABB  (slab method)
// ---------------------------------------------------------------------------
bool CollisionManager::RayVsAABB(
    const XMFLOAT3& origin, const XMFLOAT3& dir,
    const XMFLOAT3& mn, const XMFLOAT3& mx,
    float& outT, XMFLOAT3& outNormal)
{
    float tMin = 0.0f;
    float tMax = 1e30f;
    XMFLOAT3 hitNormal = { 0, 1, 0 };

    const float* o = &origin.x;
    const float* d = &dir.x;
    const float* bmin = &mn.x;
    const float* bmax = &mx.x;

    XMFLOAT3 axisNormals[3] = { {1,0,0}, {0,1,0}, {0,0,1} };

    for (int i = 0; i < 3; i++)
    {
        if (std::abs(d[i]) < 1e-8f)
        {
            if (o[i] < bmin[i] || o[i] > bmax[i])
                return false;
        }
        else
        {
            float invD = 1.0f / d[i];
            float t1 = (bmin[i] - o[i]) * invD;
            float t2 = (bmax[i] - o[i]) * invD;

            XMFLOAT3 n = axisNormals[i];
            if (t1 > t2)
            {
                std::swap(t1, t2);
                n = { -n.x, -n.y, -n.z };
            }

            if (t1 > tMin) { tMin = t1; hitNormal = n; }
            if (t2 < tMax)   tMax = t2;

            if (tMin > tMax) return false;
        }
    }

    if (tMin < 0.0f) return false;
    outT      = tMin;
    outNormal = hitNormal;
    return true;
}

// ---------------------------------------------------------------------------
// Test capsule vs world AABBs (compound-aware, spatial-grid accelerated)
// ---------------------------------------------------------------------------
std::vector<CollisionHit> CollisionManager::TestCapsuleVsWorld(
    const XMFLOAT3& capPos, float capH, float capR,
    Entity* ignore, uint32_t layerMask) const
{
    std::vector<CollisionHit> hits;

    // Broad-phase AABB for the capsule
    XMFLOAT3 capMin = { capPos.x - capR, capPos.y, capPos.z - capR };
    XMFLOAT3 capMax = { capPos.x + capR, capPos.y + capH, capPos.z + capR };

    // Query grid cells that the capsule overlaps
    int cxMin = (int)floorf(capMin.x / GRID_CELL_SIZE);
    int cxMax = (int)floorf(capMax.x / GRID_CELL_SIZE);
    int czMin = (int)floorf(capMin.z / GRID_CELL_SIZE);
    int czMax = (int)floorf(capMax.z / GRID_CELL_SIZE);

    std::unordered_set<int> tested;

    for (int gx = cxMin; gx <= cxMax; gx++)
    {
        for (int gz = czMin; gz <= czMax; gz++)
        {
            auto it = m_Grid.find(CellKey(gx, gz));
            if (it == m_Grid.end()) continue;

            for (int idx : it->second.Indices)
            {
                if (!tested.insert(idx).second) continue; // already tested

                auto& body = m_Bodies[idx];
                if (body.entity == ignore) continue;

                if (!body.collider->IsCompound() && body.collider->Shape == ColliderShape::Capsule)
                    continue;

                XMFLOAT3 unionMin, unionMax;
                body.collider->GetWorldBounds(unionMin, unionMax);
                if (capMax.x < unionMin.x || capMin.x > unionMax.x) continue;
                if (capMax.y < unionMin.y || capMin.y > unionMax.y) continue;
                if (capMax.z < unionMin.z || capMin.z > unionMax.z) continue;

                XMFLOAT3 entPos = body.transform->Position;

                if (body.collider->IsCompound())
                {
                    for (int si = 0; si < (int)body.collider->SubColliders.size(); si++)
                    {
                        auto& sc = body.collider->SubColliders[si];
                        if ((sc.LayerMask & layerMask) == 0) continue;

                        XMFLOAT3 mn, mx;
                        sc.GetWorldBounds(entPos, mn, mx);

                        if (capMax.x < mn.x || capMin.x > mx.x) continue;
                        if (capMax.y < mn.y || capMin.y > mx.y) continue;
                        if (capMax.z < mn.z || capMin.z > mx.z) continue;

                        auto hit = TestCapsuleVsAABB(capPos.x, capPos.z, capPos.y, capH, capR, mn, mx);
                        if (hit.Hit)
                        {
                            hit.Other           = body.entity;
                            hit.SubColliderIndex = si;
                            hit.IsWalkable      = sc.IsWalkable;
                            hit.BlocksMovement  = sc.BlocksMovement;
                            hits.push_back(hit);
                        }
                    }
                }
                else
                {
                    if ((body.collider->LayerMask & layerMask) == 0) continue;

                    XMFLOAT3 mn, mx;
                    body.collider->GetWorldBounds(mn, mx);

                    auto hit = TestCapsuleVsAABB(capPos.x, capPos.z, capPos.y, capH, capR, mn, mx);
                    if (hit.Hit)
                    {
                        hit.Other          = body.entity;
                        hit.IsWalkable     = body.collider->IsWalkable;
                        hit.BlocksMovement = body.collider->BlocksMovement;
                        hits.push_back(hit);
                    }
                }
            }
        }
    }
    return hits;
}

// ---------------------------------------------------------------------------
// Move capsule with iterative sliding (continuous collision)
// Only BlocksMovement colliders participate in sliding
// ---------------------------------------------------------------------------
XMFLOAT3 CollisionManager::MoveCapsuleWithSliding(
    const XMFLOAT3& startPos, const XMFLOAT3& desiredMove,
    float capH, float capR, Entity* ignore, int maxIter) const
{
    // CCD: subdivide large moves into steps no larger than capsule radius
    float moveLen = std::sqrt(desiredMove.x * desiredMove.x +
                              desiredMove.y * desiredMove.y +
                              desiredMove.z * desiredMove.z);
    if (moveLen < 1e-7f) return startPos;

    int numSteps = (int)(moveLen / capR) + 1;
    if (numSteps < 1) numSteps = 1;
    if (numSteps > 16) numSteps = 16;

    float inv = 1.0f / (float)numSteps;
    XMFLOAT3 stepMove = { desiredMove.x * inv, desiredMove.y * inv, desiredMove.z * inv };

    XMFLOAT3 pos = startPos;

    for (int s = 0; s < numSteps; s++)
    {
        XMFLOAT3 candidate = { pos.x + stepMove.x, pos.y + stepMove.y, pos.z + stepMove.z };

        auto hits = TestCapsuleVsWorld(candidate, capH, capR, ignore);
        bool blocked = false;
        for (auto& h : hits)
        {
            if (!h.BlocksMovement) continue;
            blocked = true;
            break;
        }

        if (blocked)
            return pos;  // Stop at last clean position — no push, no slide

        pos = candidate;
    }

    return pos;
}

// ---------------------------------------------------------------------------
// Raycast downward (compound-aware, grid-accelerated, with walkable output)
// ---------------------------------------------------------------------------
bool CollisionManager::RaycastDown(
    const XMFLOAT3& origin, float maxDist,
    float& outDist, XMFLOAT3& outNormal, Entity* ignore,
    bool* outWalkable) const
{
    XMFLOAT3 dir = { 0, -1, 0 };
    float closestT = maxDist + 1.0f;
    XMFLOAT3 closestN = { 0, 1, 0 };
    bool closestWalkable = false;
    bool found = false;

    // Ray goes straight down, so only need the single XZ cell the origin is in
    int gx = (int)floorf(origin.x / GRID_CELL_SIZE);
    int gz = (int)floorf(origin.z / GRID_CELL_SIZE);

    std::unordered_set<int> tested;

    // Check the cell at origin and immediate neighbours (ray might be on border)
    for (int dx = -1; dx <= 1; dx++)
    {
        for (int dz = -1; dz <= 1; dz++)
        {
            auto it = m_Grid.find(CellKey(gx + dx, gz + dz));
            if (it == m_Grid.end()) continue;

            for (int idx : it->second.Indices)
            {
                if (!tested.insert(idx).second) continue;

                auto& body = m_Bodies[idx];
                if (body.entity == ignore) continue;

                XMFLOAT3 entPos = body.transform->Position;

                if (body.collider->IsCompound())
                {
                    for (auto& sc : body.collider->SubColliders)
                    {
                        XMFLOAT3 mn, mx;
                        sc.GetWorldBounds(entPos, mn, mx);

                        if (origin.x < mn.x || origin.x > mx.x) continue;
                        if (origin.z < mn.z || origin.z > mx.z) continue;
                        if (origin.y < mn.y) continue;

                        float t;
                        XMFLOAT3 n;
                        if (RayVsAABB(origin, dir, mn, mx, t, n))
                        {
                            if (t >= 0.0f && t < closestT && t <= maxDist)
                            {
                                closestT = t;
                                closestN = n;
                                closestWalkable = sc.IsWalkable;
                                found = true;
                            }
                        }
                    }
                }
                else
                {
                    if (body.collider->Shape == ColliderShape::Capsule) continue;

                    XMFLOAT3 mn, mx;
                    body.collider->GetWorldBounds(mn, mx);

                    if (origin.x < mn.x || origin.x > mx.x) continue;
                    if (origin.z < mn.z || origin.z > mx.z) continue;
                    if (origin.y < mn.y) continue;

                    float t;
                    XMFLOAT3 n;
                    if (RayVsAABB(origin, dir, mn, mx, t, n))
                    {
                        if (t >= 0.0f && t < closestT && t <= maxDist)
                        {
                            closestT = t;
                            closestN = n;
                            closestWalkable = body.collider->IsWalkable;
                            found = true;
                        }
                    }
                }
            }
        }
    }

    if (found)
    {
        outDist   = closestT;
        outNormal = closestN;
        if (outWalkable)
            *outWalkable = closestWalkable;
    }
    return found;
}

// ---------------------------------------------------------------------------
// Step-over attempt
// ---------------------------------------------------------------------------
bool CollisionManager::TryStepOver(
    const XMFLOAT3& currentPos,
    const XMFLOAT3& moveDir, float moveDist,
    float capH, float capR, float maxStepH,
    XMFLOAT3& outPos, Entity* ignore) const
{
    // 1. Move capsule up by maxStepHeight
    XMFLOAT3 upPos = { currentPos.x, currentPos.y + maxStepH, currentPos.z };

    // Check if stepping up is free (only blocking colliders matter)
    auto upHits = TestCapsuleVsWorld(upPos, capH, capR, ignore);
    for (auto& h : upHits)
        if (h.BlocksMovement) return false;

    // 2. Move forward at elevated position
    XMFLOAT3 fwdMove = { moveDir.x * moveDist, 0, moveDir.z * moveDist };
    XMFLOAT3 fwdPos  = MoveCapsuleWithSliding(upPos, fwdMove, capH, capR, ignore, 2);

    // Check we actually moved
    float fwdDx = fwdPos.x - upPos.x;
    float fwdDz = fwdPos.z - upPos.z;
    if (fwdDx * fwdDx + fwdDz * fwdDz < 1e-6f) return false;

    // 3. Settle down — raycast to find ground below
    XMFLOAT3 rayOrigin = { fwdPos.x, fwdPos.y, fwdPos.z };
    float groundDist;
    XMFLOAT3 groundNormal;
    if (RaycastDown(rayOrigin, maxStepH + 0.5f, groundDist, groundNormal, ignore))
    {
        float settledY = fwdPos.y - groundDist;
        if (settledY >= currentPos.y - 0.05f) // don't step down more than epsilon
        {
            outPos = { fwdPos.x, settledY, fwdPos.z };

            // Verify final position is free of blocking colliders
            auto finalHits = TestCapsuleVsWorld(outPos, capH, capR, ignore);
            for (auto& h : finalHits)
                if (h.BlocksMovement) return false;
            return true;
        }
    }
    else
    {
        // No ground found — just settle to original height
        outPos = { fwdPos.x, currentPos.y, fwdPos.z };
        auto finalHits = TestCapsuleVsWorld(outPos, capH, capR, ignore);
        for (auto& h : finalHits)
            if (h.BlocksMovement) return false;
        return true;
    }

    return false;
}

// ---------------------------------------------------------------------------
// Resolve all entity-vs-entity collisions (grid-accelerated broad-phase)
// ---------------------------------------------------------------------------
void CollisionManager::ResolveAll()
{
    // Multiple resolution passes handle simultaneous contacts (e.g. wall + floor).
    // Each pass re-tests all pairs with fresh bounds; RESOLVE_ITERATIONS (3)
    // is enough for stable convergence without excessive cost.
    for (int resolvePass = 0; resolvePass < RESOLVE_ITERATIONS; resolvePass++)
    {
        std::unordered_set<uint64_t> testedPairs;
        bool anyCorrection = false;

        for (auto& cell : m_Grid)
        {
            auto& indices = cell.second.Indices;
            for (size_t ii = 0; ii < indices.size(); ii++)
            {
                for (size_t jj = ii + 1; jj < indices.size(); jj++)
                {
                    size_t i = indices[ii];
                    size_t j = indices[jj];
                    if (i > j) std::swap(i, j);

                    uint64_t pairKey = ((uint64_t)i << 32) | (uint64_t)j;
                    if (!testedPairs.insert(pairKey).second) continue;

                    auto& a = m_Bodies[i];
                    auto& b = m_Bodies[j];

                    bool aStatic = !a.rb || a.rb->IsStatic;
                    bool bStatic = !b.rb || b.rb->IsStatic;
                    if (aStatic && bStatic) continue;

                    // Re-fetch bounds each pass — positions change between passes
                    XMFLOAT3 aMin, aMax, bMin, bMax;
                    a.collider->GetWorldBounds(aMin, aMax);
                    b.collider->GetWorldBounds(bMin, bMax);

                    // Broad-phase AABB
                    if (aMax.x < bMin.x || aMin.x > bMax.x) continue;
                    if (aMax.y < bMin.y || aMin.y > bMax.y) continue;
                    if (aMax.z < bMin.z || aMin.z > bMax.z) continue;

                    // --- Narrow phase (per-sub-collider for compounds) ---
                    CollisionHit hit;
                    bool aCapsule = (!a.collider->IsCompound() && a.collider->Shape == ColliderShape::Capsule);
                    bool bCapsule = (!b.collider->IsCompound() && b.collider->Shape == ColliderShape::Capsule);

                    // Helper lambda: test capsule vs single AABB and keep deepest
                    auto testCapsuleVsBoxes = [&](const PhysBody& cap, const PhysBody& box, bool flipNormal) -> CollisionHit
                    {
                        CollisionHit best;
                        best.Hit = false;
                        best.Penetration = 0.0f;

                        auto testOneBox = [&](const XMFLOAT3& mn, const XMFLOAT3& mx)
                        {
                            auto h = TestCapsuleVsAABB(
                                cap.transform->Position.x, cap.transform->Position.z, cap.transform->Position.y,
                                cap.collider->CapsuleHeight, cap.collider->CapsuleRadius,
                                mn, mx);
                            if (h.Hit && h.Penetration > best.Penetration)
                            {
                                best = h;
                            }
                        };

                        if (box.collider->IsCompound())
                        {
                            XMFLOAT3 entPos = box.transform->Position;
                            for (auto& sc : box.collider->SubColliders)
                            {
                                XMFLOAT3 mn, mx;
                                sc.GetWorldBounds(entPos, mn, mx);
                                testOneBox(mn, mx);
                            }
                        }
                        else
                        {
                            XMFLOAT3 mn, mx;
                            box.collider->GetWorldBounds(mn, mx);
                            testOneBox(mn, mx);
                        }

                        if (best.Hit && flipNormal)
                            best.Normal = { -best.Normal.x, -best.Normal.y, -best.Normal.z };
                        return best;
                    };

                    if (aCapsule && !bCapsule)
                    {
                        hit = testCapsuleVsBoxes(a, b, false);
                    }
                    else if (!aCapsule && bCapsule)
                    {
                        hit = testCapsuleVsBoxes(b, a, true);
                    }
                    else
                    {
                        // AABB vs AABB (non-capsule, non-compound fallback)
                        float overlapX = (std::min)(aMax.x, bMax.x) - (std::max)(aMin.x, bMin.x);
                        float overlapY = (std::min)(aMax.y, bMax.y) - (std::max)(aMin.y, bMin.y);
                        float overlapZ = (std::min)(aMax.z, bMax.z) - (std::max)(aMin.z, bMin.z);

                        hit.Hit = true;

                        float cAx = (aMin.x + aMax.x) * 0.5f, cBx = (bMin.x + bMax.x) * 0.5f;
                        float cAy = (aMin.y + aMax.y) * 0.5f, cBy = (bMin.y + bMax.y) * 0.5f;
                        float cAz = (aMin.z + aMax.z) * 0.5f, cBz = (bMin.z + bMax.z) * 0.5f;

                        if (overlapX <= overlapY && overlapX <= overlapZ)
                        {
                            hit.Penetration = overlapX;
                            hit.Normal = { (cAx < cBx) ? -1.0f : 1.0f, 0, 0 };
                        }
                        else if (overlapY <= overlapX && overlapY <= overlapZ)
                        {
                            hit.Penetration = overlapY;
                            hit.Normal = { 0, (cAy < cBy) ? -1.0f : 1.0f, 0 };
                        }
                        else
                        {
                            hit.Penetration = overlapZ;
                            hit.Normal = { 0, 0, (cAz < cBz) ? -1.0f : 1.0f };
                        }
                    }

                    if (!hit.Hit) continue;
                    // No push correction — collisions only stop movement, never displace entities
                }
            }
        }

        if (!anyCorrection) break; // All overlaps within slop — converged
    }

    // Clamp all velocities to prevent runaway acceleration from collision response.
    // Without this cap, repeated collision-response kicks can compound and launch
    // an entity at unreasonable speed.
    for (auto& body : m_Bodies)
    {
        if (!body.rb || body.rb->IsStatic) continue;
        float speedSq = body.rb->Velocity.x * body.rb->Velocity.x +
                        body.rb->Velocity.y * body.rb->Velocity.y +
                        body.rb->Velocity.z * body.rb->Velocity.z;
        if (speedSq > MAX_RESOLVE_VELOCITY * MAX_RESOLVE_VELOCITY)
        {
            float scale = MAX_RESOLVE_VELOCITY / std::sqrt(speedSq);
            body.rb->Velocity.x *= scale;
            body.rb->Velocity.y *= scale;
            body.rb->Velocity.z *= scale;
        }
    }
}
