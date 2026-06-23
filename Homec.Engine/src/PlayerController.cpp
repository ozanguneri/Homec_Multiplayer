#include "Homec/Engine/PlayerController.h"
#include "Homec/Engine/CollisionManager.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Renderer/Terrain.h"
#include <cmath>
#include <algorithm>

using namespace Homec::Engine;
using namespace DirectX;

static constexpr float PI_F              = 3.14159265358979323846f;
static constexpr float MAX_DT            = 0.05f;   // Cap at ~20 FPS for stability
static constexpr float MAX_FALL_VELOCITY = 60.0f;
static constexpr float GROUND_FRICTION   = 8.0f;    // Horizontal damping rate when grounded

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
    auto preHits = colMgr.TestCapsuleVsWorld(targetPos, CapsuleHeight, CapsuleRadius, owner);
    for (auto& h : preHits)
    {
        if (!h.BlocksMovement) continue;
        if (!CanWalkOnSlope(h.Normal))
        {
            // Blocking collider in path — stop immediately, do not move
            Velocity.x = 0.0f;
            Velocity.z = 0.0f;
            return false;
        }
    }

    // --- 2. Terrain walkmask gate (water + too-steep cells authored in editor) ---
    if (TerrainRef && TerrainRef->HasWalkMask())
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

    // Secondary ground check: test capsule slightly below for thin platforms
    // the raycast might miss due to XZ alignment.
    if (!hitGround)
    {
        XMFLOAT3 probePos = { tf->Position.x, tf->Position.y - 0.05f, tf->Position.z };
        auto probeHits = colMgr.TestCapsuleVsWorld(probePos, CapsuleHeight, CapsuleRadius, owner);
        for (auto& h : probeHits)
        {
            if (!h.BlocksMovement) continue;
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
        if (CanWalkOnSlope(groundNormal))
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

