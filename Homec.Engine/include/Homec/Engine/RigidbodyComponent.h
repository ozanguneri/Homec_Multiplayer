#pragma once
#include "Component.h"
#include <DirectXMath.h>

namespace Homec::Engine
{
    class RigidbodyComponent : public Component
    {
    public:
        RigidbodyComponent() = default;

        float Mass        = 1.0f;
        bool  UseGravity  = true;
        bool  IsStatic    = false;

        DirectX::XMFLOAT3 Velocity = { 0, 0, 0 };

        void ApplyForce(const DirectX::XMFLOAT3& force);
        void Update(float deltaTime) override;

    private:
        DirectX::XMFLOAT3 m_AccumulatedForce = { 0, 0, 0 };
    };
}
