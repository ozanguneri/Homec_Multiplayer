#include "Homec/Engine/RigidbodyComponent.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/PlayerController.h"
#include "Homec/Engine/Entity.h"
#include <cmath>

using namespace Homec::Engine;
using namespace DirectX;

static constexpr float GRAVITY       = -38.0f;
static constexpr float AIR_DRAG      = 0.98f;
// Maximum velocity magnitude — prevents runaway acceleration from force spikes
// or repeated collision-response additions.
static constexpr float MAX_VELOCITY  = 80.0f;
// Cap deltaTime so a single long frame can't launch an entity through geometry.
static constexpr float MAX_DT        = 0.05f;  // ~20 FPS minimum

void RigidbodyComponent::ApplyForce(const XMFLOAT3& force)
{
    m_AccumulatedForce.x += force.x;
    m_AccumulatedForce.y += force.y;
    m_AccumulatedForce.z += force.z;
}

void RigidbodyComponent::Update(float deltaTime)
{
    if (IsStatic) return;

    auto* owner = GetOwner();
    if (!owner) return;

    // If a PlayerController is present on this entity, it handles its own
    // gravity and collision-aware movement.  Skip integration here to prevent
    // double-gravity application and non-CCD position changes that cause
    // the character to fall through thin platforms.
    if (owner->GetComponent<PlayerController>())
    {
        m_AccumulatedForce = { 0, 0, 0 };
        return;
    }

    auto* transform = owner->GetComponent<TransformComponent>();
    if (!transform) return;

    // Clamp deltaTime — a single huge frame must not teleport an entity
    // through geometry; cap ensures predictable substep sizes.
    float dt = deltaTime;
    if (dt > MAX_DT) dt = MAX_DT;

    // Gravity
    if (UseGravity)
        m_AccumulatedForce.y += GRAVITY * Mass;

    // a = F / m
    float invMass = (Mass > 0.001f) ? 1.0f / Mass : 0.0f;
    XMFLOAT3 accel = {
        m_AccumulatedForce.x * invMass,
        m_AccumulatedForce.y * invMass,
        m_AccumulatedForce.z * invMass
    };

    // v += a * dt
    Velocity.x += accel.x * dt;
    Velocity.y += accel.y * dt;
    Velocity.z += accel.z * dt;

    // Clamp max velocity — prevents runaway speed from accumulated forces
    // or repeated collision-response kicks.
    float speedSq = Velocity.x * Velocity.x +
                    Velocity.y * Velocity.y +
                    Velocity.z * Velocity.z;
    if (speedSq > MAX_VELOCITY * MAX_VELOCITY)
    {
        float scale = MAX_VELOCITY / std::sqrt(speedSq);
        Velocity.x *= scale;
        Velocity.y *= scale;
        Velocity.z *= scale;
    }

    // pos += v * dt
    transform->Position.x += Velocity.x * dt;
    transform->Position.y += Velocity.y * dt;
    transform->Position.z += Velocity.z * dt;

    // Air drag on horizontal axes only — vertical axis must not be dampened
    // so gravity produces the correct terminal velocity and fall feel.
    Velocity.x *= AIR_DRAG;
    Velocity.z *= AIR_DRAG;

    // Clear forces
    m_AccumulatedForce = { 0, 0, 0 };
}
