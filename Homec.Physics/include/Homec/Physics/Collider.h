#pragma once
#include "Homec/Math/Vector3.h"
#include "Homec/Physics/Rigidbody.h"
#include "Homec/Physics/AABB.h"

namespace Homec::Physics
{
    class Collider
    {
    public:
        virtual ~Collider() = default;
        virtual bool CheckCollision(Rigidbody& body) = 0;
    };

    // --- Basit Zemin (Plane) Collider ---
    class PlaneCollider : public Collider
    {
    public:
        PlaneCollider(const Homec::Math::Vector3& normal, float distanceFromOrigin)
            : m_Normal(normal), m_Distance(distanceFromOrigin) {
        }

        bool CheckCollision(Rigidbody& body) override;

    private:
        Homec::Math::Vector3 m_Normal;
        float m_Distance;
    };

    // --- AABB Collider ---
    class AABBCollider : public Collider
    {
    public:
        AABBCollider(const AABB& bounds) : m_Bounds(bounds) {}

        bool CheckCollision(Rigidbody& body) override;

        const AABB& GetBounds() const { return m_Bounds; }
        void SetBounds(const AABB& bounds) { m_Bounds = bounds; }

    private:
        AABB m_Bounds;
    };

    // --- AABB vs AABB statik test ---
    struct CollisionResult
    {
        bool Hit = false;
        Homec::Math::Vector3 Normal;
        float Penetration = 0.0f;
    };

    inline CollisionResult TestAABBvsAABB(const AABB& a, const AABB& b)
    {
        CollisionResult result;
        if (!a.Intersects(b))
            return result;

        result.Hit = true;

        // En az penetrasyon eksenini bul (separation axis)
        float overlapX = (std::min)(a.Max.x, b.Max.x) - (std::max)(a.Min.x, b.Min.x);
        float overlapY = (std::min)(a.Max.y, b.Max.y) - (std::max)(a.Min.y, b.Min.y);
        float overlapZ = (std::min)(a.Max.z, b.Max.z) - (std::max)(a.Min.z, b.Min.z);

        if (overlapX <= overlapY && overlapX <= overlapZ)
        {
            result.Penetration = overlapX;
            result.Normal = (a.Center().x < b.Center().x)
                ? Homec::Math::Vector3(-1, 0, 0)
                : Homec::Math::Vector3( 1, 0, 0);
        }
        else if (overlapY <= overlapX && overlapY <= overlapZ)
        {
            result.Penetration = overlapY;
            result.Normal = (a.Center().y < b.Center().y)
                ? Homec::Math::Vector3(0, -1, 0)
                : Homec::Math::Vector3(0,  1, 0);
        }
        else
        {
            result.Penetration = overlapZ;
            result.Normal = (a.Center().z < b.Center().z)
                ? Homec::Math::Vector3(0, 0, -1)
                : Homec::Math::Vector3(0, 0,  1);
        }

        return result;
    }
}
