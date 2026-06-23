#include "Homec/Engine/WorldObjectSystem.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/RenderDistanceSettings.h"
#include "Homec/Engine/Scene.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Model.h"

#include <Windows.h>
#include <algorithm>
#include <cfloat>
#include <filesystem>

using namespace DirectX;

namespace Homec::Engine
{
    namespace
    {
        constexpr uint8_t WorldObjectTypeResource = 0;
        constexpr uint8_t WorldObjectTypePlacedBuilding = 1;
        constexpr uint8_t WorldObjectTypeContainer = 2;
        constexpr uint8_t WorldObjectStateActive = 0;
        constexpr uint8_t WorldObjectStateDepleted = 1;
        constexpr uint8_t WorldObjectStateRemoved = 3;
        constexpr float WorldObjectDefaultScale = 0.02f;

        DirectX::XMFLOAT3 ScaleUniform(float value)
        {
            return { value, value, value };
        }

        DirectX::XMFLOAT3 ScaleMul(const DirectX::XMFLOAT3& value, float mul)
        {
            return { value.x * mul, value.y * mul, value.z * mul };
        }

        DirectX::XMFLOAT3 ApplyStateScale(const DirectX::XMFLOAT3& baseScale,
                                          uint8_t objectType,
                                          uint8_t state)
        {
            if (objectType == WorldObjectTypeResource && state == WorldObjectStateDepleted)
                return ScaleMul(baseScale, 0.55f);
            return baseScale;
        }

        const char* ResolveModelRelativePath(uint32_t templateId, uint8_t objectType)
        {
            if (templateId == 5 || objectType == WorldObjectTypeContainer)
                return "decorations/props/Chest_02.fbx";
            if (templateId == 4 || objectType == WorldObjectTypePlacedBuilding)
                return "buildings/utility/wooden_box_3.fbx";

            switch (templateId)
            {
            case 1:
                return "trees/Curved_Palm_Tree_01.fbx";
            case 2:
                return "rocks/Rock_001.fbx";
            case 3:
                return "bushes/BushSmall/BushSmall2.fbx";
            default:
                return "rocks/Rock_002.fbx";
            }
        }

        DirectX::XMFLOAT3 ResolveHoverColor(uint32_t templateId, uint8_t objectType)
        {
            if (templateId == 5 || objectType == WorldObjectTypeContainer)
                return { 0.95f, 0.72f, 0.34f };
            if (templateId == 4 || objectType == WorldObjectTypePlacedBuilding)
                return { 0.70f, 0.58f, 0.40f };

            switch (templateId)
            {
            case 1:
                return { 0.40f, 0.85f, 0.42f };
            case 2:
                return { 0.68f, 0.76f, 0.82f };
            case 3:
                return { 0.50f, 0.90f, 0.54f };
            default:
                return { 0.72f, 0.78f, 0.86f };
            }
        }

        float ResolveHoverAmount(uint8_t objectType, uint8_t state)
        {
            if (objectType == WorldObjectTypeResource && state == WorldObjectStateDepleted)
                return 0.02f;
            if (objectType == WorldObjectTypeContainer)
                return 0.12f;
            if (objectType == WorldObjectTypePlacedBuilding)
                return 0.07f;
            return 0.10f;
        }

        RenderCategory ResolveRenderCategory(uint32_t templateId, uint8_t objectType)
        {
            if (objectType == WorldObjectTypePlacedBuilding)
                return RenderCategory::Building;
            if (objectType == WorldObjectTypeContainer)
                return RenderCategory::SmallProp;

            switch (templateId)
            {
            case 1:
                return RenderCategory::Tree;
            case 2:
                return RenderCategory::Rock;
            case 3:
                return RenderCategory::Bush;
            default:
                return RenderCategory::SmallProp;
            }
        }

        float ResolveHitHeight(uint32_t templateId)
        {
            switch (templateId)
            {
            case 1:
                return 5.2f;
            case 2:
                return 1.45f;
            case 3:
                return 1.2f;
            case 4:
                return 0.85f;
            case 5:
                return 1.2f;
            default:
                return 1.0f;
            }
        }

