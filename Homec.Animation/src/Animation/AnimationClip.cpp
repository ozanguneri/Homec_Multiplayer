#include "AnimationClip.h"

namespace Homec::Animation
{
    BoneTrack* AnimationClip::FindTrack(int boneIndex)
    {
        for (auto& track : tracks)
        {
            if (track.boneIndex == boneIndex)
            {
                return &track;
            }
        }
        return nullptr;
    }

    const BoneTrack* AnimationClip::FindTrack(int boneIndex) const
    {
        for (const auto& track : tracks)
        {
            if (track.boneIndex == boneIndex)
            {
                return &track;
            }
        }
        return nullptr;
    }
}
