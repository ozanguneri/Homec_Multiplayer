#pragma once

#include <d3d11.h>
#include <DirectXMath.h>
#include <vector>

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    enum class WeaponEffectKind : int
    {
        Fire = 0,
        Ice = 1,
        Electric = 2,
        TestFlame = 3
    };

    struct WeaponEffectRenderInstance
    {
        DirectX::XMFLOAT3 Base{};
        DirectX::XMFLOAT3 Tip{};
        DirectX::XMFLOAT3 EffectUp{};
        DirectX::XMFLOAT3 EffectForward{};
        DirectX::XMFLOAT3 EffectSide{};
        WeaponEffectKind EffectKind = WeaponEffectKind::Fire;
        DirectX::XMFLOAT4 ColorHot = { 1.000f, 0.925f, 0.106f, 0.98f };
        DirectX::XMFLOAT4 ColorMid = { 0.831f, 0.349f, 0.075f, 0.92f };
        DirectX::XMFLOAT4 ColorSmokeDark = { 0.310f, 0.094f, 0.067f, 0.64f };
        float CoreWidth = 0.036f;
        float OuterWidth = 0.420f;
        float FlameHeight = 1.180f;
        float FlameAlpha = 0.960f;
        float Intensity = 7.20f;
        float FlameLength = 1.05f;
        float CoreWidthScale = 1.00f;
        float OuterWidthScale = 1.00f;
        float CoreBrightness = 3.90f;
        float OuterBrightness = 3.55f;
        float OuterLift = 0.14f;
        float TipLift = 0.34f;
        float NoiseStrength = 0.30f;
        float NoiseScrollSpeed1 = 0.92f;
        float NoiseScrollSpeed2 = 2.70f;
    };

    class HOMEC_RENDERER_API WeaponEffectRenderer
    {
    public:
        WeaponEffectRenderer() = default;
        ~WeaponEffectRenderer();

        bool Initialize(ID3D11Device* device);
        void Shutdown();

        void Render(ID3D11DeviceContext* context,
                    const std::vector<WeaponEffectRenderInstance>& instances,
                    const DirectX::XMMATRIX& view,
                    const DirectX::XMMATRIX& proj,
                    const DirectX::XMFLOAT3& cameraPos,
                    float timeSeconds);

    private:
        bool CreateShaders(ID3D11Device* device);
        bool CreateStates(ID3D11Device* device);
        bool CreateTextures(ID3D11Device* device);

        ID3D11VertexShader* m_VS = nullptr;
        ID3D11PixelShader* m_PS = nullptr;
        ID3D11InputLayout* m_InputLayout = nullptr;
        ID3D11Buffer* m_VertexBuffer = nullptr;
        ID3D11Buffer* m_ConstantBuffer = nullptr;
        ID3D11SamplerState* m_Sampler = nullptr;
        ID3D11BlendState* m_AdditiveBlend = nullptr;
        ID3D11BlendState* m_BodyBlend = nullptr;
        ID3D11DepthStencilState* m_DepthState = nullptr;
        ID3D11RasterizerState* m_RasterizerState = nullptr;
        ID3D11ShaderResourceView* m_FireSRV = nullptr;
        ID3D11ShaderResourceView* m_NoiseSRV = nullptr;
        ID3D11ShaderResourceView* m_AlphaSRV = nullptr;
    };
}
