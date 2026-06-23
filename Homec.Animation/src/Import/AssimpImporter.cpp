#include "AssimpImporter.h"
#include "../Utils/MathConvert.h"

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <unordered_map>

namespace Homec::Animation::Import
{
    namespace
    {
        std::string Lower(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return value;
        }

        Matrix4 Convert(const aiMatrix4x4& m, float translationScale = 1.0f)
        {
            Matrix4 result;
            // Assimp matrices are row-major and use the translation in a4/b4/c4.
            // The editor math path uses DirectX-style row-vector matrices, so we
            // transpose into that convention here, matching the runtime loader.
            result.m = {
                m.a1, m.b1, m.c1, m.d1,
                m.a2, m.b2, m.c2, m.d2,
                m.a3, m.b3, m.c3, m.d3,
                m.a4 * translationScale, m.b4 * translationScale, m.c4 * translationScale, m.d4
            };
            return result;
        }

        Vec3 NodeTranslation(const aiMatrix4x4& m, float scale)
        {
            return { m.a4 * scale, m.b4 * scale, m.c4 * scale };
        }

        Vec3 Convert(const aiVector3D& v, float scale)
        {
            return { v.x * scale, v.y * scale, v.z * scale };
        }

        struct MeshInstance
        {
            unsigned int meshIndex = 0;
            aiMatrix4x4 globalTransform;
            std::string nodeName;
        };

        Quat Convert(const aiQuaternion& q)
        {
            return { q.x, q.y, q.z, q.w };
        }

        void AddBoneRecursive(
            const aiNode* node,
            int parentIndex,
            Skeleton& skeleton,
            Logger& logger,
            float transformScale,
            const aiMatrix4x4& parentDebugTransform)
        {
            if (!node)
            {
                return;
            }

            const aiMatrix4x4 debugGlobalTransform = parentDebugTransform * node->mTransformation;

            Bone bone;
            bone.name = node->mName.C_Str();
            bone.parentIndex = parentIndex;
            bone.localTransform = Convert(node->mTransformation, transformScale);
            bone.bindPose = bone.localTransform;
            bone.globalTransform = bone.localTransform;
            bone.debugBindPosition = NodeTranslation(debugGlobalTransform, transformScale);
            bone.debugPosePosition = bone.debugBindPosition;

            if (skeleton.boneNameToIndex.find(bone.name) != skeleton.boneNameToIndex.end())
            {
                logger.Warning("Duplicate bone/node name encountered: " + bone.name);
            }

            const int index = static_cast<int>(skeleton.bones.size());
            skeleton.boneNameToIndex[bone.name] = index;
            skeleton.bones.push_back(bone);
            if (parentIndex >= 0)
            {
                skeleton.bones[parentIndex].children.push_back(index);
            }
            else
            {
                skeleton.rootBoneIndex = index;
            }

            for (unsigned int i = 0; i < node->mNumChildren; ++i)
            {
                AddBoneRecursive(node->mChildren[i], index, skeleton, logger, transformScale, debugGlobalTransform);
            }
        }

        void MarkArmatureChain(Skeleton& skeleton, int boneIndex)
        {
            while (boneIndex >= 0 && boneIndex < static_cast<int>(skeleton.bones.size()))
            {
                skeleton.bones[boneIndex].isArmatureNode = true;
                boneIndex = skeleton.bones[boneIndex].parentIndex;
            }
        }

        int FindArmatureRoot(const Skeleton& skeleton)
        {
            for (int i = 0; i < static_cast<int>(skeleton.bones.size()); ++i)
            {
                if (!skeleton.bones[i].isArmatureNode)
                {
                    continue;
                }
                const int parent = skeleton.bones[i].parentIndex;
                if (parent < 0 || !skeleton.bones[parent].isArmatureNode)
                {
                    return i;
                }
            }
            return skeleton.rootBoneIndex;
        }

