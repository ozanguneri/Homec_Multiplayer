#pragma once
#include "Component.h"
#include <DirectXMath.h>

namespace Homec::Engine
{
    class CameraComponent : public Component
    {
    public:
        CameraComponent() = default;

        void SetProjection(float width, float height);

        void Update(float deltaTime);
        DirectX::XMMATRIX GetView() const;
        DirectX::XMMATRIX GetProjection() const;

        // 3. sahis orbit kamera: her frame Scene tarafindan set edilir
        DirectX::XMFLOAT3 OrbitCenter = { 0.0f, 0.0f, 0.0f };
        bool UseOrbitLookAt = false;

    private:
        float m_FOV = DirectX::XM_PIDIV4;
        float m_Near = 0.1f;
        float m_Far = 1000.0f;

        float m_Yaw;
        float m_Pitch;
        float m_Sensitivity;
        float m_MoveSpeed;

        DirectX::XMMATRIX m_Projection{};
    };
}
