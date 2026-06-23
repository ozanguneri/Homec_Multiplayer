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
#include "Homec/Renderer/WeaponEffectRenderer.h"
#include "Homec/Renderer/Water/WaterRenderer.h"
#include "Homec/Renderer/Water/LakeComponent.h"
#include "Homec/Renderer/Sky/SkyRenderer.h"
#include "Homec/Renderer/UI/UIRenderer.h"
#include "Homec/Renderer/FogSettings.h"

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

        void DrawModelInstanced(Model& model,
            const DirectX::XMFLOAT4X4* worlds,
            unsigned int instanceCount,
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

        void DrawWeaponEffects(const std::vector<WeaponEffectRenderInstance>& instances,
                              const DirectX::XMMATRIX& view,
                              const DirectX::XMMATRIX& proj,
                              const DirectX::XMFLOAT3& cameraPos,
                              float timeSeconds);

        // Call once per frame before entity draw loop to set shared pipeline state.
        // Eliminates redundant state-setting inside DrawMesh/DrawModel/DrawTerrain.
        void PrepareScene();

        // --- Shadow Pass ---
        void BeginShadowPass();
        void EndShadowPass();
        void DrawMeshShadow(const Mesh& mesh, const DirectX::XMMATRIX& world, const DirectX::XMMATRIX& lightVP);
        void DrawModelShadow(Model& model, const DirectX::XMMATRIX& world, const DirectX::XMMATRIX& lightVP);
        void DrawModelShadowInstanced(Model& model,
            const DirectX::XMFLOAT4X4* worlds,
            unsigned int instanceCount,
            const DirectX::XMMATRIX& lightVP);
        void DrawTerrainShadow(const Terrain& terrain, const DirectX::XMMATRIX& world, const DirectX::XMMATRIX& lightVP);

        // --- Direct2D UI Overlay ---
        void BeginUI();
        void EndUI();
        void DrawTextUI(const std::wstring& text, float x, float y,
            float fontSize, float r, float g, float b, float a = 1.0f);
        void DrawTextMSDFUI(const std::wstring& text,
            float x, float y, float scale,
            const MSDFTextStyle& style = MSDFTextStyle{},
            MSDFTextAlignment alignment = MSDFTextAlignment::Left);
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
        bool LoadMSDFFontUI(const std::string& fontId,
                            const std::wstring& metricsPath,
                            const std::wstring& atlasPath = L"");
        bool SetActiveMSDFFontUI(const std::string& fontId);
        bool HasActiveMSDFFontUI() const;
        const MSDFFont* GetActiveMSDFFontUI() const;
        std::wstring GetAssetsPath() const;
        ID2D1RenderTarget* GetD2DRenderTarget() const { return m_UI.GetD2DRenderTarget(); }

        void Shutdown();

        // Pencere resize handler'i. Host (window message loop / ImGui dock /
        // engine layer) WM_SIZE benzeri event aldiginda buradan cagirir.
        // ILK COMMIT NOT'U: backbuffer (m_RenderTargetView + m_DepthStencilView)
        // ve swapchain ResizeBuffers henuz host tarafindan ele alinmiyor;
        // o is ayri bir commit. Bu fonksiyon yalnizca su reflection/refraction
        // RTT kaynaklarini yeni cozunurluge gore yeniden olusturur — boylece
        // pencere boyutu degistiginde su yansimasi stretch olmaz.
        void OnWindowResize(int newWidth, int newHeight);

        void SetVSync(bool enabled) { m_VSync = enabled; }
        bool GetVSync() const { return m_VSync; }

        // Soft FPS cap, enforced by the host main loop (not the GPU/Present).
        // <= 0 disables the limiter (uncapped). Default 60 keeps boþ sahnelerde
        // GPU'yu %95+'tan ve coil whine'dan uzak tutar.
        void SetMaxFPS(int fps) { m_MaxFPS = fps; }
        int  GetMaxFPS() const { return m_MaxFPS; }

        // Per-draw override: skip shadow receiving for the current entity
        void SetNoShadowReceive(bool v) { m_NoShadowReceive = v; }

        // Per-draw hover highlight (Fresnel rim + brightness boost)
        void SetHoverParams(float hoverAmount, float r, float g, float b, float totalTime);
        void ClearHoverParams();

        // ============================================
        //  Rastertek tut. 31 — reflection / refraction su
        // ============================================
        // Tum sahne shader'lari b2'deki ClipPlane CB'sini paylasir.
        // enabled=false oldugunda VS clipDistance=1 yaziyor, hicbir sey
        // kirpilmiyor — yani normal pass davranisi degismiyor.
        void SetClipPlane(const DirectX::XMFLOAT4& plane, bool enabled);

        // Scene su pass'larinda (reflection / refraction RTT render'i)
        // RenderComponent::Draw bu flag set'liyse DrawWater'i atlar; aksi
        // halde RTT'ye su cizmeye baslar (sonsuz dongu / read-write hazard).
        void SetSkipWaterDraw(bool v);
        bool GetSkipWaterDraw() const { return m_SkipWaterDraw; }

        // Scene::Render her frame ana pass'tan onceki adimda set eder;
        // DrawWater bu matrisi lake CB'sinin ReflectionViewProj alanina yazar.
        void SetReflectionViewMatrix(const DirectX::XMMATRIX& m);
        void ClearReflectionViewMatrix();

        // Backbuffer + viewport'u ana hedefe geri dondur (RTT pass sonrasi).
        void SetBackBufferRenderTarget();

        // Reflection / refraction pass'larini tetikleyen yardimcilar.
        void BeginReflectionPass();
        void EndReflectionPass();
        void BeginRefractionPass();
        void EndRefractionPass();

        WaterRenderer& GetWaterRenderer() { return m_WaterRenderer; }

        // Reflection/refraction RTT'leri icin kalite seviyesi.
        // - Default Medium (downscale=2): Rastertek tarzi distorted su
        //   yansimasinda full-res ile gorsel fark cok az, perf ~4x daha iyi.
        // - Set runtime'da yapilirsa RTT'ler otomatik yeniden olusturulur
        //   (m_Width/m_Height + yeni downscale ile).
        // - Ayni kalite tekrar set edilirse no-op (gereksiz GPU isi yok).
        void SetWaterRTTQuality(WaterRTTQuality q);
        WaterRTTQuality GetWaterRTTQuality() const { return m_WaterRTTQuality; }

        // Lake water tuning (Rastertek tut. 31 RefRefrParams). DrawWater
        // transient bir LakeComponent insa ediyor (cunku terrain'den geliyor),
        // dolayisiyla per-lake degil per-renderer tutuluyor; map.json'dan
        // yuklenir, editor'de tune-then-test ile ayarlanir.
        // Defaults eslesir WaterShaderParams::Defaults() ile.
        //   x = reflectRefractScale (UV bozma gucu, pratik 0.005..0.05)
        //   y = lerpFactor          (0=mirror, 0.6=Rastertek default, 1=refraction)
        void SetWaterRefRefrParams(float scale, float lerp);
        DirectX::XMFLOAT2 GetWaterRefRefrParams() const;

        // Ghost mode: transparent preview rendering (alpha blend + glow)
        void SetGhostMode(float alpha);
        void ClearGhostMode();

        // Per-entity fade alpha. DistanceVisibilityManager her entity icin set
        // eder; alpha = 1.0 -> no-op (full visible), alpha < 1.0 -> alpha blend
        // ile cizilir. GhostMode'dan farkli olarak yesil tint / hover glow
        // eklemez; sadece output alpha'yi carpar.
        // Draw'dan SONRA mutlaka ClearEntityFadeAlpha cagrilmali.
        void SetEntityFadeAlpha(float alpha);
        void ClearEntityFadeAlpha();

        // Global distance fog. SetLighting (Scene::RenderScene'in son adimi)
        // bu ayarlari light buffer'a yazar; Enabled=false iken FogParams 0
        // gonderilir ve PS shader'da fog factor zorla 0 olur.
        // Scene::SetFog* API'si hala calisir ancak SetFogSettings cagrildiktan
        // sonra renderer'inkiler son sozdur.
        void SetFogSettings(const FogSettings& s) { m_FogSettings = s; m_FogOverride = true; }
        const FogSettings& GetFogSettings() const { return m_FogSettings; }
        FogSettings& MutableFogSettings() { m_FogOverride = true; return m_FogSettings; }
        bool IsFogOverridden() const { return m_FogOverride; }

        ID3D11Device* GetDevice()  const { return m_Device; }
        ID3D11DeviceContext* GetContext() const { return m_Context; }
        ID3D11Buffer* GetLightBuffer() const { return m_LightBuffer; }

        // ---------------- Vegetation runtime overrides ----------------
        // Vegetation submesh'leri (Tree/Grass/SmallProp foliage) icin global
        // ayarlar. /veg console komutlari ile runtime'da degistirilebilir.
        //  - SetVegetationAlphaCutoff: < 0  -> per-submesh cutoff kullanilir
        //                              >= 0 -> tum vegetation cizimlerinde override
        //  - SetVegetationForceDoubleSided: nullopt benzeri overload yerine
        //    iki ayri call: Enable/Disable. Disabled iken submesh.DoubleSided
        //    kullanilir (default true foliage icin).
        void  SetVegetationAlphaCutoff(float cutoff);
        float GetVegetationAlphaCutoff() const { return m_VegAlphaCutoffOverride; }
        void  SetVegetationForceDoubleSided(int mode); // -1=auto, 0=force off, 1=force on
        int   GetVegetationForceDoubleSided() const { return m_VegForceDoubleSided; }

    private:
        bool EnsureInstanceBuffer(unsigned int instanceCount);
        ID3D11Device* m_Device = nullptr;
        ID3D11DeviceContext* m_Context = nullptr;
        IDXGISwapChain* m_SwapChain = nullptr;
        ID3D11RenderTargetView* m_RenderTargetView = nullptr;

        ID3D11VertexShader* m_VertexShader = nullptr;
        ID3D11PixelShader* m_PixelShader = nullptr;
        ID3D11InputLayout* m_InputLayout = nullptr;
        ID3D11VertexShader* m_InstancedVS = nullptr;
        ID3D11InputLayout* m_InstancedInputLayout = nullptr;
        ID3D11Buffer* m_InstanceBuffer = nullptr;
        unsigned int m_InstanceBufferCapacity = 0;
        ID3D11Buffer* m_ConstantBuffer = nullptr;
        ID3D11Buffer* m_LightBuffer = nullptr;

        ID3D11DepthStencilView* m_DepthStencilView = nullptr;

        ID3D11RasterizerState* m_NoCullRS = nullptr;
        ID3D11ShaderResourceView* m_TextureView = nullptr;
        ID3D11ShaderResourceView* m_WhiteFallback = nullptr;
        ID3D11ShaderResourceView* m_BlackFallback = nullptr;
        ID3D11SamplerState* m_SamplerState = nullptr;

        // --- Skinned pipeline (GPU skeletal animation) ---
        ID3D11VertexShader* m_SkinnedVS = nullptr;
        ID3D11InputLayout* m_SkinnedInputLayout = nullptr;
        ID3D11Buffer* m_BoneBuffer = nullptr;

        // --- Sky pipeline (delegated to dedicated subsystem) ---
        SkyRenderer m_SkyRenderer;

        // --- Water pipeline (delegated to dedicated subsystem) ---
        WaterRenderer             m_WaterRenderer;
        WeaponEffectRenderer       m_WeaponEffectRenderer;

        // --- Direct2D / DirectWrite / WIC overlay (delegated to dedicated subsystem) ---
        UIRenderer                m_UI;

        bool m_VSync = true;
        int  m_MaxFPS = 144;
        bool m_NoShadowReceive = false;

        FogSettings m_FogSettings{};
        bool        m_FogOverride = false; // true => SetLighting renderer settings'i Scene'inkilerin yerine yazar

        // --- Hover highlight (register b4) ---
        ID3D11Buffer* m_HoverBuffer = nullptr;

        // --- Clip plane buffer (register b2) — Rastertek tut. 31 refl/refr ---
        ID3D11Buffer* m_ClipPlaneBuffer = nullptr;

        // --- Rastertek su pass durum bilgisi (Scene set eder) ---
        bool          m_SkipWaterDraw     = false;
        bool          m_HasReflectionView = false;
        DirectX::XMMATRIX m_ReflectionView = DirectX::XMMatrixIdentity();

        // RTT kalite seviyesi (downscale = DownscaleFromWaterRTTQuality).
        // Default Medium = downscale 2 = half-res (bkz. SetWaterRTTQuality).
        WaterRTTQuality m_WaterRTTQuality = WaterRTTQuality::Medium;
        // Lake reflection/refraction tuning — bkz. SetWaterRefRefrParams.
        // Defaults WaterShaderParams::Defaults() ile birebir ayni.
        DirectX::XMFLOAT2 m_WaterRefRefrParams = { 0.01f, 0.6f };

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
        ID3D11VertexShader* m_InstancedShadowVS = nullptr;
        ID3D11InputLayout* m_InstancedShadowIL = nullptr;
        // Skinned variants (skeletal animation casts proper shadows)
        ID3D11VertexShader* m_SkinnedShadowVS = nullptr;
        ID3D11InputLayout* m_SkinnedShadowIL = nullptr;

        // Viewport dimensions (for restoring after shadow pass)
        int m_Width = 0;
        int m_Height = 0;

        // Vegetation runtime overrides (negative = use per-submesh values)
        float m_VegAlphaCutoffOverride = -1.0f;
        int   m_VegForceDoubleSided    = -1; // -1 auto, 0 off, 1 on
    };
}

