#include "Homec/Renderer/GrassRenderer.h"
#include "Homec/Renderer/Terrain.h"
#include "WICTextureLoader.h"
#include <wincodec.h>
#include <d3dcompiler.h>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <cmath>

#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "windowscodecs.lib")


using namespace DirectX;
using namespace Homec::Renderer;

// Deterministik hash — pozisyon jitter ve rotasyon icin
static float HashFloat(int x, int y, int seed = 0)
{
    int n = x * 374761393 + y * 668265263 + seed * 1013904223;
    n = (n ^ (n >> 13)) * 1274126177;
    n = n ^ (n >> 16);
    return (float)(n & 0x7FFFFFFF) / (float)0x7FFFFFFF;
}

// Colormap'i RGBA olarak oku (WIC ile)
static bool ReadColormapRGBA(const std::wstring& filepath,
                             std::vector<uint8_t>& outPixels,
                             int& outWidth, int& outHeight)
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
    outWidth  = (int)w;
    outHeight = (int)h;

    IWICFormatConverter* converter = nullptr;
    factory->CreateFormatConverter(&converter);
    converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA,
        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);

    outPixels.resize(w * h * 4);
    converter->CopyPixels(nullptr, w * 4, (UINT)outPixels.size(), outPixels.data());

    converter->Release();
    frame->Release();
    decoder->Release();
    factory->Release();
    return true;
}

// ==================== Initialize ====================

bool GrassRenderer::Initialize(ID3D11Device* device,
                                ID3D11DeviceContext* context,
                                const std::wstring& colormapPath,
                                const std::wstring& grassTexPath,
                                const Terrain* terrain,
                                int spacing,
                                float grassScale,
                                const std::string& modelPath)
{
    m_GrassScale = grassScale;
    m_Terrain    = terrain;
    m_Device     = device;
    m_Spacing    = spacing;

    if (!CreatePipeline(device))
    {
        OutputDebugStringA("[GrassRenderer] Pipeline olusturulamadi!\n");
        return false;
    }

    // OBJ model verildi ise yukle, yoksa dahili cross-billboard kullan
    if (!modelPath.empty())
    {
        if (!LoadGrassModel(device, modelPath))
        {
            OutputDebugStringA("[GrassRenderer] Model yuklenemedi, fallback quad kullaniliyor\n");
            if (!CreateFallbackQuad(device)) return false;
        }
    }
    else
    {
        if (!CreateFallbackQuad(device)) return false;
    }

    if (!GenerateInstances(device, colormapPath, terrain, spacing))
    {
        OutputDebugStringA("[GrassRenderer] Instance'lar olusturulamadi!\n");
        return false;
    }

    // Grass texture yukle
    HRESULT hr = CreateWICTextureFromFile(device, context,
        grassTexPath.c_str(), nullptr, m_GrassTexture.GetAddressOf());
    if (FAILED(hr))
    {
        OutputDebugStringA("[GrassRenderer] Grass texture yuklenemedi!\n");
        return false;
    }

    // Sampler
    D3D11_SAMPLER_DESC sd{};
    sd.Filter   = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    sd.MinLOD = 0;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    device->CreateSamplerState(&sd, m_Sampler.GetAddressOf());

    // No-cull rasterizer (cim her iki taraftan gorunsun)
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.FrontCounterClockwise = FALSE;
    rd.DepthClipEnable = TRUE;
    device->CreateRasterizerState(&rd, m_NoCullRS.GetAddressOf());

    OutputDebugStringA(("[GrassRenderer] Hazir: " +
        std::to_string(m_InstanceCount) + " cim parcasi\n").c_str());
    return true;
}

// ==================== Pipeline (Shaders + Geometry) ====================