        void AddWeight(SkinnedVertex& vertex, int boneId, float weight, int& truncatedWeights)
        {
            for (int i = 0; i < 4; ++i)
            {
                if (vertex.boneWeights[i] <= 0.0f)
                {
                    vertex.boneIds[i] = boneId;
                    vertex.boneWeights[i] = weight;
                    return;
                }
            }

            int weakest = 0;
            for (int i = 1; i < 4; ++i)
            {
                if (vertex.boneWeights[i] < vertex.boneWeights[weakest])
                {
                    weakest = i;
                }
            }

            if (weight > vertex.boneWeights[weakest])
            {
                vertex.boneIds[weakest] = boneId;
                vertex.boneWeights[weakest] = weight;
            }
            ++truncatedWeights;
        }

        void NormalizeWeights(SkinnedVertex& vertex)
        {
            float sum = 0.0f;
            for (float weight : vertex.boneWeights)
            {
                sum += weight;
            }
            if (sum > 0.00001f)
            {
                for (float& weight : vertex.boneWeights)
                {
                    weight /= sum;
                }
            }
        }

        void CollectMeshInstances(
            const aiScene* scene,
            const aiNode* node,
            const aiMatrix4x4& parentTransform,
            std::vector<MeshInstance>& outInstances)
        {
            if (!scene || !node)
            {
                return;
            }

            const aiMatrix4x4 globalTransform = parentTransform * node->mTransformation;
            for (unsigned int i = 0; i < node->mNumMeshes; ++i)
            {
                outInstances.push_back({
                    node->mMeshes[i],
                    globalTransform,
                    node->mName.C_Str()
                });
            }

            for (unsigned int i = 0; i < node->mNumChildren; ++i)
            {
                CollectMeshInstances(scene, node->mChildren[i], globalTransform, outInstances);
            }
        }
    }

    bool AssimpImporter::CanImport(const std::string& path) const
    {
        const std::string ext = Lower(std::filesystem::path(path).extension().string());
        return ext == ".fbx" || ext == ".dae" || ext == ".gltf" || ext == ".glb";
    }

