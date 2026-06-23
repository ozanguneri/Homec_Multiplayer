#pragma once
#include <d3d11.h>
#include <DirectXMath.h>
#include <wrl/client.h>
#include <vector>
#include <string>
#include <unordered_map>
#include <cfloat>
#include "Mesh.h"
#include "ObjModelLoader.h"
#include "Material.h"

#ifdef HOMEC_RENDERER_EXPORTS
#define HOMEC_RENDERER_API __declspec(dllexport)
#else
#define HOMEC_RENDERER_API __declspec(dllimport)
#endif

#define MAX_BONES_PER_VERTEX 4

struct aiMesh;
struct aiNode;
struct aiScene;

namespace Homec::Renderer
{
    struct SubMesh
    {
        Microsoft::WRL::ComPtr<ID3D11Buffer> VertexBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer> IndexBuffer;
        UINT IndexCount = 0;
        bool IsDynamic = false;
        bool IsSkinned = false;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> DiffuseTexture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> RoughnessTexture;

        // PBR / Specular params
        float Metallic  = 0.0f;
        float Roughness = 0.5f;
        float Specular  = 0.5f;
        bool IsBarkMaterial = false;

        // --- Foliage / alpha-clip support ---
        std::string MeshName;
        std::string MaterialName;
        std::string DiffusePath;       // resolved absolute path (or original if not found)
        AlphaMode   Mode         = AlphaMode::Opaque;
        float       AlphaCutoff  = 0.5f;   // discard threshold for AlphaClip mode
        bool        DoubleSided  = false;  // disable back-face culling
        bool        TextureHasAlpha = false;
        bool        TextureMissing  = false; // magenta debug fallback used
    };

    struct VertexBoneData
    {
        int   IDs[MAX_BONES_PER_VERTEX]    = {-1,-1,-1,-1};
        float Weights[MAX_BONES_PER_VERTEX] = {0,0,0,0};
        void Add(int id, float w) {
            for (int i = 0; i < MAX_BONES_PER_VERTEX; i++)
                if (Weights[i] == 0.0f) { IDs[i]=id; Weights[i]=w; return; }
        }
    };

    struct BoneInfo {
        DirectX::XMFLOAT4X4 Offset;
        DirectX::XMFLOAT4X4 Final;
    };

    struct AnimKeyPos { float Time; DirectX::XMFLOAT3 Val; };
    struct AnimKeyRot { float Time; DirectX::XMFLOAT4 Val; };
    struct AnimKeyScl { float Time; DirectX::XMFLOAT3 Val; };

    struct AnimChannel {
        std::string NodeName;
        std::vector<AnimKeyPos> Pos;
        std::vector<AnimKeyRot> Rot;
        std::vector<AnimKeyScl> Scl;
    };

    struct SkelNode {
        std::string Name;
        DirectX::XMFLOAT4X4 LocalTransform;
        int Parent = -1;
        std::vector<int> Children;
    };

    struct SkinData {
        std::vector<Vertex> OrigVerts;
        std::vector<VertexBoneData> BoneWeights;
    };

    struct AnimClip {
        float Duration = 0.0f;
        float TPS      = 25.0f;
        std::vector<AnimChannel> Channels;
    };

    class HOMEC_RENDERER_API Model
    {
    public:
        Model() = default;

        bool LoadFromFile(const std::string& filepath, ID3D11Device* device, bool staticModel = false);
        bool LoadFromObjFile(const std::string& filepath, ID3D11Device* device);
        bool LoadFromBinary(const std::string& filepath, ID3D11Device* device);
        bool LoadFromPak(const std::string& pakPath, const std::string& assetName, ID3D11Device* device);
        bool ExportToBinary(const std::string& filepath) const;
        void UpdateAnimation(float deltaTime, ID3D11DeviceContext* context);
        void Draw(ID3D11DeviceContext* context,
                  ID3D11SamplerState* sampler = nullptr,
                  ID3D11ShaderResourceView* fallbackSRV = nullptr) const;

        bool LoadAnimFromFile(const std::string& filepath, const std::string& clipName);
        void SetActiveClip(const std::string& clipName);
        bool HasClip(const std::string& clipName) const;

        float GetAnimTime() const { return m_AnimTime; }
        void  ResetAnimTime() { m_AnimTime = 0.0f; }
        float GetActiveClipDuration() const;
        float GetActiveClipTPS() const;
        const std::string& GetActiveClipName() const { return m_ActiveClipName; }

