#pragma once
#include "Component.h"
#include <DirectXMath.h>

namespace Homec::Engine
{
    enum class LightType
    {
        Point,
        Spot
    };

    class LightComponent : public Component
    {
    public:
        LightComponent() = default;

        LightType Type = LightType::Point;

        DirectX::XMFLOAT3 Color     = { 1.0f, 1.0f, 1.0f };
        float Intensity              = 1.0f;
        float Range                  = 20.0f;

        // Spot only
        DirectX::XMFLOAT3 Direction = { 0.0f, -1.0f, 0.0f };
        float InnerAngleDeg         = 20.0f;
        float OuterAngleDeg         = 30.0f;
    };
}
