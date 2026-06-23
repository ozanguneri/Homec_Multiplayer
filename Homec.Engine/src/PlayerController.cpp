#include "Homec/Engine/PlayerController.h"
#include "Homec/Engine/CollisionManager.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Renderer/Terrain.h"
#include <Windows.h>
#include <cmath>
#include <algorithm>
#include <cstdio>

using namespace Homec::Engine;
using namespace DirectX;

static constexpr float PI_F              = 3.14159265358979323846f;
static constexpr float MAX_DT            = 0.05f;   // Cap at ~20 FPS for stability
static constexpr float MAX_FALL_VELOCITY = 60.0f;
static constexpr float GROUND_FRICTION   = 8.0f;    // Horizontal damping rate when grounded

namespace
{
    static bool TrySnapMoveTargetToWalkableGround(
        const XMFLOAT3& startPos,
        XMFLOAT3& targetPos,
        const XMFLOAT3& moveDelta,
        const PlayerController& controller,
        CollisionManager& colMgr,
        Entity* owner)
    {
        const float stepUp = (std::max)(controller.MaxStepHeight, 0.0f);
        const float allowedStepDown = controller.GroundCheckDist + controller.SkinWidth + 0.08f;
        const float probePadding = controller.SkinWidth + 0.08f;

        const XMFLOAT3 probeOrigin = {
            targetPos.x,
            startPos.y + controller.CapsuleHeight + stepUp + probePadding,
            targetPos.z
        };

        // ---- Candidate 1: standard downward raycast (terrain-like meshes,
        // ordinary collider AABBs, plus walkable colliders we happen to be
        // standing on top of).
        float groundY = -FLT_MAX;
        XMFLOAT3 groundNormal = { 0, 1, 0 };
        bool foundCandidate = false;
        const char* groundSource = "none";

        float groundDist = 0.0f;
        XMFLOAT3 rayNormal = { 0, 1, 0 };
        bool rayWalkable = false;
        const float maxProbeDist = controller.CapsuleHeight + stepUp + allowedStepDown + probePadding;
        if (colMgr.RaycastDown(probeOrigin, maxProbeDist, groundDist, rayNormal, owner, &rayWalkable))
        {
            const float rayHitY = probeOrigin.y - groundDist;
            if ((rayWalkable && rayNormal.y > 0.05f) || rayNormal.y >= 0.05f)
            {
                groundY = rayHitY;
                groundNormal = rayNormal;
                foundCandidate = true;
                groundSource = rayWalkable ? "walkable-ray" : "terrain-ray";
            }
        }

        // ---- Candidate 2: dedicated walkable-surface probe. Robust against
        // capsule penetrating the volume (raycast from above the collider AABB
        // and only accept upward-facing faces) — this is what rescues the
        // player when they are stuck inside a ramp / wedge collider.
        // IMPORTANT: walkable colliders are treated as authored-geometry that
        // the player must always sit on top of. We INTENTIONALLY skip the
        // MaxStepHeight cap for this candidate — designers placed the
        // collider explicitly so the character should snap to its surface
        // instantly, no matter how tall the ramp is.
        // BUT: only when the capsule actually overlaps the walkable volume.
        // Otherwise a high balcony / second-floor walkable above the player
        // would teleport them up while just walking on the ground below.
        bool walkableSnap = false;

        auto considerWalkableProbe = [&](float probeX, float probeZ, const char* sourceLabel)
        {
            float walkableY = 0.0f;
            XMFLOAT3 walkableNormal = { 0, 1, 0 };
            if (!colMgr.FindWalkableSurfaceY(probeX, probeZ, walkableY, walkableNormal, owner,
                                             0.05f, controller.CapsuleRadius))
            {
                return;
            }

            // Capsule occupies [startPos.y .. startPos.y + capsuleHeight].
            // The walkable surface must lie within this range (or no more
            // than a small step above the head) for it to be considered an
            // actual contact. A small downward tolerance lets us still snap
            // to surfaces just below the feet (stepping down).
            const float maxLift = controller.CapsuleHeight + controller.SkinWidth + 0.05f;
            const float maxDrop = controller.GroundCheckDist + controller.SkinWidth + 0.10f;
            if (walkableY <= startPos.y + maxLift &&
                walkableY >= startPos.y - maxDrop &&
                (!foundCandidate || walkableY > groundY))
            {
                groundY = walkableY;
                groundNormal = walkableNormal;
                foundCandidate = true;
                walkableSnap = true;
                groundSource = sourceLabel;
            }
        };

        // Sample only inside the capsule footprint in XZ. Walkable should act
        // like support under the character, not like a forward attractor that
        // pulls the capsule through geometry in front of it.
        considerWalkableProbe(targetPos.x, targetPos.z, "walkable-center");

        const float moveLenSq = moveDelta.x * moveDelta.x + moveDelta.z * moveDelta.z;
        if (moveLenSq > 1e-8f)
        {
            const float moveLen = std::sqrt(moveLenSq);
            const float invMoveLen = 1.0f / moveLen;
            const float dirX = moveDelta.x * invMoveLen;
            const float dirZ = moveDelta.z * invMoveLen;
            const float rightX = -dirZ;
            const float rightZ =  dirX;

            const float sideDist = controller.CapsuleRadius * 0.55f;

            considerWalkableProbe(
                targetPos.x + rightX * sideDist,
                targetPos.z + rightZ * sideDist,
                "walkable-right");

            considerWalkableProbe(
                targetPos.x - rightX * sideDist,
                targetPos.z - rightZ * sideDist,
                "walkable-left");
        }

        if (!foundCandidate)
            return false;

        if (groundNormal.y <= 0.05f)
            return false;

        // Step-up / step-down limits only apply to non-walkable terrain hits.
        // A walkable collider — once the proximity check above accepted it —
        // is allowed to lift the character all the way to its top surface in
        // a single frame, even if that exceeds MaxStepHeight (ramps, stairs).
        if (!walkableSnap)
        {
            if (groundY > startPos.y + stepUp + 0.02f)
                return false;
            if (groundY < startPos.y - allowedStepDown)
                return false;
        }

        // Throttled debug: walkable ground hit + chosen source.
        static float s_lastLogTime = 0.0f;
        s_lastLogTime += 1.0f;
        if (s_lastLogTime > 30.0f)
        {
            s_lastLogTime = 0.0f;
            char buf[224];
            std::snprintf(buf, sizeof(buf),
                "[PlayerController] walkable ground hit y=%.3f normal=(%.2f,%.2f,%.2f)"
                " chosen ground source: %s\n",
                groundY, groundNormal.x, groundNormal.y, groundNormal.z, groundSource);
            OutputDebugStringA(buf);
        }

        targetPos.y = groundY;
        return true;
    }
}

