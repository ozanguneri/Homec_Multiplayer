#pragma once

#include "EditorLayer.h"

namespace Homec::Animation::Editor
{
    enum class AnimationPromptAction
    {
        None,
        ApplyCommand,
        Clear,
        GenerateFrogAttack,
        GenerateIdle,
        GenerateWalking
    };

    AnimationPromptAction DrawAnimationPromptPanel(EditorState& state);
}
