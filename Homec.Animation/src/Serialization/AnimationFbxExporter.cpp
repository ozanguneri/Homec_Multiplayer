#include "AnimationFbxExporter.h"

#include "../Animation/AnimationSampler.h"
#include "../Utils/MathConvert.h"

#include <assimp/Importer.hpp>
#include <assimp/Exporter.hpp>
#include <assimp/anim.h>
#include <assimp/cexport.h>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace Homec::Animation::Serialization
{
    namespace
    {
        Vec3 ConvertPositionForExport(Vec3 value, bool convertFromLeftHandedEditorSpace)
        {
            if (convertFromLeftHandedEditorSpace)
            {
                value.z = -value.z;
            }
            return value;
        }

        Quat ConvertRotationForExport(Quat value, bool convertFromLeftHandedEditorSpace)
        {
            if (convertFromLeftHandedEditorSpace)
            {
                value.x = -value.x;
                value.y = -value.y;
            }
            return value;
        }

        Matrix4 ConvertMatrixForExport(const Matrix4& matrix, bool convertFromLeftHandedEditorSpace)
        {
            if (!convertFromLeftHandedEditorSpace)
            {
                return matrix;
            }

            const Matrix4 reflect = Math::Compose({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 1.0f, 1.0f, -1.0f });
            return Math::Multiply(Math::Multiply(reflect, matrix), reflect);
        }

        aiVector3D ToAi(Vec3 value)
        {
            return { value.x, value.y, value.z };
        }

        aiQuaternion ToAi(Quat value)
        {
            return { value.w, value.x, value.y, value.z };
        }

        aiMatrix4x4 ToAiMatrix(const Matrix4& matrix, bool convertFromLeftHandedEditorSpace)
        {
            const auto transform = Math::Decompose(ConvertMatrixForExport(matrix, convertFromLeftHandedEditorSpace));
            return aiMatrix4x4(ToAi(transform.scale), ToAi(transform.rotation), ToAi(transform.position));
        }

        aiMatrix4x4 ToAiBindMatrix(const Bone& bone, bool convertFromLeftHandedEditorSpace)
        {
            return ToAiMatrix(bone.bindPose, convertFromLeftHandedEditorSpace);
        }

        aiNode* BuildNodeRecursive(
            const Skeleton& skeleton,
            int boneIndex,
            aiNode* parent,
            std::vector<int>& exportedBoneIndices,
            bool convertFromLeftHandedEditorSpace)
        {
            if (boneIndex < 0 || boneIndex >= static_cast<int>(skeleton.bones.size()))
            {
                return nullptr;
            }

            const Bone& bone = skeleton.bones[boneIndex];

            aiNode* node = new aiNode();
            node->mParent = parent;
            node->mName.Set(bone.name);
            node->mTransformation = ToAiBindMatrix(bone, convertFromLeftHandedEditorSpace);
            exportedBoneIndices.push_back(boneIndex);

            std::vector<aiNode*> children;
            for (int childIndex : bone.children)
            {
                if (aiNode* child = BuildNodeRecursive(skeleton, childIndex, node, exportedBoneIndices, convertFromLeftHandedEditorSpace))
                {
                    children.push_back(child);
                }
            }

            node->mNumChildren = static_cast<unsigned int>(children.size());
            if (!children.empty())
            {
                node->mChildren = new aiNode*[children.size()];
                for (size_t i = 0; i < children.size(); ++i)
                {
                    node->mChildren[i] = children[i];
                }
            }

            return node;
        }

        aiNode* BuildSceneRoot(const Skeleton& skeleton, std::vector<int>& exportedBoneIndices, bool convertFromLeftHandedEditorSpace)
        {
            if (skeleton.rootBoneIndex >= 0
                && skeleton.rootBoneIndex < static_cast<int>(skeleton.bones.size())
                && skeleton.bones[skeleton.rootBoneIndex].parentIndex < 0)
            {
                if (aiNode* root = BuildNodeRecursive(skeleton, skeleton.rootBoneIndex, nullptr, exportedBoneIndices, convertFromLeftHandedEditorSpace))
                {
                    return root;
                }
            }

            aiNode* root = new aiNode("Root");
            std::vector<aiNode*> children;
            for (int boneIndex = 0; boneIndex < static_cast<int>(skeleton.bones.size()); ++boneIndex)
            {
                if (skeleton.bones[boneIndex].parentIndex < 0)
                {
                    if (aiNode* child = BuildNodeRecursive(skeleton, boneIndex, root, exportedBoneIndices, convertFromLeftHandedEditorSpace))
                    {
                        children.push_back(child);
                    }
                }
            }

            root->mNumChildren = static_cast<unsigned int>(children.size());
            if (!children.empty())
            {
                root->mChildren = new aiNode*[children.size()];
                for (size_t i = 0; i < children.size(); ++i)
                {
                    root->mChildren[i] = children[i];
                }
            }
            return root;
        }

        std::vector<double> BuildSampleTimes(const AnimationClip& clip, double sampleRate)
        {
            const double bakedRate = sampleRate > 0.0 ? sampleRate : 30.0;
            if (clip.durationSeconds <= 0.0f)
            {
                return { 0.0 };
            }

            const int intervalCount = (std::max)(1, static_cast<int>(std::ceil(clip.durationSeconds * bakedRate)));
            std::vector<double> sampleTimes;
            sampleTimes.reserve(static_cast<size_t>(intervalCount) + 1);
            for (int sampleIndex = 0; sampleIndex <= intervalCount; ++sampleIndex)
            {
                double sampleTime = static_cast<double>(sampleIndex) / bakedRate;
                if (sampleIndex == intervalCount || sampleTime > clip.durationSeconds)
                {
                    sampleTime = clip.durationSeconds;
                }
                sampleTimes.push_back(sampleTime);
            }
            return sampleTimes;
        }

        void FillBakedKeys(
            const std::vector<Pose>& sampledPoses,
            const std::vector<double>& sampleTimes,
            int boneIndex,
            double ticksPerSecond,
            aiNodeAnim& channel,
            bool convertFromLeftHandedEditorSpace)
        {
            const size_t keyCount = sampleTimes.size();
            channel.mNumPositionKeys = static_cast<unsigned int>(keyCount);
            channel.mPositionKeys = new aiVectorKey[keyCount];
            channel.mNumRotationKeys = static_cast<unsigned int>(keyCount);
            channel.mRotationKeys = new aiQuatKey[keyCount];
            channel.mNumScalingKeys = static_cast<unsigned int>(keyCount);
            channel.mScalingKeys = new aiVectorKey[keyCount];
            for (size_t i = 0; i < keyCount; ++i)
            {
                const BonePose& sampledBone = sampledPoses[i].bones[boneIndex];
                const double sampleTick = sampleTimes[i] * ticksPerSecond;
                channel.mPositionKeys[i] = aiVectorKey(
                    sampleTick,
                    ToAi(ConvertPositionForExport(sampledBone.position, convertFromLeftHandedEditorSpace)));
                channel.mRotationKeys[i] = aiQuatKey(
                    sampleTick,
                    ToAi(ConvertRotationForExport(sampledBone.rotation, convertFromLeftHandedEditorSpace)));
                channel.mScalingKeys[i] = aiVectorKey(sampleTick, ToAi(sampledBone.scale));
            }
        }

        void ClearAnimations(aiScene& scene)
        {
            for (unsigned int i = 0; i < scene.mNumAnimations; ++i)
            {
                delete scene.mAnimations[i];
            }
            delete[] scene.mAnimations;
            scene.mAnimations = nullptr;
            scene.mNumAnimations = 0;
        }

        void ClearNodeMeshBindings(aiNode* node)
        {
            if (!node)
            {
                return;
            }

            delete[] node->mMeshes;
            node->mMeshes = nullptr;
            node->mNumMeshes = 0;

            for (unsigned int childIndex = 0; childIndex < node->mNumChildren; ++childIndex)
            {
                ClearNodeMeshBindings(node->mChildren[childIndex]);
            }
        }

        void ClearMaterials(aiScene& scene)
        {
            for (unsigned int materialIndex = 0; materialIndex < scene.mNumMaterials; ++materialIndex)
            {
                delete scene.mMaterials[materialIndex];
            }
            delete[] scene.mMaterials;
            scene.mMaterials = nullptr;
            scene.mNumMaterials = 0;
        }

        void ClearMeshes(aiScene& scene)
        {
            for (unsigned int meshIndex = 0; meshIndex < scene.mNumMeshes; ++meshIndex)
            {
                delete scene.mMeshes[meshIndex];
            }
            delete[] scene.mMeshes;
            scene.mMeshes = nullptr;
            scene.mNumMeshes = 0;
            ClearNodeMeshBindings(scene.mRootNode);
        }

        void ClearLights(aiScene& scene)
        {
            for (unsigned int lightIndex = 0; lightIndex < scene.mNumLights; ++lightIndex)
            {
                delete scene.mLights[lightIndex];
            }
            delete[] scene.mLights;
            scene.mLights = nullptr;
            scene.mNumLights = 0;
        }

        void ClearCameras(aiScene& scene)
        {
            for (unsigned int cameraIndex = 0; cameraIndex < scene.mNumCameras; ++cameraIndex)
            {
                delete scene.mCameras[cameraIndex];
            }
            delete[] scene.mCameras;
            scene.mCameras = nullptr;
            scene.mNumCameras = 0;
        }

        aiAnimation* BuildAnimation(
            const AnimationProject& project,
            const AnimationClip& clip,
            const std::vector<int>& exportedBoneIndices,
            bool convertFromLeftHandedEditorSpace)
        {
            if (exportedBoneIndices.empty())
            {
                return nullptr;
            }

            aiAnimation* animation = new aiAnimation();
            animation->mName.Set(clip.name);
            animation->mTicksPerSecond = clip.ticksPerSecond > 0.0f ? clip.ticksPerSecond : 30.0;
            const std::vector<double> sampleTimes = BuildSampleTimes(clip, animation->mTicksPerSecond);
            std::vector<Pose> sampledPoses;
            sampledPoses.reserve(sampleTimes.size());
            for (double sampleTime : sampleTimes)
            {
                sampledPoses.push_back(AnimationSampler::SampleClamped(project.skeleton, clip, static_cast<float>(sampleTime)));
            }

            animation->mDuration = sampleTimes.empty() ? 0.0 : sampleTimes.back() * animation->mTicksPerSecond;
            animation->mNumChannels = static_cast<unsigned int>(exportedBoneIndices.size());
            animation->mChannels = new aiNodeAnim*[exportedBoneIndices.size()];

            for (size_t i = 0; i < exportedBoneIndices.size(); ++i)
            {
                const int boneIndex = exportedBoneIndices[i];
                const Bone& bone = project.skeleton.bones[boneIndex];
                aiNodeAnim* channel = new aiNodeAnim();
                channel->mNodeName.Set(bone.name);
                FillBakedKeys(sampledPoses, sampleTimes, boneIndex, animation->mTicksPerSecond, *channel, convertFromLeftHandedEditorSpace);
                channel->mPreState = aiAnimBehaviour_DEFAULT;
                channel->mPostState = aiAnimBehaviour_DEFAULT;
                animation->mChannels[i] = channel;
            }

            return animation;
        }

        std::unique_ptr<aiScene> BuildAnimationScene(const AnimationProject& project, const AnimationClip& clip, bool convertFromLeftHandedEditorSpace)
        {
            auto scene = std::make_unique<aiScene>();
            scene->mFlags = AI_SCENE_FLAGS_INCOMPLETE;
            scene->mNumMaterials = 1;
            scene->mMaterials = new aiMaterial*[1];
            scene->mMaterials[0] = new aiMaterial();

            std::vector<int> exportedBoneIndices;
            scene->mRootNode = BuildSceneRoot(project.skeleton, exportedBoneIndices, convertFromLeftHandedEditorSpace);
            if (!scene->mRootNode)
            {
                return nullptr;
            }

            scene->mNumAnimations = 1;
            scene->mAnimations = new aiAnimation*[1];
            aiAnimation* animation = BuildAnimation(project, clip, exportedBoneIndices, convertFromLeftHandedEditorSpace);
            if (!animation)
            {
                return nullptr;
            }

            scene->mAnimations[0] = animation;
            return scene;
        }

        aiScene* BuildAnimationSceneFromSource(const AnimationProject& project, const AnimationClip& clip, bool convertFromLeftHandedEditorSpace)
        {
            if (project.sourceFbxPath.empty())
            {
                return nullptr;
            }

            Assimp::Importer importer;
            const aiScene* importedScene = importer.ReadFile(project.sourceFbxPath, 0);
            if (!importedScene || !importedScene->mRootNode)
            {
                return nullptr;
            }

            aiScene* copiedScene = nullptr;
            aiCopyScene(importedScene, &copiedScene);
            if (!copiedScene || !copiedScene->mRootNode)
            {
                return nullptr;
            }

            std::vector<int> exportedBoneIndices;
            exportedBoneIndices.reserve(project.skeleton.bones.size());
            for (int boneIndex = 0; boneIndex < static_cast<int>(project.skeleton.bones.size()); ++boneIndex)
            {
                const Bone& bone = project.skeleton.bones[boneIndex];
                if (!copiedScene->mRootNode->FindNode(bone.name.c_str()))
                {
                    continue;
                }
                exportedBoneIndices.push_back(boneIndex);
            }

            aiAnimation* animation = BuildAnimation(project, clip, exportedBoneIndices, convertFromLeftHandedEditorSpace);
            if (!animation)
            {
                aiFreeScene(copiedScene);
                return nullptr;
            }

            ClearAnimations(*copiedScene);
            ClearMeshes(*copiedScene);
            ClearMaterials(*copiedScene);
            ClearLights(*copiedScene);
            ClearCameras(*copiedScene);
            copiedScene->mNumAnimations = 1;
            copiedScene->mAnimations = new aiAnimation*[1];
            copiedScene->mAnimations[0] = animation;
            copiedScene->mFlags &= ~AI_SCENE_FLAGS_INCOMPLETE;
            return copiedScene;
        }

        std::string FindFbxFormatId(Assimp::Exporter& exporter)
        {
            for (size_t i = 0; i < exporter.GetExportFormatCount(); ++i)
            {
                const aiExportFormatDesc* format = exporter.GetExportFormatDescription(i);
                if (!format || !format->id || !format->fileExtension)
                {
                    continue;
                }

                if (std::string(format->fileExtension) == "fbx")
                {
                    return format->id;
                }
            }
            return {};
        }
    }

    bool ExportClipFbx(
        const AnimationProject& project,
        const AnimationClip& clip,
        const std::string& path,
        bool convertFromLeftHandedEditorSpace,
        std::string* errorMessage)
    {
        if (errorMessage)
        {
            errorMessage->clear();
        }

        if (project.skeleton.bones.empty())
        {
            if (errorMessage)
            {
                *errorMessage = "No skeleton is loaded, so FBX export cannot build an animation hierarchy.";
            }
            return false;
        }

        std::unique_ptr<aiScene> fallbackScene;
        aiScene* copiedScene = BuildAnimationSceneFromSource(project, clip, convertFromLeftHandedEditorSpace);
        if (!copiedScene)
        {
            fallbackScene = BuildAnimationScene(project, clip, convertFromLeftHandedEditorSpace);
        }

        aiScene* scene = copiedScene ? copiedScene : fallbackScene.get();
        if (!scene)
        {
            if (errorMessage)
            {
                *errorMessage = "Failed to build an Assimp scene for FBX export.";
            }
            return false;
        }

        Assimp::Exporter exporter;
        const std::string formatId = FindFbxFormatId(exporter);
        if (formatId.empty())
        {
            if (errorMessage)
            {
                *errorMessage = "Assimp was built without an FBX exporter.";
            }
            if (copiedScene)
            {
                aiFreeScene(copiedScene);
            }
            return false;
        }

        const aiReturn result = exporter.Export(scene, formatId, path);
        if (copiedScene)
        {
            aiFreeScene(copiedScene);
        }
        if (result != aiReturn_SUCCESS)
        {
            if (errorMessage)
            {
                *errorMessage = exporter.GetErrorString();
            }
            return false;
        }

        return true;
    }
}
