#pragma once

#include "Bone.h"
#include <vector>

namespace Homec::Animation
{
    struct BonePose
    {
        Vec3 position;
        Quat rotation;
        Vec3 scale{ 1.0f, 1.0f, 1.0f };
    };

    struct Pose
    {
        std::vector<BonePose> bones;
    };
}
