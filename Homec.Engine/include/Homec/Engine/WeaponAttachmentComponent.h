#pragma once

#include "Component.h"
#include <DirectXMath.h>
#include <string>

struct ID3D11Device;

namespace Homec::Renderer
{
    class DX11Renderer;
    class Model;
}

namespace Homec::Engine
{
    class WeaponAttachmentComponent : public Component
    {
    public:
        struct DebugInfo
        {
            bool DebugDrawEnabled = true;
            bool HasCharacterHand = false;
            bool HasCharacterSocket = false;
            bool HasCharacterAttach = false;
            bool HasWeaponGrip = false;
            bool HasWeaponSocket = false;
            bool HasWeaponFxBase = false;
            bool HasWeaponFxTip = false;

            std::string CharacterHandNodeName;
            std::string CharacterSocketNodeName;
            std::string CharacterAttachNodeName;
            std::string WeaponGripNodeName;
            std::string WeaponSocketNodeName;
            std::string WeaponFxBaseNodeName;
            std::string WeaponFxTipNodeName;

            DirectX::XMFLOAT4X4 CharacterHandWorld{};
            DirectX::XMFLOAT4X4 CharacterSocketWorld{};
            DirectX::XMFLOAT4X4 CharacterAttachWorld{};
            DirectX::XMFLOAT4X4 WeaponGripLocal{};
            DirectX::XMFLOAT4X4 WeaponGripWorld{};
            DirectX::XMFLOAT4X4 WeaponSocketWorld{};
            DirectX::XMFLOAT4X4 WeaponFxBaseWorld{};
            DirectX::XMFLOAT4X4 WeaponFxTipWorld{};
            DirectX::XMFLOAT4X4 FinalWeaponWorld{};
            float AlignmentError = 0.0f;
        };

        WeaponAttachmentComponent() = default;
        ~WeaponAttachmentComponent() override;

        DirectX::XMFLOAT3 WeaponAttachOffsetPosition = { 0.0f, 0.0f, 0.0f };
        // x: blade lateral aim, y: blade axial twist, z: hand grip angle
        DirectX::XMFLOAT3 WeaponAttachOffsetRotationEuler = { -10.0f, -50.0f, -75.0f }; // degrees
        DirectX::XMFLOAT3 WeaponAttachOffsetScale = { 0.65f, 0.65f, 0.65f };

        bool LoadWeaponModel(const std::string& filepath, ID3D11Device* device);
        void ClearWeaponModel();

        bool HasWeaponModel() const { return m_WeaponModel != nullptr; }
        const std::string& GetWeaponPath() const { return m_WeaponPath; }
        bool GetDebugInfo(DebugInfo& outInfo) const;
        bool IsDebugDrawEnabled() const { return m_DebugDrawEnabled; }
        void SetDebugDrawEnabled(bool enabled) { m_DebugDrawEnabled = enabled; }

        bool BuildWeaponWorldMatrix(DirectX::XMMATRIX& outWorld) const;
        void Draw(Homec::Renderer::DX11Renderer& renderer,
                  const DirectX::XMMATRIX& view,
                  const DirectX::XMMATRIX& proj) const;
        void DrawShadow(Homec::Renderer::DX11Renderer& renderer,
                        const DirectX::XMMATRIX& lightVP) const;

    private:
        std::string m_WeaponPath;
        Homec::Renderer::Model* m_WeaponModel = nullptr;
        bool m_DebugDrawEnabled = true;
        mutable bool m_HasLoggedAlignmentMismatch = false;
        mutable std::string m_LastAlignmentMismatchSignature;
    };
}
