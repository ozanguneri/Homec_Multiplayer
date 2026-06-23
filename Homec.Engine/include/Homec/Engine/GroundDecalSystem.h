#pragma once

#include <d3d11.h>
#include <DirectXMath.h>
#include <string>
#include <vector>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer { class Terrain; }

namespace Homec::Engine
{
    struct GroundTexture
    {
        std::string name;      // e.g. "stone_path.png"
        std::string path;      // full filesystem path
        ID3D11ShaderResourceView* srv = nullptr;
    };

    struct DecalPlacement
    {
        DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
        float size = 2.0f;
        float rotation = 0.0f;
        int   textureIndex = 0;   // index into GroundDecalSystem::m_Textures
    };

    class HOMEC_ENGINE_API GroundDecalSystem
    {
    public:
        GroundDecalSystem();
        ~GroundDecalSystem();

        // Initialize GPU resources (shaders, vertex buffer, blend state)
        bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context);

        // Scan Textures/Ground and Textures/FloorTiles for decal/splat textures
        void ScanAndLoadTextures(const std::string& assetsPath, ID3D11Device* device);

        // Release all GPU resources
        void Shutdown();

        // --- Placement ---
        void AddDecal(const DecalPlacement& decal);
        void RemoveDecal(int index);
        int  GetDecalCount() const { return (int)m_Decals.size(); }
        const DecalPlacement& GetDecal(int index) const { return m_Decals[index]; }

        // --- Texture list ---
        int GetTextureCount() const { return (int)m_Textures.size(); }
        const GroundTexture& GetTexture(int index) const { return m_Textures[index]; }

        // --- Save / Load ---
        void SaveToJson(const std::string& mapDir) const;
        void LoadFromJson(const std::string& mapDir, const std::string& assetsPath, ID3D11Device* device);

        // --- Rendering ---
        void Render(const DirectX::XMMATRIX& view,
                    const DirectX::XMMATRIX& proj,
                    const Homec::Renderer::Terrain* terrain = nullptr,
                    const DirectX::XMFLOAT3& terrainOffset = { 0.0f, 0.0f, 0.0f });

        void RenderEditorPaintDisks(const std::vector<DirectX::XMFLOAT4>& disks,
                                    const DirectX::XMMATRIX& view,
                                    const DirectX::XMMATRIX& proj,
                                    const Homec::Renderer::Terrain* terrain,
                                    const DirectX::XMFLOAT3& terrainOffset,
                                    const DirectX::XMFLOAT4& color);

    private:
        void CreatePipeline(ID3D11Device* device);
        void ReleaseTextures();

        ID3D11Device*             m_Device  = nullptr;
        ID3D11DeviceContext*      m_Context = nullptr;

        // Decal rendering pipeline
        ID3D11VertexShader*       m_DecalVS        = nullptr;
        ID3D11PixelShader*        m_DecalPS        = nullptr;
        ID3D11PixelShader*        m_SolidPaintPS   = nullptr;
        ID3D11InputLayout*        m_DecalLayout     = nullptr;
        ID3D11Buffer*             m_DecalVB         = nullptr;
        ID3D11Buffer*             m_DecalCB         = nullptr;
        ID3D11Buffer*             m_PaintCB         = nullptr;
        ID3D11BlendState*         m_AlphaBlendState = nullptr;
        ID3D11DepthStencilState*  m_DecalDepthState = nullptr;
        ID3D11SamplerState*       m_DecalSampler    = nullptr;
        ID3D11RasterizerState*    m_NoCullRS        = nullptr;

        std::vector<GroundTexture>  m_Textures;
        std::vector<DecalPlacement> m_Decals;
    };
}