    bool AssimpImporter::ImportFile(const std::string& path, const ImportSettings& settings, AnimationProject& outProject, Logger& logger)
    {
        Assimp::Importer importer;
        unsigned int flags = aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_LimitBoneWeights | aiProcess_JoinIdenticalVertices;
        if (settings.flipUVs)
        {
            flags |= aiProcess_FlipUVs;
        }
        if (settings.convertToLeftHanded)
        {
            flags |= aiProcess_ConvertToLeftHanded;
        }
        if (settings.globalScale != 1.0f)
        {
            importer.SetPropertyFloat(AI_CONFIG_GLOBAL_SCALE_FACTOR_KEY, settings.globalScale);
            flags |= aiProcess_GlobalScale;
        }

        const aiScene* scene = importer.ReadFile(path, flags);
        if (!scene)
        {
            logger.Error(std::string("Assimp failed to import file: ") + importer.GetErrorString());
            return false;
        }

        AnimationProject project;
        project.sourceFbxPath = path;
        project.sourceConvertedToLeftHanded = settings.convertToLeftHanded;
        const float importScale = settings.unitScale * settings.globalScale;
        project.globalInverseTransform = Math::Inverse(Convert(scene->mRootNode->mTransformation, importScale));
        AddBoneRecursive(scene->mRootNode, -1, project.skeleton, logger, importScale, aiMatrix4x4());

        const auto sourceFolder = std::filesystem::path(path).parent_path();
        project.materials.reserve(scene->mNumMaterials);
        for (unsigned int i = 0; i < scene->mNumMaterials; ++i)
        {
            MaterialInfo material;
            material.name = scene->mMaterials[i]->GetName().C_Str();
            aiString texturePath;
            if (scene->mMaterials[i]->GetTexture(aiTextureType_DIFFUSE, 0, &texturePath) == AI_SUCCESS)
            {
                const auto resolved = sourceFolder / texturePath.C_Str();
                material.diffuseTexture = resolved.string();
                material.missingDiffuseTexture = !std::filesystem::exists(resolved);
                if (material.missingDiffuseTexture)
                {
                    project.missingTextures.push_back(material.diffuseTexture);
                    logger.Warning("Missing diffuse texture: " + material.diffuseTexture);
                }
            }
            project.materials.push_back(material);
        }

        std::vector<MeshInstance> meshInstances;
        CollectMeshInstances(scene, scene->mRootNode, aiMatrix4x4(), meshInstances);

        int truncatedWeights = 0;
        for (size_t meshInstanceIndex = 0; meshInstanceIndex < meshInstances.size(); ++meshInstanceIndex)
        {
            const MeshInstance& instance = meshInstances[meshInstanceIndex];
            if (instance.meshIndex >= scene->mNumMeshes)
            {
                logger.Warning("Scene node references out-of-range mesh index: " + std::to_string(instance.meshIndex));
                continue;
            }

            const aiMesh* sourceMesh = scene->mMeshes[instance.meshIndex];
            ModelMesh mesh;
            if (sourceMesh->mName.length > 0 && !instance.nodeName.empty() && instance.nodeName != sourceMesh->mName.C_Str())
            {
                mesh.name = std::string(sourceMesh->mName.C_Str()) + " [" + instance.nodeName + "]";
            }
            else if (sourceMesh->mName.length > 0)
            {
                mesh.name = sourceMesh->mName.C_Str();
            }
            else if (!instance.nodeName.empty())
            {
                mesh.name = instance.nodeName + "_Mesh" + std::to_string(meshInstanceIndex);
            }
            else
            {
                mesh.name = "Mesh" + std::to_string(meshInstanceIndex);
            }
            mesh.materialIndex = static_cast<int>(sourceMesh->mMaterialIndex);
            mesh.vertices.resize(sourceMesh->mNumVertices);
            const bool keepMeshInLocalSpace = sourceMesh->mNumBones > 0;

            for (unsigned int i = 0; i < sourceMesh->mNumVertices; ++i)
            {
                const aiVector3D transformedPosition = keepMeshInLocalSpace
                    ? sourceMesh->mVertices[i]
                    : instance.globalTransform * sourceMesh->mVertices[i];
                mesh.vertices[i].position = Convert(transformedPosition, importScale);
                if (sourceMesh->HasNormals())
                {
                    mesh.vertices[i].normal = Convert(sourceMesh->mNormals[i], 1.0f);
                }
                if (sourceMesh->HasTextureCoords(0))
                {
                    mesh.vertices[i].texCoord = { sourceMesh->mTextureCoords[0][i].x, sourceMesh->mTextureCoords[0][i].y };
                }
            }

            for (unsigned int i = 0; i < sourceMesh->mNumFaces; ++i)
            {
                const aiFace& face = sourceMesh->mFaces[i];
                if (face.mNumIndices == 3)
                {
                    mesh.indices.push_back(face.mIndices[0]);
                    mesh.indices.push_back(face.mIndices[1]);
                    mesh.indices.push_back(face.mIndices[2]);
                }
            }

            for (unsigned int i = 0; i < sourceMesh->mNumBones; ++i)
            {
                const aiBone* sourceBone = sourceMesh->mBones[i];
                const std::string boneName = sourceBone->mName.C_Str();
                int boneIndex = project.skeleton.FindBone(boneName);
                if (boneIndex < 0)
                {
                    logger.Warning("Mesh weight references unknown bone: " + boneName);
                    continue;
                }

                project.skeleton.bones[boneIndex].inverseBindPose = Convert(sourceBone->mOffsetMatrix, importScale);
                project.skeleton.bones[boneIndex].isSkinBone = true;
                MarkArmatureChain(project.skeleton, boneIndex);
                mesh.hasSkinning = true;
                for (unsigned int w = 0; w < sourceBone->mNumWeights; ++w)
                {
                    const aiVertexWeight& weight = sourceBone->mWeights[w];
                    if (weight.mVertexId < mesh.vertices.size())
                    {
                        AddWeight(mesh.vertices[weight.mVertexId], boneIndex, weight.mWeight, truncatedWeights);
                    }
                }
            }

            for (auto& vertex : mesh.vertices)
            {
                NormalizeWeights(vertex);
            }
            project.meshes.push_back(std::move(mesh));
        }

        if (truncatedWeights > 0)
        {
            logger.Warning("Trimmed " + std::to_string(truncatedWeights) + " vertex bone influences to max 4.");
        }
        int skinBoneCount = 0;
        for (const Bone& bone : project.skeleton.bones)
        {
            if (bone.isSkinBone)
            {
                ++skinBoneCount;
            }
        }
        project.skeleton.rootBoneIndex = FindArmatureRoot(project.skeleton);

        if (project.skeleton.bones.empty() || skinBoneCount == 0)
        {
            logger.Warning("No skeleton/armature found.");
        }

        for (unsigned int animIndex = 0; animIndex < scene->mNumAnimations; ++animIndex)
        {
            const aiAnimation* sourceAnimation = scene->mAnimations[animIndex];
            AnimationClip clip;
            clip.name = sourceAnimation->mName.length > 0 ? sourceAnimation->mName.C_Str() : "Clip" + std::to_string(animIndex);
            clip.ticksPerSecond = sourceAnimation->mTicksPerSecond > 0.0 ? static_cast<float>(sourceAnimation->mTicksPerSecond) : 30.0f;
            clip.durationSeconds = static_cast<float>(sourceAnimation->mDuration / clip.ticksPerSecond);

            for (unsigned int channelIndex = 0; channelIndex < sourceAnimation->mNumChannels; ++channelIndex)
            {
                const aiNodeAnim* channel = sourceAnimation->mChannels[channelIndex];
                const int boneIndex = project.skeleton.FindBone(channel->mNodeName.C_Str());
                if (boneIndex < 0)
                {
                    logger.Warning(std::string("Animation track points to unknown bone: ") + channel->mNodeName.C_Str());
                    continue;
                }

                BoneTrack track;
                track.boneIndex = boneIndex;
                for (unsigned int i = 0; i < channel->mNumPositionKeys; ++i)
                {
                    track.positionKeys.push_back({ static_cast<float>(channel->mPositionKeys[i].mTime / clip.ticksPerSecond), Convert(channel->mPositionKeys[i].mValue, importScale) });
                }
                for (unsigned int i = 0; i < channel->mNumRotationKeys; ++i)
                {
                    track.rotationKeys.push_back({ static_cast<float>(channel->mRotationKeys[i].mTime / clip.ticksPerSecond), Convert(channel->mRotationKeys[i].mValue) });
                }
                for (unsigned int i = 0; i < channel->mNumScalingKeys; ++i)
                {
                    track.scaleKeys.push_back({ static_cast<float>(channel->mScalingKeys[i].mTime / clip.ticksPerSecond), Convert(channel->mScalingKeys[i].mValue, 1.0f) });
                }
                clip.tracks.push_back(std::move(track));
            }
            project.clips.push_back(std::move(clip));
        }

        if (project.clips.empty())
        {
            logger.Warning("No animation clips found. Use Animation > New Clip to author one.");
        }

        project.skeleton.UpdateGlobalTransforms();
        outProject = std::move(project);
        logger.Info("Imported: " + path);
        logger.Info("Import summary: meshes=" + std::to_string(outProject.meshes.size())
            + ", sceneNodes=" + std::to_string(outProject.skeleton.bones.size())
            + ", skinBones=" + std::to_string(skinBoneCount)
            + ", clips=" + std::to_string(outProject.clips.size()));
        return true;
    }

    std::unique_ptr<IModelImporter> CreateDefaultImporter()
    {
        return std::make_unique<AssimpImporter>();
    }
}
