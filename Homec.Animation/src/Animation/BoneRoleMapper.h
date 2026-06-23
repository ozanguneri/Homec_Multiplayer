#pragma once

#include "Skeleton.h"

#include <array>
#include <string>
#include <vector>

namespace Homec::Animation
{
    enum class BoneRole
    {
        Root = 0,
        Body,
        Spine,
        Head,
        Jaw,
        Tongue,
        LeftFrontLeg,
        RightFrontLeg,
        LeftBackLeg,
        RightBackLeg,
        LeftFoot,
        RightFoot,
        Tail,
        Count
    };

    struct BoneRoleMatch
    {
        BoneRole role = BoneRole::Root;
        int boneIndex = -1;
        std::string boneName;
        std::string matchedKeyword;
    };

    struct BoneRoleMap
    {
        BoneRoleMap();

        int Find(BoneRole role) const;
        bool Has(BoneRole role) const;
        void Set(BoneRole role, int boneIndex);

        std::array<int, static_cast<size_t>(BoneRole::Count)> roleToBoneIndex;
        std::vector<BoneRoleMatch> matches;
    };

    BoneRoleMap DetectBoneRoles(const Skeleton& skeleton);
    const char* ToString(BoneRole role);
}
