#include "Homec/Engine/GroundDecalSystem.h"
#include "Homec/Renderer/Terrain.h"

#include <d3dcompiler.h>
#pragma comment(lib, "d3dcompiler.lib")

#include "WICTextureLoader.h"

#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <algorithm>

using namespace DirectX;
using namespace Homec::Engine;
using json = nlohmann::json;

// ============================================================
//  Decal constant buffer (per-decal transform)
// ============================================================
struct CBDecal
{
    XMFLOAT4X4 WorldViewProj;
};

struct CBPaint
{
    XMFLOAT4 Color;
};

// ============================================================
//  Simple quad vertex
// ============================================================
struct DecalVertex
{
    XMFLOAT3 pos;
    XMFLOAT2 uv;
};

// ============================================================
//  Ctor / Dtor
// ============================================================
GroundDecalSystem::GroundDecalSystem() {}
GroundDecalSystem::~GroundDecalSystem() { Shutdown(); }

// ============================================================
//  Initialize
// ============================================================
bool GroundDecalSystem::Initialize(ID3D11Device* device, ID3D11DeviceContext* context)
{
    if (!device || !context) return false;
    m_Device  = device;
    m_Context = context;
    CreatePipeline(device);
    return m_DecalVS != nullptr;
}

// ============================================================
//  CreatePipeline — inline shaders like the rest of the engine
// ============================================================
void GroundDecalSystem::CreatePipeline(ID3D11Device* device)
{
    // --- Vertex Shader ---
    const char* vsCode = R"(
        cbuffer CBDecal : register(b0)
        {
            matrix worldViewProj;
        };
        struct VS_IN
        {
            float3 pos : POSITION;
            float2 uv  : TEXCOORD;
        };
        struct PS_IN
        {
            float4 pos : SV_POSITION;
            float2 uv  : TEXCOORD;
        };
        PS_IN main(VS_IN input)
        {
            PS_IN o;
            o.pos = mul(float4(input.pos, 1), worldViewProj);
            o.uv  = input.uv;
            return o;
        }
    )";

    // --- Pixel Shader ---
    const char* psCode = R"(
        Texture2D    decalTex : register(t0);
        SamplerState samp     : register(s0);
        struct PS_IN
        {
            float4 pos : SV_POSITION;
            float2 uv  : TEXCOORD;
        };
        float4 main(PS_IN input) : SV_Target
        {
            float4 c = decalTex.Sample(samp, input.uv);
            clip(c.a - 0.01);
            return c;
        }
    )";

    // Compile VS
    ID3DBlob* vsBlob = nullptr;
    ID3DBlob* errBlob = nullptr;
    HRESULT hr = D3DCompile(vsCode, strlen(vsCode), nullptr, nullptr, nullptr,
                            "main", "vs_5_0", 0, 0, &vsBlob, &errBlob);
    if (errBlob) { OutputDebugStringA((const char*)errBlob->GetBufferPointer()); errBlob->Release(); }
    if (FAILED(hr)) { OutputDebugStringA("[GroundDecal] VS compile failed!\n"); return; }

    device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &m_DecalVS);

    // Input layout: POSITION + TEXCOORD
    D3D11_INPUT_ELEMENT_DESC layout[] =
    {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    device->CreateInputLayout(layout, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &m_DecalLayout);
    vsBlob->Release();

    // Compile PS
    ID3DBlob* psBlob = nullptr;
    hr = D3DCompile(psCode, strlen(psCode), nullptr, nullptr, nullptr,
                    "main", "ps_5_0", 0, 0, &psBlob, &errBlob);
    if (errBlob) { OutputDebugStringA((const char*)errBlob->GetBufferPointer()); errBlob->Release(); }
    if (FAILED(hr)) { OutputDebugStringA("[GroundDecal] PS compile failed!\n"); return; }

    device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &m_DecalPS);
    psBlob->Release();

    const char* solidPaintPSCode = R"(
        cbuffer CBPaint : register(b1)
        {
            float4 color;
        };
        struct PS_IN
        {
            float4 pos : SV_POSITION;
            float2 uv  : TEXCOORD;
        };
        float4 main(PS_IN input) : SV_Target
        {
            float dist = length(input.uv - float2(0.5, 0.5)) * 2.0;
            float edge = saturate((dist - 0.82) / 0.18);
            float fade = edge * edge * (3.0 - 2.0 * edge);
            float alpha = color.a * (1.0 - fade);
            clip(alpha - 0.003);
            return float4(color.rgb, alpha);
        }
    )";

    ID3DBlob* solidPaintBlob = nullptr;
    hr = D3DCompile(solidPaintPSCode, strlen(solidPaintPSCode), nullptr, nullptr, nullptr,
                    "main", "ps_5_0", 0, 0, &solidPaintBlob, &errBlob);
    if (errBlob) { OutputDebugStringA((const char*)errBlob->GetBufferPointer()); errBlob->Release(); }
    if (SUCCEEDED(hr) && solidPaintBlob)
    {
        device->CreatePixelShader(solidPaintBlob->GetBufferPointer(), solidPaintBlob->GetBufferSize(), nullptr, &m_SolidPaintPS);
        solidPaintBlob->Release();
    }

    // Constant buffer
    D3D11_BUFFER_DESC cbd{};
    cbd.Usage     = D3D11_USAGE_DEFAULT;
    cbd.ByteWidth = sizeof(CBDecal);
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    device->CreateBuffer(&cbd, nullptr, &m_DecalCB);

    D3D11_BUFFER_DESC paintCbd{};
    paintCbd.Usage     = D3D11_USAGE_DEFAULT;
    paintCbd.ByteWidth = sizeof(CBPaint);
    paintCbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    device->CreateBuffer(&paintCbd, nullptr, &m_PaintCB);

    // Quad vertex buffer (dynamic — terrain-conforming subdivided grid updated per decal)
    // SUB_DIV x SUB_DIV grid = SUB_DIV^2 quads = SUB_DIV^2 * 6 vertices
    static constexpr int SUB_DIV = 8;
    static constexpr int MAX_VERTS = SUB_DIV * SUB_DIV * 6;
    D3D11_BUFFER_DESC vbd{};
    vbd.Usage          = D3D11_USAGE_DYNAMIC;
    vbd.ByteWidth      = sizeof(DecalVertex) * MAX_VERTS;
    vbd.BindFlags      = D3D11_BIND_VERTEX_BUFFER;
    vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    device->CreateBuffer(&vbd, nullptr, &m_DecalVB);

    // Alpha blend state
    D3D11_BLEND_DESC bsd{};
    bsd.RenderTarget[0].BlendEnable           = TRUE;
    bsd.RenderTarget[0].SrcBlend              = D3D11_BLEND_SRC_ALPHA;
    bsd.RenderTarget[0].DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
    bsd.RenderTarget[0].BlendOp               = D3D11_BLEND_OP_ADD;
    bsd.RenderTarget[0].SrcBlendAlpha         = D3D11_BLEND_ONE;
    bsd.RenderTarget[0].DestBlendAlpha         = D3D11_BLEND_ZERO;
    bsd.RenderTarget[0].BlendOpAlpha          = D3D11_BLEND_OP_ADD;
    bsd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    device->CreateBlendState(&bsd, &m_AlphaBlendState);

    // Depth state: read-only (write off, test on)
    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable    = TRUE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dsd.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
    device->CreateDepthStencilState(&dsd, &m_DecalDepthState);

    // Sampler
    D3D11_SAMPLER_DESC sampDesc{};
    sampDesc.Filter   = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampDesc.AddressU = sampDesc.AddressV = sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    sampDesc.MinLOD = 0;
    sampDesc.MaxLOD = D3D11_FLOAT32_MAX;
    device->CreateSamplerState(&sampDesc, &m_DecalSampler);

    // No-cull rasterizer
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode        = D3D11_FILL_SOLID;
    rd.CullMode        = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    rd.DepthBias       = -100;       // polygon offset to avoid z-fighting
    rd.SlopeScaledDepthBias = -1.0f;
    device->CreateRasterizerState(&rd, &m_NoCullRS);

    OutputDebugStringA("[GroundDecal] Pipeline hazir.\n");
}

