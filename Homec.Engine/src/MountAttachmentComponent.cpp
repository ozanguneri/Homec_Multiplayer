#include "Homec/Engine/MountAttachmentComponent.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/TransformComponent.h"

using namespace Homec::Engine;
using namespace DirectX;

void MountAttachmentComponent::Update(float /*deltaTime*/)
{
    auto* owner = GetOwner();
    if (!owner || !m_Target || owner == m_Target)
        return;

    auto* ownerTf = owner->GetComponent<TransformComponent>();
    auto* targetTf = m_Target->GetComponent<TransformComponent>();
    if (!ownerTf || !targetTf)
        return;

    const XMMATRIX targetRot = XMMatrixRotationRollPitchYaw(
        targetTf->Rotation.x,
        targetTf->Rotation.y,
        targetTf->Rotation.z);

    XMVECTOR localOffset = XMLoadFloat3(&m_LocalOffset);
    XMVECTOR worldOffset = XMVector3TransformNormal(localOffset, targetRot);

    XMFLOAT3 rotatedOffset;
    XMStoreFloat3(&rotatedOffset, worldOffset);

    ownerTf->Position = {
        targetTf->Position.x + rotatedOffset.x,
        targetTf->Position.y + rotatedOffset.y,
        targetTf->Position.z + rotatedOffset.z
    };

    ownerTf->Rotation = {
        targetTf->Rotation.x + m_LocalRotationOffset.x,
        targetTf->Rotation.y + m_LocalRotationOffset.y,
        targetTf->Rotation.z + m_LocalRotationOffset.z
    };
}
