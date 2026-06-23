#include "Homec/Engine/LootBoxSystem.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/RenderComponent.h"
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
    LootBoxSystem::~LootBoxSystem()
    {
        Clear();
    }

    void LootBoxSystem::SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene)
    {
        m_Renderer = renderer;
        m_Scene = scene;
    }

    std::string LootBoxSystem::ResolveModelPath(const std::string& resourceId) const
    {
        if (!m_Renderer)
            return {};

        const std::filesystem::path assets = std::filesystem::path(m_Renderer->GetAssetsPath());
        if (resourceId == "monster_box")
            return (assets / "Objects" / "loot" / "monster_box.fbx").string();

        std::filesystem::path candidate(resourceId);
        if (candidate.is_relative())
            candidate = assets / candidate;
        return candidate.string();
    }

    void LootBoxSystem::Spawn(uint32_t entityId,
                              const XMFLOAT3& position,
                              const std::string& resourceId,
                              uint32_t remainingLifetimeMs)
    {
        if (!m_Renderer || !m_Scene || entityId == 0)
            return;

        Despawn(entityId);

        const std::string modelPath = ResolveModelPath(resourceId);
        auto* model = new Homec::Renderer::Model();
        if (!model->LoadFromFile(modelPath, m_Renderer->GetDevice(), true))
        {
            OutputDebugStringA(("[LootBoxSystem] Model yuklenemedi: " + modelPath + "\n").c_str());
            delete model;
            return;
        }

        auto* entity = new Entity("LootBox_" + std::to_string(entityId), "LootBox");
        auto* tf = entity->AddComponent<TransformComponent>();
        tf->Position = position;
        tf->Scale = { 1.0f, 1.0f, 1.0f };

        auto* rc = entity->AddComponent<RenderComponent>();
        rc->SetModel(model);
        rc->SetHoverColor(0.95f, 0.76f, 0.25f);

        m_Scene->AddEntity(entity);

        LootBoxRenderInstance inst;
        inst.EntityPtr = entity;
        inst.ModelPtr = model;
        inst.Position = position;
        inst.RemainingLifetimeMs = remainingLifetimeMs;
        m_Boxes[entityId] = inst;

        OutputDebugStringA(("[LootBoxSystem] Spawn loot box id=" + std::to_string(entityId) + "\n").c_str());
    }

    void LootBoxSystem::Despawn(uint32_t entityId)
    {
        auto it = m_Boxes.find(entityId);
        if (it == m_Boxes.end())
            return;

        if (m_Scene && it->second.EntityPtr)
            m_Scene->RemoveEntity(it->second.EntityPtr);
        delete it->second.ModelPtr;
        m_Boxes.erase(it);
    }

    void LootBoxSystem::Clear()
    {
        for (auto& [entityId, inst] : m_Boxes)
        {
            if (m_Scene && inst.EntityPtr)
                m_Scene->RemoveEntity(inst.EntityPtr);
            delete inst.ModelPtr;
        }
        m_Boxes.clear();
    }

    void LootBoxSystem::Update(float deltaTime)
    {
        const uint32_t elapsed = static_cast<uint32_t>((std::max)(0.0f, deltaTime) * 1000.0f);
        for (auto& [entityId, inst] : m_Boxes)
        {
            inst.RemainingLifetimeMs = inst.RemainingLifetimeMs > elapsed
                ? inst.RemainingLifetimeMs - elapsed
                : 0;
        }
    }

    bool LootBoxSystem::HitTestScreen(float mouseX, float mouseY,
                                      const XMMATRIX& viewProjection,
                                      int viewportW, int viewportH,
                                      uint32_t& outEntityId) const
    {
        outEntityId = 0;
        float best = FLT_MAX;

        for (const auto& [entityId, inst] : m_Boxes)
        {
            const XMVECTOR baseW = XMVectorSet(inst.Position.x, inst.Position.y, inst.Position.z, 1.0f);
            const XMVECTOR topW = XMVectorSet(inst.Position.x, inst.Position.y + 1.2f, inst.Position.z, 1.0f);
            const XMVECTOR baseClip = XMVector4Transform(baseW, viewProjection);
            const XMVECTOR topClip = XMVector4Transform(topW, viewProjection);
            const float bw = XMVectorGetW(baseClip);
            const float tw = XMVectorGetW(topClip);
            if (bw < 0.01f || tw < 0.01f)
                continue;

            const float sx = (XMVectorGetX(baseClip) / bw * 0.5f + 0.5f) * static_cast<float>(viewportW);
            const float syBase = (-XMVectorGetY(baseClip) / bw * 0.5f + 0.5f) * static_cast<float>(viewportH);
            const float syTop = (-XMVectorGetY(topClip) / tw * 0.5f + 0.5f) * static_cast<float>(viewportH);

            const float hitW = 96.0f;
            const float hitTop = syTop - 18.0f;
            const float hitBottom = syBase + 14.0f;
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
                outEntityId = entityId;
            }
        }

        return outEntityId != 0;
    }
}
