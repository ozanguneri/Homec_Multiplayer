#include "Homec/Engine/TransformComponent.h"

using namespace Homec::Engine;
using namespace DirectX;

XMMATRIX TransformComponent::GetWorldMatrix() const
{
    XMMATRIX translation = XMMatrixTranslation(Position.x, Position.y, Position.z);
    XMMATRIX rotationX = XMMatrixRotationX(Rotation.x);
    XMMATRIX rotationY = XMMatrixRotationY(Rotation.y);
    XMMATRIX rotationZ = XMMatrixRotationZ(Rotation.z);
    XMMATRIX scale = XMMatrixScaling(Scale.x, Scale.y, Scale.z);

    return scale * rotationX * rotationY * rotationZ * translation;
}


XMFLOAT3 TransformComponent::Forward() const
{
    XMMATRIX rotMat = XMMatrixRotationRollPitchYaw(Rotation.x, Rotation.y, Rotation.z);

    XMVECTOR forward = XMVector3TransformNormal(
        XMVectorSet(0, 0, 1, 0),  // Local forward vector
        rotMat
    );

    XMFLOAT3 result;
    XMStoreFloat3(&result, forward);
    return result;
}

XMFLOAT3 TransformComponent::Up() const
{
    XMMATRIX rotMat = XMMatrixRotationRollPitchYaw(Rotation.x, Rotation.y, Rotation.z);

    XMVECTOR up = XMVector3TransformNormal(
        XMVectorSet(0, 1, 0, 0),  // Local up vector
        rotMat
    );

    XMFLOAT3 result;
    XMStoreFloat3(&result, up);
    return result;
}