#pragma once

#include "Component.h"
#include "CharacterData.h"
#include <d3d11.h>
#include <DirectXMath.h>
#include <array>
#include <cstdint>
#include <string>

namespace Homec::Renderer { class Model; class DX11Renderer; }

namespace Homec::Engine
{
    // Manages a modular character with swappable mesh slots.
    // All meshes are expected to bind to the same shared skeleton (Mixamo rig).
    // The base body model holds the skeleton + default mesh.
    // Each equipment slot can override its mesh independently.
    class ModularCharacterComponent : public Component
    {
    public:
        enum class MovementState : uint8_t
        {
            Idle,
            Forward,
            Backward
        };

        ModularCharacterComponent() = default;
        ~ModularCharacterComponent() override;

        void Update(float deltaTime) override { m_DeltaTime = deltaTime; }

        // Set the base body model that owns the skeleton
        void SetBaseModel(Homec::Renderer::Model* baseModel);
        // Reference the RenderComponent base model for body-part visibility.
        // Ownership stays with the animator/render component.
        void SetBaseModelReference(Homec::Renderer::Model* baseModel);
        Homec::Renderer::Model* GetBaseModel() const { return m_BaseModel; }

        // Equip a model to a specific slot (takes ownership)
        void SetSlotModel(EquipmentSlot slot, Homec::Renderer::Model* model);

        // Remove equipment from a slot
        void ClearSlot(EquipmentSlot slot);

        // Get the model for a given slot (nullptr if empty)
        Homec::Renderer::Model* GetSlotModel(EquipmentSlot slot) const;

        // Animation clips are loaded into each equipped skinned clothing part.
        void SetAnimationSources(const std::string& idleClipPath,
                                 const std::string& forwardClipPath,
                                 const std::string& backwardClipPath);
        void SetMovementState(MovementState state);

        bool LoadSlotModel(EquipmentSlot slot, const std::string& filepath, ID3D11Device* device);

        // Update all animated models
        void UpdateAnimation(float deltaTime, ID3D11DeviceContext* context);
        void AdvanceAnimation(ID3D11DeviceContext* context);

        // Draw all slot models (caller must set transforms/matrices first)
        void DrawAll(Homec::Renderer::DX11Renderer& renderer,
                     const DirectX::XMMATRIX& world,
                     const DirectX::XMMATRIX& view,
                     const DirectX::XMMATRIX& proj);
        void DrawShadowAll(Homec::Renderer::DX11Renderer& renderer,
                           const DirectX::XMMATRIX& world,
                           const DirectX::XMMATRIX& lightVP);

        // Apply a full appearance set (loads models from file paths)
        void ApplyAppearance(const CharacterAppearance& appearance,
                             ID3D11Device* device);

    private:
        void LoadConfiguredAnimations(Homec::Renderer::Model* model) const;
        void ApplyActiveClip(Homec::Renderer::Model* model) const;
        void UpdateBasePartVisibility();

        Homec::Renderer::Model* m_BaseModel = nullptr;
        bool m_OwnsBaseModel = false;
        std::array<Homec::Renderer::Model*, EQUIP_SLOT_COUNT> m_SlotModels = {};
        std::string m_IdleClipPath;
        std::string m_ForwardClipPath;
        std::string m_BackwardClipPath;
        MovementState m_State = MovementState::Idle;
        float m_DeltaTime = 0.0f;
    };
}
