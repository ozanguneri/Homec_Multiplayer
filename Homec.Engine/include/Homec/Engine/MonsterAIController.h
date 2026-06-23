#pragma once
//
// MonsterAIController
// -------------------
// Finite state machine that drives a monster entity:
//   Idle -> Patrol -> Chase -> Attack -> (Dead)
//
// Requirements on the owning Entity:
//   * TransformComponent
//   * AnimatorComponent (with clips registered for Idle/Walk/Attack/Death)
//   * (optional) RigidbodyComponent for gravity / external forces
//   * (optional) ColliderComponent — disabled on death
//
// The controller is target-driven: SetTarget(playerEntity).
//
#include "Component.h"

#include <DirectXMath.h>

namespace Homec::Engine
{
    class Entity;

    enum class MonsterState
    {
        Idle,
        Patrol,
        Chase,
        Attack,
        Dead
    };

    class MonsterAIController : public Component
    {
    public:
        MonsterAIController() = default;

        // Required wiring -----------------------------------------------------
        void SetTarget(Entity* player) { m_Target = player; }
        Entity* GetTarget() const      { return m_Target; }

        // Stats ---------------------------------------------------------------
        int   MaxHP            = 100;
        int   HP               = 100;
        int   AttackDamage     = 10;

        // Ranges (world units) ------------------------------------------------
        float DetectionRange   = 15.0f;
        float AttackRange      = 2.0f;
        float PatrolRadius     = 8.0f;

        // Movement ------------------------------------------------------------
        float MoveSpeed        = 3.0f;
        float RotationLerp     = 8.0f;   // per-second slerp factor
        float GroundY          = 0.0f;   // Y is clamped to this value

        // Timing --------------------------------------------------------------
        float AttackCooldown   = 1.5f;   // min time between attack starts
        float IdleDuration     = 2.0f;   // seconds to idle before re-patrolling
        float PatrolReachDist  = 0.6f;   // distance to consider waypoint reached

        // Damage / death ------------------------------------------------------
        void  TakeDamage(int amount);
        bool  IsDead() const { return m_State == MonsterState::Dead; }
        MonsterState GetState() const { return m_State; }

        // Frame update --------------------------------------------------------
        void Update(float deltaTime) override;

    private:
        // FSM helpers
        void EnterState(MonsterState s);
        void TickIdle(float dt);
        void TickPatrol(float dt);
        void TickChase(float dt);
        void TickAttack(float dt);
        void TickDead(float dt);

        // Utility
        void  PickPatrolPoint();
        float DistanceXZTo(const DirectX::XMFLOAT3& p) const;
        void  MoveTowards(const DirectX::XMFLOAT3& p, float dt);
        void  RotateTowards(const DirectX::XMFLOAT3& p, float dt);
        void  ClampToGround();
        void  DisableCollider();

        Entity*           m_Target       = nullptr;
        MonsterState      m_State        = MonsterState::Idle;
        bool              m_OriginSet    = false;
        DirectX::XMFLOAT3 m_Origin       = { 0,0,0 };
        DirectX::XMFLOAT3 m_PatrolTarget = { 0,0,0 };
        bool              m_HasPatrol    = false;
        float             m_StateTimer   = 0.0f;
        float             m_AttackTimer  = 0.0f; // counts up to cooldown
        bool              m_AttackHitFired = false;
        bool              m_ColliderDisabled = false;
    };
}
