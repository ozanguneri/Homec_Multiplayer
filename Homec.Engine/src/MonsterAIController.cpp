#include "Homec/Engine/MonsterAIController.h"
#include "Homec/Engine/AnimatorComponent.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/RigidbodyComponent.h"
#include "Homec/Engine/ColliderComponent.h"
#include "Homec/Engine/Entity.h"

#include <Windows.h>
#include <DirectXMath.h>
#include <cmath>
#include <cstdlib>

using namespace DirectX;
using namespace Homec::Engine;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static float RandUnit() { return (float)std::rand() / (float)RAND_MAX; }
static float RandRange(float a, float b) { return a + (b - a) * RandUnit(); }

float MonsterAIController::DistanceXZTo(const XMFLOAT3& p) const
{
    auto* tf = m_Owner ? m_Owner->GetComponent<TransformComponent>() : nullptr;
    if (!tf) return 0.0f;
    float dx = p.x - tf->Position.x;
    float dz = p.z - tf->Position.z;
    return std::sqrt(dx * dx + dz * dz);
}

void MonsterAIController::ClampToGround()
{
    auto* tf = m_Owner->GetComponent<TransformComponent>();
    if (!tf) return;
    tf->Position.y = GroundY;

    if (auto* rb = m_Owner->GetComponent<RigidbodyComponent>())
        rb->Velocity.y = 0.0f;
}

void MonsterAIController::RotateTowards(const XMFLOAT3& p, float dt)
{
    auto* tf = m_Owner->GetComponent<TransformComponent>();
    if (!tf) return;

    float dx = p.x - tf->Position.x;
    float dz = p.z - tf->Position.z;
    if (dx * dx + dz * dz < 1e-6f) return;

    float targetYaw = std::atan2f(dx, dz);          // matches Y-up, +Z forward
    float curYaw    = tf->Rotation.y;

    // Shortest-arc lerp.
    float diff = targetYaw - curYaw;
    while (diff >  XM_PI) diff -= XM_2PI;
    while (diff < -XM_PI) diff += XM_2PI;

    float t = 1.0f - std::expf(-RotationLerp * dt); // frame-rate independent
    tf->Rotation.y = curYaw + diff * t;
}

void MonsterAIController::MoveTowards(const XMFLOAT3& p, float dt)
{
    auto* tf = m_Owner->GetComponent<TransformComponent>();
    if (!tf) return;

    float dx = p.x - tf->Position.x;
    float dz = p.z - tf->Position.z;
    float d  = std::sqrt(dx * dx + dz * dz);
    if (d < 1e-4f) return;

    float nx = dx / d;
    float nz = dz / d;
    float step = MoveSpeed * dt;
    if (step > d) step = d;

    // Prefer velocity-based motion if a Rigidbody exists, else translate.
    if (auto* rb = m_Owner->GetComponent<RigidbodyComponent>())
    {
        rb->Velocity.x = nx * MoveSpeed;
        rb->Velocity.z = nz * MoveSpeed;
        // Position is integrated by physics; still apply small nudge so we
        // don't fully depend on physics tick rate for AI navigation.
    }

    tf->Position.x += nx * step;
    tf->Position.z += nz * step;
    ClampToGround();
}

void MonsterAIController::DisableCollider()
{
    if (m_ColliderDisabled) return;
    auto* col = m_Owner ? m_Owner->GetComponent<ColliderComponent>() : nullptr;
    if (!col) { m_ColliderDisabled = true; return; }
    col->BlocksMovement = false;
    col->LayerMask      = CollisionLayer::None;
    for (auto& sc : col->SubColliders)
    {
        sc.BlocksMovement = false;
        sc.LayerMask      = CollisionLayer::None;
    }
    m_ColliderDisabled = true;
}

// ---------------------------------------------------------------------------
// State transitions
// ---------------------------------------------------------------------------
void MonsterAIController::EnterState(MonsterState s)
{
    m_State        = s;
    m_StateTimer   = 0.0f;
    m_AttackHitFired = false;

    auto* anim = m_Owner ? m_Owner->GetComponent<AnimatorComponent>() : nullptr;
    if (!anim) return;

    switch (s)
    {
    case MonsterState::Idle:
    case MonsterState::Patrol:
        // Patrol uses Walk anim; Idle uses Idle anim.
        anim->Play(s == MonsterState::Idle ? MonsterAnimState::Idle
                                           : MonsterAnimState::Walk);
        break;

    case MonsterState::Chase:
        anim->Play(MonsterAnimState::Walk);
        break;

    case MonsterState::Attack:
        // Stop motion immediately.
        if (auto* rb = m_Owner->GetComponent<RigidbodyComponent>())
        { rb->Velocity.x = 0.0f; rb->Velocity.z = 0.0f; }
        anim->Play(MonsterAnimState::Attack); // randomly picks attack_1/2
        m_AttackTimer = 0.0f;
        break;

    case MonsterState::Dead:
        if (auto* rb = m_Owner->GetComponent<RigidbodyComponent>())
        { rb->Velocity = { 0,0,0 }; rb->UseGravity = false; rb->IsStatic = true; }
        anim->Play(MonsterAnimState::Death, /*force*/ true);
        break;
    }
}

void MonsterAIController::PickPatrolPoint()
{
    float angle = RandRange(0.0f, XM_2PI);
    float r     = RandRange(PatrolRadius * 0.3f, PatrolRadius);
    m_PatrolTarget = {
        m_Origin.x + std::cosf(angle) * r,
        m_Origin.y,
        m_Origin.z + std::sinf(angle) * r
    };
    m_HasPatrol = true;
}

