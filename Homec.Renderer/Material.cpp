#include "Homec/Renderer/Material.h"
#include "WICTextureLoader.h"

using namespace Homec::Renderer;

// Ortak yardimci: WIC ile texture yukle
static bool LoadWICTexture(const std::wstring& filepath,
                           ID3D11Device* device,
                           ID3D11DeviceContext* context,
                           Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& outSRV,
                           const char* debugLabel)
{
    HRESULT hr = DirectX::CreateWICTextureFromFile(
        device, context,
        filepath.c_str(),
        nullptr,
        outSRV.ReleaseAndGetAddressOf()
    );

    if (FAILED(hr))
    {
        OutputDebugStringA(("[Material] " + std::string(debugLabel) + " yuklenemedi!\n").c_str());
        return false;
    }

    OutputDebugStringA(("[Material] " + std::string(debugLabel) + " yuklendi.\n").c_str());
    return true;
}

bool Material::LoadTexture(const std::wstring& filepath,
                           ID3D11Device* device,
                           ID3D11DeviceContext* context)
{
    return LoadWICTexture(filepath, device, context, m_DiffuseTexture, "Diffuse");
}

bool Material::LoadRoughnessMap(const std::wstring& filepath,
                                ID3D11Device* device,
                                ID3D11DeviceContext* context)
{
    return LoadWICTexture(filepath, device, context, m_RoughnessTexture, "Roughness");
}

bool Material::LoadColormapTexture(const std::wstring& filepath,
                                   ID3D11Device* device,
                                   ID3D11DeviceContext* context)
{
    return LoadWICTexture(filepath, device, context, m_ColormapTexture, "Colormap");
}

bool Material::LoadSplatmap(const std::wstring& filepath,
                            ID3D11Device* device,
                            ID3D11DeviceContext* context)
{
    return LoadWICTexture(filepath, device, context, m_SplatmapTexture, "Splatmap");
}

bool Material::LoadDisplacementMap(const std::wstring& filepath,
                                    ID3D11Device* device,
                                    ID3D11DeviceContext* context)
{
    return LoadWICTexture(filepath, device, context, m_DisplacementTexture, "Displacement");
}

bool Material::LoadNormalMap(const std::wstring& filepath,
                              ID3D11Device* device,
                              ID3D11DeviceContext* context)
{
    return LoadWICTexture(filepath, device, context, m_NormalTexture, "NormalMap");
}
