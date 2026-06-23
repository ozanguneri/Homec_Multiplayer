#pragma once

#include "AnimationClip.h"
#include "AnimationCommand.h"
#include "BoneRoleMapper.h"

#include <string>
#include <vector>

namespace Homec::Animation
{
    struct GeneratedAnimationResult
    {
        bool succeeded = false;
        AnimationClip clip;
        int startFrame = 1;
        int endFrame = 1;
        float fps = 30.0f;
        BoneRoleMap detectedRoles;
        std::vector<std::string> animatedBoneNames;
        std::vector<std::string> warnings;
        std::string summary;
    };

    GeneratedAnimationResult GeneratePresetClip(const Skeleton& skeleton, const AnimationCommand& command, const std::string& clipName);
    GeneratedAnimationResult GenerateFrogAttackPreset(const Skeleton& skeleton, const std::string& clipName);
    GeneratedAnimationResult GenerateIdlePreset(const Skeleton& skeleton, const std::string& clipName);
    GeneratedAnimationResult GenerateWalkingPreset(const Skeleton& skeleton, const std::string& clipName);
}
