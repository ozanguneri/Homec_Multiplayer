#pragma once
#include <d3d11.h>
#include <wrl/client.h>
#include <string>

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    // Per-material alpha handling for foliage / glass / opaque meshes.
    //  Opaque     : ignore alpha (default)
    //  AlphaClip  : sample alpha and discard pixel if alpha < cutoff (foliage / leaves)
    //  AlphaBlend : real translucency, requires sorting (water / glass — future use)
    enum class AlphaMode
    {
        Opaque = 0,
        AlphaClip = 1,
        AlphaBlend = 2,
    };

    class HOMEC_RENDERER_API Material
    {
    public:
        Material() = default;
        ~Material() = default;

        // Texture dosyasını yükle (PNG, JPG, BMP vs.)
        bool LoadTexture(const std::wstring& filepath,
                         ID3D11Device* device,
                         ID3D11DeviceContext* context);

        bool LoadRoughnessMap(const std::wstring& filepath,
                              ID3D11Device* device,
                              ID3D11DeviceContext* context);

        bool LoadColormapTexture(const std::wstring& filepath,
                                 ID3D11Device* device,
                                 ID3D11DeviceContext* context);

        bool LoadSplatmap(const std::wstring& filepath,
                          ID3D11Device* device,
                          ID3D11DeviceContext* context);

        bool LoadDisplacementMap(const std::wstring& filepath,
                                 ID3D11Device* device,
                                 ID3D11DeviceContext* context);

        bool LoadNormalMap(const std::wstring& filepath,
                           ID3D11Device* device,
                           ID3D11DeviceContext* context);

        ID3D11ShaderResourceView* GetTextureView()       const { return m_DiffuseTexture.Get(); }
        ID3D11ShaderResourceView* GetRoughnessView()     const { return m_RoughnessTexture.Get(); }
        ID3D11ShaderResourceView* GetColormapView()      const { return m_ColormapTexture.Get(); }
        ID3D11ShaderResourceView* GetSplatmapView()      const { return m_SplatmapTexture.Get(); }
        ID3D11ShaderResourceView* GetDisplacementView()  const { return m_DisplacementTexture.Get(); }
        ID3D11ShaderResourceView* GetNormalView()        const { return m_NormalTexture.Get(); }

        bool HasTexture()         const { return m_DiffuseTexture != nullptr; }
        bool HasRoughnessMap()    const { return m_RoughnessTexture != nullptr; }
        bool HasColormap()        const { return m_ColormapTexture != nullptr; }
        bool HasSplatmap()        const { return m_SplatmapTexture != nullptr; }
        bool HasDisplacementMap() const { return m_DisplacementTexture != nullptr; }
        bool HasNormalMap()       const { return m_NormalTexture != nullptr; }

    private:
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_DiffuseTexture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_RoughnessTexture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_ColormapTexture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_SplatmapTexture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_DisplacementTexture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_NormalTexture;
    };
}