bool GrassRenderer::CreatePipeline(ID3D11Device* device)
{
    // ---------- Vertex Shader (instanced, uniform scale) ----------
    const char* vsCode = R"(
        cbuffer CBGrass : register(b0)
        {
            matrix viewProj;
            matrix world;
            float4 grassParams; // x=scale
        };

        struct VS_IN
        {
            float3 localPos : POSITION;
            float2 tex      : TEXCOORD;
            float3 instPos  : INST_POS;
            float  instRot  : INST_ROT;
        };

        struct PS_IN
        {
            float4 pos      : SV_POSITION;
            float2 tex      : TEXCOORD0;
            float3 worldPos : TEXCOORD1;
        };

        PS_IN main(VS_IN input)
        {
            float s = grassParams.x;

            // Uniform scale
            float3 scaled = input.localPos * s;

            // Y ekseni etrafinda rastgele donus
            float cosR = cos(input.instRot);
            float sinR = sin(input.instRot);
            float3 rotated;
            rotated.x = scaled.x * cosR - scaled.z * sinR;
            rotated.y = scaled.y;
            rotated.z = scaled.x * sinR + scaled.z * cosR;

            // Instance dunya pozisyonuna ekle
            float3 wp = rotated + input.instPos;
            wp = mul(float4(wp, 1), world).xyz;

            PS_IN o;
            o.pos      = mul(float4(wp, 1), viewProj);
            o.tex      = input.tex;
            o.worldPos = wp;
            return o;
        }
    )";

    // ---------- Pixel Shader (alpha-test + aydinlatma + fog + tonemap) ----------
    const char* psCode = R"(
        #define MAX_POINT_LIGHTS 4
        #define MAX_SPOT_LIGHTS  2

        struct PointLight
        {
            float3 Position; float Range;
            float3 Color;    float Intensity;
        };
        struct SpotLight
        {
            float3 Position;  float Range;
            float3 Direction; float InnerCos;
            float3 Color;     float OuterCos;
        };

        cbuffer CBLighting : register(b1)
        {
            float4     dirLightDir;
            float4     dirLightColor;
            float4     ambientColor;
            float4     cameraPos;
            PointLight pointLights[MAX_POINT_LIGHTS];
            SpotLight  spotLights[MAX_SPOT_LIGHTS];
            float4     lightCounts;
            matrix     lightViewProj;
            float4     shadowParams;
            float4     fogParams;
            float4     fogColor;
        };

        Texture2D    grassTex  : register(t0);
        Texture2D    texShadow : register(t6);
        SamplerState samp      : register(s0);
        SamplerComparisonState shadowSamp : register(s1);

        struct PS_IN
        {
            float4 pos      : SV_POSITION;
            float2 tex      : TEXCOORD0;
            float3 worldPos : TEXCOORD1;
        };

        float4 main(PS_IN input) : SV_Target
        {
            // Mipmap-stable alpha test. Uzaklasinca alt mip'ler cim seritlerini
            // birlestirip ortalama luminance'i siyah->gri'ye yuklitiyor, bu da
            // "lum < 0.08" esiginin piksel piksel acilip kapanmasina (karinca-
            // lanma) yol aciyordu. Cozum: discard kararini top-mip'ten al,
            // renk icin normal mip kullan, kenari da smoothstep ile yumusat.
            float4 color  = grassTex.Sample(samp, input.tex);
            float4 colorT = grassTex.SampleLevel(samp, input.tex, 0.0);

            float lumT = dot(colorT.rgb, float3(0.299, 0.587, 0.114));
            if (lumT < 0.08) discard;

            // Kenar yumusatma: top-mip luminance ile alpha soften
            float edge = smoothstep(0.08, 0.25, lumT);
            color.a *= edge;
            color.rgb = lerp(colorT.rgb, color.rgb, edge);

            // Shadow
            float shadowFactor = 1.0;
            if (shadowParams.z > 0.5)
            {
                float4 lightSpacePos = mul(float4(input.worldPos, 1), lightViewProj);
                float3 sc = lightSpacePos.xyz / lightSpacePos.w;
                sc.x =  sc.x * 0.5 + 0.5;
                sc.y = -sc.y * 0.5 + 0.5;
                if (sc.x >= 0.0 && sc.x <= 1.0 && sc.y >= 0.0 && sc.y <= 1.0 && sc.z >= 0.0 && sc.z <= 1.0)
                {
                    float texelSize = 1.0 / shadowParams.y;
                    float shadow = 0.0;
                    [unroll] for (int x = -1; x <= 1; x++)
                    {
                        [unroll] for (int y = -1; y <= 1; y++)
                        {
                            shadow += texShadow.SampleCmpLevelZero(
                                shadowSamp,
                                sc.xy + float2(x, y) * texelSize,
                                sc.z - shadowParams.x);
                        }
                    }
                    shadowFactor = shadow / 9.0;
                }
            }

            // Basit directional lighting
            float3 L = normalize(-dirLightDir.xyz);
            float NdotL = saturate(dot(float3(0, 1, 0), L));
            float3 lighting = ambientColor.rgb + dirLightColor.rgb * NdotL * 0.7 * shadowFactor;

            float3 finalColor = color.rgb * lighting;

            // Hafif parlaklik duzetmesi
            finalColor = pow(saturate(finalColor), 0.75);

            // --- Distance fog (FogSettings, renderer-side) ---
            // fogParams: x=start y=end z=density w=enabled(1/0)
            if (fogParams.w > 0.5 && fogParams.y > fogParams.x)
            {
                float eyeDist = length(cameraPos.xyz - input.worldPos);
                float fogF = saturate((eyeDist - fogParams.x) / (fogParams.y - fogParams.x));
                fogF = saturate(fogF * fogParams.z);
                finalColor = lerp(finalColor, fogColor.rgb, fogF);
            }

            return float4(finalColor, 1.0);
        }
    )";

    ID3DBlob* vsBlob  = nullptr;
    ID3DBlob* psBlob  = nullptr;
    ID3DBlob* errBlob = nullptr;

    HRESULT hr = D3DCompile(vsCode, strlen(vsCode), nullptr, nullptr, nullptr,
        "main", "vs_5_0", 0, 0, &vsBlob, &errBlob);
    if (FAILED(hr))
    {
        if (errBlob) {
            OutputDebugStringA("[GrassRenderer] VS hata: ");
            OutputDebugStringA((const char*)errBlob->GetBufferPointer());
            errBlob->Release();
        }
        return false;
    }

    hr = D3DCompile(psCode, strlen(psCode), nullptr, nullptr, nullptr,
        "main", "ps_5_0", 0, 0, &psBlob, &errBlob);
    if (FAILED(hr))
    {
        if (errBlob) {
            OutputDebugStringA("[GrassRenderer] PS hata: ");
            OutputDebugStringA((const char*)errBlob->GetBufferPointer());
            errBlob->Release();
        }
        vsBlob->Release();
        return false;
    }

    device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(),
        nullptr, m_VS.GetAddressOf());
    device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(),
        nullptr, m_PS.GetAddressOf());

    // Input layout: per-vertex (slot 0) + per-instance (slot 1)
    D3D11_INPUT_ELEMENT_DESC layout[] =
    {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D11_INPUT_PER_VERTEX_DATA,   0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA,   0},
        {"INST_POS", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1,  0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INST_ROT", 0, DXGI_FORMAT_R32_FLOAT,       1, 12, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };

    hr = device->CreateInputLayout(layout, 4,
        vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(),
        m_InputLayout.GetAddressOf());

    vsBlob->Release();
    psBlob->Release();
    if (FAILED(hr)) return false;

    // Constant buffer
    D3D11_BUFFER_DESC cbd{};
    cbd.Usage     = D3D11_USAGE_DEFAULT;
    cbd.ByteWidth = sizeof(CBGrass);
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    device->CreateBuffer(&cbd, nullptr, m_ConstantBuffer.GetAddressOf());

    return true;
}

