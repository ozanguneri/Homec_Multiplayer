#pragma once
#include <d3d11.h>
#include <DirectXMath.h>
#include "WaterShaderParams.h"

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    class LakeComponent;

    // Reflection/refraction RTT cozunurluk kalite seviyesi.
    // Backbuffer'a gore downscale faktorunu belirler:
    //   Low    = 1/4  (perf-oncelikli — dusuk uclu donanim)
    //   Medium = 1/2  (default — Knight Online tarzi distorted water'da
    //                  full-res ile gorsel fark neredeyse yok, ~4x perf)
    //   High   = 1/1  (full-res — ekran goruntusu / showcase / yuksek uc)
    enum class WaterRTTQuality
    {
        Low,
        Medium,
        High
    };

    // Quality enum -> downscale factor donusumu. WaterRenderer ve
    // host renderer ayni mantigi paylassin diye tek yerde tanimli.
    inline int DownscaleFromWaterRTTQuality(WaterRTTQuality q)
    {
        switch (q)
        {
            case WaterRTTQuality::Low:    return 4;
            case WaterRTTQuality::Medium: return 2;
            case WaterRTTQuality::High:   return 1;
        }
        return 2; // emniyet
    }

    // Dedicated water rendering subsystem. Owns its own pipeline state:
    // VS/PS, sampler, blend state, depth-stencil state, rasterizer state,
    // procedural water-normal map, and the WaterParams constant buffer.
    //
    // It is decoupled from terrain or any specific scene class — call
    // RenderLake() once per LakeComponent per frame after the opaque
    // pass. Supports any number of lake instances in the same scene.
    class HOMEC_RENDERER_API WaterRenderer
    {
    public:
        WaterRenderer() = default;
        ~WaterRenderer();

        bool Initialize(ID3D11Device* device);
        void Shutdown();

        // Rastertek tut. 31: reflection ve refraction render-to-texture
        // hedeflerini olustur/yeniden olustur. Backbuffer ile ayni cozunurluk
        // kullanilir; pencere yeniden boyutlanirsa host yeniden cagirir.
        // Initialize'dan SONRA, swapchain hazir olunca cagrilmali.
        bool InitializeRTTs(ID3D11Device* device, int width, int height);

        // Pencere resize handler'i. Eski reflection/refraction RTT'lerini
        // (Tex2D + RTV + SRV + paylasilan DSV) release eder ve verilen yeni
        // boyutta tekrar olusturur. width/height 0 veya negatifse 1'e clamp
        // edilir; hicbir DX kaynagi sizdirilmaz. Backbuffer'a dokunulmaz —
        // host swapchain ResizeBuffers'i kendi yapmali.
        bool OnResize(ID3D11Device* device, int newWidth, int newHeight);

        // Reflection / refraction pass'leri. Begin* sirasinda RTV+DSV+viewport
        // ilgili RTT'ye bagli kalir; End* sirasinda kontrol caller'a birakilir
        // (caller backbuffer'i geri set etmek zorunda).
        void BeginReflectionPass(ID3D11DeviceContext* ctx);
        void EndReflectionPass  (ID3D11DeviceContext* ctx);
        void BeginRefractionPass(ID3D11DeviceContext* ctx);
        void EndRefractionPass  (ID3D11DeviceContext* ctx);

        ID3D11ShaderResourceView* GetReflectionSRV() const { return m_ReflectionSRV; }
        ID3D11ShaderResourceView* GetRefractionSRV() const { return m_RefractionSRV; }
        bool HasRTTs() const { return m_ReflectionSRV && m_RefractionSRV; }

        // Renders a single lake. Caller must have already bound the
        // back-buffer RTV+DSV. Internally enables alpha blending, keeps
        // depth-test ON (so terrain occludes underwater pixels) and
        // depth-write OFF (so transparents behind don't z-fight).
        // After the call all overridden pipeline state is left unbound;
        // re-bind your scene's default VS/PS/IL afterward.
        void RenderLake(ID3D11DeviceContext* ctx,
                        const LakeComponent& lake,
                        const DirectX::XMMATRIX& view,
                        const DirectX::XMMATRIX& proj,
                        const DirectX::XMFLOAT3& cameraPos,
                        float timeSeconds,
                        ID3D11ShaderResourceView* waterMaskSRV = nullptr);

    private:
        bool CreateShaders(ID3D11Device* device);
        bool CreateStates(ID3D11Device* device);
        bool CreateNormalMap(ID3D11Device* device);
        void ReleaseRTTs();

        ID3D11VertexShader*       m_VS         = nullptr;
        ID3D11PixelShader*        m_PS         = nullptr;
        ID3D11Buffer*             m_CB         = nullptr;
        ID3D11SamplerState*       m_Sampler    = nullptr;
        ID3D11BlendState*         m_Blend      = nullptr;
        ID3D11DepthStencilState*  m_DepthState = nullptr;
        ID3D11RasterizerState*    m_RS         = nullptr;
        ID3D11ShaderResourceView* m_NormalSRV  = nullptr;
        ID3D11ShaderResourceView* m_DefaultWaterMaskSRV = nullptr;

        // --- Reflection / Refraction RTT'leri (Rastertek tut. 31) ---
        int                       m_RTTWidth  = 0;
        int                       m_RTTHeight = 0;
        ID3D11Texture2D*          m_ReflectionTex  = nullptr;
        ID3D11RenderTargetView*   m_ReflectionRTV  = nullptr;
        ID3D11ShaderResourceView* m_ReflectionSRV  = nullptr;
        ID3D11Texture2D*          m_RefractionTex  = nullptr;
        ID3D11RenderTargetView*   m_RefractionRTV  = nullptr;
        ID3D11ShaderResourceView* m_RefractionSRV  = nullptr;
        // Tek bir DSV iki pass icin paylasilir (uretilen depth atilabilir).
        ID3D11Texture2D*          m_RTTDepthTex    = nullptr;
        ID3D11DepthStencilView*   m_RTTDSV         = nullptr;
    };
}
