#include "Homec/Physics/Rigidbody.h"

namespace Homec::Physics
{
    Rigidbody::Rigidbody(float mass, bool useGravity)
        : m_Mass(mass), m_UseGravity(useGravity)
    {
    }

    void Rigidbody::SetMass(float m)
    {
        m_Mass = (m <= 0.0f) ? 1.0f : m;
    }

    float Rigidbody::GetMass() const { return m_Mass; }

    void Rigidbody::SetUseGravity(bool enabled) { m_UseGravity = enabled; }
    bool Rigidbody::IsUsingGravity() const { return m_UseGravity; }

    void Rigidbody::SetPosition(const Homec::Math::Vector3& pos) { m_Position = pos; }
    Homec::Math::Vector3 Rigidbody::GetPosition() const { return m_Position; }

    void Rigidbody::SetVelocity(const Homec::Math::Vector3& vel) { m_Velocity = vel; }
    Homec::Math::Vector3 Rigidbody::GetVelocity() const { return m_Velocity; }

    void Rigidbody::ApplyForce(const Homec::Math::Vector3& force)
    {
        m_AccumulatedForces += force;
    }

    void Rigidbody::ClearForces()
    {
        m_AccumulatedForces = { 0, 0, 0 };
    }

    void Rigidbody::Update(float deltaTime)
    {
        if (m_Type != BodyType::Dynamic)
            return;

        // Yerçekimi uygula
        if (m_UseGravity)
            m_AccumulatedForces += Homec::Math::Vector3(0.0f, GRAVITY * m_Mass, 0.0f);

        // Newton ikinci yasa: F = m * a  ?  a = F / m
        m_Acceleration = m_AccumulatedForces / m_Mass;

        // v = v + a * dt
        m_Velocity += m_Acceleration * deltaTime;

        // p = p + v * dt
        m_Position += m_Velocity * deltaTime;

        // Hava sürtünmesi
        m_Velocity *= AIR_DRAG;

        // Kuvvetleri sýfýrla
        ClearForces();
    }
}
