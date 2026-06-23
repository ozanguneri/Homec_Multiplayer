#pragma once
#include <vector>
#include <DirectXMath.h>
#include "Component.h"

namespace Homec::Engine
{
    enum class AnimationType
    {
        None,
        Rotate,
        Bob,
        Path
    };

    class AnimationComponent : public Component
    {
    public:
        AnimationComponent() = default;

        void Update(float deltaTime) override;

        // --- Ortak ---
        AnimationType Type = AnimationType::None;
        bool IsPlaying = true;

        // --- Rotate ---
        DirectX::XMFLOAT3 RotationSpeed = { 0.0f, 0.0f, 0.0f }; // radyan/saniye

        // --- Bob (sinüzoidal yukarı-aşağı) ---
        float BobAmplitude = 1.0f;   // hareket genliği
        float BobFrequency = 1.0f;   // salınım hızı (Hz)

        // --- Path (waypoint takibi) ---
        std::vector<DirectX::XMFLOAT3> Waypoints;
        float PathSpeed = 2.0f;      // birim/saniye
        bool  LoopPath  = true;

    private:
        // Bob dahili durum
        float m_BobTime = 0.0f;
        DirectX::XMFLOAT3 m_BobOrigin = { 0.0f, 0.0f, 0.0f };
        bool  m_BobOriginSet = false;

        // Path dahili durum
        int   m_CurrentWaypoint = 0;
        bool  m_PathForward = true;
    };
}
