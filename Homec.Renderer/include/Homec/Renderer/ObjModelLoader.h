#pragma once
#include <d3d11.h>
#include <wrl/client.h>
#include <DirectXMath.h>
#include <string>
#include <vector>
#include <unordered_map>
#include "Mesh.h"

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    struct SubMesh;  // forward decl (Model.h)

    // MTL material tanimi
    struct ObjMaterial
    {
        std::string Name;
        DirectX::XMFLOAT3 Kd = { 1.0f, 1.0f, 1.0f };  // diffuse color
        std::string MapKd;                                // diffuse texture filename
    };

    // Face vertex indeksi (position/texcoord/normal)
    struct ObjFaceVertex
    {
        int V  = -1;  // position index  (1-based in file, 0-based after parse)
        int Vt = -1;  // texcoord index
        int Vn = -1;  // normal index
    };

    // Material'e gore gruplanmis face'ler
    struct ObjMeshGroup
    {
        std::string MaterialName;
        std::vector<ObjFaceVertex> Faces;   // her 3'lu bir ucgen
    };

    // ========================================================================
    //  ObjModelLoader — OBJ + MTL native parser
    // ========================================================================
    class HOMEC_RENDERER_API ObjModelLoader
    {
    public:
        ObjModelLoader() = default;

        // OBJ dosyasini parse et ve SubMesh dizisi olustur.
        // filepath : .obj dosyasinin tam yolu
        // device   : GPU buffer olusturmak icin D3D11 device
        // outSubMeshes: olusturulan SubMesh'ler buraya eklenir
        // Returns true on success.
        bool Load(const std::string& filepath,
                  ID3D11Device* device,
                  std::vector<SubMesh>& outSubMeshes);

        const std::vector<DirectX::XMFLOAT3>& GetPositions() const { return m_Positions; }

    private:
        // Raw OBJ data
        std::vector<DirectX::XMFLOAT3> m_Positions;
        std::vector<DirectX::XMFLOAT2> m_TexCoords;
        std::vector<DirectX::XMFLOAT3> m_Normals;
        std::vector<ObjMeshGroup>       m_Groups;

        // Materials
        std::unordered_map<std::string, ObjMaterial> m_Materials;

        // Base directory of the OBJ file (for resolving relative paths)
        std::string m_BaseDir;

        bool ParseObjFile(const std::string& filepath);
        bool ParseMtlFile(const std::string& filepath);
        ObjFaceVertex ParseFaceToken(const std::string& token) const;

        // Texture'u yukle ve SRV dondur
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>
            LoadTexture(const std::string& texFilename, ID3D11Device* device) const;

        // Yol normalizasyonu: backslash -> forward slash
        static std::string NormalizePath(const std::string& path);

        void Clear();
    };
}
