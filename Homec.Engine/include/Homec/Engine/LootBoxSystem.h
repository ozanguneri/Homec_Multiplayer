#pragma once

#include "Export.h"

#include <DirectXMath.h>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace Homec::Renderer { class DX11Renderer; class Model; }

namespace Homec::Engine
{
    class Entity;
    class Scene;

    class HOMEC_ENGINE_API LootBoxSystem
    {
    public:
        LootBoxSystem() = default;
        ~LootBoxSystem();

        void SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene);
        void Spawn(uint32_t entityId,
                   const DirectX::XMFLOAT3& position,
                   const std::string& resourceId,
                   uint32_t remainingLifetimeMs);
        void Despawn(uint32_t entityId);
        void Clear();
        void Update(float deltaTime);

        bool HitTestScreen(float mouseX, float mouseY,
                           const DirectX::XMMATRIX& viewProjection,
                           int viewportW, int viewportH,
                           uint32_t& outEntityId) const;

    private:
        struct LootBoxRenderInstance
        {
            Entity* EntityPtr = nullptr;
            Homec::Renderer::Model* ModelPtr = nullptr;
            DirectX::XMFLOAT3 Position = { 0.0f, 0.0f, 0.0f };
            uint32_t RemainingLifetimeMs = 0;
        };

        std::string ResolveModelPath(const std::string& resourceId) const;

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        Scene* m_Scene = nullptr;
        std::unordered_map<uint32_t, LootBoxRenderInstance> m_Boxes;
    };
}