bool PlayerController::CanWalkOnSlope(const XMFLOAT3& normal) const
{
    // normal.y == 1 means flat ground (0°), normal.y == 0 means vertical wall (90°)
    float cosMax = std::cos(MaxSlopeAngle * PI_F / 180.0f);
    return normal.y >= cosMax;
}

bool PlayerController::MoveAndSlide(
    const XMFLOAT3& direction, float speed, float dt,
    CollisionManager& colMgr)
{
    auto* owner = GetOwner();
    if (!owner) return false;
    auto* tf = owner->GetComponent<TransformComponent>();
    if (!tf) return false;

    // Clamp deltaTime so a single long frame can't produce a huge move
    // that tunnels through geometry.
    if (dt > MAX_DT) dt = MAX_DT;

    XMFLOAT3 move = { direction.x * speed * dt, 0, direction.z * speed * dt };
    float moveLenSq = move.x * move.x + move.z * move.z;
    if (moveLenSq < 1e-10f) return false;

    XMFLOAT3 startPos = tf->Position;

    // --- 1. Pre-move collision check — test target position BEFORE moving ---
    XMFLOAT3 targetPos = { startPos.x + move.x, startPos.y, startPos.z + move.z };
    const bool predictedWalkableSnap =
        TrySnapMoveTargetToWalkableGround(startPos, targetPos, move, *this, colMgr, owner);
    bool blockedBySteep = false;

    {
        auto preHits = colMgr.TestCapsuleVsWorld(targetPos, CapsuleHeight, CapsuleRadius, owner);
        for (auto& h : preHits)
        {
        if (!h.BlocksMovement) continue;
        if (h.IsWalkable)
        {
            // Walkable colliders are pure ground geometry: never block lateral
            // movement, regardless of the contact normal. Vertical placement
            // is handled entirely by the ground-snap pass below + gravity in
            // UpdatePhysics. Any normal-based gating here ends up rejecting
            // legit slope climbs (the deepest-face normal returned by the
            // capsule-vs-convex test for a 45°+ ramp is itself ~45°, which
            // some MaxSlopeAngle / threshold settings will reject).
            continue;
        }

        if (!CanWalkOnSlope(h.Normal))
        {
            blockedBySteep = true;
            break;
        }
    }

    }

    if (blockedBySteep)
    {
        // Try to step over the obstacle (stairs, low ledges, curbs, etc.).
        // Only attempt when grounded — prevents mid-air "wall climbing".
        if (IsGrounded && MaxStepHeight > 0.0f)
        {
            float moveLen = std::sqrt(moveLenSq);
            XMFLOAT3 dirN = { move.x / moveLen, 0.0f, move.z / moveLen };

            XMFLOAT3 steppedPos;
            if (colMgr.TryStepOver(startPos, dirN, moveLen,
                                   CapsuleHeight, CapsuleRadius,
                                   MaxStepHeight, steppedPos, owner))
            {
                float stepWalkableY = 0.0f;
                XMFLOAT3 stepWalkableNormal = { 0, 1, 0 };
                const bool stepHasWalkableSupport =
                    colMgr.FindWalkableSurfaceY(steppedPos.x, steppedPos.z,
                                                stepWalkableY, stepWalkableNormal, owner,
                                                0.05f, CapsuleRadius);

                // Honour terrain walkmask at the stepped landing position too.
                if (stepHasWalkableSupport ||
                    !TerrainRef || !TerrainRef->HasWalkMask() ||
                    TerrainRef->IsWalkableAtWorld(steppedPos.x, steppedPos.z))
                {
                    tf->Position = steppedPos;
                    return true;
                }
            }
        }

        // Step-over failed (or not grounded) — block movement as before.
        Velocity.x = 0.0f;
        Velocity.z = 0.0f;
        return false;
    }

    // Walkable top surface: try to follow the slope. If the snap succeeds
    // (target is still over a walkable face) targetPos.y is updated; if it
    // fails (we just stepped off the edge onto thin air) we MUST still allow
    // the lateral move — gravity in UpdatePhysics will catch the fall the
    // following frame. Blocking here would freeze the player at the edge of
    // the ramp and prevent walking onto adjacent terrain.
    bool hasWalkableSupport = predictedWalkableSnap;
    if (!hasWalkableSupport)
        hasWalkableSupport = TrySnapMoveTargetToWalkableGround(startPos, targetPos, move, *this, colMgr, owner);

    // --- 2. Terrain walkmask gate (water + too-steep cells authored in editor) ---
    if (!hasWalkableSupport && TerrainRef && TerrainRef->HasWalkMask())
    {
        if (!TerrainRef->IsWalkableAtWorld(targetPos.x, targetPos.z))
        {
            // Try axis-separated slide so the player can still skim along edges.
            XMFLOAT3 tryX = { startPos.x + move.x, startPos.y, startPos.z };
            XMFLOAT3 tryZ = { startPos.x,          startPos.y, startPos.z + move.z };
            bool okX = TerrainRef->IsWalkableAtWorld(tryX.x, tryX.z);
            bool okZ = TerrainRef->IsWalkableAtWorld(tryZ.x, tryZ.z);
            if (okX)        targetPos = tryX;
            else if (okZ)   targetPos = tryZ;
            else
            {
                Velocity.x = 0.0f;
                Velocity.z = 0.0f;
                return false;
            }
        }
    }

    // --- 3. No blocking collision ahead — apply move ---
    tf->Position = targetPos;
    return true;
}

