#pragma once
#include "Component.h"
#include <DirectXMath.h>

namespace Homec::Renderer { class Terrain; }

namespace Homec::Engine
{
    class CollisionManager;

    class PlayerController : public Component
    {
    public:
        PlayerController() = default;

        // --- Configuration ---
        float GravityForce    = -38.0f;
        float MaxStepHeight   = 0.40f;  // 40 cm
        float MaxSlopeAngle   = 45.0f;  // degrees
        float CapsuleRadius   = 0.35f;
        float CapsuleHeight   = 1.8f;
        float GroundCheckDist = 0.15f;  // extra distance below feet to detect ground
        float SkinWidth       = 0.01f;  // small gap to prevent jitter

        // Optional terrain reference. When set, MoveAndSlide consults the
        // terrain walkmask (water/too-steep cells = blocked) before applying
        // horizontal motion. Wired by MapManager when the Player entity loads.
        const Homec::Renderer::Terrain* TerrainRef = nullptr;

        // --- Runtime state (read-only from outside) ---
        bool  IsGrounded = false;
        // When true, gravity is disabled and Scene applies WASD+Space+Ctrl free-fly.
        // Toggled via the /gamemode 1 chat command (admin/dev fly mode).
        bool  FlyMode    = false;
        // When true (and FlyMode is on), camera is forced straight down (top-down)
        // and WASD becomes screen-relative XZ pan. Toggled via /gamemode 2.
        bool  TopDownMode = false;
        // Top-down camera altitude (world units above player). Adjustable via
        // mouse wheel while in top-down mode.
        float TopDownHeight = 80.0f;
        // Geçici (admin) hiz carpani. /speed konsol komutu ile gecici olarak
        // arttirilip /speed reset (veya /speed 1) ile geri alinabilir. Hem
        // klavye hareketini hem de click-to-move hizini olceklendirir.
        float SpeedMultiplier = 1.0f;
        DirectX::XMFLOAT3 Velocity = { 0, 0, 0 };

        // Move player in the given direction with collision & sliding.
        // Returns true if any horizontal movement was achieved.
        bool MoveAndSlide(const DirectX::XMFLOAT3& direction, float speed,
                          float deltaTime, CollisionManager& colMgr);

        // Apply gravity, ground detection, anti-jitter.  Call once per frame.
        void UpdatePhysics(float deltaTime, CollisionManager& colMgr);

    private:
        bool CanWalkOnSlope(const DirectX::XMFLOAT3& normal) const;
    };
}
