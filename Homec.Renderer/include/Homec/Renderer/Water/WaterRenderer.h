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
                        float timeSeconds);

    private:
        bool CreateShaders(ID3D11Device* device);
        bool CreateStates(ID3D11Device* device);
        bool CreateNormalMap(ID3D11Device* device);

        ID3D11VertexShader*       m_VS         = nullptr;
        ID3D11PixelShader*        m_PS         = nullptr;
        ID3D11Buffer*             m_CB         = nullptr;
        ID3D11SamplerState*       m_Sampler    = nullptr;
        ID3D11BlendState*         m_Blend      = nullptr;
        ID3D11DepthStencilState*  m_DepthState = nullptr;
        ID3D11RasterizerState*    m_RS         = nullptr;
        ID3D11ShaderResourceView* m_NormalSRV  = nullptr;
    };
}