        // Pause/unpause animation playback. When paused, UpdateAnimation
        // does not advance time (still re-skins from the frozen pose).
        void SetPaused(bool paused) { m_AnimPaused = paused; }
        bool IsPaused() const { return m_AnimPaused; }

        size_t GetSubMeshCount() const { return m_SubMeshes.size(); }
        const std::vector<SubMesh>& GetSubMeshes() const { return m_SubMeshes; }
        bool HasAnimation() const { return !m_AnimClips.empty(); }
        bool HasSkinning() const { return m_HasSkinning; }
        size_t GetBoneCount() const { return m_Bones.size(); }
        static constexpr int MAX_GPU_BONES = 128;
        void GetBoneMatrices(DirectX::XMFLOAT4X4* outMatrices, int maxBones) const;
        bool HasEmbeddedTextures() const { return m_HasEmbeddedTex; }
        DirectX::XMMATRIX GetRootTransform() const;

        const DirectX::XMFLOAT3& GetBoundsMin() const { return m_BoundsMin; }
        const DirectX::XMFLOAT3& GetBoundsMax() const { return m_BoundsMax; }

        // Per-submesh bounding boxes (compound collider generation icin)
        struct SubMeshBounds { DirectX::XMFLOAT3 Min; DirectX::XMFLOAT3 Max; };
        const std::vector<SubMeshBounds>& GetSubMeshBoundsList() const { return m_SubMeshBounds; }

        // Collider nodes extracted from FBX naming convention ("col_" or "UCX_" prefix)
        struct ColliderNodeInfo
        {
            std::string Name;
            DirectX::XMFLOAT3 BoundsMin = { 0, 0, 0 };
            DirectX::XMFLOAT3 BoundsMax = { 0, 0, 0 };
            DirectX::XMFLOAT3 Offset    = { 0, 0, 0 };   // center in model-local space
            DirectX::XMFLOAT3 HalfExtents = { 0, 0, 0 };
            bool IsWalkable     = false;
            bool IsTrigger      = false;
            bool BlocksMovement = true;
        };
        const std::vector<ColliderNodeInfo>& GetColliderNodes() const { return m_ColliderNodes; }
        bool HasColliderNodes() const { return !m_ColliderNodes.empty(); }

        // Binary model format magic
        static constexpr uint32_t HMDL_MAGIC   = 0x4C444D48; // "HMDL"
        static constexpr uint32_t HMDL_VERSION = 1;

    private:
        std::vector<SubMesh> m_SubMeshes;

        // Skeleton & animation
        std::vector<BoneInfo> m_Bones;
        std::unordered_map<std::string,int> m_BoneMap;
        std::vector<SkelNode> m_Nodes;
        std::unordered_map<std::string,int> m_NodeMap;
        std::unordered_map<std::string, AnimClip> m_AnimClips;
        std::string m_ActiveClipName;
        std::vector<SkinData> m_Skins;
        DirectX::XMFLOAT4X4 m_GlobalInvTransform;
        float m_AnimTime = 0.0f;
        bool  m_AnimPaused = false;

        void LoadBones(const aiMesh* mesh, int idx);
        void BuildSkeleton(const aiNode* node, int parent);
        void LoadAnim(const aiScene* scene);
        void ComputeBones();

        bool CreateGPUBuffers(ID3D11Device* device);
        bool LoadFromMemory(const std::vector<uint8_t>& data, ID3D11Device* device);

        // Vertex obfuscation
        static void ObfuscateVertices(std::vector<Vertex>& verts);
        static void DeobfuscateVertices(std::vector<Vertex>& verts);

        bool m_HasEmbeddedTex = false;
        bool m_HasSkinning = false;

        DirectX::XMFLOAT3 m_BoundsMin = {  FLT_MAX,  FLT_MAX,  FLT_MAX };
        DirectX::XMFLOAT3 m_BoundsMax = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
        std::vector<SubMeshBounds> m_SubMeshBounds;

        // Collider nodes from FBX "col_" / "UCX_" naming convention
        std::vector<ColliderNodeInfo> m_ColliderNodes;
        void CollectColliderMeshIndices(const aiNode* node, const aiScene* scene,
                                        DirectX::XMMATRIX parentTransform,
                                        std::unordered_map<unsigned int, bool>& outColliderMeshes);

        void ExpandBounds(const std::vector<Vertex>& verts);
    };
}