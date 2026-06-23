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

    class HOMEC_ENGINE_API WorldObjectSystem
    {
    public:
        struct SpawnPacket
        {
            uint32_t WorldObjectId = 0;
            uint32_t TemplateId = 0;
            uint8_t ObjectType = 0;
            uint8_t State = 0;
            DirectX::XMFLOAT3 Position = { 0.0f, 0.0f, 0.0f };
            float RotY = 0.0f;
            uint32_t CurrentHealth = 0;
            uint32_t MaxHealth = 0;
        };

        struct UpdatePacket
        {
            uint32_t WorldObjectId = 0;
            uint8_t State = 0;
            uint32_t CurrentHealth = 0;
            DirectX::XMFLOAT3 Position = { 0.0f, 0.0f, 0.0f };
            float RotY = 0.0f;
        };

        struct ObjectInfo
        {
            uint32_t WorldObjectId = 0;
            uint32_t TemplateId = 0;
            uint8_t ObjectType = 0;
            uint8_t State = 0;
            uint32_t CurrentHealth = 0;
            uint32_t MaxHealth = 0;
        };

        WorldObjectSystem() = default;
        ~WorldObjectSystem();

        void SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene);
        void SpawnOrUpdate(const SpawnPacket& packet);
        void UpdateObject(const UpdatePacket& packet);
        void Despawn(uint32_t worldObjectId);
        void Clear();
        bool TryGetObjectInfo(uint32_t worldObjectId, ObjectInfo& outInfo) const;

        bool HitTestHarvestableScreen(float mouseX, float mouseY,
                                      const DirectX::XMMATRIX& viewProjection,
                                      int viewportW, int viewportH,
                                      uint32_t& outWorldObjectId) const;
        bool HitTestRemovableScreen(float mouseX, float mouseY,
                                    const DirectX::XMMATRIX& viewProjection,
                                    int viewportW, int viewportH,
                                    uint32_t& outWorldObjectId) const;
        bool HitTestContainerScreen(float mouseX, float mouseY,
                                    const DirectX::XMMATRIX& viewProjection,
                                    int viewportW, int viewportH,
                                    uint32_t& outWorldObjectId) const;

    private:
        struct WorldObjectRenderInstance
        {
            Entity* EntityPtr = nullptr;
            Homec::Renderer::Model* ModelPtr = nullptr;
            DirectX::XMFLOAT3 Position = { 0.0f, 0.0f, 0.0f };
            float RotY = 0.0f;
            uint32_t TemplateId = 0;
            uint8_t ObjectType = 0;
            uint8_t State = 0;
            uint32_t CurrentHealth = 0;
            uint32_t MaxHealth = 0;
        };

        std::string ResolveModelPath(uint32_t templateId, uint8_t objectType) const;
        DirectX::XMFLOAT3 ResolveScale(uint32_t templateId, uint8_t objectType) const;
        void ApplyTransform(WorldObjectRenderInstance& instance,
                            const DirectX::XMFLOAT3& position,
                            float rotY);

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        Scene* m_Scene = nullptr;
        std::unordered_map<uint32_t, WorldObjectRenderInstance> m_Objects;
    };
}
