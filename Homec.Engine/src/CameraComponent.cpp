#include "Homec/Engine/CameraComponent.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/Entity.h"  
#include "Homec/Engine/Input.h"

using namespace DirectX;
using namespace Homec::Engine;

void CameraComponent::SetProjection(float width, float height)
{
    m_Projection = XMMatrixPerspectiveFovLH(
        m_FOV,
        width / height,
        m_Near,
        m_Far
    );
}

XMMATRIX CameraComponent::GetProjection() const
{
    return m_Projection;
}

XMMATRIX CameraComponent::GetView() const
{
    auto* transform = GetOwner()->GetComponent<TransformComponent>();
    if (!transform)
        return XMMatrixIdentity();

    XMVECTOR pos = XMLoadFloat3(&transform->Position);

    if (UseOrbitLookAt)
    {
        XMVECTOR target = XMLoadFloat3(&OrbitCenter);
        return XMMatrixLookAtLH(pos, target, XMVectorSet(0, 1, 0, 0));
    }

    DirectX::XMFLOAT3 forwardF = transform->Forward();
    DirectX::XMFLOAT3 upF = transform->Up();
    XMVECTOR forward = XMLoadFloat3(&forwardF);
    XMVECTOR up = XMLoadFloat3(&upF);
    return XMMatrixLookAtLH(pos, pos + forward, up);
}

void CameraComponent::Update(float deltaTime)
{
    const float pitchSpeed = 1.2f;

    auto* transform = GetOwner()->GetComponent<TransformComponent>();
    if (!transform) return;

    // Page Up / Page Down ile pitch kontrolu
    if (Input::IsKeyDown(VK_PRIOR))
        transform->Rotation.x -= pitchSpeed * deltaTime;
    if (Input::IsKeyDown(VK_NEXT))
        transform->Rotation.x += pitchSpeed * deltaTime;

    // MMO-style pitch clamp: kamera asla yerin altina inmesin
    const float maxPitch =  0.5f;  // kamera en fazla ~29 derece asagi bakabilir
    const float minPitch = -1.2f;  // kamera yukari ~69 dereceye kadar cikabilir
    if (transform->Rotation.x > maxPitch) transform->Rotation.x = maxPitch;
    if (transform->Rotation.x < minPitch) transform->Rotation.x = minPitch;
}