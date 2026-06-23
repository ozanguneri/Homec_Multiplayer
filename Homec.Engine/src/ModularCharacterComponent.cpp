#include "Homec/Engine/ModularCharacterComponent.h"
#include "Homec/Renderer/Model.h"
#include "Homec/Renderer/DX11Renderer.h"

using namespace Homec::Engine;
using namespace Homec::Renderer;

ModularCharacterComponent::~ModularCharacterComponent()
{
    delete m_BaseModel;
    m_BaseModel = nullptr;

    for (auto& m : m_SlotModels)
    {
        delete m;
        m = nullptr;
    }
}

void ModularCharacterComponent::SetBaseModel(Model* baseModel)
{
    delete m_BaseModel;
    m_BaseModel = baseModel;
}

void ModularCharacterComponent::SetSlotModel(EquipmentSlot slot, Model* model)
{
    int idx = static_cast<int>(slot);
    if (idx < 0 || idx >= EQUIP_SLOT_COUNT) return;

    delete m_SlotModels[idx];
    m_SlotModels[idx] = model;
}

void ModularCharacterComponent::ClearSlot(EquipmentSlot slot)
{
    int idx = static_cast<int>(slot);
    if (idx < 0 || idx >= EQUIP_SLOT_COUNT) return;

    delete m_SlotModels[idx];
    m_SlotModels[idx] = nullptr;
}

Model* ModularCharacterComponent::GetSlotModel(EquipmentSlot slot) const
{
    int idx = static_cast<int>(slot);
    if (idx < 0 || idx >= EQUIP_SLOT_COUNT) return nullptr;
    return m_SlotModels[idx];
}

void ModularCharacterComponent::UpdateAnimation(float deltaTime, ID3D11DeviceContext* context)
{
    if (m_BaseModel)
        m_BaseModel->UpdateAnimation(deltaTime, context);

    for (auto* m : m_SlotModels)
    {
        if (m)
            m->UpdateAnimation(deltaTime, context);
    }
}

void ModularCharacterComponent::DrawAll(DX11Renderer& renderer,
                                        const DirectX::XMMATRIX& world,
                                        const DirectX::XMMATRIX& view,
                                        const DirectX::XMMATRIX& proj)
{
    if (m_BaseModel)
        renderer.DrawModel(*m_BaseModel, world, view, proj);

    for (auto* m : m_SlotModels)
    {
        if (m)
            renderer.DrawModel(*m, world, view, proj);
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

        auto* model = new Model();
        if (model->LoadFromFile(meshFile, device))
        {
            SetSlotModel(static_cast<EquipmentSlot>(i), model);
        }
        else
        {
            delete model;
            OutputDebugStringA(("[ModularCharacter] Slot model yuklenemedi: " + meshFile + "\n").c_str());
        }
    }
}