        float ResolveHitWidth(uint32_t templateId, uint8_t objectType)
        {
            if (objectType == WorldObjectTypeContainer)
                return 104.0f;
            if (objectType == WorldObjectTypePlacedBuilding)
                return 112.0f;

            switch (templateId)
            {
            case 1:
                return 124.0f;
            case 2:
                return 92.0f;
            case 3:
                return 88.0f;
            default:
                return 86.0f;
            }
        }
    }

    WorldObjectSystem::~WorldObjectSystem()
    {
        Clear();
    }

    void WorldObjectSystem::SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene)
    {
        m_Renderer = renderer;
        m_Scene = scene;
    }

    std::string WorldObjectSystem::ResolveModelPath(uint32_t templateId, uint8_t objectType) const
    {
        if (!m_Renderer)
            return {};

        const std::filesystem::path assets = std::filesystem::path(m_Renderer->GetAssetsPath());

        return (assets / "Objects" / std::filesystem::path(ResolveModelRelativePath(templateId, objectType))).string();
    }

    XMFLOAT3 WorldObjectSystem::ResolveScale(uint32_t templateId, uint8_t objectType) const
    {
        if (templateId == 5 || objectType == WorldObjectTypeContainer)
            return ScaleUniform(0.026f);
        if (templateId == 4 || objectType == WorldObjectTypePlacedBuilding)
            return { 0.065f, 0.022f, 0.065f };

        switch (templateId)
        {
        case 1:
            return ScaleUniform(0.026f);
        case 2:
            return ScaleUniform(0.55f);
        case 3:
            return ScaleUniform(0.048f);
        default:
            return ScaleUniform(WorldObjectDefaultScale);
        }
    }

    void WorldObjectSystem::ApplyTransform(WorldObjectRenderInstance& instance,
                                           const XMFLOAT3& position,
                                           float rotY)
    {
        instance.Position = position;
        instance.RotY = rotY;

        if (!instance.EntityPtr)
            return;

        if (auto* tf = instance.EntityPtr->GetComponent<TransformComponent>())
        {
            tf->Position = position;
            tf->Rotation.y = rotY;
        }
    }

    void WorldObjectSystem::SpawnOrUpdate(const SpawnPacket& packet)
    {
        if (packet.WorldObjectId == 0)
            return;

        if (packet.State == WorldObjectStateRemoved)
        {
            Despawn(packet.WorldObjectId);
            return;
        }

        auto existing = m_Objects.find(packet.WorldObjectId);
        if (existing != m_Objects.end())
        {
            const bool visualChanged =
                existing->second.TemplateId != packet.TemplateId ||
                existing->second.ObjectType != packet.ObjectType;
            if (visualChanged)
            {
                Despawn(packet.WorldObjectId);
            }
            else
            {
                existing->second.TemplateId = packet.TemplateId;
                existing->second.ObjectType = packet.ObjectType;
                existing->second.State = packet.State;
                existing->second.CurrentHealth = packet.CurrentHealth;
                existing->second.MaxHealth = packet.MaxHealth;
                ApplyTransform(existing->second, packet.Position, packet.RotY);
                if (existing->second.EntityPtr)
                {
                    if (auto* tf = existing->second.EntityPtr->GetComponent<TransformComponent>())
                    {
                        tf->Scale = ApplyStateScale(ResolveScale(packet.TemplateId, packet.ObjectType),
                                                    packet.ObjectType,
                                                    packet.State);
                    }
                    if (auto* rc = existing->second.EntityPtr->GetComponent<RenderComponent>())
                    {
                        const XMFLOAT3 hoverColor = ResolveHoverColor(packet.TemplateId, packet.ObjectType);
                        rc->SetHoverColor(hoverColor.x, hoverColor.y, hoverColor.z);
                        rc->SetHoverAmount(ResolveHoverAmount(packet.ObjectType, packet.State));
                    }
                }
                return;
            }
        }

        if (!m_Renderer || !m_Scene)
            return;

        const std::string modelPath = ResolveModelPath(packet.TemplateId, packet.ObjectType);
        auto* model = new Homec::Renderer::Model();
        if (!model->LoadFromFile(modelPath, m_Renderer->GetDevice(), true))
        {
            OutputDebugStringA(("[WorldObjectSystem] Model yuklenemedi: " + modelPath + "\n").c_str());
            delete model;
            return;
        }

        auto* entity = new Entity("WorldObject_" + std::to_string(packet.WorldObjectId), "WorldObject");
        auto* tf = entity->AddComponent<TransformComponent>();
        tf->Position = packet.Position;
        tf->Rotation.y = packet.RotY;
        tf->Scale = ApplyStateScale(ResolveScale(packet.TemplateId, packet.ObjectType),
                                    packet.ObjectType,
                                    packet.State);

        auto* rc = entity->AddComponent<RenderComponent>();
        rc->SetModel(model);
        const XMFLOAT3 hoverColor = ResolveHoverColor(packet.TemplateId, packet.ObjectType);
        rc->SetHoverColor(hoverColor.x, hoverColor.y, hoverColor.z);
        rc->SetHoverAmount(ResolveHoverAmount(packet.ObjectType, packet.State));
        rc->SetCategory(ResolveRenderCategory(packet.TemplateId, packet.ObjectType));

        m_Scene->AddEntity(entity);

        WorldObjectRenderInstance instance;
        instance.EntityPtr = entity;
        instance.ModelPtr = model;
        instance.Position = packet.Position;
        instance.RotY = packet.RotY;
        instance.TemplateId = packet.TemplateId;
        instance.ObjectType = packet.ObjectType;
        instance.State = packet.State;
        instance.CurrentHealth = packet.CurrentHealth;
        instance.MaxHealth = packet.MaxHealth;
        m_Objects[packet.WorldObjectId] = instance;

        OutputDebugStringA(("[WorldObjectSystem] Spawn world object id=" +
            std::to_string(packet.WorldObjectId) + "\n").c_str());
    }

    void WorldObjectSystem::UpdateObject(const UpdatePacket& packet)
    {
        if (packet.WorldObjectId == 0)
            return;

        if (packet.State == WorldObjectStateRemoved)
        {
            Despawn(packet.WorldObjectId);
            return;
        }

        auto it = m_Objects.find(packet.WorldObjectId);
        if (it == m_Objects.end())
            return;

        it->second.State = packet.State;
        it->second.CurrentHealth = packet.CurrentHealth;
        ApplyTransform(it->second, packet.Position, packet.RotY);
        if (it->second.EntityPtr)
        {
            if (auto* tf = it->second.EntityPtr->GetComponent<TransformComponent>())
            {
                tf->Scale = ApplyStateScale(ResolveScale(it->second.TemplateId, it->second.ObjectType),
                                            it->second.ObjectType,
                                            it->second.State);
            }
            if (auto* rc = it->second.EntityPtr->GetComponent<RenderComponent>())
            {
                const XMFLOAT3 hoverColor = ResolveHoverColor(it->second.TemplateId, it->second.ObjectType);
                rc->SetHoverColor(hoverColor.x, hoverColor.y, hoverColor.z);
                rc->SetHoverAmount(ResolveHoverAmount(it->second.ObjectType, it->second.State));
            }
        }
    }

    void WorldObjectSystem::Despawn(uint32_t worldObjectId)
    {
        auto it = m_Objects.find(worldObjectId);
        if (it == m_Objects.end())
            return;

        if (m_Scene && it->second.EntityPtr)
            m_Scene->RemoveEntity(it->second.EntityPtr);
        delete it->second.ModelPtr;
        m_Objects.erase(it);
    }

    void WorldObjectSystem::Clear()
    {
        for (auto& [worldObjectId, instance] : m_Objects)
        {
            if (m_Scene && instance.EntityPtr)
                m_Scene->RemoveEntity(instance.EntityPtr);
            delete instance.ModelPtr;
        }
        m_Objects.clear();
    }

    bool WorldObjectSystem::TryGetObjectInfo(uint32_t worldObjectId, ObjectInfo& outInfo) const
    {
        auto it = m_Objects.find(worldObjectId);
        if (it == m_Objects.end())
            return false;

        outInfo.WorldObjectId = worldObjectId;
        outInfo.TemplateId = it->second.TemplateId;
        outInfo.ObjectType = it->second.ObjectType;
        outInfo.State = it->second.State;
        outInfo.CurrentHealth = it->second.CurrentHealth;
        outInfo.MaxHealth = it->second.MaxHealth;
        return true;
    }

    bool WorldObjectSystem::HitTestHarvestableScreen(float mouseX, float mouseY,
                                                     const XMMATRIX& viewProjection,
                                                     int viewportW, int viewportH,
                                                     uint32_t& outWorldObjectId) const
    {
        outWorldObjectId = 0;
        float best = FLT_MAX;

        for (const auto& [worldObjectId, instance] : m_Objects)
        {
            if (instance.ObjectType != WorldObjectTypeResource)
                continue;
            if (instance.State != WorldObjectStateActive ||
                instance.State == WorldObjectStateDepleted ||
                instance.State == WorldObjectStateRemoved)
            {
                continue;
            }

            const float hitHeight = ResolveHitHeight(instance.TemplateId);
            const XMVECTOR baseW = XMVectorSet(instance.Position.x, instance.Position.y, instance.Position.z, 1.0f);
            const XMVECTOR topW = XMVectorSet(instance.Position.x, instance.Position.y + hitHeight, instance.Position.z, 1.0f);
            const XMVECTOR baseClip = XMVector4Transform(baseW, viewProjection);
            const XMVECTOR topClip = XMVector4Transform(topW, viewProjection);
            const float bw = XMVectorGetW(baseClip);
            const float tw = XMVectorGetW(topClip);
            if (bw < 0.01f || tw < 0.01f)
                continue;

            const float sx = (XMVectorGetX(baseClip) / bw * 0.5f + 0.5f) * static_cast<float>(viewportW);
            const float syBase = (-XMVectorGetY(baseClip) / bw * 0.5f + 0.5f) * static_cast<float>(viewportH);
            const float syTop = (-XMVectorGetY(topClip) / tw * 0.5f + 0.5f) * static_cast<float>(viewportH);

            const float hitW = ResolveHitWidth(instance.TemplateId, instance.ObjectType);
            const float hitTop = syTop - 20.0f;
            const float hitBottom = syBase + 18.0f;
            const float hitLeft = sx - hitW * 0.5f;
            const float hitRight = sx + hitW * 0.5f;

            if (mouseX < hitLeft || mouseX > hitRight || mouseY < hitTop || mouseY > hitBottom)
                continue;

            const float dx = mouseX - sx;
            const float dy = mouseY - (hitTop + hitBottom) * 0.5f;
            const float d2 = dx * dx + dy * dy;
            if (d2 < best)
            {
                best = d2;
                outWorldObjectId = worldObjectId;
            }
        }

        return outWorldObjectId != 0;
    }

    bool WorldObjectSystem::HitTestRemovableScreen(float mouseX, float mouseY,
                                                   const XMMATRIX& viewProjection,
                                                   int viewportW, int viewportH,
                                                   uint32_t& outWorldObjectId) const
    {
        outWorldObjectId = 0;
        float best = FLT_MAX;

        for (const auto& [worldObjectId, instance] : m_Objects)
        {
            if (instance.ObjectType != WorldObjectTypePlacedBuilding &&
                instance.ObjectType != WorldObjectTypeContainer)
            {
                continue;
            }

            if (instance.State != WorldObjectStateActive ||
                instance.State == WorldObjectStateRemoved)
            {
                continue;
            }

            const float hitHeight = ResolveHitHeight(instance.TemplateId);
            const XMVECTOR baseW = XMVectorSet(instance.Position.x, instance.Position.y, instance.Position.z, 1.0f);
            const XMVECTOR topW = XMVectorSet(instance.Position.x, instance.Position.y + hitHeight, instance.Position.z, 1.0f);
            const XMVECTOR baseClip = XMVector4Transform(baseW, viewProjection);
            const XMVECTOR topClip = XMVector4Transform(topW, viewProjection);
            const float bw = XMVectorGetW(baseClip);
            const float tw = XMVectorGetW(topClip);
            if (bw < 0.01f || tw < 0.01f)
                continue;

            const float sx = (XMVectorGetX(baseClip) / bw * 0.5f + 0.5f) * static_cast<float>(viewportW);
            const float syBase = (-XMVectorGetY(baseClip) / bw * 0.5f + 0.5f) * static_cast<float>(viewportH);
            const float syTop = (-XMVectorGetY(topClip) / tw * 0.5f + 0.5f) * static_cast<float>(viewportH);

            const float hitW = ResolveHitWidth(instance.TemplateId, instance.ObjectType);
            const float hitTop = syTop - 16.0f;
            const float hitBottom = syBase + 18.0f;
            const float hitLeft = sx - hitW * 0.5f;
            const float hitRight = sx + hitW * 0.5f;

            if (mouseX < hitLeft || mouseX > hitRight || mouseY < hitTop || mouseY > hitBottom)
                continue;

            const float dx = mouseX - sx;
            const float dy = mouseY - (hitTop + hitBottom) * 0.5f;
            const float d2 = dx * dx + dy * dy;
            if (d2 < best)
            {
                best = d2;
                outWorldObjectId = worldObjectId;
            }
        }

        return outWorldObjectId != 0;
    }

    bool WorldObjectSystem::HitTestContainerScreen(float mouseX, float mouseY,
                                                   const XMMATRIX& viewProjection,
                                                   int viewportW, int viewportH,
                                                   uint32_t& outWorldObjectId) const
    {
        outWorldObjectId = 0;
        float best = FLT_MAX;

        for (const auto& [worldObjectId, instance] : m_Objects)
        {
            if (instance.ObjectType != WorldObjectTypeContainer)
                continue;

            if (instance.State != WorldObjectStateActive ||
                instance.State == WorldObjectStateRemoved)
            {
                continue;
            }

            const float hitHeight = ResolveHitHeight(instance.TemplateId);
            const XMVECTOR baseW = XMVectorSet(instance.Position.x, instance.Position.y, instance.Position.z, 1.0f);
            const XMVECTOR topW = XMVectorSet(instance.Position.x, instance.Position.y + hitHeight, instance.Position.z, 1.0f);
            const XMVECTOR baseClip = XMVector4Transform(baseW, viewProjection);
            const XMVECTOR topClip = XMVector4Transform(topW, viewProjection);
            const float bw = XMVectorGetW(baseClip);
            const float tw = XMVectorGetW(topClip);
            if (bw < 0.01f || tw < 0.01f)
                continue;

            const float sx = (XMVectorGetX(baseClip) / bw * 0.5f + 0.5f) * static_cast<float>(viewportW);
            const float syBase = (-XMVectorGetY(baseClip) / bw * 0.5f + 0.5f) * static_cast<float>(viewportH);
            const float syTop = (-XMVectorGetY(topClip) / tw * 0.5f + 0.5f) * static_cast<float>(viewportH);

            const float hitW = ResolveHitWidth(instance.TemplateId, instance.ObjectType);
            const float hitTop = syTop - 16.0f;
            const float hitBottom = syBase + 18.0f;
            const float hitLeft = sx - hitW * 0.5f;
            const float hitRight = sx + hitW * 0.5f;

            if (mouseX < hitLeft || mouseX > hitRight || mouseY < hitTop || mouseY > hitBottom)
                continue;

            const float dx = mouseX - sx;
            const float dy = mouseY - (hitTop + hitBottom) * 0.5f;
            const float d2 = dx * dx + dy * dy;
            if (d2 < best)
            {
                best = d2;
                outWorldObjectId = worldObjectId;
            }
        }

        return outWorldObjectId != 0;
    }
}