// ---------------------------------------------------------------------------
// Per-state ticks
// ---------------------------------------------------------------------------
void MonsterAIController::TickIdle(float dt)
{
    m_StateTimer += dt;

    auto* tf = m_Owner->GetComponent<TransformComponent>();
    if (m_Target && tf)
    {
        auto* tgtTf = m_Target->GetComponent<TransformComponent>();
        if (tgtTf && DistanceXZTo(tgtTf->Position) <= DetectionRange)
        {
            EnterState(MonsterState::Chase);
            return;
        }
    }

    if (m_StateTimer >= IdleDuration)
    {
        PickPatrolPoint();
        EnterState(MonsterState::Patrol);
    }
}

void MonsterAIController::TickPatrol(float dt)
{
    m_StateTimer += dt;

    if (!m_HasPatrol)
    {
        PickPatrolPoint();
    }

    // Player detection takes priority.
    if (m_Target)
    {
        auto* tgtTf = m_Target->GetComponent<TransformComponent>();
        if (tgtTf && DistanceXZTo(tgtTf->Position) <= DetectionRange)
        {
            EnterState(MonsterState::Chase);
            return;
        }
    }

    // Clamp patrol point inside radius (paranoia in case origin moved).
    float dxo = m_PatrolTarget.x - m_Origin.x;
    float dzo = m_PatrolTarget.z - m_Origin.z;
    float dist = std::sqrt(dxo * dxo + dzo * dzo);
    if (dist > PatrolRadius && dist > 1e-4f)
    {
        m_PatrolTarget.x = m_Origin.x + (dxo / dist) * PatrolRadius;
        m_PatrolTarget.z = m_Origin.z + (dzo / dist) * PatrolRadius;
    }

    RotateTowards(m_PatrolTarget, dt);
    MoveTowards (m_PatrolTarget, dt);

    if (DistanceXZTo(m_PatrolTarget) <= PatrolReachDist)
    {
        m_HasPatrol = false;
        EnterState(MonsterState::Idle);
    }
}

void MonsterAIController::TickChase(float dt)
{
    if (!m_Target) { EnterState(MonsterState::Idle); return; }
    auto* tgtTf = m_Target->GetComponent<TransformComponent>();
    if (!tgtTf)   { EnterState(MonsterState::Idle); return; }

    float d = DistanceXZTo(tgtTf->Position);

    if (d > DetectionRange)
    {
        EnterState(MonsterState::Patrol);
        return;
    }
    if (d <= AttackRange)
    {
        EnterState(MonsterState::Attack);
        return;
    }

    RotateTowards(tgtTf->Position, dt);
    MoveTowards (tgtTf->Position, dt);
}

void MonsterAIController::TickAttack(float dt)
{
    m_AttackTimer += dt;

    auto* anim = m_Owner->GetComponent<AnimatorComponent>();
    auto* tgtTf = m_Target ? m_Target->GetComponent<TransformComponent>() : nullptr;

    // Keep facing the player while winding up.
    if (tgtTf) RotateTowards(tgtTf->Position, dt);

    // Fire damage event once mid-swing (~50% through clip) -- placeholder hook.
    if (anim && !m_AttackHitFired && anim->IsLocked() == false)
    {
        // anim is no longer locked => clip just finished this frame.
    }
    if (anim && !m_AttackHitFired && m_AttackTimer >= 0.35f)
    {
        m_AttackHitFired = true;
        OutputDebugStringA("[MonsterAI] Player hit\n");
        // Hook in your damage system here, e.g.:
        //   if (auto* hp = m_Target->GetComponent<HealthComponent>())
        //       hp->TakeDamage(AttackDamage);
    }

    // Wait for attack animation to finish AND cooldown to elapse.
    bool clipDone = !anim || anim->IsActiveClipFinished() || !anim->IsLocked();
    if (!clipDone) return;
    if (m_AttackTimer < AttackCooldown) return;

    // Decide next state.
    if (!tgtTf) { EnterState(MonsterState::Idle); return; }
    float d = DistanceXZTo(tgtTf->Position);
    if (d <= AttackRange)         EnterState(MonsterState::Attack);
    else if (d <= DetectionRange) EnterState(MonsterState::Chase);
    else                          EnterState(MonsterState::Patrol);
}

void MonsterAIController::TickDead(float /*dt*/)
{
    auto* anim = m_Owner ? m_Owner->GetComponent<AnimatorComponent>() : nullptr;
    if (anim && anim->IsActiveClipFinished() && !m_ColliderDisabled)
        DisableCollider();
}

// ---------------------------------------------------------------------------
// Damage
// ---------------------------------------------------------------------------
void MonsterAIController::TakeDamage(int amount)
{
    if (m_State == MonsterState::Dead || amount <= 0) return;
    HP -= amount;
    if (HP <= 0)
    {
        HP = 0;
        EnterState(MonsterState::Dead);
    }
}

// ---------------------------------------------------------------------------
// Update
// ---------------------------------------------------------------------------
void MonsterAIController::Update(float deltaTime)
{
    if (!m_Owner) return;

    auto* tf = m_Owner->GetComponent<TransformComponent>();
    if (!tf) return;

    if (!m_OriginSet)
    {
        m_Origin    = tf->Position;
        m_OriginSet = true;
    }

    // Clamp Y at all times (no flying monsters).
    if (m_State != MonsterState::Dead)
        ClampToGround();

    switch (m_State)
    {
    case MonsterState::Idle:   TickIdle(deltaTime);   break;
    case MonsterState::Patrol: TickPatrol(deltaTime); break;
    case MonsterState::Chase:  TickChase(deltaTime);  break;
    case MonsterState::Attack: TickAttack(deltaTime); break;
    case MonsterState::Dead:   TickDead(deltaTime);   break;
    }
}