// ============================================================
//  ScanAndLoadTextures
// ============================================================
void GroundDecalSystem::ScanAndLoadTextures(const std::string& assetsPath,
                                            ID3D11Device* device)
{
    ReleaseTextures();

    const auto texturesDir = std::filesystem::path(assetsPath) / "Textures";
    auto scanDir = [&](const std::filesystem::path& dir) -> bool
    {
        if (!std::filesystem::exists(dir))
            return false;

        for (const auto& entry : std::filesystem::directory_iterator(dir))
        {
            if (!entry.is_regular_file()) continue;
            auto ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext != ".png" && ext != ".jpg" && ext != ".jpeg") continue;

            const std::string fileName = entry.path().filename().string();
            auto dup = std::find_if(m_Textures.begin(), m_Textures.end(),
                [&](const GroundTexture& tex) { return tex.name == fileName; });
            if (dup != m_Textures.end())
            {
                OutputDebugStringA(("[GroundDecal] Ayni isimde duplicate texture atlandi: " + fileName + "\n").c_str());
                continue;
            }

            std::string fullPath = entry.path().string();
            std::wstring wPath(fullPath.begin(), fullPath.end());

            ID3D11ShaderResourceView* srv = nullptr;
        // Pass the device context so WICTextureLoader auto-generates a full
        // mip-chain. Layer textures are sampled with a heavy tile factor
        // (~32x) in the terrain pixel shader, so without mips minification
        // produces severe moiré shimmer ("karincalanma") on painted areas.
        HRESULT hr = CreateWICTextureFromFile(device, m_Context, wPath.c_str(),
                                              nullptr, &srv);
        if (FAILED(hr) || !srv)
        {
            // Fallback to no-mip path so a missing context still loads the texture.
            hr = CreateWICTextureFromFile(device, wPath.c_str(), nullptr, &srv);
        }
        if (FAILED(hr) || !srv)
        {
            OutputDebugStringA(("[GroundDecal] Texture yuklenemedi: " + fullPath + "\n").c_str());
            continue;
        }

            GroundTexture gt;
            gt.name = fileName;
            gt.path = fullPath;
            gt.srv  = srv;
            m_Textures.push_back(gt);

            OutputDebugStringA(("[GroundDecal] Texture yuklendi: " + gt.name + "\n").c_str());
        }
        return true;
    };

    const bool foundAnyDir =
        scanDir(texturesDir / "Ground") |
        scanDir(texturesDir / "FloorTiles");
    if (!foundAnyDir)
    {
        OutputDebugStringA("[GroundDecal] Textures/Ground ve Textures/FloorTiles klasorleri bulunamadi.\n");
        return;
    }

    OutputDebugStringA(("[GroundDecal] Toplam " + std::to_string(m_Textures.size()) +
                        " texture yuklendi.\n").c_str());
}

