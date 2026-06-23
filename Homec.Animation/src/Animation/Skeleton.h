#pragma once

#include "Bone.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace Homec::Animation
{
    struct Skeleton
    {
        int rootBoneIndex = -1;
        std::vector<Bone> bones;
        std::unordered_map<std::string, int> boneNameToIndex;

        int FindBone(const std::string& name) const;
        void RebuildNameMap();
        void UpdateGlobalTransforms();
        void UpdateDebugPosePositions();
    };
}
