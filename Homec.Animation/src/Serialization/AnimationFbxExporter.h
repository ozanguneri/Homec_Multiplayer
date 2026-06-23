#pragma once

#include "../Animation/AnimationClip.h"

#include <string>

namespace Homec::Animation::Serialization
{
    bool ExportClipFbx(
        const AnimationProject& project,
        const AnimationClip& clip,
        const std::string& path,
        bool convertFromLeftHandedEditorSpace = false,
        std::string* errorMessage = nullptr);
}
