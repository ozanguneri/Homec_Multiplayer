#include "Homec/Renderer/Terrain.h"
#include "WICTextureLoader.h"
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#pragma comment(lib, "windowscodecs.lib")

// windows.h pulled in by upstream headers defines min/max macros which
// shred std::min/std::max. Undef them here so the splat code below builds.
#ifdef min
#  undef min
#endif
#ifdef max
#  undef max
#endif

using namespace DirectX;
using namespace Homec::Renderer;

// Heightmap PNG'yi gri tonlama olarak oku.
// 16-bit gri PNG'yi (TerrainEditor 'in export ettiği format) NATIVE olarak okur;
// 8-bit'e dusurmek 256 yukseklik seviyesi yaratiyor ve duzgun smoothstep tepeler
// oyun icinde "kat kat" / yatay bantli gorunuyor. 16-bit'te 65536 seviye var,
// gozle ayirt edilemeyecek kadar pürüzsüz.
static bool ReadHeightmapPixels(const std::wstring& filepath,
                                std::vector<float>& outData,
                                int& outWidth, int& outHeight)
{
    // WIC factory
    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
        CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return false;

    // Decoder
    IWICBitmapDecoder* decoder = nullptr;
    hr = factory->CreateDecoderFromFilename(filepath.c_str(), nullptr,
        GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) { factory->Release(); return false; }

    IWICBitmapFrameDecode* frame = nullptr;
    decoder->GetFrame(0, &frame);

    UINT w = 0, h = 0;
    frame->GetSize(&w, &h);
    outWidth  = static_cast<int>(w);
    outHeight = static_cast<int>(h);

    // PNG'nin native pikselformatini sor; 16bpp gri ise direkt 16bpp oku.
    WICPixelFormatGUID nativeFmt = {};
    frame->GetPixelFormat(&nativeFmt);
    bool wantsHigh =
        nativeFmt == GUID_WICPixelFormat16bppGray  ||
        nativeFmt == GUID_WICPixelFormat48bppRGB   ||
        nativeFmt == GUID_WICPixelFormat64bppRGBA;

    IWICFormatConverter* converter = nullptr;
    factory->CreateFormatConverter(&converter);
    GUID dstFmt = wantsHigh ? GUID_WICPixelFormat16bppGray : GUID_WICPixelFormat8bppGray;
    converter->Initialize(frame, dstFmt,
        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);

    outData.resize((size_t)w * h);
    if (wantsHigh)
    {
        std::vector<uint16_t> pixels((size_t)w * h);
        UINT stride = w * sizeof(uint16_t);
        converter->CopyPixels(nullptr, stride,
            static_cast<UINT>(pixels.size() * sizeof(uint16_t)),
            reinterpret_cast<BYTE*>(pixels.data()));
        const float inv = 1.0f / 65535.0f;
        for (UINT i = 0; i < w * h; ++i)
            outData[i] = pixels[i] * inv;
    }
    else
    {
        std::vector<BYTE> pixels((size_t)w * h);
        converter->CopyPixels(nullptr, w,
            static_cast<UINT>(pixels.size()), pixels.data());
        const float inv = 1.0f / 255.0f;
        for (UINT i = 0; i < w * h; ++i)
            outData[i] = pixels[i] * inv;
    }

    converter->Release();
    frame->Release();
    decoder->Release();
    factory->Release();
    return true;
}

