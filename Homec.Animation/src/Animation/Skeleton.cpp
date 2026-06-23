#include "Skeleton.h"
#include "../Utils/MathConvert.h"

namespace Homec::Animation
{
    int Skeleton::FindBone(const std::string& name) const
    {
        const auto it = boneNameToIndex.find(name);
        return it == boneNameToIndex.end() ? -1 : it->second;
    }

    void Skeleton::RebuildNameMap()
    {
        boneNameToIndex.clear();
        for (int i = 0; i < static_cast<int>(bones.size()); ++i)
        {
            boneNameToIndex[bones[i].name] = i;
        }
    }

    void Skeleton::UpdateGlobalTransforms()
    {
        for (int i = 0; i < static_cast<int>(bones.size()); ++i)
        {
            const int parent = bones[i].parentIndex;
            bones[i].globalTransform = parent >= 0
                ? Math::Multiply(bones[i].localTransform, bones[parent].globalTransform)
                : bones[i].localTransform;
        }
        UpdateDebugPosePositions();
    }

    void Skeleton::UpdateDebugPosePositions()
    {
        std::vector<Matrix4> bindGlobals(bones.size(), Matrix4::Identity());
        int sceneRootIndex = -1;

        for (int i = 0; i < static_cast<int>(bones.size()); ++i)
        {
            const int parent = bones[i].parentIndex;
            bindGlobals[i] = parent >= 0
                ? Math::Multiply(bones[i].bindPose, bindGlobals[parent])
                : bones[i].bindPose;
            if (parent < 0 && sceneRootIndex < 0)
            {
                sceneRootIndex = i;
            }
        }

        Matrix4 sceneRootInverse = Matrix4::Identity();
        if (sceneRootIndex >= 0)
        {
            sceneRootInverse = Math::Inverse(bindGlobals[sceneRootIndex]);
        }

        for (int i = 0; i < static_cast<int>(bones.size()); ++i)
        {
            const Matrix4 bindModel = Math::Multiply(bindGlobals[i], sceneRootInverse);
            const Matrix4 poseModel = Math::Multiply(bones[i].globalTransform, sceneRootInverse);
            bones[i].debugBindPosition = Math::TransformPoint(bindModel, {});
            bones[i].debugPosePosition = Math::TransformPoint(poseModel, {});
        }
    }
}
