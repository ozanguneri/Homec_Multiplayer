#include "Homec/Engine/ModularCharacterComponent.h"
#include "Homec/Renderer/Model.h"
#include "Homec/Renderer/DX11Renderer.h"

#include <vector>

using namespace Homec::Engine;
using namespace Homec::Renderer;

namespace
{
    int SlotIndex(EquipmentSlot slot)
    {
        const int idx = static_cast<int>(slot);
        return (idx >= 0 && idx < EQUIP_SLOT_COUNT) ? idx : -1;
    }

    std::vector<std::string> BasePartKeywordsForSlot(EquipmentSlot slot)
    {
        switch (slot)
        {
        case EquipmentSlot::Head:
            return { "hunter.head", ".head", "head" };
        case EquipmentSlot::Chest:
            return { "hunter.body", ".body", "body", "chest", "torso" };
        case EquipmentSlot::Legs:
            return { "hunter.pads", ".pads", "pads", "legs" };
        case EquipmentSlot::Hands:
            return { "hunter.gauntlets", ".gauntlets", "gauntlets", "hands", "gloves" };
        case EquipmentSlot::Feet:
            return { "hunter.boots", ".boots", "boots", "feet" };
        default:
            return {};
        }
    }
}

ModularCharacterComponent::~ModularCharacterComponent()
{
    if (m_OwnsBaseModel)
        delete m_BaseModel;
    m_BaseModel = nullptr;
    m_OwnsBaseModel = false;

    for (auto& m : m_SlotModels)
    {
        delete m;
        m = nullptr;
    }
}

void ModularCharacterComponent::SetBaseModel(Model* baseModel)
{
    if (m_OwnsBaseModel && m_BaseModel != baseModel)
        delete m_BaseModel;
    m_BaseModel = baseModel;
    m_OwnsBaseModel = true;
    UpdateBasePartVisibility();
}

void ModularCharacterComponent::SetBaseModelReference(Model* baseModel)
{
    if (m_OwnsBaseModel && m_BaseModel != baseModel)
        delete m_BaseModel;

    m_BaseModel = baseModel;
    m_OwnsBaseModel = false;
    UpdateBasePartVisibility();
}

void ModularCharacterComponent::SetSlotModel(EquipmentSlot slot, Model* model)
{
    const int idx = SlotIndex(slot);
    if (idx < 0) return;

    delete m_SlotModels[idx];
    m_SlotModels[idx] = model;
    ApplyActiveClip(m_SlotModels[idx]);
    UpdateBasePartVisibility();
}

void ModularCharacterComponent::ClearSlot(EquipmentSlot slot)
{
    const int idx = SlotIndex(slot);
    if (idx < 0) return;

    delete m_SlotModels[idx];
    m_SlotModels[idx] = nullptr;
    UpdateBasePartVisibility();
}

Model* ModularCharacterComponent::GetSlotModel(EquipmentSlot slot) const
{
    const int idx = SlotIndex(slot);
    if (idx < 0) return nullptr;
    return m_SlotModels[idx];
}

void ModularCharacterComponent::SetAnimationSources(const std::string& idleClipPath,
                                                    const std::string& forwardClipPath,
                                                    const std::string& backwardClipPath)
{
    m_IdleClipPath = idleClipPath;
    m_ForwardClipPath = forwardClipPath;
    m_BackwardClipPath = backwardClipPath;

    if (m_BaseModel && m_OwnsBaseModel)
    {
        LoadConfiguredAnimations(m_BaseModel);
        ApplyActiveClip(m_BaseModel);
    }

    for (auto* m : m_SlotModels)
    {
        if (!m) continue;
        LoadConfiguredAnimations(m);
        ApplyActiveClip(m);
    }
}

void ModularCharacterComponent::SetMovementState(MovementState state)
{
    if (m_State == state)
        return;

    m_State = state;

    if (m_BaseModel && m_OwnsBaseModel)
        ApplyActiveClip(m_BaseModel);

    for (auto* m : m_SlotModels)
    {
        if (m)
            ApplyActiveClip(m);
    }
}

