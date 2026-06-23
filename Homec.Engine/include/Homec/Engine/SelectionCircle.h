#pragma once

#include <DirectXMath.h>
#include <vector>
#include <algorithm>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    // Configurable selection circle appearance
    struct SelectionCircleSettings
    {
        DirectX::XMFLOAT3 Color = { 1.0f, 0.85f, 0.4f }; // warm gold

        float Radius         = 3.5f;   // world units
        float PulseSpeed     = 3.0f;   // breathing animation speed
        float PulseAmplitude = 0.06f;  // breathing scale amplitude
        float RotationSpeed  = 1.5f;   // rotating dashes speed (rad/s)

        int   GlowLayers    = 20;     // concentric outline glow layers
        int   RingCount      = 4;      // crisp outline ring count
        int   DashCount      = 16;     // number of rotating dashes

        bool  EnableCenterGlow = true;
    };

    // Preset factory helpers
    namespace SelectionPresets
    {
        // Warm gold — default for friendly characters
        inline SelectionCircleSettings Character()
        {
            return {};
        }

        // Warm gold — for monsters / enemies (MMO-style ground circle)
        inline SelectionCircleSettings Monster()
        {
            SelectionCircleSettings s;
            s.Color = { 1.0f, 0.85f, 0.4f };  // warm gold
            s.Radius = 1.8f;                   // compact
            s.PulseSpeed = 3.0f;
            s.RotationSpeed = 1.5f;
            return s;
        }

        // Friendly green — for NPCs
        inline SelectionCircleSettings NPC()
        {
            SelectionCircleSettings s;
            s.Color = { 0.3f, 1.0f, 0.5f };
            s.Radius = 3.0f;
            s.PulseSpeed = 2.5f;
            s.RotationSpeed = 1.0f;
            s.DashCount = 12;
            return s;
        }

        // Blue — for other players (party/neutral)
        inline SelectionCircleSettings Player()
        {
            SelectionCircleSettings s;
            s.Color = { 0.3f, 0.7f, 1.0f };
            s.Radius = 1.8f;
            s.PulseSpeed = 3.0f;
            s.RotationSpeed = 1.5f;
            return s;
        }
    }

    // Standalone, reusable ground selection circle effect.
    // Can be used for any entity: characters, monsters, NPCs, players.
    class HOMEC_ENGINE_API SelectionCircle
    {
    public:
        SelectionCircle() = default;
        ~SelectionCircle() = default;

        void SetRenderer(Homec::Renderer::DX11Renderer* renderer) { m_Renderer = renderer; }
        void SetViewport(int width, int height) { m_ViewportW = width; m_ViewportH = height; }

        // Attach to a world position (e.g., entity feet)
        void SetWorldPosition(const DirectX::XMFLOAT3& position) { m_Position = position; }

        // Set how visible the circle is (0=invisible, 1=fully visible — supports smooth lerp)
        void SetIntensity(float intensity) { m_Intensity = intensity; }
        float GetIntensity() const { return m_Intensity; }

        // Access settings for customization
        SelectionCircleSettings& GetSettings() { return m_Settings; }
        const SelectionCircleSettings& GetSettings() const { return m_Settings; }
        void SetSettings(const SelectionCircleSettings& settings) { m_Settings = settings; }

        // Accumulate time for animations (call every frame)
        void Update(float deltaTime);

        // Draw the circle using D2D overlay.
        // viewProj = camera view * projection matrix.
        // If manageBatch=true, handles BeginUI/EndUI internally.
        // Set manageBatch=false when batching multiple circles within a single BeginUI/EndUI pair.
        void Draw(const DirectX::XMMATRIX& viewProj, bool manageBatch = true);

        bool IsVisible() const { return m_Intensity > 0.01f; }

        // Batch-draw multiple circles efficiently (single BeginUI/EndUI)
        static void DrawBatch(Homec::Renderer::DX11Renderer* renderer,
                              const DirectX::XMMATRIX& viewProj,
                              SelectionCircle* circles, int count);

    private:
        static DirectX::XMFLOAT2 WorldToScreen(const DirectX::XMFLOAT3& worldPos,
                                                const DirectX::XMMATRIX& viewProj,
                                                int vpW, int vpH);

        void DrawCircleInternal(const DirectX::XMMATRIX& viewProj);

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        SelectionCircleSettings m_Settings;
        DirectX::XMFLOAT3 m_Position = { 0.f, 0.f, 0.f };
        float m_Intensity  = 0.0f;
        float m_TotalTime  = 0.0f;
        int   m_ViewportW  = 0;
        int   m_ViewportH  = 0;
    };
}