bool Terrain::LoadFromHeightmap(const std::wstring& filepath,
                                 ID3D11Device* device,
                                 float heightScale,
                                 float worldScale)
{
    m_HeightScale = heightScale;
    m_WorldScale  = worldScale;

    if (!ReadHeightmapPixels(filepath, m_HeightData, m_Width, m_Height))
    {
        OutputDebugStringA("[Terrain] Heightmap okunamadi!\n");
        return false;
    }

    // Vertex'leri oluştur
    std::vector<Vertex> vertices;
    vertices.reserve(m_Width * m_Height);

    float halfW = (m_Width  - 1) * worldScale * 0.5f;
    float halfH = (m_Height - 1) * worldScale * 0.5f;

    for (int z = 0; z < m_Height; z++)
    {
        for (int x = 0; x < m_Width; x++)
        {
            float y = m_HeightData[z * m_Width + x] * heightScale;

            Vertex v{};
            v.Position = { x * worldScale - halfW, y, z * worldScale - halfH };
            v.Normal   = { 0, 1, 0 };
            v.Color    = { 1, 1, 1, 1 };
            // UV: 0-1 tile
            v.TexCoord = { static_cast<float>(x) / (m_Width - 1),
                           static_cast<float>(z) / (m_Height - 1) };

            vertices.push_back(v);
        }
    }

    // Index'leri oluştur (iki üçgen / quad)
    std::vector<UINT> indices;
    indices.reserve((m_Width - 1) * (m_Height - 1) * 6);

    for (int z = 0; z < m_Height - 1; z++)
    {
        for (int x = 0; x < m_Width - 1; x++)
        {
            UINT topLeft     = z * m_Width + x;
            UINT topRight    = topLeft + 1;
            UINT bottomLeft  = (z + 1) * m_Width + x;
            UINT bottomRight = bottomLeft + 1;

            // Üçgen 1
            indices.push_back(topLeft);
            indices.push_back(bottomLeft);
            indices.push_back(topRight);

            // Üçgen 2
            indices.push_back(topRight);
            indices.push_back(bottomLeft);
            indices.push_back(bottomRight);
        }
    }

    m_IndexCount = static_cast<UINT>(indices.size());

    // Normal hesapla
    CalculateNormals(vertices, indices);

    // Vertex buffer
    D3D11_BUFFER_DESC vbd{};
    vbd.Usage     = D3D11_USAGE_DEFAULT;
    vbd.ByteWidth = static_cast<UINT>(sizeof(Vertex) * vertices.size());
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;

    D3D11_SUBRESOURCE_DATA vData{};
    vData.pSysMem = vertices.data();
    device->CreateBuffer(&vbd, &vData, &m_VertexBuffer);

    // Index buffer
    D3D11_BUFFER_DESC ibd{};
    ibd.Usage     = D3D11_USAGE_DEFAULT;
    ibd.ByteWidth = static_cast<UINT>(sizeof(UINT) * indices.size());
    ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;

    D3D11_SUBRESOURCE_DATA iData{};
    iData.pSysMem = indices.data();
    device->CreateBuffer(&ibd, &iData, &m_IndexBuffer);

    OutputDebugStringA(("[Terrain] Yuklendi: " + std::to_string(m_Width) + "x"
        + std::to_string(m_Height) + " (" + std::to_string(m_IndexCount / 3) + " tri)\n").c_str());

    return true;
}

void Terrain::CalculateNormals(std::vector<Vertex>& vertices,
                                const std::vector<UINT>& indices)
{
    // Tüm normalleri sıfırla
    for (auto& v : vertices)
        v.Normal = { 0, 0, 0 };

    // Her üçgenden face normal hesapla ve vertex'lere ekle
    for (size_t i = 0; i < indices.size(); i += 3)
    {
        UINT i0 = indices[i];
        UINT i1 = indices[i + 1];
        UINT i2 = indices[i + 2];

        XMVECTOR v0 = XMLoadFloat3(&vertices[i0].Position);
        XMVECTOR v1 = XMLoadFloat3(&vertices[i1].Position);
        XMVECTOR v2 = XMLoadFloat3(&vertices[i2].Position);

        XMVECTOR edge1 = XMVectorSubtract(v1, v0);
        XMVECTOR edge2 = XMVectorSubtract(v2, v0);
        XMVECTOR faceNormal = XMVector3Cross(edge1, edge2);

        XMFLOAT3 fn;
        XMStoreFloat3(&fn, faceNormal);

        vertices[i0].Normal.x += fn.x;
        vertices[i0].Normal.y += fn.y;
        vertices[i0].Normal.z += fn.z;

        vertices[i1].Normal.x += fn.x;
        vertices[i1].Normal.y += fn.y;
        vertices[i1].Normal.z += fn.z;

        vertices[i2].Normal.x += fn.x;
        vertices[i2].Normal.y += fn.y;
        vertices[i2].Normal.z += fn.z;
    }

    // Normalize
    for (auto& v : vertices)
    {
        XMVECTOR n = XMLoadFloat3(&v.Normal);
        n = XMVector3Normalize(n);
        XMStoreFloat3(&v.Normal, n);
    }
}

