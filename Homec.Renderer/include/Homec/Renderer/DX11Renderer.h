#pragma once
#include <d3d11.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <string>
#include "Renderer.h"
#include "Homec/Renderer/Mesh.h"
#include "Homec/Renderer/Model.h"
#include "Homec/Renderer/Material.h"
#include "Homec/Renderer/Terrain.h"
#include "Homec/Renderer/Light.h"
#include "Homec/Renderer/Camera.h"
#include "Homec/Renderer/Water/WaterRenderer.h"
#include "Homec/Renderer/Water/LakeComponent.h"
#include "Homec/Renderer/Sky/SkyRenderer.h"
#include "Homec/Renderer/UI/UIRenderer.h"

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    class HOMEC_RENDERER_API DX11Renderer : public IRenderer
    {
    public:
        DX11Renderer();
        virtual ~DX11Renderer();

        bool Initialize(void* windowHandle, int width, int height) override;
        void BeginFrame(float r, float g, float b) override;
        void EndFrame() override;
        void DrawMesh(const Mesh& mesh,
            const DirectX::XMMATRIX& world,
            const DirectX::XMMATRIX& view,
            const DirectX::XMMATRIX& proj,
            Material* material = nullptr);

        void DrawModel(Model& model,
            const DirectX::XMMATRIX& world,
            const DirectX::XMMATRIX& view,
            const DirectX::XMMATRIX& proj,
            Material* material = nullptr,
            bool noCull = false);

        void DrawTerrain(const Terrain& terrain,
            const DirectX::XMMATRIX& world,
            const DirectX::XMMATRIX& view,
            const DirectX::XMMATRIX& proj,
            Material* material = nullptr);

        void SetLighting(const CBLighting& lightData);
        void DrawSky(const CBSky& skyData);

        // Translucent water plane at terrain.GetWaterLevel(), spanning terrain bounds.
        // Call after DrawTerrain so depth-test against terrain rejects underwater pixels
        // beneath the seabed. No-op if terrain has waterLevel <= -1e6f (sentinel "off").
        void DrawWater(const Terrain& terrain,
            const DirectX::XMMATRIX& world,
            const DirectX::XMMATRIX& view,
            const DirectX::XMMATRIX& proj);

        // Call once per frame before entity draw loop to set shared pipeline state.
        // Eliminates redundant state-setting inside DrawMesh/DrawModel/DrawTerrain.
        void PrepareScene();

        // --- Shadow Pass ---
        void BeginShadowPass();
        void EndShadowPass();
        void DrawMeshShadow(const Mesh& mesh, const DirectX::XMMATRIX& world, const DirectX::XMMATRIX& lightVP);
        void DrawModelShadow(Model& model, const DirectX::XMMATRIX& world, const DirectX::XMMATRIX& lightVP);
        void DrawTerrainShadow(const Terrain& terrain, const DirectX::XMMATRIX& world, const DirectX::XMMATRIX& lightVP);

        // --- Direct2D UI Overlay ---
        void BeginUI();
        void EndUI();
        void DrawTextUI(const std::wstring& text, float x, float y,
            float fontSize, float r, float g, float b, float a = 1.0f);
        void DrawRectUI(float x, float y, float w, float h,
            float r, float g, float b, float a = 1.0f);
        void DrawFilledRectUI(float x, float y, float w, float h,
            float r, float g, float b, float a = 1.0f);
        void DrawLineUI(float x1, float y1, float x2, float y2,
            float r, float g, float b, float a = 1.0f, float thickness = 2.0f);
        void DrawEllipseUI(float cx, float cy, float rx, float ry,
            float r, float g, float b, float a = 1.0f, float thickness = 2.0f);
        void DrawFilledEllipseUI(float cx, float cy, float rx, float ry,
            float r, float g, float b, float a = 1.0f);

        // --- Loading Screen Background ---
        bool LoadLoadingBackground(const std::wstring& filePath);
        bool UpdateLoadingBackgroundFromMemory(const BYTE* bgra, UINT width, UINT height, UINT stride);
        void DrawLoadingBackground(float x, float y, float w, float h, float opacity = 1.0f);
        void ClearLoadingBackground();
        bool HasLoadingBackground() const { return m_UI.HasLoadingBackground(); }

        // --- Generic UI Bitmap (caller owns the returned pointer, release with ->Release()) ---
        ID2D1Bitmap* LoadBitmapUI(const std::wstring& filePath);
        void DrawBitmapUI(ID2D1Bitmap* bitmap, float x, float y, float w, float h, float opacity = 1.0f);
        std::wstring GetAssetsPath() const;
        ID2D1RenderTarget* GetD2DRenderTarget() const { return m_UI.GetD2DRenderTarget(); }

        void Shutdown();

        void SetVSync(bool enabled) { m_VSync = enabled; }
        bool GetVSync() const { return m_VSync; }

        // Per-draw override: skip shadow receiving for the current entity
        void SetNoShadowReceive(bool v) { m_NoShadowReceive = v; }

        // Per-draw hover highlight (Fresnel rim + brightness boost)
        void SetHoverParams(float hoverAmount, float r, float g, float b, float totalTime);
        void ClearHoverParams();

        // Ghost mode: transparent preview rendering (alpha blend + glow)
        void SetGhostMode(float alpha);
        void ClearGhostMode();

        ID3D11Device* GetDevice()  const { return m_Device; }
        ID3D11DeviceContext* GetContext() const { return m_Context; }
        ID3D11Buffer* GetLightBuffer() const { return m_LightBuffer; }

    private:
        ID3D11Device* m_Device = nullptr;
        ID3D11DeviceContext* m_Context = nullptr;
        IDXGISwapChain* m_SwapChain = nullptr;
        ID3D11RenderTargetView* m_RenderTargetView = nullptr;

        ID3D11VertexShader* m_VertexShader = nullptr;
        ID3D11PixelShader* m_PixelShader = nullptr;
        ID3D11InputLayout* m_InputLayout = nullptr;
        ID3D11Buffer* m_ConstantBuffer = nullptr;
        ID3D11Buffer* m_LightBuffer = nullptr;

        ID3D11DepthStencilView* m_DepthStencilView = nullptr;

        ID3D11RasterizerState* m_NoCullRS = nullptr;
        ID3D11ShaderResourceView* m_TextureView = nullptr;
        ID3D11ShaderResourceView* m_WhiteFallback = nullptr;
        ID3D11SamplerState* m_SamplerState = nullptr;

        // --- Skinned pipeline (GPU skeletal animation) ---
        ID3D11VertexShader* m_SkinnedVS = nullptr;
        ID3D11InputLayout* m_SkinnedInputLayout = nullptr;
        ID3D11Buffer* m_BoneBuffer = nullptr;

        // --- Sky pipeline (delegated to dedicated subsystem) ---
        SkyRenderer m_SkyRenderer;

        // --- Water pipeline (delegated to dedicated subsystem) ---
        WaterRenderer             m_WaterRenderer;

        // --- Direct2D / DirectWrite / WIC overlay (delegated to dedicated subsystem) ---
        UIRenderer                m_UI;

        bool m_VSync = true;
        bool m_NoShadowReceive = false;

        // --- Hover highlight (register b4) ---
        ID3D11Buffer* m_HoverBuffer = nullptr;

        // --- Alpha blend state (ghost preview) ---
        ID3D11BlendState* m_AlphaBlendState = nullptr;

        // --- Shadow map ---
        static constexpr int SHADOW_MAP_SIZE = 2048;
        ID3D11Texture2D* m_ShadowMapTex = nullptr;
        ID3D11DepthStencilView* m_ShadowDSV = nullptr;
        ID3D11ShaderResourceView* m_ShadowSRV = nullptr;
        ID3D11SamplerState* m_ShadowSampler = nullptr;
        ID3D11VertexShader* m_ShadowVS = nullptr;
        ID3D11InputLayout* m_ShadowIL = nullptr;
        // Skinned variants (skeletal animation casts proper shadows)
        ID3D11VertexShader* m_SkinnedShadowVS = nullptr;
        ID3D11InputLayout* m_SkinnedShadowIL = nullptr;

        // Viewport dimensions (for restoring after shadow pass)
        int m_Width = 0;
        int m_Height = 0;
    };
}