// ==================== OBJ Model Yukleme (Assimp) ====================

bool GrassRenderer::LoadGrassModel(ID3D11Device* device, const std::string& modelPath)
{
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(modelPath,
        aiProcess_Triangulate | aiProcess_FlipUVs | aiProcess_GenNormals);

    if (!scene || !scene->mRootNode || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE))
    {
        OutputDebugStringA("[GrassRenderer] Assimp hata: ");
        OutputDebugStringA(importer.GetErrorString());
        OutputDebugStringA("\n");
        return false;
    }

    // Tum mesh'leri birlestir
    std::vector<GrassVertex> vertices;
    std::vector<UINT> indices;
    UINT vertexOffset = 0;

    for (unsigned int m = 0; m < scene->mNumMeshes; m++)
    {
        aiMesh* mesh = scene->mMeshes[m];

        for (unsigned int v = 0; v < mesh->mNumVertices; v++)
        {
            GrassVertex gv{};
            gv.Position = { mesh->mVertices[v].x, mesh->mVertices[v].y, mesh->mVertices[v].z };
            if (mesh->mTextureCoords[0])
                gv.TexCoord = { mesh->mTextureCoords[0][v].x, mesh->mTextureCoords[0][v].y };
            vertices.push_back(gv);
        }

        for (unsigned int f = 0; f < mesh->mNumFaces; f++)
            for (unsigned int j = 0; j < mesh->mFaces[f].mNumIndices; j++)
                indices.push_back(vertexOffset + mesh->mFaces[f].mIndices[j]);

        vertexOffset += mesh->mNumVertices;
    }

    // Bounding box hesapla ve tabani Y=0'a hizala
    float minY = FLT_MAX;
    for (auto& v : vertices)
        if (v.Position.y < minY) minY = v.Position.y;
    for (auto& v : vertices)
        v.Position.y -= minY;

    m_IndexCount = (UINT)indices.size();

    OutputDebugStringA(("[GrassRenderer] OBJ yuklendi: " +
        std::to_string(vertices.size()) + " vertex, " +
        std::to_string(m_IndexCount / 3) + " tri\n").c_str());

    // Vertex buffer
    D3D11_BUFFER_DESC vbd{};
    vbd.Usage     = D3D11_USAGE_DEFAULT;
    vbd.ByteWidth = (UINT)(sizeof(GrassVertex) * vertices.size());
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vData{};
    vData.pSysMem = vertices.data();
    device->CreateBuffer(&vbd, &vData, m_VertexBuffer.GetAddressOf());

    // Index buffer
    D3D11_BUFFER_DESC ibd{};
    ibd.Usage     = D3D11_USAGE_DEFAULT;
    ibd.ByteWidth = (UINT)(sizeof(UINT) * indices.size());
    ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA iData{};
    iData.pSysMem = indices.data();
    device->CreateBuffer(&ibd, &iData, m_IndexBuffer.GetAddressOf());

    return true;
}

