#pragma once

#include "Component.h"
#include <DirectXMath.h>

namespace Homec::Engine
{
    class Entity;

    // Keeps the owning entity attached to a target entity using a local-space
    // seat offset and rotation offset. Used by the admin mount editor so the
    // live player can ride preview mounts without requiring transform parenting.
    class MountAttachmentComponent : public Component
    {
    public:
        MountAttachmentComponent() = default;

        void AttachTo(Entity* target) { m_Target = target; }
        void Detach() { m_Target = nullptr; }

        Entity* GetTarget() const { return m_Target; }
        bool IsAttached() const { return m_Target != nullptr; }

        void SetLocalOffset(const DirectX::XMFLOAT3& offset) { m_LocalOffset = offset; }
        const DirectX::XMFLOAT3& GetLocalOffset() const { return m_LocalOffset; }

        void SetLocalRotationOffset(const DirectX::XMFLOAT3& offset) { m_LocalRotationOffset = offset; }
        const DirectX::XMFLOAT3& GetLocalRotationOffset() const { return m_LocalRotationOffset; }

        void Update(float deltaTime) override;

    private:
        Entity* m_Target = nullptr;
        DirectX::XMFLOAT3 m_LocalOffset = { 0.0f, 0.0f, 0.0f };
        DirectX::XMFLOAT3 m_LocalRotationOffset = { 0.0f, 0.0f, 0.0f };
    };
}
