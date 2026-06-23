#pragma once
#include "Homec/Math/Vector3.h"
#include "Homec/Math/Transform.h"
#include "Homec/Physics/PhysicsCommon.h"

namespace Homec::Physics
{
    class Rigidbody
    {
    public:
        // --- Yapýcý & Temel Özellikler ---
        explicit Rigidbody(float mass = 1.0f, bool useGravity = true);

        void SetMass(float m);
        float GetMass() const;

        void SetUseGravity(bool enabled);
        bool IsUsingGravity() const;

        void SetPosition(const Homec::Math::Vector3& pos);
        Homec::Math::Vector3 GetPosition() const;

        void SetVelocity(const Homec::Math::Vector3& vel);
        Homec::Math::Vector3 GetVelocity() const;

        // --- Kuvvet Ýþlemleri ---
        void ApplyForce(const Homec::Math::Vector3& force);
        void ClearForces();

        // --- Güncelleme (her frame çaðrýlýr) ---
        void Update(float deltaTime);

    private:
        Homec::Math::Vector3 m_Position{ 0, 0, 0 };
        Homec::Math::Vector3 m_Velocity{ 0, 0, 0 };
        Homec::Math::Vector3 m_Acceleration{ 0, 0, 0 };
        Homec::Math::Vector3 m_AccumulatedForces{ 0, 0, 0 };

        float   m_Mass = 1.0f;
        bool    m_UseGravity = true;
        BodyType m_Type = BodyType::Dynamic;
    };
}
