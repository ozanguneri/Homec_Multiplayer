#include "Homec/Physics/PhysicsWorld.h"


namespace Homec::Physics
{
    std::shared_ptr<Rigidbody> PhysicsWorld::CreateRigidbody(float mass, bool useGravity)
    {
        auto body = std::make_shared<Rigidbody>(mass, useGravity);
        m_Bodies.push_back(body);
        return body;
    }

    void PhysicsWorld::StepSimulation(float deltaTime)
    {
        m_Accumulator += deltaTime;

        while (m_Accumulator >= FIXED_TIME_STEP)
        {
            for (auto& body : m_Bodies)
            {
                body->Update(FIXED_TIME_STEP);

                // --- Collider kontrolü ---
                for (auto& collider : m_Colliders)
                {
                    collider->CheckCollision(*body);
                }
            }

            m_Accumulator -= FIXED_TIME_STEP;
        }
    }
}
