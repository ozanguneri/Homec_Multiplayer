#pragma once
#include <DirectXMath.h>

namespace Homec::Renderer
{
    class Camera
    {
    public:
        Camera()
        {
            using namespace DirectX;
            m_Position = XMFLOAT3(0.0f, 2.0f, -10.0f);
            m_Target = XMFLOAT3(0.0f, 0.0f, 0.0f);
            m_Up = XMFLOAT3(0.0f, 1.0f, 0.0f);
            UpdateViewMatrix();
            SetProjection(45.0f, 16.0f / 9.0f, 0.1f, 1000.0f);
        }

        void SetPosition(float x, float y, float z)
        {
            m_Position = { x, y, z };
            UpdateViewMatrix();
        }

        void SetTarget(float x, float y, float z)
        {
            m_Target = { x, y, z };
            UpdateViewMatrix();
        }

        void Move(float dx, float dy, float dz)
        {
            m_Position.x += dx;
            m_Position.y += dy;
            m_Position.z += dz;
            m_Target.x += dx;
            m_Target.y += dy;
            m_Target.z += dz;
            UpdateViewMatrix();
        }

        void SetProjection(float fovDegrees, float aspect, float nearZ, float farZ)
        {
            using namespace DirectX;
            float fovRadians = XMConvertToRadians(fovDegrees);
            XMStoreFloat4x4(&m_Projection, XMMatrixPerspectiveFovLH(fovRadians, aspect, nearZ, farZ));
        }

        const DirectX::XMFLOAT4X4& GetViewMatrix() const { return m_View; }
        const DirectX::XMFLOAT4X4& GetProjectionMatrix() const { return m_Projection; }
        const DirectX::XMFLOAT3& GetPosition() const { return m_Position; }

    private:
        void UpdateViewMatrix()
        {
            using namespace DirectX;
            XMVECTOR pos = XMLoadFloat3(&m_Position);
            XMVECTOR target = XMLoadFloat3(&m_Target);
            XMVECTOR up = XMLoadFloat3(&m_Up);
            XMStoreFloat4x4(&m_View, XMMatrixLookAtLH(pos, target, up));
        }

        DirectX::XMFLOAT3 m_Position;
        DirectX::XMFLOAT3 m_Target;
        DirectX::XMFLOAT3 m_Up;
        DirectX::XMFLOAT4X4 m_View;
        DirectX::XMFLOAT4X4 m_Projection;
    };
}
