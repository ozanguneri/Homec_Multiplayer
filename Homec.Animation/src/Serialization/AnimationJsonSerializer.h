#pragma once

#include "../Animation/AnimationClip.h"
#include "../Animation/Skeleton.h"

#include <string>

namespace Homec::Animation::Serialization
{
    bool ExportClipJson(const AnimationClip& clip, const Skeleton& skeleton, const std::string& path);
}