// ============================================================
//  Placement helpers
// ============================================================
void GroundDecalSystem::AddDecal(const DecalPlacement& decal)
{
    m_Decals.push_back(decal);
}

void GroundDecalSystem::RemoveDecal(int index)
{
    if (index >= 0 && index < (int)m_Decals.size())
        m_Decals.erase(m_Decals.begin() + index);
}

// ============================================================
//  Save to JSON  (decals.json per map)
// ============================================================
void GroundDecalSystem::SaveToJson(const std::string& mapDir) const
{
    json root;
    json arr = json::array();

    for (const auto& d : m_Decals)
    {
        json obj;
        if (d.textureIndex >= 0 && d.textureIndex < (int)m_Textures.size())
            obj["texture"] = m_Textures[d.textureIndex].name;
        else
            obj["texture"] = "";
        obj["x"]        = d.position.x;
        obj["y"]        = d.position.y;
        obj["z"]        = d.position.z;
        obj["size"]     = d.size;
        obj["rotation"] = d.rotation;
        arr.push_back(obj);
    }
    root["decals"] = arr;

    std::string filePath = mapDir + "/decals.json";
    std::ofstream ofs(filePath);
    if (ofs.is_open())
    {
        ofs << root.dump(2);
        ofs.close();
        OutputDebugStringA(("[GroundDecal] Kaydedildi: " + std::to_string(m_Decals.size()) + " decal\n").c_str());
    }
}

