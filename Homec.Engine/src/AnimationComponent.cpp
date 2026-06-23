#include "Homec/Engine/AnimationComponent.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/TransformComponent.h"
#include <cmath>

using namespace Homec::Engine;
using namespace DirectX;

void AnimationComponent::Update(float deltaTime)
{
    if (!IsPlaying || !m_Owner) return;

    auto* transform = m_Owner->GetComponent<TransformComponent>();
    if (!transform) return;

    switch (Type)
    {
    case AnimationType::Rotate:
    {
        transform->Rotation.x += RotationSpeed.x * deltaTime;
        transform->Rotation.y += RotationSpeed.y * deltaTime;
        transform->Rotation.z += RotationSpeed.z * deltaTime;
        break;
    }

    case AnimationType::Bob:
    {
        // İlk frame'de orijin pozisyonu kaydet
        if (!m_BobOriginSet)
        {
            m_BobOrigin = transform->Position;
            m_BobOriginSet = true;
        }

        m_BobTime += deltaTime;
        float offset = sinf(m_BobTime * BobFrequency * 6.2831853f) * BobAmplitude;
        transform->Position.y = m_BobOrigin.y + offset;
        break;
    }

    case AnimationType::Path:
    {
        if (Waypoints.size() < 2) break;

        XMFLOAT3 target = Waypoints[m_CurrentWaypoint];
        XMFLOAT3& pos = transform->Position;

        float dx = target.x - pos.x;
        float dy = target.y - pos.y;
        float dz = target.z - pos.z;
        float dist = sqrtf(dx * dx + dy * dy + dz * dz);

        float step = PathSpeed * deltaTime;

        if (dist <= step)
        {
            // Waypoint'e ulaştı — sonrakine geç
            pos = target;

            if (LoopPath)
            {
                m_CurrentWaypoint = (m_CurrentWaypoint + 1) % static_cast<int>(Waypoints.size());
            }
            else
            {
                // Ping-pong
                if (m_PathForward)
                {
                    m_CurrentWaypoint++;
                    if (m_CurrentWaypoint >= static_cast<int>(Waypoints.size()))
                    {
                        m_CurrentWaypoint = static_cast<int>(Waypoints.size()) - 2;
                        m_PathForward = false;
                    }
                }
                else
                {
                    m_CurrentWaypoint--;
                    if (m_CurrentWaypoint < 0)
                    {
                        m_CurrentWaypoint = 1;
                        m_PathForward = true;
                    }
                }
            }
        }
        else
        {
            // Hedefe doğru hareket
            float invDist = 1.0f / dist;
            pos.x += dx * invDist * step;
            pos.y += dy * invDist * step;
            pos.z += dz * invDist * step;
        }
        break;
    }

    default:
        break;
    }
}