void PlayerController::UpdatePhysics(float dt, CollisionManager& colMgr)
{
    auto* owner = GetOwner();
    if (!owner) return;
    auto* tf = owner->GetComponent<TransformComponent>();
    if (!tf) return;

    // Clamp deltaTime — a single huge frame must not produce a gravity
    // move large enough to tunnel through a thin bridge or platform.
    if (dt > MAX_DT) dt = MAX_DT;

    // --- Ground detection ---
    XMFLOAT3 feetOrigin = {
        tf->Position.x,
        tf->Position.y + SkinWidth + 0.01f,
        tf->Position.z
    };

    float groundDist;
    XMFLOAT3 groundNormal;
    bool groundWalkable = false;
    bool hitGround = colMgr.RaycastDown(
        feetOrigin, GroundCheckDist + SkinWidth + 0.02f,
        groundDist, groundNormal, owner, &groundWalkable);

    // Walkable-collider rescue: if the capsule overlaps a walkable volume in
    // any way (standing on, penetrating, just stepped onto), teleport the
    // capsule to the surface IMMEDIATELY. No step-height cap, no gradual
    // rise — designers placed walkable colliders precisely so that the
    // character snaps onto them like terrain.
    // PROXIMITY GATE: only snap if the surface lies within the capsule's
    // vertical extent (feet .. head + small margin). A walkable collider
    // sitting far above the player (balcony, second floor) must NOT pull
    // the character up off the ground.
    {
        float walkableY = 0.0f;
        XMFLOAT3 walkableNormal = { 0, 1, 0 };
        if (colMgr.FindWalkableSurfaceY(tf->Position.x, tf->Position.z,
                                        walkableY, walkableNormal, owner,
                                        0.05f, CapsuleRadius))
        {
            const float feetY = tf->Position.y;
            const float maxLift = CapsuleHeight + SkinWidth + 0.05f;
            // Only snap UP (or onto exactly the surface) AND only if the
            // walkable surface actually intersects the capsule volume — i.e.
            // it sits at most one capsule height above the feet. Higher
            // walkables (balcony / upper floor) are ignored so the player
            // doesn't get teleported up while walking on the ground below.
            if (walkableY >= feetY - SkinWidth - 0.01f &&
                walkableY <= feetY + maxLift)
            {
                tf->Position.y = walkableY;
                groundDist = 0.0f;
                groundNormal = walkableNormal;
                groundWalkable = true;
                hitGround = true;
                if (Velocity.y < 0.0f) Velocity.y = 0.0f;

                static float s_lastRescueLog = 0.0f;
                s_lastRescueLog += 1.0f;
                if (s_lastRescueLog > 60.0f)
                {
                    s_lastRescueLog = 0.0f;
                    char buf[192];
                    std::snprintf(buf, sizeof(buf),
                        "[PlayerController] walkable ground hit y=%.3f normal=(%.2f,%.2f,%.2f)"
                        " chosen ground source: walkable (rescue)\n",
                        walkableY, walkableNormal.x, walkableNormal.y, walkableNormal.z);
                    OutputDebugStringA(buf);
                }
            }
        }
    }

    // Secondary ground check: test capsule slightly below for thin platforms
    // the raycast might miss due to XZ alignment.
    if (!hitGround)
    {
        XMFLOAT3 probePos = { tf->Position.x, tf->Position.y - 0.05f, tf->Position.z };
        auto probeHits = colMgr.TestCapsuleVsWorld(probePos, CapsuleHeight, CapsuleRadius, owner);
        for (auto& h : probeHits)
        {
            // Upward-facing normal means we're standing on it
            if (h.Normal.y > 0.5f && h.IsWalkable)
            {
                hitGround = true;
                groundDist = 0.05f;
                groundNormal = h.Normal;
                groundWalkable = true;
                break;
            }
        }
    }

    if (hitGround && groundDist <= GroundCheckDist + SkinWidth + 0.02f)
    {
        if (CanWalkOnSlope(groundNormal) || (groundWalkable && groundNormal.y > 0.05f))
        {
            IsGrounded = true;

            // Snap to ground (prevent floating / sinking)
            float desiredY = feetOrigin.y - groundDist;
            if (tf->Position.y > desiredY + 0.01f)
                tf->Position.y = desiredY;

            // Kill downward velocity when grounded — prevents accumulation
            // that would launch the character through the floor on the next
            // frame where IsGrounded flickers to false.
            if (Velocity.y < 0.0f)
                Velocity.y = 0.0f;
        }
        else
        {
            IsGrounded = false;
        }
    }
    else
    {
        IsGrounded = false;
    }

    // --- Gravity ---
    // FlyMode (admin /gamemode 1) suppresses gravity entirely so WASD+Space+Ctrl
    // movement applied by Scene can position the player freely.
    if (FlyMode)
    {
        Velocity = { 0, 0, 0 };
        IsGrounded = false;
        return;
    }
    if (!IsGrounded)
    {
        Velocity.y += GravityForce * dt;

        // Terminal velocity clamp — prevents unbounded fall speed
        if (Velocity.y < -MAX_FALL_VELOCITY) Velocity.y = -MAX_FALL_VELOCITY;

        XMFLOAT3 gravMove = { 0, Velocity.y * dt, 0 };
        XMFLOAT3 newPos = colMgr.MoveCapsuleWithSliding(
            tf->Position, gravMove, CapsuleHeight, CapsuleRadius, owner, 2);

        float snapDist = 0.0f;
        XMFLOAT3 snapNormal = { 0, 1, 0 };
        bool snapWalkable = false;
        XMFLOAT3 snapOrigin = {
            newPos.x,
            tf->Position.y + SkinWidth + 0.08f,
            newPos.z
        };
        if (Velocity.y <= 0.0f &&
            colMgr.RaycastDown(snapOrigin, 0.16f + SkinWidth, snapDist, snapNormal, owner, &snapWalkable) &&
            snapWalkable &&
            snapNormal.y > 0.05f)
        {
            newPos.y = snapOrigin.y - snapDist;
            Velocity.y = 0.0f;
            IsGrounded = true;
        }

        // If collision pushed us back up (hit floor), zero velocity.
        // This prevents velocity from accumulating frame-over-frame when
        // the character repeatedly hits a surface.
        if (newPos.y >= tf->Position.y && Velocity.y < 0.0f)
            Velocity.y = 0.0f;

        tf->Position = newPos;
    }
    else
    {
        // Small downward bias keeps the character snapped to slopes
        // and prevents ground-detection flicker on gentle inclines.
        Velocity.y = -0.5f;

        // Ground friction — dampen horizontal velocity to prevent
        // residual speed from sliding or collision response.
        float friction = 1.0f / (1.0f + GROUND_FRICTION * dt);
        Velocity.x *= friction;
        Velocity.z *= friction;
    }
}

