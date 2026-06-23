#pragma once

#include "AnimationClip.h"
#include "Pose.h"
#include "Skeleton.h"

namespace Homec::Animation
{
    class AnimationSampler
    {
    public:
        static Pose Sample(const Skeleton& skeleton, const AnimationClip& clip, float timeSeconds);
        static Pose SampleClamped(const Skeleton& skeleton, const AnimationClip& clip, float timeSeconds);
        static void ApplyPose(Skeleton& skeleton, const Pose& pose);
        static Keyframe ReadCurrentLocalTransform(const Bone& bone, float timeSeconds);
    };
}
