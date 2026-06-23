#pragma once
#include <d3d11.h>
#include <DirectXMath.h>
#include <wrl/client.h>
#include <vector>
#include <string>
#include <unordered_map>
#include <cfloat>
#include <cstdint>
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
        size_t SkinIndex = static_cast<size_t>(-1);
        bool IsDynamic = false;
        bool IsSkinned = false;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> DiffuseTexture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> RoughnessTexture;

        // PBR / Specular params
        float Metallic  = 0.0f;
        float Roughness = 0.5f;
        float Specular  = 0.5f;
        bool IsBarkMaterial = false;
        bool IsAnimalMaterial = false;

        // --- Foliage / alpha-clip support ---
        std::string MeshName;
        std::string MaterialName;
        std::string DiffusePath;       // resolved absolute path (or original if not found)
        bool        Visible      = true;    // runtime-only: hide base body parts under equipment
        AlphaMode   Mode         = AlphaMode::Opaque;
        float       AlphaCutoff  = 0.5f;   // discard threshold for AlphaClip mode
        bool        DoubleSided  = false;  // disable back-face culling
        bool        TextureHasAlpha = false;
        bool        TextureMissing  = false; // magenta debug fallback used
        bool        HasDiffuseTexture = false; // submesh SRV exists; otherwise renderer uses white fallback
        bool        IsVegetation    = false; // tree/grass/bush/foliage submesh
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
        int NodeIndex = -1;
        bool UseOffset = true;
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

    struct SkinBoneInfo {
        std::string Name;
        DirectX::XMFLOAT4X4 Offset;
        DirectX::XMFLOAT4X4 Final;
        int NodeIndex = -1;
        bool UseOffset = true;
    };

    struct SkinData {
        std::vector<Vertex> OrigVerts;
        std::vector<VertexBoneData> BoneWeights;
        std::vector<SkinBoneInfo> Bones;
    };

    struct AnimClip {
        float Duration = 0.0f;
        float TPS      = 25.0f;
        std::vector<AnimChannel> Channels;
    };

    struct SubMeshDebugInfo
    {
        std::string MeshName;
        std::string NodeName;
        DirectX::XMFLOAT4X4 LocalTransform{};
        DirectX::XMFLOAT4X4 BindModelTransform{};
        DirectX::XMFLOAT4X4 BindWorldTransform{};
        DirectX::XMFLOAT3 Origin = { 0, 0, 0 };
        DirectX::XMFLOAT3 BoundsMin = { 0, 0, 0 };
        DirectX::XMFLOAT3 BoundsMax = { 0, 0, 0 };
        unsigned int BoneCount = 0;
        unsigned int PaletteBoneCount = 0;
        bool SkinningApplied = false;
        bool UsesRigidNodeBinding = false;
    };

    class HOMEC_RENDERER_API Model
    {
    public:
        Model() = default;

        bool LoadFromFile(const std::string& filepath, ID3D11Device* device, bool staticModel = false);
        bool LoadFromObjFile(const std::string& filepath, ID3D11Device* device);
        bool LoadFromBinary(const std::string& filepath, ID3D11Device* device);
        bool LoadFromPak(const std::string& pakPath, const std::string& assetName, ID3D11Device* device);
        bool OverrideDiffuseTexture(const std::string& texturePath, const std::string& modelDir, ID3D11Device* device);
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

        // Playback speed multiplier (1.0 = native TPS). Used to keep run-cycle
        // foot-plants in sync with world movement speed (prevents foot sliding).
        void  SetPlaybackSpeed(float speed) { m_PlaybackSpeed = (speed > 0.01f) ? speed : 0.01f; }
        float GetPlaybackSpeed() const { return m_PlaybackSpeed; }

        size_t GetSubMeshCount() const { return m_SubMeshes.size(); }
        const std::vector<SubMesh>& GetSubMeshes() const { return m_SubMeshes; }
        bool SetSubMeshesVisibleByKeywords(const std::vector<std::string>& keywords, bool visible);
        void SetAllSubMeshesVisible(bool visible);
        // Tum submesh'leri opaque/double-sided olmaya zorla. AlphaClip yanlis
        // tetiklendiginde (mesela diffuse texture'i premultiplied alpha tasiyan
        // bir at govdesi) modelin govdesi yari seffaf gorunur; bu helper'i
        // cagirarak hata duzeltilebilir.
        void ForceAllOpaque(bool doubleSided = true)
        {
            for (auto& s : m_SubMeshes)
            {
                s.Mode            = AlphaMode::Opaque;
                s.AlphaCutoff     = 0.0f;
                s.DoubleSided     = doubleSided;
                s.TextureHasAlpha = false;
            }
        }
        bool HasAnimation() const { return !m_AnimClips.empty(); }
        bool HasSkinning() const { return m_HasSkinning; }
        bool MirrorLocalXOnDraw() const { return m_MirrorLocalXOnDraw; }
        size_t GetBoneCount() const { return m_Bones.size(); }
        size_t GetNodeCount() const;
        static constexpr int MAX_GPU_BONES = 128;
        void GetBoneMatrices(DirectX::XMFLOAT4X4* outMatrices, int maxBones) const;
        void GetSubMeshBoneMatrices(size_t subMeshIndex, DirectX::XMFLOAT4X4* outMatrices, int maxBones) const;
        bool HasEmbeddedTextures() const { return m_HasEmbeddedTex; }
        DirectX::XMMATRIX GetRootTransform() const;
        bool IsHorseDebugModel() const;
        bool GetSubMeshDebugInfo(size_t subMeshIndex, SubMeshDebugInfo& outInfo) const;
        bool GetNodeModelSpacePosition(int nodeIndex, DirectX::XMFLOAT3& outPos) const;
        bool GetNodeModelTransform(int nodeIndex, DirectX::XMFLOAT4X4& outTransform) const;
        bool GetNodeName(int nodeIndex, std::string& outName) const;
        int  GetNodeParent(int nodeIndex) const;
        int  FindNodeIndexByExactNames(const std::vector<std::string>& names) const;
        int  FindNodeIndexByKeywords(const std::vector<std::string>& keywords) const;

        const DirectX::XMFLOAT3& GetBoundsMin() const { return m_BoundsMin; }
        const DirectX::XMFLOAT3& GetBoundsMax() const { return m_BoundsMax; }
        float GetGroundContactY() const;

        // Per-submesh bounding boxes (compound collider generation icin)
        struct SubMeshBounds { DirectX::XMFLOAT3 Min; DirectX::XMFLOAT3 Max; };
        const std::vector<SubMeshBounds>& GetSubMeshBoundsList() const { return m_SubMeshBounds; }

        // Collider nodes extracted from FBX naming convention ("col_" or "UCX_" prefix)
        struct ColliderNodeInfo
        {
            std::string Name;
            std::string TargetRenderMeshName;
            DirectX::XMFLOAT3 BoundsMin = { 0, 0, 0 };
            DirectX::XMFLOAT3 BoundsMax = { 0, 0, 0 };
            DirectX::XMFLOAT3 Offset    = { 0, 0, 0 };   // center in model-local space
            DirectX::XMFLOAT3 HalfExtents = { 0, 0, 0 };
            std::vector<DirectX::XMFLOAT3> Vertices;
            std::vector<uint32_t> Indices;
            bool IsUCX          = false;
            bool NameMatched    = false;
            bool IsConvex       = false;
            bool HasNegativeScale = false;
            bool HasNonUnitScale  = false;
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
        std::vector<DirectX::XMFLOAT4X4> m_NodeBindModelTransforms;
        std::vector<DirectX::XMFLOAT4X4> m_NodePoseModelTransforms;
        float m_AnimTime = 0.0f;
        bool  m_AnimPaused = false;
        float m_PlaybackSpeed = 1.0f;
        bool  m_NodePoseValid = false;
        bool  m_DebugHorseModel = false;
        bool  m_HasLoggedHorsePose = false;

        struct ImportedSubMeshBinding
        {
            int NodeIndex = -1;
            int RigidBoneIndex = -1;
            std::string NodeName;
            DirectX::XMFLOAT4X4 LocalTransform{};
            DirectX::XMFLOAT4X4 BindModelTransform{};
            DirectX::XMFLOAT4X4 BindWorldTransform{};
            unsigned int SourceBoneCount = 0;
            bool UsesRigidNodeBinding = false;
        };
        std::vector<ImportedSubMeshBinding> m_SubMeshBindings;
        std::unordered_map<int, int> m_RigidNodeBoneMap;

        void LoadBones(const aiMesh* mesh, int idx);
        void BuildSkeleton(const aiNode* node, int parent);
        void LoadAnim(const aiScene* scene);
        void ComputeBones();
        void RefreshBindPoseNodeTransforms();
        void RefreshBindPoseBoneTransforms();
        int  EnsureRigidNodeBone(int nodeIndex);
        void LogHorseSubMeshDebug(size_t subMeshIndex) const;

        bool CreateGPUBuffers(ID3D11Device* device);
        bool LoadFromMemory(const std::vector<uint8_t>& data, ID3D11Device* device);

        // Vertex obfuscation
        static void ObfuscateVertices(std::vector<Vertex>& verts);
        static void DeobfuscateVertices(std::vector<Vertex>& verts);

        bool m_HasEmbeddedTex = false;
        bool m_HasSkinning = false;
        bool m_MirrorLocalXOnDraw = false;

        DirectX::XMFLOAT3 m_BoundsMin = {  FLT_MAX,  FLT_MAX,  FLT_MAX };
        DirectX::XMFLOAT3 m_BoundsMax = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
        std::vector<SubMeshBounds> m_SubMeshBounds;
        std::vector<float> m_BoundsSampleY;
        mutable bool  m_GroundContactYValid = false;
        mutable float m_GroundContactY = 0.0f;

        // Collider nodes from FBX "col_" / "UCX_" naming convention
        std::vector<ColliderNodeInfo> m_ColliderNodes;
        void CollectColliderMeshIndices(const aiNode* node, const aiScene* scene,
                                        DirectX::XMMATRIX parentTransform,
                                        std::unordered_map<unsigned int, bool>& outColliderMeshes);

        void ExpandBounds(const std::vector<Vertex>& verts);
    };
}
