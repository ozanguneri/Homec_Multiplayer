#pragma once

#include "Homec/Renderer/WeaponEffectRenderer.h"
#include "Homec/Renderer/Model.h"

#include <DirectXMath.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <string>

namespace Homec::Animation::Rendering
{
    class WeaponEffectPreview
    {
    public:
        struct SwordVertex
        {
            DirectX::XMFLOAT3 Position;
            DirectX::XMFLOAT3 Normal;
            DirectX::XMFLOAT4 Color;
            DirectX::XMFLOAT2 TexCoord;
        };

        struct CBSword
        {
            DirectX::XMFLOAT4X4 ViewProj;
        };

        bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context);
        void Shutdown();
        void DrawWindow(float deltaSeconds);
        bool IsVisible() const;
        void SetVisible(bool visible);

    private:
        bool EnsurePreviewTarget(int width, int height);
        bool EnsureSwordPipeline();
        bool EnsureSwordModel();
        void RenderPreview(int width, int height);
        void RenderPreviewAtYaw(int width, int height, float cameraYawDegrees);
        bool ExportWeaponEffectPngSet();
        bool SavePreviewTargetPng(const std::wstring& path) const;
        DirectX::XMMATRIX BuildSwordWorld(const DirectX::XMFLOAT3& offset, int effectKind) const;
        bool ResolveSwordFxSegment(const DirectX::XMMATRIX& swordWorld,
                                   DirectX::XMFLOAT3& outBase,
                                   DirectX::XMFLOAT3& outTip) const;
        void DescribeTestFlameSource();
        void DrawSword(const DirectX::XMMATRIX& viewProj);
        void DrawSwordModel(const DirectX::XMMATRIX& viewProj, const DirectX::XMFLOAT3& offset, int effectKind);

        ID3D11Device* m_device = nullptr;
        ID3D11DeviceContext* m_context = nullptr;

        Homec::Renderer::WeaponEffectRenderer m_effectRenderer;
        bool m_effectRendererReady = false;

        Microsoft::WRL::ComPtr<ID3D11Texture2D> m_colorTexture;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> m_depthTexture;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_renderTargetView;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_shaderResourceView;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilView> m_depthStencilView;

        Microsoft::WRL::ComPtr<ID3D11VertexShader> m_swordVS;
        Microsoft::WRL::ComPtr<ID3D11PixelShader> m_swordPS;
        Microsoft::WRL::ComPtr<ID3D11InputLayout> m_swordInputLayout;
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_swordVertexBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_swordConstantBuffer;
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_swordRasterizerState;

        Homec::Renderer::Model m_swordModel;
        bool m_swordModelLoaded = false;
        std::string m_swordModelStatus;
        std::string m_testFlameSourceStatus;
        std::string m_exportStatus;

        int m_targetWidth = 0;
        int m_targetHeight = 0;
        float m_timeSeconds = 0.0f;

        float m_outerWidth = 0.42f;
        float m_flameHeight = 1.18f;
        float m_intensity = 7.20f;
        float m_flameAlpha = 0.96f;
        float m_cameraYawDegrees = 0.0f;
        bool m_orbitCamera = true;
        bool m_showAllEffects = true;
        int m_effectKind = 3;
        bool m_showWindow = true;
    };
}