void Terrain::Draw(ID3D11DeviceContext* context) const
{
    if (!m_VertexBuffer || !m_IndexBuffer) return;

    UINT stride = sizeof(Vertex);
    UINT offset = 0;
    context->IASetVertexBuffers(0, 1, m_VertexBuffer.GetAddressOf(), &stride, &offset);
    context->IASetIndexBuffer(m_IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->DrawIndexed(m_IndexCount, 0, 0);
}

float Terrain::GetHeightAt(int x, int z) const
{
    if (x < 0 || x >= m_Width || z < 0 || z >= m_Height)
        return 0.0f;
    return m_HeightData[z * m_Width + x] * m_HeightScale;
}

float Terrain::GetHeightAtWorld(float worldX, float worldZ) const
{
    if (m_Width <= 0 || m_Height <= 0 || m_HeightData.empty())
        return 0.0f;

    float halfW = (m_Width  - 1) * m_WorldScale * 0.5f;
    float halfH = (m_Height - 1) * m_WorldScale * 0.5f;

    float gx = (worldX + halfW) / m_WorldScale;
    float gz = (worldZ + halfH) / m_WorldScale;

    int x0 = static_cast<int>(floorf(gx));
    int z0 = static_cast<int>(floorf(gz));
    int x1 = x0 + 1;
    int z1 = z0 + 1;

    // Clamp
    if (x0 < 0) x0 = 0; if (x0 >= m_Width)  x0 = m_Width  - 1;
    if (x1 < 0) x1 = 0; if (x1 >= m_Width)  x1 = m_Width  - 1;
    if (z0 < 0) z0 = 0; if (z0 >= m_Height) z0 = m_Height - 1;
    if (z1 < 0) z1 = 0; if (z1 >= m_Height) z1 = m_Height - 1;

    float fx = gx - floorf(gx);
    float fz = gz - floorf(gz);

    float h00 = m_HeightData[z0 * m_Width + x0] * m_HeightScale;
    float h10 = m_HeightData[z0 * m_Width + x1] * m_HeightScale;
    float h01 = m_HeightData[z1 * m_Width + x0] * m_HeightScale;
    float h11 = m_HeightData[z1 * m_Width + x1] * m_HeightScale;

    // Bilinear interpolation
    float h0 = h00 + (h10 - h00) * fx;
    float h1 = h01 + (h11 - h01) * fx;
    return h0 + (h1 - h0) * fz;
}

DirectX::XMFLOAT3 Terrain::GetNormalAtWorld(float worldX, float worldZ) const
{
    // Finite-difference normal from nearby height samples
    const float eps = m_WorldScale * 0.5f;
    float hL = GetHeightAtWorld(worldX - eps, worldZ);
    float hR = GetHeightAtWorld(worldX + eps, worldZ);
    float hD = GetHeightAtWorld(worldX, worldZ - eps);
    float hU = GetHeightAtWorld(worldX, worldZ + eps);

    XMVECTOR n = XMVector3Normalize(XMVectorSet(hL - hR, 2.0f * eps, hD - hU, 0.0f));
    XMFLOAT3 result;
    XMStoreFloat3(&result, n);
    return result;
}

bool Terrain::LoadWalkMask(const std::wstring& filepath)
{
    // Reuse the same WIC pipeline as the heightmap, but keep the raw byte
    // values (0 / 255) so the gameplay code can do a cheap "is this pixel
    // blocked?" check without floating-point comparisons.
    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
        CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return false;

    IWICBitmapDecoder* decoder = nullptr;
    hr = factory->CreateDecoderFromFilename(filepath.c_str(), nullptr,
        GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) { factory->Release(); return false; }

    IWICBitmapFrameDecode* frame = nullptr;
    decoder->GetFrame(0, &frame);

    UINT w = 0, h = 0;
    frame->GetSize(&w, &h);

    IWICFormatConverter* converter = nullptr;
    factory->CreateFormatConverter(&converter);
    converter->Initialize(frame, GUID_WICPixelFormat8bppGray,
        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);

    m_WalkMask.assign(static_cast<size_t>(w) * h, 0);
    converter->CopyPixels(nullptr, w, static_cast<UINT>(m_WalkMask.size()), m_WalkMask.data());

    m_WalkW = static_cast<int>(w);
    m_WalkH = static_cast<int>(h);

    converter->Release();
    frame->Release();
    decoder->Release();
    factory->Release();

    OutputDebugStringA(("[Terrain] Walkmask yuklendi: " + std::to_string(m_WalkW) + "x"
        + std::to_string(m_WalkH) + "\n").c_str());
    return true;
}

bool Terrain::LoadWaterMask(const std::wstring& filepath, ID3D11Device* device)
{
    if (!device)
        return false;

    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
        CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return false;

    IWICBitmapDecoder* decoder = nullptr;
    hr = factory->CreateDecoderFromFilename(filepath.c_str(), nullptr,
        GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) { factory->Release(); return false; }

    IWICBitmapFrameDecode* frame = nullptr;
    decoder->GetFrame(0, &frame);

    UINT w = 0, h = 0;
    frame->GetSize(&w, &h);

    IWICFormatConverter* converter = nullptr;
    factory->CreateFormatConverter(&converter);
    converter->Initialize(frame, GUID_WICPixelFormat8bppGray,
        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);

    std::vector<unsigned char> pixels(static_cast<size_t>(w) * h, 0);
    converter->CopyPixels(nullptr, w, static_cast<UINT>(pixels.size()), pixels.data());

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = pixels.data();
    init.SysMemPitch = w;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    hr = device->CreateTexture2D(&desc, &init, texture.GetAddressOf());
    if (SUCCEEDED(hr))
        hr = device->CreateShaderResourceView(texture.Get(), nullptr, m_WaterMaskSRV.ReleaseAndGetAddressOf());

    converter->Release();
    frame->Release();
    decoder->Release();
    factory->Release();

    if (FAILED(hr))
    {
        m_WaterMaskSRV.Reset();
        OutputDebugStringA("[Terrain] Watermask GPU texture olusturulamadi!\n");
        return false;
    }

    OutputDebugStringA(("[Terrain] Watermask yuklendi: " + std::to_string(w) + "x"
        + std::to_string(h) + "\n").c_str());
    return true;
}

bool Terrain::LoadDigMask(const std::wstring& filepath)
{
    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
        CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return false;

    IWICBitmapDecoder* decoder = nullptr;
    hr = factory->CreateDecoderFromFilename(filepath.c_str(), nullptr,
        GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) { factory->Release(); return false; }

    IWICBitmapFrameDecode* frame = nullptr;
    decoder->GetFrame(0, &frame);

    UINT w = 0, h = 0;
    frame->GetSize(&w, &h);

    IWICFormatConverter* converter = nullptr;
    factory->CreateFormatConverter(&converter);
    converter->Initialize(frame, GUID_WICPixelFormat8bppGray,
        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);

    m_DigMask.assign(static_cast<size_t>(w) * h, 0);
    converter->CopyPixels(nullptr, w, static_cast<UINT>(m_DigMask.size()), m_DigMask.data());

    m_DigW = static_cast<int>(w);
    m_DigH = static_cast<int>(h);

    converter->Release();
    frame->Release();
    decoder->Release();
    factory->Release();

    OutputDebugStringA(("[Terrain] Digmask yuklendi: " + std::to_string(m_DigW) + "x"
        + std::to_string(m_DigH) + "\n").c_str());
    return true;
}

bool Terrain::LoadResourceMap(const std::wstring& filepath)
{
    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
        CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return false;

    IWICBitmapDecoder* decoder = nullptr;
    hr = factory->CreateDecoderFromFilename(filepath.c_str(), nullptr,
        GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) { factory->Release(); return false; }

    IWICBitmapFrameDecode* frame = nullptr;
    decoder->GetFrame(0, &frame);

    UINT w = 0, h = 0;
    frame->GetSize(&w, &h);

    IWICFormatConverter* converter = nullptr;
    factory->CreateFormatConverter(&converter);
    converter->Initialize(frame, GUID_WICPixelFormat24bppBGR,
        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);

    m_ResourceMap.assign(static_cast<size_t>(w) * h * 3, 0);
    converter->CopyPixels(nullptr, w * 3,
        static_cast<UINT>(m_ResourceMap.size()), m_ResourceMap.data());

    m_ResourceW = static_cast<int>(w);
    m_ResourceH = static_cast<int>(h);

    converter->Release();
    frame->Release();
    decoder->Release();
    factory->Release();

    OutputDebugStringA(("[Terrain] Resource map yuklendi: " + std::to_string(m_ResourceW) + "x"
        + std::to_string(m_ResourceH) + "\n").c_str());
    return true;
}

bool Terrain::LoadLayerTexture(int layer, const std::wstring& filepath,
                               ID3D11Device* device, ID3D11DeviceContext* context)
{
    if (layer < 0 || layer >= kSplatLayers || !device)
        return false;

    auto& owned = m_OwnedLayerSRVs[layer];
    HRESULT hr = CreateWICTextureFromFile(device,
                                          context,
                                          filepath.c_str(),
                                          nullptr,
                                          owned.ReleaseAndGetAddressOf());
    if (FAILED(hr))
    {
        hr = CreateWICTextureFromFile(device,
                                      filepath.c_str(),
                                      nullptr,
                                      owned.ReleaseAndGetAddressOf());
    }

    if (FAILED(hr) || !owned)
    {
        m_LayerSRVs[layer] = nullptr;
        OutputDebugStringA(("[Terrain] Layer texture yuklenemedi: layer "
            + std::to_string(layer) + "\n").c_str());
        return false;
    }

    m_LayerSRVs[layer] = owned.Get();
    return true;
}

bool Terrain::WorldToMaskPixel(float worldX, float worldZ,
                               int maskW, int maskH,
                               int& outX, int& outZ) const
{
    if (maskW <= 0 || maskH <= 0 || m_Width <= 0 || m_Height <= 0 || m_WorldScale <= 0.0f)
        return false;

    // Map world (X,Z) into walkmask pixel space using the same centering as
    // GetHeightAtWorld so they stay in sync.
    float halfW = (m_Width  - 1) * m_WorldScale * 0.5f;
    float halfH = (m_Height - 1) * m_WorldScale * 0.5f;
    float gx = (worldX + halfW) / m_WorldScale;
    float gz = (worldZ + halfH) / m_WorldScale;

    // Walkmask is sized W x H (same as heightmap) per the terrain editor exporter.
    int ix = static_cast<int>(gx + 0.5f);
    int iz = static_cast<int>(gz + 0.5f);
    if (ix < 0) ix = 0; if (ix >= maskW) ix = maskW - 1;
    if (iz < 0) iz = 0; if (iz >= maskH) iz = maskH - 1;
    outX = ix;
    outZ = iz;
    return true;
}

bool Terrain::IsWalkableAtWorld(float worldX, float worldZ) const
{
    // No mask authored -> everything is walkable (legacy behaviour).
    if (m_WalkMask.empty() || m_WalkW <= 0 || m_WalkH <= 0)
        return true;

    int ix = 0, iz = 0;
    if (!WorldToMaskPixel(worldX, worldZ, m_WalkW, m_WalkH, ix, iz))
        return true;

    return m_WalkMask[static_cast<size_t>(iz) * m_WalkW + ix] != 0;
}

bool Terrain::IsDiggableAtWorld(float worldX, float worldZ, unsigned char* outBudget) const
{
    if (outBudget)
        *outBudget = 0;
    if (m_DigMask.empty() || m_DigW <= 0 || m_DigH <= 0)
        return false;

    int ix = 0, iz = 0;
    if (!WorldToMaskPixel(worldX, worldZ, m_DigW, m_DigH, ix, iz))
        return false;

    const unsigned char budget = m_DigMask[static_cast<size_t>(iz) * m_DigW + ix];
    if (outBudget)
        *outBudget = budget;
    return budget != 0;
}

Terrain::ResourceSample Terrain::SampleResourceAtWorld(float worldX, float worldZ) const
{
    ResourceSample sample{};
    if (m_ResourceMap.empty() || m_ResourceW <= 0 || m_ResourceH <= 0)
        return sample;

    int ix = 0, iz = 0;
    if (!WorldToMaskPixel(worldX, worldZ, m_ResourceW, m_ResourceH, ix, iz))
        return sample;

    const size_t off = (static_cast<size_t>(iz) * m_ResourceW + ix) * 3;
    sample.ClaySand = m_ResourceMap[off + 0];
    sample.SoilRoots = m_ResourceMap[off + 1];
    sample.StoneOre = m_ResourceMap[off + 2];
    return sample;
}

// =====================================================================================
//  Live splat painting (admin /gamemode 1 paint tool).
//  Algorithm ported from Homec.TerrainEditor: signed-distance brush mask per shape +
//  binary stochastic spray (per-stroke seeded hash gate). Single RGBA8 texture, four
//  layers in R/G/B/A. Painting one layer steals weight proportionally from the others.
// =====================================================================================

namespace
{
    inline float HashF01(int x, int y)
    {
        uint32_t h = static_cast<uint32_t>(x * 374761393) ^ static_cast<uint32_t>(y * 668265263);
        h = (h ^ (h >> 13)) * 1274126177u;
        return (h & 0xFFFF) / 65535.0f;
    }

    // Returns 1 well inside the shape, smoothly to 0 across the boundary, 0 outside.
    float BrushShapeWeight(float dx, float dy, float r, Terrain::BrushShape shape)
    {
        if (r <= 0.f) return 0.f;
        float ax = std::fabs(dx), ay = std::fabs(dy);
        float sd; // signed distance: <=0 inside, >0 outside
        switch (shape)
        {
        case Terrain::BrushShape::Square:
            sd = std::max(ax, ay) - r; break;
        case Terrain::BrushShape::Diamond:
            sd = (ax + ay) - r; break;
        case Terrain::BrushShape::Ellipse:
        {
            float ry = r * 0.6f;
            float ux = dx / r, uy = dy / std::max(0.0001f, ry);
            sd = (std::sqrt(ux * ux + uy * uy) - 1.f) * r;
            break;
        }
        case Terrain::BrushShape::Trapezoid:
        {
            if (ay > r) { sd = ay - r; break; }
            float t = (dy + r) / (2.f * r);
            if (t < 0.f) t = 0.f; if (t > 1.f) t = 1.f;
            float halfW = r * (0.45f + 0.55f * t);
            sd = std::max(ax - halfW, ay - r);
            break;
        }
        case Terrain::BrushShape::Circle:
        default:
            sd = std::sqrt(dx * dx + dy * dy) - r; break;
        }
        float edge = std::max(1.f, r * 0.08f);
        float t = -sd / edge;
        if (t <= 0.f) return 0.f;
        if (t >= 1.f) return 1.f;
        return t * t * (3.f - 2.f * t);
    }

    void PackSplatTextureRect(const std::vector<unsigned char>& source,
                              int fullWidth,
                              int x0, int y0, int rectWidth, int rectHeight,
                              int textureIndex,
                              std::vector<unsigned char>& out)
    {
        out.assign(static_cast<size_t>(rectWidth) * rectHeight * Terrain::kSplatChannelsPerTexture, 0);
        const int layerBase = textureIndex * Terrain::kSplatChannelsPerTexture;
        for (int y = 0; y < rectHeight; ++y)
        {
            for (int x = 0; x < rectWidth; ++x)
            {
                const size_t srcOff =
                    (static_cast<size_t>(y0 + y) * fullWidth + (x0 + x)) * Terrain::kSplatLayers + layerBase;
                const size_t dstOff =
                    (static_cast<size_t>(y) * rectWidth + x) * Terrain::kSplatChannelsPerTexture;
                for (int c = 0; c < Terrain::kSplatChannelsPerTexture; ++c)
                    out[dstOff + c] = source[srcOff + c];
            }
        }
    }
}

void Terrain::EnsureSplat(ID3D11Device* device)
{
    if (!device || m_Width <= 0 || m_Height <= 0) return;
    bool hasAllGpuTextures = true;
    for (int i = 0; i < kSplatTextures; ++i)
    {
        if (!m_SplatTex[i] || !m_SplatSRV[i])
        {
            hasAllGpuTextures = false;
            break;
        }
    }
    if (!m_SplatData.empty() && hasAllGpuTextures) return;

    const size_t expectedBytes = static_cast<size_t>(m_Width) * m_Height * kSplatLayers;
    if (m_SplatData.size() != expectedBytes)
        m_SplatData.assign(expectedBytes, 0);

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(m_Width);
    td.Height = static_cast<UINT>(m_Height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    for (int textureIndex = 0; textureIndex < kSplatTextures; ++textureIndex)
    {
        std::vector<unsigned char> packed;
        PackSplatTextureRect(m_SplatData, m_Width, 0, 0, m_Width, m_Height, textureIndex, packed);
        D3D11_SUBRESOURCE_DATA sd{
            packed.data(),
            static_cast<UINT>(m_Width * kSplatChannelsPerTexture),
            0
        };
        if (FAILED(device->CreateTexture2D(&td, &sd, m_SplatTex[textureIndex].ReleaseAndGetAddressOf())))
            return;
        device->CreateShaderResourceView(m_SplatTex[textureIndex].Get(), nullptr,
                                         m_SplatSRV[textureIndex].ReleaseAndGetAddressOf());
    }

    m_SplatHasDirty = false;
}

void Terrain::LoadSplat(int width, int height, const unsigned char* data,
                        ID3D11Device* device)
{
    if (!device || !data) return;
    if (width != m_Width || height != m_Height) return;

    m_SplatData.assign(data, data + static_cast<size_t>(width) * height * kSplatLayers);

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(m_Width);
    td.Height = static_cast<UINT>(m_Height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    for (int textureIndex = 0; textureIndex < kSplatTextures; ++textureIndex)
    {
        std::vector<unsigned char> packed;
        PackSplatTextureRect(m_SplatData, m_Width, 0, 0, m_Width, m_Height, textureIndex, packed);
        D3D11_SUBRESOURCE_DATA sd{
            packed.data(),
            static_cast<UINT>(m_Width * kSplatChannelsPerTexture),
            0
        };
        if (FAILED(device->CreateTexture2D(&td, &sd, m_SplatTex[textureIndex].ReleaseAndGetAddressOf())))
            return;
        device->CreateShaderResourceView(m_SplatTex[textureIndex].Get(), nullptr,
                                         m_SplatSRV[textureIndex].ReleaseAndGetAddressOf());
    }
    m_SplatHasDirty = false;
}

void Terrain::PaintSplat(int cx, int cy, int radius, int layer,
                         BrushShape shape, float strength, bool spray, int seed)
{
    if (m_SplatData.empty() || m_Width <= 0 || m_Height <= 0) return;
    if (radius <= 0) return;
    if (layer < 0 || layer >= kSplatLayers) return;

    int x0 = std::max(0, cx - radius), x1 = std::min(m_Width  - 1, cx + radius);
    int y0 = std::max(0, cy - radius), y1 = std::min(m_Height - 1, cy + radius);
    if (x1 < x0 || y1 < y0) return;

    int delta = static_cast<int>(std::round(std::clamp(strength, 0.f, 1.f) * 64.f));
    if (delta < 1) delta = 1;
    int strokeSeed = seed + cx * 7919 + cy * 6151;

    for (int y = y0; y <= y1; ++y)
    {
        for (int x = x0; x <= x1; ++x)
        {
            float dx = static_cast<float>(x - cx);
            float dy = static_cast<float>(y - cy);
            float w  = BrushShapeWeight(dx, dy, static_cast<float>(radius), shape);
            if (w <= 0.f) continue;

            size_t pixOff = (static_cast<size_t>(y) * m_Width + x) * kSplatLayers;
            unsigned char* pix = &m_SplatData[pixOff];
            int oldA = pix[layer];

            int add = delta;
            if (spray)
            {
                // Dithered fade mode: keep the new decal faint and speckled so
                // two terrain patterns can transition into each other without
                // the new layer hard-switching old pixels in a frame or two.
                float prob = std::clamp(w * 0.75f, 0.f, 0.75f);
                float n1   = HashF01(x + strokeSeed, y * 31 + strokeSeed * 17);
                if (n1 > prob) continue;
                const int targetAlpha = 128; // ~50% blend weight
                add = targetAlpha - oldA;
                if (add <= 0) continue;
            }
            else
            {
                add = static_cast<int>(std::round(delta * w));
                if (add <= 0) continue;
            }
            int newA = std::clamp(oldA + add, 0, 255);
            int gained = newA - oldA;
            pix[layer] = static_cast<unsigned char>(newA);
            if (gained > 0)
            {
                int otherSum = 0;
                for (int L = 0; L < kSplatLayers; ++L)
                    if (L != layer) otherSum += pix[L];
                if (otherSum > 0)
                {
                    int taken = 0;
                    for (int L = 0; L < kSplatLayers; ++L)
                    {
                        if (L == layer) continue;
                        int cur  = pix[L];
                        int take = (gained * cur) / otherSum;
                        int newC = std::clamp(cur - take, 0, 255);
                        taken += (cur - newC);
                        pix[L] = static_cast<unsigned char>(newC);
                    }
                    int leftover = gained - taken;
                    for (int L = 0; L < kSplatLayers && leftover > 0; ++L)
                    {
                        if (L == layer) continue;
                        int cur  = pix[L];
                        int take = std::min(cur, leftover);
                        pix[L]   = static_cast<unsigned char>(cur - take);
                        leftover -= take;
                    }
                }
            }
        }
    }

    if (!m_SplatHasDirty)
    {
        m_SplatDirtyL = x0; m_SplatDirtyT = y0;
        m_SplatDirtyR = x1 + 1; m_SplatDirtyB = y1 + 1;
        m_SplatHasDirty = true;
    }
    else
    {
        m_SplatDirtyL = std::min(m_SplatDirtyL, x0);
        m_SplatDirtyT = std::min(m_SplatDirtyT, y0);
        m_SplatDirtyR = std::max(m_SplatDirtyR, x1 + 1);
        m_SplatDirtyB = std::max(m_SplatDirtyB, y1 + 1);
    }
}

void Terrain::UploadSplatDirty(ID3D11DeviceContext* context)
{
    if (!context || !m_SplatHasDirty || m_SplatData.empty()) return;
    int x0 = std::clamp(m_SplatDirtyL, 0, m_Width);
    int y0 = std::clamp(m_SplatDirtyT, 0, m_Height);
    int x1 = std::clamp(m_SplatDirtyR, 0, m_Width);
    int y1 = std::clamp(m_SplatDirtyB, 0, m_Height);
    if (x1 > x0 && y1 > y0)
    {
        D3D11_BOX box{ static_cast<UINT>(x0), static_cast<UINT>(y0), 0,
                       static_cast<UINT>(x1), static_cast<UINT>(y1), 1 };
        const int rectWidth = x1 - x0;
        const int rectHeight = y1 - y0;
        for (int textureIndex = 0; textureIndex < kSplatTextures; ++textureIndex)
        {
            if (!m_SplatTex[textureIndex]) continue;
            std::vector<unsigned char> packed;
            PackSplatTextureRect(m_SplatData, m_Width, x0, y0, rectWidth, rectHeight, textureIndex, packed);
            context->UpdateSubresource(m_SplatTex[textureIndex].Get(), 0, &box, packed.data(),
                                       static_cast<UINT>(rectWidth * kSplatChannelsPerTexture), 0);
        }
    }
    m_SplatHasDirty = false;
}
