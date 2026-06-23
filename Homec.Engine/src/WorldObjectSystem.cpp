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
                return 3.0f;
            case 2:
                return 1.25f;
            case 3:
                return 1.1f;
            default:
                return 1.0f;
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

        if (templateId == 5 || objectType == WorldObjectTypeContainer)
            return (assets / "Objects" / "decorations" / "props" / "Chest_01.fbx").string();
        if (templateId == 4 || objectType == WorldObjectTypePlacedBuilding)
            return (assets / "Objects" / "buildings" / "utility" / "wooden_box_1.fbx").string();

        switch (templateId)
        {
        case 1:
            return (assets / "Objects" / "trees" / "Small_Broadleaf_Tree_01.fbx").string();
        case 2:
            return (assets / "Objects" / "rocks" / "Rock_001.fbx").string();
        case 3:
            return (assets / "Objects" / "bushes" / "BushSmall" / "BushSmall1.fbx").string();
        default:
            return (assets / "Objects" / "rocks" / "Rock_002.fbx").string();
        }
    }

    XMFLOAT3 WorldObjectSystem::ResolveScale(uint32_t templateId, uint8_t objectType) const
    {
        if (templateId == 4 || templateId == 5 ||
            objectType == WorldObjectTypePlacedBuilding ||
            objectType == WorldObjectTypeContainer)
        {
            return { WorldObjectDefaultScale, WorldObjectDefaultScale, WorldObjectDefaultScale };
        }

        switch (templateId)
        {
        case 1:
            return { WorldObjectDefaultScale, WorldObjectDefaultScale, WorldObjectDefaultScale };
        case 2:
            return { 0.03f, 0.03f, 0.03f };
        case 3:
            return { WorldObjectDefaultScale, WorldObjectDefaultScale, WorldObjectDefaultScale };
        default:
            return { WorldObjectDefaultScale, WorldObjectDefaultScale, WorldObjectDefaultScale };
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
        tf->Scale = ResolveScale(packet.TemplateId, packet.ObjectType);

        auto* rc = entity->AddComponent<RenderComponent>();
        rc->SetModel(model);
        rc->SetHoverColor(0.35f, 0.78f, 0.42f);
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

            const float hitW = (instance.TemplateId == 1) ? 120.0f : 86.0f;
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

            const float hitW = 92.0f;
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

            const float hitW = 92.0f;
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
