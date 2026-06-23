#include "Homec/Physics/Collider.h"

namespace Homec::Physics
{
    bool PlaneCollider::CheckCollision(Rigidbody& body)
    {
        auto position = body.GetPosition();
        float distance = m_Normal.x * position.x +
            m_Normal.y * position.y +
            m_Normal.z * position.z - m_Distance;

        if (distance < 0.0f)
        {
            auto correction = m_Normal * (-distance);
            position += correction;
            body.SetPosition(position);

            auto velocity = body.GetVelocity();
            if (Homec::Math::Vector3::Dot(m_Normal, velocity) < 0)
            {
                velocity -= m_Normal * Homec::Math::Vector3::Dot(velocity, m_Normal);
                body.SetVelocity({ velocity.x, 0, velocity.z });
            }

            return true;
        }
        return false;
    }

    bool AABBCollider::CheckCollision(Rigidbody& body)
    {
        auto pos = body.GetPosition();

        if (!m_Bounds.Contains(pos))
            return false;

        float dx1 = pos.x - m_Bounds.Min.x;
        float dx2 = m_Bounds.Max.x - pos.x;
        float dy1 = pos.y - m_Bounds.Min.y;
        float dy2 = m_Bounds.Max.y - pos.y;
        float dz1 = pos.z - m_Bounds.Min.z;
        float dz2 = m_Bounds.Max.z - pos.z;

        float minDist = dx1;
        Homec::Math::Vector3 pushNormal(-1, 0, 0);

        if (dx2 < minDist) { minDist = dx2; pushNormal = { 1, 0, 0}; }
        if (dy1 < minDist) { minDist = dy1; pushNormal = { 0,-1, 0}; }
        if (dy2 < minDist) { minDist = dy2; pushNormal = { 0, 1, 0}; }
        if (dz1 < minDist) { minDist = dz1; pushNormal = { 0, 0,-1}; }
        if (dz2 < minDist) { minDist = dz2; pushNormal = { 0, 0, 1}; }

        body.SetPosition(pos + pushNormal * minDist);

        auto vel = body.GetVelocity();
        float velDot = Homec::Math::Vector3::Dot(vel, pushNormal);
        if (velDot < 0)
            body.SetVelocity(vel - pushNormal * velDot);

        return true;
    }
}
