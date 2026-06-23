#include "Homec/Renderer/ObjModelLoader.h"
#include "Homec/Renderer/Model.h"
#include "WICTextureLoader.h"

#include <fstream>
#include <sstream>
#include <filesystem>
#include <algorithm>

using namespace DirectX;
using namespace Homec::Renderer;
using Microsoft::WRL::ComPtr;

// ====================================================================
//  Utility
// ====================================================================
std::string ObjModelLoader::NormalizePath(const std::string& path)
{
    std::string out = path;
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

static std::string Trim(const std::string& s)
{
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

void ObjModelLoader::Clear()
{
    m_Positions.clear();
    m_TexCoords.clear();
    m_Normals.clear();
    m_Groups.clear();
    m_Materials.clear();
    m_BaseDir.clear();
}

// ====================================================================
//  Load — ana giris noktasi
// ====================================================================
bool ObjModelLoader::Load(const std::string& filepath,
                          ID3D11Device* device,
                          std::vector<SubMesh>& outSubMeshes)
{
    Clear();

    m_BaseDir = NormalizePath(
        std::filesystem::path(filepath).parent_path().string());
    if (!m_BaseDir.empty() && m_BaseDir.back() != '/')
        m_BaseDir += '/';

    OutputDebugStringA(("[ObjLoader] Yukleniyor: " + filepath + "\n").c_str());
    OutputDebugStringA(("[ObjLoader] Base dir  : " + m_BaseDir + "\n").c_str());

    // 1) OBJ parse
    if (!ParseObjFile(filepath))
    {
        OutputDebugStringA("[ObjLoader] OBJ parse basarisiz!\n");
        return false;
    }

    OutputDebugStringA(("[ObjLoader] Positions : " + std::to_string(m_Positions.size()) + "\n").c_str());
    OutputDebugStringA(("[ObjLoader] TexCoords : " + std::to_string(m_TexCoords.size()) + "\n").c_str());
    OutputDebugStringA(("[ObjLoader] Normals   : " + std::to_string(m_Normals.size()) + "\n").c_str());
    OutputDebugStringA(("[ObjLoader] Groups    : " + std::to_string(m_Groups.size()) + "\n").c_str());
    OutputDebugStringA(("[ObjLoader] Materials : " + std::to_string(m_Materials.size()) + "\n").c_str());

    // 2) Her group icin SubMesh olustur
    for (const auto& group : m_Groups)
    {
        if (group.Faces.empty()) continue;

        // Vertex ve index olustur (face vertex'leri unique Vertex'e donustur)
        std::vector<Vertex> vertices;
        std::vector<UINT> indices;

        // map: (v, vt, vn) -> index
        struct FaceKey {
            int v, vt, vn;
            bool operator==(const FaceKey& o) const {
                return v == o.v && vt == o.vt && vn == o.vn;
            }
        };
        struct FaceKeyHash {
            size_t operator()(const FaceKey& k) const {
                return std::hash<int>()(k.v) ^ (std::hash<int>()(k.vt) << 10)
                       ^ (std::hash<int>()(k.vn) << 20);
            }
        };
        std::unordered_map<FaceKey, UINT, FaceKeyHash> vertexMap;

        // Material'den diffuse color al
        XMFLOAT4 diffuseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        auto matIt = m_Materials.find(group.MaterialName);
        if (matIt != m_Materials.end())
        {
            diffuseColor = { matIt->second.Kd.x, matIt->second.Kd.y, matIt->second.Kd.z, 1.0f };
        }

        for (const auto& fv : group.Faces)
        {
            FaceKey key{ fv.V, fv.Vt, fv.Vn };
            auto it = vertexMap.find(key);
            if (it != vertexMap.end())
            {
                indices.push_back(it->second);
            }
            else
            {
                Vertex vert{};

                // Position
                if (fv.V >= 0 && fv.V < static_cast<int>(m_Positions.size()))
                    vert.Position = m_Positions[fv.V];

                // Normal
                if (fv.Vn >= 0 && fv.Vn < static_cast<int>(m_Normals.size()))
                    vert.Normal = m_Normals[fv.Vn];

                // TexCoord
                if (fv.Vt >= 0 && fv.Vt < static_cast<int>(m_TexCoords.size()))
                    vert.TexCoord = m_TexCoords[fv.Vt];

                // Color (material diffuse)
                vert.Color = diffuseColor;

                UINT idx = static_cast<UINT>(vertices.size());
                vertices.push_back(vert);
                vertexMap[key] = idx;
                indices.push_back(idx);
            }
        }

        if (vertices.empty() || indices.empty()) continue;

        SubMesh sub;
        sub.IndexCount = static_cast<UINT>(indices.size());
        sub.IsDynamic = false;

        // Vertex buffer
        D3D11_BUFFER_DESC vbd{};
        vbd.ByteWidth = static_cast<UINT>(sizeof(Vertex) * vertices.size());
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbd.Usage = D3D11_USAGE_DEFAULT;
        D3D11_SUBRESOURCE_DATA vd{};
        vd.pSysMem = vertices.data();
        HRESULT hr = device->CreateBuffer(&vbd, &vd, &sub.VertexBuffer);
        if (FAILED(hr))
        {
            OutputDebugStringA("[ObjLoader] Vertex buffer olusturulamadi!\n");
            continue;
        }

        // Index buffer
        D3D11_BUFFER_DESC ibd{};
        ibd.ByteWidth = static_cast<UINT>(sizeof(UINT) * indices.size());
        ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
        ibd.Usage = D3D11_USAGE_DEFAULT;
        D3D11_SUBRESOURCE_DATA id{};
        id.pSysMem = indices.data();
        hr = device->CreateBuffer(&ibd, &id, &sub.IndexBuffer);
        if (FAILED(hr))
        {
            OutputDebugStringA("[ObjLoader] Index buffer olusturulamadi!\n");
            continue;
        }

        // Texture yukle (MTL'den map_Kd)
        if (matIt != m_Materials.end() && !matIt->second.MapKd.empty())
        {
            sub.DiffuseTexture = LoadTexture(matIt->second.MapKd, device);
            if (sub.DiffuseTexture)
            {
                OutputDebugStringA(("[ObjLoader] Texture yuklendi: " +
                    matIt->second.MapKd + " (mat: " + group.MaterialName + ")\n").c_str());
            }
        }

        outSubMeshes.push_back(std::move(sub));
    }

    OutputDebugStringA(("[ObjLoader] Toplam SubMesh: " +
        std::to_string(outSubMeshes.size()) + "\n").c_str());
    return !outSubMeshes.empty();
}

// ====================================================================
//  OBJ parser
// ====================================================================
bool ObjModelLoader::ParseObjFile(const std::string& filepath)
{
    std::ifstream file(filepath);
    if (!file.is_open())
    {
        OutputDebugStringA(("[ObjLoader] Dosya acilamadi: " + filepath + "\n").c_str());
        return false;
    }

    // Varsayilan bir grup baslatiyoruz
    m_Groups.push_back({});
    m_Groups.back().MaterialName = "";

    std::string line;
    while (std::getline(file, line))
    {
        line = Trim(line);
        if (line.empty() || line[0] == '#') continue;

        std::istringstream iss(line);
        std::string prefix;
        iss >> prefix;

        if (prefix == "v")
        {
            // Vertex position
            XMFLOAT3 pos{};
            iss >> pos.x >> pos.y >> pos.z;
            m_Positions.push_back(pos);
        }
        else if (prefix == "vt")
        {
            // Texture coordinate
            XMFLOAT2 tc{};
            iss >> tc.x >> tc.y;
            m_TexCoords.push_back(tc);
        }
        else if (prefix == "vn")
        {
            // Vertex normal
            XMFLOAT3 n{};
            iss >> n.x >> n.y >> n.z;
            m_Normals.push_back(n);
        }
        else if (prefix == "f")
        {
            // Face — triangulate polygon (fan triangulation)
            std::vector<ObjFaceVertex> faceVerts;
            std::string token;
            while (iss >> token)
            {
                faceVerts.push_back(ParseFaceToken(token));
            }

            // Fan triangulation: 0-1-2, 0-2-3, 0-3-4, ...
            auto& currentGroup = m_Groups.back();
            for (size_t i = 2; i < faceVerts.size(); i++)
            {
                currentGroup.Faces.push_back(faceVerts[0]);
                currentGroup.Faces.push_back(faceVerts[i - 1]);
                currentGroup.Faces.push_back(faceVerts[i]);
            }
        }
        else if (prefix == "mtllib")
        {
            // MTL dosya referansi
            std::string mtlFile;
            std::getline(iss >> std::ws, mtlFile);
            mtlFile = Trim(mtlFile);

            std::string mtlPath = m_BaseDir + NormalizePath(mtlFile);
            OutputDebugStringA(("[ObjLoader] MTL dosyasi: " + mtlPath + "\n").c_str());

            if (!ParseMtlFile(mtlPath))
            {
                OutputDebugStringA(("[ObjLoader] MTL parse basarisiz: " + mtlPath + "\n").c_str());
            }
        }
        else if (prefix == "usemtl")
        {
            // Material degistir — yeni grup baslat
            std::string matName;
            std::getline(iss >> std::ws, matName);
            matName = Trim(matName);

            // Mevcut grup bos ise ayni grubu kullan
            if (m_Groups.back().Faces.empty())
            {
                m_Groups.back().MaterialName = matName;
            }
            else
            {
                m_Groups.push_back({});
                m_Groups.back().MaterialName = matName;
            }
        }
        else if (prefix == "g" || prefix == "o")
        {
            // Group/object — material'i koruyarak yeni grup baslat
            std::string groupName;
            std::getline(iss >> std::ws, groupName);

            if (!m_Groups.back().Faces.empty())
            {
                std::string prevMat = m_Groups.back().MaterialName;
                m_Groups.push_back({});
                m_Groups.back().MaterialName = prevMat;
            }
        }
    }

    // Bos gruplari temizle
    m_Groups.erase(
        std::remove_if(m_Groups.begin(), m_Groups.end(),
            [](const ObjMeshGroup& g) { return g.Faces.empty(); }),
        m_Groups.end());

    return !m_Positions.empty();
}

// ====================================================================
//  Face token parser:  "v", "v/vt", "v/vt/vn", "v//vn"
// ====================================================================
ObjFaceVertex ObjModelLoader::ParseFaceToken(const std::string& token) const
{
    ObjFaceVertex fv;

    // '/' ile ayir
    std::vector<std::string> parts;
    std::stringstream ss(token);
    std::string part;
    while (std::getline(ss, part, '/'))
        parts.push_back(part);

    // v  (1-based -> 0-based, negatives for relative indexing)
    if (parts.size() >= 1 && !parts[0].empty())
    {
        int idx = std::stoi(parts[0]);
        fv.V = (idx > 0) ? idx - 1 : static_cast<int>(m_Positions.size()) + idx;
    }

    // vt
    if (parts.size() >= 2 && !parts[1].empty())
    {
        int idx = std::stoi(parts[1]);
        fv.Vt = (idx > 0) ? idx - 1 : static_cast<int>(m_TexCoords.size()) + idx;
    }

    // vn
    if (parts.size() >= 3 && !parts[2].empty())
    {
        int idx = std::stoi(parts[2]);
        fv.Vn = (idx > 0) ? idx - 1 : static_cast<int>(m_Normals.size()) + idx;
    }

    return fv;
}

// ====================================================================
//  MTL parser
// ====================================================================
bool ObjModelLoader::ParseMtlFile(const std::string& filepath)
{
    std::ifstream file(filepath);
    if (!file.is_open())
    {
        OutputDebugStringA(("[ObjLoader] MTL dosyasi acilamadi: " + filepath + "\n").c_str());
        return false;
    }

    ObjMaterial* currentMat = nullptr;
    std::string line;

    while (std::getline(file, line))
    {
        line = Trim(line);
        if (line.empty() || line[0] == '#') continue;

        std::istringstream iss(line);
        std::string prefix;
        iss >> prefix;

        if (prefix == "newmtl")
        {
            std::string matName;
            std::getline(iss >> std::ws, matName);
            matName = Trim(matName);

            m_Materials[matName] = ObjMaterial{};
            m_Materials[matName].Name = matName;
            currentMat = &m_Materials[matName];
        }
        else if (prefix == "Kd" && currentMat)
        {
            iss >> currentMat->Kd.x >> currentMat->Kd.y >> currentMat->Kd.z;
        }
        else if (prefix == "map_Kd" && currentMat)
        {
            std::string texPath;
            std::getline(iss >> std::ws, texPath);
            texPath = Trim(texPath);
            currentMat->MapKd = texPath;
        }
    }

    OutputDebugStringA(("[ObjLoader] MTL parse edildi: " +
        std::to_string(m_Materials.size()) + " material\n").c_str());
    return true;
}

// ====================================================================
//  Texture loader — WIC ile texture yukle
// ====================================================================
ComPtr<ID3D11ShaderResourceView> ObjModelLoader::LoadTexture(
    const std::string& texFilename, ID3D11Device* device) const
{
    ComPtr<ID3D11ShaderResourceView> srv;
    std::string normalizedName = NormalizePath(texFilename);

    // 1) Oncelikle tam yol dene (eger dosya adinda dizin bilgisi varsa)
    std::filesystem::path texPath;

    if (std::filesystem::path(normalizedName).is_absolute())
    {
        texPath = normalizedName;
    }
    else
    {
        texPath = std::filesystem::path(m_BaseDir) / normalizedName;
    }

    // 2) Dosya yoksa, yalniz dosya adini base dir icerisinde ara
    if (!std::filesystem::exists(texPath))
    {
        std::string filenameOnly = std::filesystem::path(normalizedName).filename().string();
        texPath = std::filesystem::path(m_BaseDir) / filenameOnly;

        OutputDebugStringA(("[ObjLoader] Texture yolu bulunamadi, fallback: " +
            texPath.string() + "\n").c_str());
    }

    // 3) Hala yoksa, alt dizinlerde recursive ara
    if (!std::filesystem::exists(texPath))
    {
        std::string filenameOnly = std::filesystem::path(normalizedName).filename().string();
        std::string lowerTarget = filenameOnly;
        std::transform(lowerTarget.begin(), lowerTarget.end(), lowerTarget.begin(), ::tolower);

        bool found = false;
        try
        {
            for (auto& entry : std::filesystem::recursive_directory_iterator(m_BaseDir))
            {
                if (!entry.is_regular_file()) continue;
                std::string entryName = entry.path().filename().string();
                std::string lowerEntry = entryName;
                std::transform(lowerEntry.begin(), lowerEntry.end(), lowerEntry.begin(), ::tolower);
                if (lowerEntry == lowerTarget)
                {
                    texPath = entry.path();
                    found = true;
                    break;
                }
            }
        }
        catch (...) {}

        if (!found)
        {
            OutputDebugStringA(("[ObjLoader] HATA: Texture bulunamadi: " +
                texFilename + "\n").c_str());
            return nullptr;
        }
    }

    // WIC ile yukle
    std::wstring wPath = texPath.wstring();
    // Pass immediate context so WICTextureLoader auto-generates a mip chain.
    // Without mips, high-frequency textures (trees, props) shimmer during
    // minification — the same "karincalanma" problem we fixed for Model.cpp.
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> ctx;
    device->GetImmediateContext(ctx.GetAddressOf());
    HRESULT hr = CreateWICTextureFromFile(
        device, ctx.Get(),
        wPath.c_str(),
        nullptr,
        srv.ReleaseAndGetAddressOf());

    if (FAILED(hr))
    {
        OutputDebugStringA(("[ObjLoader] HATA: Texture yuklenemedi (HRESULT=0x" +
            std::to_string(hr) + "): " + texPath.string() + "\n").c_str());
        return nullptr;
    }

    return srv;
}