// ============================================================
//  Load from JSON
// ============================================================
void GroundDecalSystem::LoadFromJson(const std::string& mapDir,
                                     const std::string& assetsPath,
                                     ID3D11Device* device)
{
    m_Decals.clear();

    // Ensure textures are loaded
    if (m_Textures.empty())
        ScanAndLoadTextures(assetsPath, device);

    auto filePath = std::filesystem::path(mapDir) / "decals.json";
    if (!std::filesystem::exists(filePath))
        return;

    std::ifstream ifs(filePath);
    if (!ifs.is_open()) return;

    try
    {
        json root;
        ifs >> root;
        ifs.close();

        if (!root.contains("decals")) return;

        for (auto& d : root["decals"])
        {
            DecalPlacement dp;
            dp.position.x = d.value("x", 0.0f);
            dp.position.y = d.value("y", 0.0f);
            dp.position.z = d.value("z", 0.0f);
            dp.size        = d.value("size", 2.0f);
            dp.rotation    = d.value("rotation", 0.0f);

            std::string texName = d.value("texture", "");
            dp.textureIndex = -1;
            for (int i = 0; i < (int)m_Textures.size(); i++)
            {
                if (m_Textures[i].name == texName)
                {
                    dp.textureIndex = i;
                    break;
                }
            }

            if (dp.textureIndex >= 0)
                m_Decals.push_back(dp);
            else
                OutputDebugStringA(("[GroundDecal] Texture bulunamadi: " + texName + ", decal atlanıyor.\n").c_str());
        }

        OutputDebugStringA(("[GroundDecal] " + std::to_string(m_Decals.size()) +
                            " decal yuklendi.\n").c_str());
    }
    catch (const json::parse_error& e)
    {
        OutputDebugStringA(("[GroundDecal] JSON parse hatasi: " + std::string(e.what()) + "\n").c_str());
    }
}