bool ModularCharacterComponent::LoadSlotModel(EquipmentSlot slot, const std::string& filepath, ID3D11Device* device)
{
    if (!IsVisibleCharacterSlot(slot))
        return false;

    if (filepath.empty())
    {
        ClearSlot(slot);
        return true;
    }

    auto* model = new Model();
    if (!model->LoadFromFile(filepath, device))
    {
        delete model;
        OutputDebugStringA(("[ModularCharacter] Slot model yuklenemedi: " + filepath + "\n").c_str());
        return false;
    }

    LoadConfiguredAnimations(model);
    SetSlotModel(slot, model);
    return true;
}

void ModularCharacterComponent::UpdateAnimation(float deltaTime, ID3D11DeviceContext* context)
{
    if (m_BaseModel && m_OwnsBaseModel)
        m_BaseModel->UpdateAnimation(deltaTime, context);

    for (auto* m : m_SlotModels)
    {
        if (m)
            m->UpdateAnimation(deltaTime, context);
    }
}

void ModularCharacterComponent::AdvanceAnimation(ID3D11DeviceContext* context)
{
    UpdateAnimation(m_DeltaTime, context);
}

void ModularCharacterComponent::DrawAll(DX11Renderer& renderer,
                                        const DirectX::XMMATRIX& world,
                                        const DirectX::XMMATRIX& view,
                                        const DirectX::XMMATRIX& proj)
{
    if (m_BaseModel && m_OwnsBaseModel)
        renderer.DrawModel(*m_BaseModel, world, view, proj);

    for (auto* m : m_SlotModels)
    {
        if (m)
            renderer.DrawModel(*m, world, view, proj);
    }
}

void ModularCharacterComponent::DrawShadowAll(DX11Renderer& renderer,
                                              const DirectX::XMMATRIX& world,
                                              const DirectX::XMMATRIX& lightVP)
{
    if (m_BaseModel && m_OwnsBaseModel)
        renderer.DrawModelShadow(*m_BaseModel, world, lightVP);

    for (auto* m : m_SlotModels)
    {
        if (m)
            renderer.DrawModelShadow(*m, world, lightVP);
    }
}

void ModularCharacterComponent::ApplyAppearance(const CharacterAppearance& appearance,
                                                 ID3D11Device* device)
{
    for (int i = 0; i < EQUIP_SLOT_COUNT; i++)
    {
        const auto& meshFile = appearance.slotMeshes[i];
        if (meshFile.empty())
        {
            ClearSlot(static_cast<EquipmentSlot>(i));
            continue;
        }

        LoadSlotModel(static_cast<EquipmentSlot>(i), meshFile, device);
    }
}

void ModularCharacterComponent::LoadConfiguredAnimations(Model* model) const
{
    if (!model)
        return;

    if (!m_IdleClipPath.empty())
        model->LoadAnimFromFile(m_IdleClipPath, "idle");
    if (!m_ForwardClipPath.empty())
        model->LoadAnimFromFile(m_ForwardClipPath, "run");
    if (!m_BackwardClipPath.empty())
        model->LoadAnimFromFile(m_BackwardClipPath, "backward");
}

void ModularCharacterComponent::UpdateBasePartVisibility()
{
    if (!m_BaseModel)
        return;

    const EquipmentSlot slots[] = {
        EquipmentSlot::Head,
        EquipmentSlot::Chest,
        EquipmentSlot::Legs,
        EquipmentSlot::Hands,
        EquipmentSlot::Feet
    };

    for (EquipmentSlot slot : slots)
    {
        const int idx = SlotIndex(slot);
        if (idx < 0)
            continue;

        const bool hasOverride = m_SlotModels[idx] != nullptr;
        const auto keywords = BasePartKeywordsForSlot(slot);
        if (!keywords.empty())
            m_BaseModel->SetSubMeshesVisibleByKeywords(keywords, !hasOverride);
    }
}

void ModularCharacterComponent::ApplyActiveClip(Model* model) const
{
    if (!model)
        return;

    const char* desired = "idle";
    if (m_State == MovementState::Forward)
        desired = "run";
    else if (m_State == MovementState::Backward)
        desired = "backward";

    if (model->HasClip(desired))
        model->SetActiveClip(desired);
    else if (m_State != MovementState::Idle && model->HasClip("run"))
        model->SetActiveClip("run");
    else if (model->HasClip("idle"))
        model->SetActiveClip("idle");
    else if (model->HasClip("default"))
        model->SetActiveClip("default");
}
