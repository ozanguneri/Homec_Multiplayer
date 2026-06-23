#pragma once
#include <vector>
#include <memory>
#include "Homec/Physics/Rigidbody.h"
#include "Homec/Physics/PhysicsCommon.h"
#include "Homec/Physics/Collider.h"

namespace Homec::Physics
{
    class PhysicsWorld
    {
    public:
        PhysicsWorld() = default;

        // Rigidbody ekle
        std::shared_ptr<Rigidbody> CreateRigidbody(float mass = 1.0f, bool useGravity = true);

        // Dünya güncellemesi
        void StepSimulation(float deltaTime);

        // Rigidbody listesine eriþim
        const std::vector<std::shared_ptr<Rigidbody>>& GetBodies() const { return m_Bodies; }

        void AddCollider(std::shared_ptr<Collider> collider)
        {
            m_Colliders.push_back(collider);
        }

    private:
        std::vector<std::shared_ptr<Rigidbody>> m_Bodies;
        std::vector<std::shared_ptr<Collider>> m_Colliders;
        float m_Accumulator = 0.0f;
    };
}