// ==================== Fallback Cross-Billboard ====================

bool GrassRenderer::CreateFallbackQuad(ID3D11Device* device)
{
    // Fallback boyutlari: tipik 3DS Max cim modeli olcegine uyumlu (yuzlerce birim).
    // grassScale (ornegin 0.004) ile carpilinca makul dunya boyutu olusur.
    const float W = 75.0f;   // yarim genislik
    const float H = 200.0f;  // yukseklik

    GrassVertex vertices[] =
    {
        // Quad 1 (X ekseni boyunca)
        {{ -W,  0.0f, 0.0f }, { 0.0f, 1.0f }},
        {{  W,  0.0f, 0.0f }, { 1.0f, 1.0f }},
        {{  W,  H,    0.0f }, { 1.0f, 0.0f }},
        {{ -W,  H,    0.0f }, { 0.0f, 0.0f }},
        // Quad 2 (Z ekseni boyunca)
        {{ 0.0f, 0.0f, -W }, { 0.0f, 1.0f }},
        {{ 0.0f, 0.0f,  W }, { 1.0f, 1.0f }},
        {{ 0.0f, H,     W }, { 1.0f, 0.0f }},
        {{ 0.0f, H,    -W }, { 0.0f, 0.0f }},
    };

    UINT indices[] =
    {
        0, 1, 2,  0, 2, 3,
        4, 5, 6,  4, 6, 7,
    };
    m_IndexCount = 12;

    D3D11_BUFFER_DESC vbd{};
    vbd.Usage     = D3D11_USAGE_DEFAULT;
    vbd.ByteWidth = sizeof(vertices);
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vData{};
    vData.pSysMem = vertices;
    device->CreateBuffer(&vbd, &vData, m_VertexBuffer.GetAddressOf());

    D3D11_BUFFER_DESC ibd{};
    ibd.Usage     = D3D11_USAGE_DEFAULT;
    ibd.ByteWidth = sizeof(indices);
    ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA iData{};
    iData.pSysMem = indices;
    device->CreateBuffer(&ibd, &iData, m_IndexBuffer.GetAddressOf());

    return true;
}

// ==================== Instance Uretimi ====================

