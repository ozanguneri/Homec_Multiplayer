#pragma once
#include <DirectXMath.h>
#include "Component.h"

namespace Homec::Engine
{
    class TransformComponent : public Component
    {
    public:
        TransformComponent() = default;

        DirectX::XMMATRIX GetWorldMatrix() const;   // <-- SADECE DEKLARASYON

        DirectX::XMFLOAT3 Position = { 0.0f, 0.0f, 0.0f };
        DirectX::XMFLOAT3 Rotation = { 0.0f, 0.0f, 0.0f };
        DirectX::XMFLOAT3 Scale = { 1.0f, 1.0f, 1.0f };

        DirectX::XMFLOAT3 Forward() const;
        DirectX::XMFLOAT3 Up() const;
    };
}
