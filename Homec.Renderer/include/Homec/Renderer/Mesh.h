#pragma once
#include <d3d11.h>
#include <DirectXMath.h>   // ✅ DirectX türleri için eklendi
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    struct Vertex
    {
        DirectX::XMFLOAT3 Position;
        DirectX::XMFLOAT3 Normal;      // ← YENİ: Aydınlatma için
        DirectX::XMFLOAT4 Color;
        DirectX::XMFLOAT2 TexCoord;
    };

    struct SkinnedVertex
    {
        DirectX::XMFLOAT3 Position;
        DirectX::XMFLOAT3 Normal;
        DirectX::XMFLOAT4 Color;
        DirectX::XMFLOAT2 TexCoord;
        int                BoneIDs[4];
        float              BoneWeights[4];
    };

    class HOMEC_RENDERER_API Mesh
    {
    public:
        Mesh() = default;
        bool InitializeCube(ID3D11Device* device);
        void Draw(ID3D11DeviceContext* context) const;

    private:
        ComPtr<ID3D11Buffer> m_VertexBuffer;
        ComPtr<ID3D11Buffer> m_IndexBuffer;
        UINT m_IndexCount = 0;
    };
}