bool GrassRenderer::GenerateInstances(ID3D11Device* device,
                                       const std::wstring& colormapPath,
                                       const Terrain* terrain,
                                       int spacing)
{
    std::vector<uint8_t> pixels;
    int cmW = 0, cmH = 0;
    if (!ReadColormapRGBA(colormapPath, pixels, cmW, cmH))
    {
        OutputDebugStringA("[GrassRenderer] Colormap okunamadi!\n");
        return false;
    }

    int terrainW = terrain->GetWidth();
    int terrainH = terrain->GetHeight();
    float worldScale = terrain->GetWorldScale();
    float halfW = (terrainW - 1) * worldScale * 0.5f;
    float halfH = (terrainH - 1) * worldScale * 0.5f;

    std::vector<GrassInstance> instances;
    instances.reserve((cmW / spacing) * (cmH / spacing) / 2);

    for (int py = 0; py < cmH; py += spacing)
    {
        for (int px = 0; px < cmW; px += spacing)
        {
            int idx = (py * cmW + px) * 4;
            uint8_t r = pixels[idx + 0];
            uint8_t g = pixels[idx + 1];
            uint8_t b = pixels[idx + 2];

            // Cim yerlestirme kosulu: cok koyu (su/golge) ve cok acik (kaya/kar) alanlari atla
            float lum = (r * 0.299f + g * 0.587f + b * 0.114f);
            if (lum < 30.0f || lum > 240.0f) continue;

            // Colormap UV -> dunya koordinati
            float u = (float)px / (float)(cmW - 1);
            float v = (float)py / (float)(cmH - 1);

            float worldX = u * (terrainW - 1) * worldScale - halfW;
            float worldZ = v * (terrainH - 1) * worldScale - halfH;

            // Grid hucresinde rastgele kaydirma
            float cellSize = (float)spacing * worldScale *
                             ((float)(terrainW - 1) / (float)(cmW - 1));
            worldX += (HashFloat(px, py, 0) - 0.5f) * cellSize * 0.8f;
            worldZ += (HashFloat(px, py, 1) - 0.5f) * cellSize * 0.8f;

            float worldY = terrain->GetHeightAtWorld(worldX, worldZ);

            GrassInstance inst;
            inst.Position = { worldX, worldY, worldZ };
            inst.Rotation = HashFloat(px, py, 2) * 6.2831853f;
            instances.push_back(inst);
        }
    }

    m_InstanceCount = (UINT)instances.size();
    if (m_InstanceCount == 0)
    {
        OutputDebugStringA("[GrassRenderer] Yesil alan bulunamadi!\n");
        return false;
    }

    OutputDebugStringA(("[GrassRenderer] " + std::to_string(m_InstanceCount) +
        " instance olusturuldu (colormap " + std::to_string(cmW) + "x" +
        std::to_string(cmH) + ", spacing=" + std::to_string(spacing) + ")\n").c_str());

    D3D11_BUFFER_DESC instBd{};
    instBd.Usage     = D3D11_USAGE_DEFAULT;
    instBd.ByteWidth = sizeof(GrassInstance) * m_InstanceCount;
    instBd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA instData{};
    instData.pSysMem = instances.data();
    device->CreateBuffer(&instBd, &instData, m_InstanceBuffer.GetAddressOf());

    return true;
}

// ==================== Draw ====================

