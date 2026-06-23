#pragma once
#include <d3d11.h>
#include <DirectXMath.h>
#include <wrl/client.h>
#include <string>
#include <vector>

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    class Terrain;

    // Cim bolge tanimi — oyun ici editor ile yerlestirilir
    struct HOMEC_RENDERER_API GrassZone
    {
        DirectX::XMFLOAT3 Center = { 0, 0, 0 };
        float Radius = 15.0f;
    };

    class HOMEC_RENDERER_API GrassRenderer
    {
    public:
        GrassRenderer() = default;
        ~GrassRenderer() = default;

        // colormapPath  : yesil alanlari tespit etmek icin colormap
        // grassTexPath  : cim texture'u (JPG/PNG)
        // terrain       : yukseklik bilgisi
        // spacing       : kac piksel araliginla cim yerlestirilecek (kucuk = yogun)
        // grassScale    : cim modeli olcek carpani
        // modelPath     : OBJ cim modeli (bos ise dahili cross-billboard kullanilir)
        bool Initialize(ID3D11Device* device,
                        ID3D11DeviceContext* context,
                        const std::wstring& colormapPath,
                        const std::wstring& grassTexPath,
                        const Terrain* terrain,
                        int spacing = 4,
                        float grassScale = 0.004f,
                        const std::string& modelPath = "");

        void Draw(ID3D11DeviceContext* context,
                  const DirectX::XMMATRIX& world,
                  const DirectX::XMMATRIX& view,
                  const DirectX::XMMATRIX& proj,
                  ID3D11Buffer* lightBuffer);

        int GetInstanceCount() const { return (int)m_InstanceCount; }

        // ===== Zone-based cim yerlestirme =====
        void AddZone(const DirectX::XMFLOAT3& center, float radius);
        void RemoveNearestZone(const DirectX::XMFLOAT3& pos);
        void ClearZones();
        const std::vector<GrassZone>& GetZones() const { return m_Zones; }
        void SetZones(const std::vector<GrassZone>& zones) { m_Zones = zones; }
        bool RebuildFromZones(ID3D11Device* device);

    private:
        struct GrassVertex
        {
            DirectX::XMFLOAT3 Position;
            DirectX::XMFLOAT2 TexCoord;
        };

        struct GrassInstance
        {
            DirectX::XMFLOAT3 Position;
            float Rotation;
        };

        struct alignas(16) CBGrass
        {
            DirectX::XMFLOAT4X4 ViewProj;
            DirectX::XMFLOAT4X4 World;
            DirectX::XMFLOAT4   GrassParams; // x=scale, y=0, z=0, w=0
        };

        bool CreatePipeline(ID3D11Device* device);
        bool LoadGrassModel(ID3D11Device* device, const std::string& modelPath);
        bool CreateFallbackQuad(ID3D11Device* device);
        bool GenerateInstances(ID3D11Device* device,
                               const std::wstring& colormapPath,
                               const Terrain* terrain,
                               int spacing);

        Microsoft::WRL::ComPtr<ID3D11VertexShader>        m_VS;
        Microsoft::WRL::ComPtr<ID3D11PixelShader>         m_PS;
        Microsoft::WRL::ComPtr<ID3D11InputLayout>         m_InputLayout;
        Microsoft::WRL::ComPtr<ID3D11Buffer>              m_VertexBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer>              m_IndexBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer>              m_InstanceBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer>              m_ConstantBuffer;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>  m_GrassTexture;
        Microsoft::WRL::ComPtr<ID3D11SamplerState>        m_Sampler;
        Microsoft::WRL::ComPtr<ID3D11RasterizerState>     m_NoCullRS;

        UINT  m_IndexCount    = 0;
        UINT  m_InstanceCount = 0;
        float m_GrassScale    = 0.004f;

        // Zone verileri ve rebuild icin saklanan referanslar
        std::vector<GrassZone> m_Zones;
        const Terrain* m_Terrain = nullptr;
        ID3D11Device*  m_Device  = nullptr;
        int            m_Spacing = 5;
    };
}