// ============================================================
//  Render — draw all decals as terrain-conforming subdivided quads
// ============================================================
void GroundDecalSystem::Render(const DirectX::XMMATRIX& view,
                               const DirectX::XMMATRIX& proj,
                               const Homec::Renderer::Terrain* terrain,
                               const DirectX::XMFLOAT3& terrainOffset)
{
    if (!m_Context || !m_DecalVS || !m_DecalVB || m_Decals.empty()) return;

    // Save current state
    ID3D11BlendState* prevBlend = nullptr;
    FLOAT prevBlendFactor[4];
    UINT  prevSampleMask;
    m_Context->OMGetBlendState(&prevBlend, prevBlendFactor, &prevSampleMask);

    ID3D11DepthStencilState* prevDepth = nullptr;
    UINT prevStencilRef;
    m_Context->OMGetDepthStencilState(&prevDepth, &prevStencilRef);

    ID3D11RasterizerState* prevRS = nullptr;
    m_Context->RSGetState(&prevRS);

    // Set decal pipeline
    m_Context->IASetInputLayout(m_DecalLayout);
    m_Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    UINT stride = sizeof(DecalVertex);
    UINT offset = 0;
    m_Context->IASetVertexBuffers(0, 1, &m_DecalVB, &stride, &offset);

    m_Context->VSSetShader(m_DecalVS, nullptr, 0);
    m_Context->PSSetShader(m_DecalPS, nullptr, 0);
    m_Context->VSSetConstantBuffers(0, 1, &m_DecalCB);

    float blendFactor[4] = { 0, 0, 0, 0 };
    m_Context->OMSetBlendState(m_AlphaBlendState, blendFactor, 0xFFFFFFFF);
    m_Context->OMSetDepthStencilState(m_DecalDepthState, 0);
    m_Context->RSSetState(m_NoCullRS);
    m_Context->PSSetSamplers(0, 1, &m_DecalSampler);

    XMMATRIX vp = view * proj;

    // Small offset above terrain to prevent z-fighting
    static constexpr float DECAL_HEIGHT_OFFSET = 0.02f;

    // Subdivision parameters — must match CreatePipeline
    static constexpr int SUB_DIV   = 8;
    static constexpr int MAX_VERTS = SUB_DIV * SUB_DIV * 6;

    for (const auto& d : m_Decals)
    {
        if (d.textureIndex < 0 || d.textureIndex >= (int)m_Textures.size()) continue;

        float cosR = cosf(d.rotation * (XM_PI / 180.0f));
        float sinR = sinf(d.rotation * (XM_PI / 180.0f));
        float halfSize = d.size * 0.5f;

        // Build subdivided grid vertices
        DecalVertex verts[MAX_VERTS];
        int vi = 0;

        for (int row = 0; row < SUB_DIV; row++)
        {
            for (int col = 0; col < SUB_DIV; col++)
            {
                // 4 corners of this sub-cell in local [-0.5, 0.5] space
                float u0 = (float)col       / SUB_DIV;
                float u1 = (float)(col + 1) / SUB_DIV;
                float v0 = (float)row       / SUB_DIV;
                float v1 = (float)(row + 1) / SUB_DIV;

                // Local positions (centered at origin, range [-0.5 .. 0.5])
                float lx[4] = { u0 - 0.5f, u0 - 0.5f, u1 - 0.5f, u1 - 0.5f };
                float lz[4] = { v0 - 0.5f, v1 - 0.5f, v1 - 0.5f, v0 - 0.5f };

                // UV coordinates
                XMFLOAT2 uv[4] = {
                    { u0, 1.0f - v0 },
                    { u0, 1.0f - v1 },
                    { u1, 1.0f - v1 },
                    { u1, 1.0f - v0 },
                };

                // Transform each corner to world space and sample terrain
                XMFLOAT3 wp[4];
                for (int k = 0; k < 4; k++)
                {
                    float sx = lx[k] * d.size;
                    float sz = lz[k] * d.size;
                    float rx = sx * cosR - sz * sinR;
                    float rz = sx * sinR + sz * cosR;

                    float wx = d.position.x + rx;
                    float wz = d.position.z + rz;

                    float wy;
                    if (terrain)
                    {
                        wy = terrain->GetHeightAtWorld(wx - terrainOffset.x, wz - terrainOffset.z)
                           + terrainOffset.y + DECAL_HEIGHT_OFFSET;
                    }
                    else
                    {
                        wy = d.position.y + DECAL_HEIGHT_OFFSET;
                    }
                    wp[k] = { wx, wy, wz };
                }

                // Two triangles: 0-1-2, 0-2-3
                verts[vi++] = { wp[0], uv[0] };
                verts[vi++] = { wp[1], uv[1] };
                verts[vi++] = { wp[2], uv[2] };

                verts[vi++] = { wp[0], uv[0] };
                verts[vi++] = { wp[2], uv[2] };
                verts[vi++] = { wp[3], uv[3] };
            }
        }

        // Upload to dynamic VB
        D3D11_MAPPED_SUBRESOURCE mapped{};
        HRESULT hr = m_Context->Map(m_DecalVB, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        if (SUCCEEDED(hr))
        {
            memcpy(mapped.pData, verts, sizeof(DecalVertex) * vi);
            m_Context->Unmap(m_DecalVB, 0);
        }

        // World matrix is identity — vertices are already in world space
        CBDecal cb;
        XMStoreFloat4x4(&cb.WorldViewProj, XMMatrixTranspose(vp));
        m_Context->UpdateSubresource(m_DecalCB, 0, nullptr, &cb, 0, 0);

        ID3D11ShaderResourceView* srv = m_Textures[d.textureIndex].srv;
        m_Context->PSSetShaderResources(0, 1, &srv);

        m_Context->Draw(vi, 0);
    }

    // Restore previous state
    m_Context->OMSetBlendState(prevBlend, prevBlendFactor, prevSampleMask);
    if (prevBlend) prevBlend->Release();
    m_Context->OMSetDepthStencilState(prevDepth, prevStencilRef);
    if (prevDepth) prevDepth->Release();
    m_Context->RSSetState(prevRS);
    if (prevRS) prevRS->Release();
}

void GroundDecalSystem::RenderEditorPaintDisks(const std::vector<DirectX::XMFLOAT4>& disks,
                                               const DirectX::XMMATRIX& view,
                                               const DirectX::XMMATRIX& proj,
                                               const Homec::Renderer::Terrain* terrain,
                                               const DirectX::XMFLOAT3& terrainOffset,
                                               const DirectX::XMFLOAT4& color)
{
    if (!m_Context || !m_DecalVS || !m_SolidPaintPS || !m_DecalVB || !m_DecalCB || !m_PaintCB || disks.empty())
        return;

    ID3D11BlendState* prevBlend = nullptr;
    FLOAT prevBlendFactor[4];
    UINT  prevSampleMask;
    m_Context->OMGetBlendState(&prevBlend, prevBlendFactor, &prevSampleMask);

    ID3D11DepthStencilState* prevDepth = nullptr;
    UINT prevStencilRef;
    m_Context->OMGetDepthStencilState(&prevDepth, &prevStencilRef);

    ID3D11RasterizerState* prevRS = nullptr;
    m_Context->RSGetState(&prevRS);

    m_Context->IASetInputLayout(m_DecalLayout);
    m_Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    UINT stride = sizeof(DecalVertex);
    UINT offset = 0;
    m_Context->IASetVertexBuffers(0, 1, &m_DecalVB, &stride, &offset);

    m_Context->VSSetShader(m_DecalVS, nullptr, 0);
    m_Context->PSSetShader(m_SolidPaintPS, nullptr, 0);
    m_Context->VSSetConstantBuffers(0, 1, &m_DecalCB);
    m_Context->PSSetConstantBuffers(1, 1, &m_PaintCB);

    float blendFactor[4] = { 0, 0, 0, 0 };
    m_Context->OMSetBlendState(m_AlphaBlendState, blendFactor, 0xFFFFFFFF);
    m_Context->OMSetDepthStencilState(m_DecalDepthState, 0);
    m_Context->RSSetState(m_NoCullRS);

    XMMATRIX vp = view * proj;
    CBDecal cb;
    XMStoreFloat4x4(&cb.WorldViewProj, XMMatrixTranspose(vp));
    m_Context->UpdateSubresource(m_DecalCB, 0, nullptr, &cb, 0, 0);

    CBPaint paintCb;
    paintCb.Color = color;
    m_Context->UpdateSubresource(m_PaintCB, 0, nullptr, &paintCb, 0, 0);

    static constexpr float PAINT_HEIGHT_OFFSET = 0.035f;
    static constexpr int SUB_DIV   = 8;
    static constexpr int MAX_VERTS = SUB_DIV * SUB_DIV * 6;

    for (const auto& disk : disks)
    {
        const float size = (std::max)(0.1f, disk.w * 2.0f);
        DecalVertex verts[MAX_VERTS];
        int vi = 0;

        for (int row = 0; row < SUB_DIV; row++)
        {
            for (int col = 0; col < SUB_DIV; col++)
            {
                float u0 = (float)col       / SUB_DIV;
                float u1 = (float)(col + 1) / SUB_DIV;
                float v0 = (float)row       / SUB_DIV;
                float v1 = (float)(row + 1) / SUB_DIV;

                float lx[4] = { u0 - 0.5f, u0 - 0.5f, u1 - 0.5f, u1 - 0.5f };
                float lz[4] = { v0 - 0.5f, v1 - 0.5f, v1 - 0.5f, v0 - 0.5f };

                XMFLOAT2 uv[4] = {
                    { u0, 1.0f - v0 },
                    { u0, 1.0f - v1 },
                    { u1, 1.0f - v1 },
                    { u1, 1.0f - v0 },
                };

                XMFLOAT3 wp[4];
                for (int k = 0; k < 4; k++)
                {
                    const float wx = disk.x + lx[k] * size;
                    const float wz = disk.z + lz[k] * size;

                    float wy;
                    if (terrain)
                    {
                        wy = terrain->GetHeightAtWorld(wx - terrainOffset.x, wz - terrainOffset.z)
                           + terrainOffset.y + PAINT_HEIGHT_OFFSET;
                    }
                    else
                    {
                        wy = disk.y + PAINT_HEIGHT_OFFSET;
                    }
                    wp[k] = { wx, wy, wz };
                }

                verts[vi++] = { wp[0], uv[0] };
                verts[vi++] = { wp[1], uv[1] };
                verts[vi++] = { wp[2], uv[2] };
                verts[vi++] = { wp[0], uv[0] };
                verts[vi++] = { wp[2], uv[2] };
                verts[vi++] = { wp[3], uv[3] };
            }
        }

        D3D11_MAPPED_SUBRESOURCE mapped{};
        HRESULT hr = m_Context->Map(m_DecalVB, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        if (SUCCEEDED(hr))
        {
            memcpy(mapped.pData, verts, sizeof(DecalVertex) * vi);
            m_Context->Unmap(m_DecalVB, 0);
            m_Context->Draw(vi, 0);
        }
    }

    m_Context->OMSetBlendState(prevBlend, prevBlendFactor, prevSampleMask);
    if (prevBlend) prevBlend->Release();
    m_Context->OMSetDepthStencilState(prevDepth, prevStencilRef);
    if (prevDepth) prevDepth->Release();
    m_Context->RSSetState(prevRS);
    if (prevRS) prevRS->Release();
}

// ============================================================
//  Shutdown
// ============================================================
void GroundDecalSystem::Shutdown()
{
    ReleaseTextures();
    m_Decals.clear();

    if (m_NoCullRS)        { m_NoCullRS->Release();        m_NoCullRS = nullptr; }
    if (m_DecalSampler)    { m_DecalSampler->Release();    m_DecalSampler = nullptr; }
    if (m_DecalDepthState) { m_DecalDepthState->Release(); m_DecalDepthState = nullptr; }
    if (m_AlphaBlendState) { m_AlphaBlendState->Release(); m_AlphaBlendState = nullptr; }
    if (m_PaintCB)         { m_PaintCB->Release();         m_PaintCB = nullptr; }
    if (m_DecalCB)         { m_DecalCB->Release();         m_DecalCB = nullptr; }
    if (m_DecalVB)         { m_DecalVB->Release();         m_DecalVB = nullptr; }
    if (m_DecalLayout)     { m_DecalLayout->Release();     m_DecalLayout = nullptr; }
    if (m_SolidPaintPS)    { m_SolidPaintPS->Release();    m_SolidPaintPS = nullptr; }
    if (m_DecalPS)         { m_DecalPS->Release();         m_DecalPS = nullptr; }
    if (m_DecalVS)         { m_DecalVS->Release();         m_DecalVS = nullptr; }

    m_Device  = nullptr;
    m_Context = nullptr;
}

void GroundDecalSystem::ReleaseTextures()
{
    for (auto& t : m_Textures)
    {
        if (t.srv) { t.srv->Release(); t.srv = nullptr; }
    }
    m_Textures.clear();
}