void GrassRenderer::Draw(ID3D11DeviceContext* context,
                          const XMMATRIX& world,
                          const XMMATRIX& view,
                          const XMMATRIX& proj,
                          ID3D11Buffer* lightBuffer)
{
    if (m_InstanceCount == 0) return;

    // Constant buffer guncelle
    CBGrass cb{};
    XMStoreFloat4x4(&cb.ViewProj, XMMatrixTranspose(view * proj));
    XMStoreFloat4x4(&cb.World, XMMatrixTranspose(world));
    cb.GrassParams = { m_GrassScale, 0.0f, 0.0f, 0.0f };

    context->UpdateSubresource(m_ConstantBuffer.Get(), 0, nullptr, &cb, 0, 0);

    // Pipeline
    context->IASetInputLayout(m_InputLayout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    ID3D11Buffer* buffers[] = { m_VertexBuffer.Get(), m_InstanceBuffer.Get() };
    UINT strides[] = { sizeof(GrassVertex), sizeof(GrassInstance) };
    UINT offsets[] = { 0, 0 };
    context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
    context->IASetIndexBuffer(m_IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);

    context->VSSetShader(m_VS.Get(), nullptr, 0);
    context->PSSetShader(m_PS.Get(), nullptr, 0);

    ID3D11Buffer* vsCBs[] = { m_ConstantBuffer.Get() };
    context->VSSetConstantBuffers(0, 1, vsCBs);
    context->PSSetConstantBuffers(1, 1, &lightBuffer);

    ID3D11ShaderResourceView* srv = m_GrassTexture.Get();
    context->PSSetShaderResources(0, 1, &srv);
    ID3D11SamplerState* samp = m_Sampler.Get();
    context->PSSetSamplers(0, 1, &samp);

    // No-cull rasterizer
    ID3D11RasterizerState* prevRS = nullptr;
    context->RSGetState(&prevRS);
    context->RSSetState(m_NoCullRS.Get());

    // Instanced draw
    context->DrawIndexedInstanced(m_IndexCount, m_InstanceCount, 0, 0, 0);

    // Onceki rasterizer state'i geri yukle
    context->RSSetState(prevRS);
    if (prevRS) prevRS->Release();
}

// ==================== Zone Yonetimi ====================

void GrassRenderer::AddZone(const XMFLOAT3& center, float radius)
{
    GrassZone zone;
    zone.Center = center;
    zone.Radius = radius;
    m_Zones.push_back(zone);
}

void GrassRenderer::RemoveNearestZone(const XMFLOAT3& pos)
{
    if (m_Zones.empty()) return;

    size_t nearest = 0;
    float bestDist = FLT_MAX;
    for (size_t i = 0; i < m_Zones.size(); i++)
    {
        float dx = m_Zones[i].Center.x - pos.x;
        float dz = m_Zones[i].Center.z - pos.z;
        float d  = dx * dx + dz * dz;
        if (d < bestDist) { bestDist = d; nearest = i; }
    }
    m_Zones.erase(m_Zones.begin() + nearest);
}

void GrassRenderer::ClearZones()
{
    m_Zones.clear();
}

bool GrassRenderer::RebuildFromZones(ID3D11Device* device)
{
    if (!m_Terrain || m_Zones.empty())
    {
        m_InstanceCount = 0;
        m_InstanceBuffer.Reset();
        return true;
    }

    float worldScale = m_Terrain->GetWorldScale();
    float gridStep   = (float)m_Spacing * worldScale;
    if (gridStep < 0.5f) gridStep = 0.5f;

    std::vector<GrassInstance> instances;
    instances.reserve(m_Zones.size() * 500);

    for (const auto& zone : m_Zones)
    {
        float r = zone.Radius;
        float r2 = r * r;

        // Zone bounding box icinde grid tara
        float startX = zone.Center.x - r;
        float endX   = zone.Center.x + r;
        float startZ = zone.Center.z - r;
        float endZ   = zone.Center.z + r;

        for (float gz = startZ; gz <= endZ; gz += gridStep)
        {
            for (float gx = startX; gx <= endX; gx += gridStep)
            {
                float dx = gx - zone.Center.x;
                float dz = gz - zone.Center.z;
                if (dx * dx + dz * dz > r2) continue;

                // Grid noktasini tamsayiya cevir (hash icin)
                int ix = (int)(gx * 10.0f);
                int iz = (int)(gz * 10.0f);

                float worldX = gx + (HashFloat(ix, iz, 0) - 0.5f) * gridStep * 0.8f;
                float worldZ = gz + (HashFloat(ix, iz, 1) - 0.5f) * gridStep * 0.8f;
                float worldY = m_Terrain->GetHeightAtWorld(worldX, worldZ);

                GrassInstance inst;
                inst.Position = { worldX, worldY, worldZ };
                inst.Rotation = HashFloat(ix, iz, 2) * 6.2831853f;
                instances.push_back(inst);
            }
        }
    }

    m_InstanceCount = (UINT)instances.size();
    m_InstanceBuffer.Reset();

    if (m_InstanceCount == 0) return true;

    D3D11_BUFFER_DESC instBd{};
    instBd.Usage     = D3D11_USAGE_DEFAULT;
    instBd.ByteWidth = sizeof(GrassInstance) * m_InstanceCount;
    instBd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA instData{};
    instData.pSysMem = instances.data();
    device->CreateBuffer(&instBd, &instData, m_InstanceBuffer.GetAddressOf());

    OutputDebugStringA(("[GrassRenderer] Zone rebuild: " +
        std::to_string(m_InstanceCount) + " instance, " +
        std::to_string(m_Zones.size()) + " zone\n").c_str());
    return true;
}
