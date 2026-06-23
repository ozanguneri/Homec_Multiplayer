#pragma once
#include <d3d11.h>
#include "Homec/Renderer/Light.h" // CBSky

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    // Dedicated procedural sky subsystem. Owns its own VS/PS, the sky
    // constant buffer (slot b2) and a depth-disabled depth-stencil state.
    //
    // Render() draws a fullscreen triangle (no IA buffers needed) so the
    // caller must have already bound the back-buffer RTV+DSV. The default
    // depth-stencil state is restored before returning so subsequent opaque
    // draws keep their normal depth behavior.
    class HOMEC_RENDERER_API SkyRenderer
    {
    public:
        SkyRenderer() = default;
        ~SkyRenderer();

        bool Initialize(ID3D11Device* device);
        void Shutdown();

        void Render(ID3D11DeviceContext* ctx, const CBSky& skyData);

    private:
        ID3D11VertexShader*      m_VS         = nullptr;
        ID3D11PixelShader*       m_PS         = nullptr;
        ID3D11Buffer*            m_CB         = nullptr;
        ID3D11DepthStencilState* m_DepthState = nullptr;
    };
}
