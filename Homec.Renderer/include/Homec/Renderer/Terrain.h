#pragma once
#include <d3d11.h>
#include <DirectXMath.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include "Mesh.h"

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    class HOMEC_RENDERER_API Terrain
    {
    public:
        Terrain() = default;

        // Heightmap PNG'den arazi mesh'i oluştur
        // heightScale : beyaz pikselin max yüksekliği
        // worldScale  : grid hücresi başına dünya birimi
        bool LoadFromHeightmap(const std::wstring& filepath,
                               ID3D11Device* device,
                               float heightScale = 10.0f,
                               float worldScale = 1.0f);

        void Draw(ID3D11DeviceContext* context) const;

        int   GetWidth()  const { return m_Width; }
        int   GetHeight() const { return m_Height; }
        float GetWorldScale() const { return m_WorldScale; }
        float GetHeightAt(int x, int z) const;

        // Dunya koordinatlarindan (worldX, worldZ) arazinin yuksekligini dondur
        float GetHeightAtWorld(float worldX, float worldZ) const;

        // Dunya koordinatlarindan (worldX, worldZ) arazinin normalini dondur
        DirectX::XMFLOAT3 GetNormalAtWorld(float worldX, float worldZ) const;

        // Walkmask: 8-bit grayscale PNG aligned with the heightmap. 0 = blocked
        // (water or too-steep), 255 = walkable. Returns false if file cannot be read.
        bool LoadWalkMask(const std::wstring& filepath);
        bool LoadWaterMask(const std::wstring& filepath, ID3D11Device* device);
        bool LoadDigMask(const std::wstring& filepath);
        bool LoadResourceMap(const std::wstring& filepath);

        // True if the terrain has no walkmask, or the sampled pixel is non-zero.
        bool IsWalkableAtWorld(float worldX, float worldZ) const;
        bool IsDiggableAtWorld(float worldX, float worldZ, unsigned char* outBudget = nullptr) const;

        struct ResourceSample
        {
            unsigned char ClaySand = 0;
            unsigned char SoilRoots = 0;
            unsigned char StoneOre = 0;
        };
        ResourceSample SampleResourceAtWorld(float worldX, float worldZ) const;

        bool  HasWalkMask()    const { return !m_WalkMask.empty(); }
        bool  HasWaterMask()   const { return m_WaterMaskSRV != nullptr; }
        bool  HasDigMask()     const { return !m_DigMask.empty(); }
        bool  HasResourceMap() const { return !m_ResourceMap.empty(); }
        float GetWaterLevel()  const { return m_WaterLevel; }
        float GetMaxSlopeDeg() const { return m_MaxSlopeDeg; }
        ID3D11ShaderResourceView* GetWaterMaskSRV() const { return m_WaterMaskSRV.Get(); }

        void  SetWaterLevel(float v)  { m_WaterLevel = v; }
        void  SetMaxSlopeDeg(float v) { m_MaxSlopeDeg = v; }

        // ---- Live splat painting (admin /gamemode 1 paint tool) ----
        // Splat layout mirrors TerrainEditor: multiple RGBA8 textures, one
        // weight channel per layer. We currently expose 8 layers as two RGBA
        // textures so the in-game admin paint tool can keep more decal
        // patterns alive at once without repainting older strokes.
        enum class BrushShape { Circle, Square, Diamond, Ellipse, Trapezoid };
        static constexpr int kSplatChannelsPerTexture = 4;
        static constexpr int kSplatTextures = 2;
        static constexpr int kSplatLayers = kSplatChannelsPerTexture * kSplatTextures;

        // Lazily allocates the splat textures (W*H*kSplatLayers bytes, all zero)
        // on first call.
        void EnsureSplat(ID3D11Device* device);

        // Paint into 'layer' (0..kSplatLayers-1) at terrain pixel (px, py) with
        // the given shape mask. When 'spray' is true the binary stochastic dot
        // pattern from TerrainEditor is used; otherwise a solid additive splat.
        // 'seed' controls the per-stroke randomness so successive presses look
        // different. Marks a dirty rect; call UploadSplatDirty() to push.
        void PaintSplat(int px, int py, int radius, int layer,
                        BrushShape shape, float strength, bool spray, int seed);

        // Push pending dirty rect to the GPU texture. Cheap if nothing dirty.
        void UploadSplatDirty(ID3D11DeviceContext* context);

        ID3D11ShaderResourceView* GetSplatSRV(int textureIndex) const
        {
            if (textureIndex < 0 || textureIndex >= kSplatTextures) return nullptr;
            return m_SplatSRV[textureIndex].Get();
        }
        bool HasSplat() const { return !m_SplatData.empty(); }

        // ---- Per-layer ground textures (sampled by PS, weighted by splat) ----
        // Engine pushes the user-selected pattern SRV here for the matching
        // splat channel so painted areas immediately show the actual pattern.
        // Caller retains ownership of the SRV (no AddRef).
        void SetLayerTexture(int layer, ID3D11ShaderResourceView* srv)
        {
            if (layer >= 0 && layer < kSplatLayers) m_LayerSRVs[layer] = srv;
        }
        void SetLayerTextureTile(int layer, float worldUnitsPerRepeat)
        {
            if (layer >= 0 && layer < kSplatLayers)
                m_LayerTexTiles[layer] = (worldUnitsPerRepeat > 0.5f) ? worldUnitsPerRepeat : 21.0f;
        }
        bool LoadLayerTexture(int layer, const std::wstring& filepath,
                              ID3D11Device* device, ID3D11DeviceContext* context);
        ID3D11ShaderResourceView* GetLayerSRV(int layer) const
        {
            if (layer < 0 || layer >= kSplatLayers) return nullptr;
            return m_LayerSRVs[layer];
        }
        float GetLayerTextureTile(int layer) const
        {
            if (layer < 0 || layer >= kSplatLayers) return 21.0f;
            return m_LayerTexTiles[layer];
        }
        bool HasAnyLayerTexture() const
        {
            for (int i = 0; i < kSplatLayers; i++) if (m_LayerSRVs[i]) return true;
            return false;
        }

        // ---- Persistence helpers for splat painting ----
        // Engine-side filename associated with each layer (e.g. "stone_path.png").
        // Used so SaveDecals/LoadDecals can re-bind the same SRV after a map reload.
        void SetLayerTextureName(int layer, const std::string& name)
        {
            if (layer >= 0 && layer < kSplatLayers) m_LayerTexNames[layer] = name;
        }
        const std::string& GetLayerTextureName(int layer) const
        {
            static const std::string empty;
            if (layer < 0 || layer >= kSplatLayers) return empty;
            return m_LayerTexNames[layer];
        }

        // Raw splat bytes (W*H*kSplatLayers). Empty when nothing has been painted.
        const std::vector<unsigned char>& GetSplatData() const { return m_SplatData; }

        // Replace splat contents from saved data and (re)create the GPU texture.
        // Width/height must match the terrain dimensions.
        void LoadSplat(int width, int height, const unsigned char* data,
                       ID3D11Device* device);

    private:
        void CalculateNormals(std::vector<Vertex>& vertices,
                              const std::vector<UINT>& indices);
        bool WorldToMaskPixel(float worldX, float worldZ,
                              int maskW, int maskH,
                              int& outX, int& outZ) const;

        Microsoft::WRL::ComPtr<ID3D11Buffer> m_VertexBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_IndexBuffer;
        UINT m_IndexCount = 0;

        int m_Width  = 0;
        int m_Height = 0;
        float m_HeightScale = 10.0f;
        float m_WorldScale  = 1.0f;
        std::vector<float> m_HeightData;

        // MMO-style walkability authored in the terrain editor.
        std::vector<unsigned char> m_WalkMask;
        int   m_WalkW = 0;
        int   m_WalkH = 0;
        std::vector<unsigned char> m_DigMask;
        int   m_DigW = 0;
        int   m_DigH = 0;
        std::vector<unsigned char> m_ResourceMap; // 24bpp BGR: B clay/sand, G soil/roots, R stone/ore.
        int   m_ResourceW = 0;
        int   m_ResourceH = 0;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_WaterMaskSRV;
        // Sentinel: water disabled. Set explicitly via SetWaterLevel() when map.json has "waterLevel".
        float m_WaterLevel  = -1.0e9f;
        float m_MaxSlopeDeg = 45.0f;

        // Splat (live painting). One byte per layer per pixel.
        std::vector<unsigned char> m_SplatData;
        Microsoft::WRL::ComPtr<ID3D11Texture2D>          m_SplatTex[kSplatTextures];
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_SplatSRV[kSplatTextures];
        int  m_SplatDirtyL = 0, m_SplatDirtyT = 0, m_SplatDirtyR = 0, m_SplatDirtyB = 0;
        bool m_SplatHasDirty = false;

        // Owned layer textures loaded from map.json, plus non-owning SRV slots
        // that can still be overridden by editor/admin tooling.
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_OwnedLayerSRVs[kSplatLayers];
        ID3D11ShaderResourceView* m_LayerSRVs[kSplatLayers] = {};
        float m_LayerTexTiles[kSplatLayers] = { 21.0f, 21.0f, 21.0f, 21.0f, 21.0f, 21.0f, 21.0f, 21.0f };

        // Per-layer texture filenames (set by engine; used for save/load).
        std::string m_LayerTexNames[kSplatLayers];
    };
}
