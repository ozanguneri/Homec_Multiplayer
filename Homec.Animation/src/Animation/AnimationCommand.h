#pragma once

#include <string>
#include <vector>

namespace Homec::Animation
{
    enum class CreatureType
    {
        Unknown,
        Frog
    };

    enum class ActionType
    {
        Unknown,
        Attack,
        Idle,
        Walk,
        HitReact,
        Death,
        Jump
    };

    struct AnimationCommand
    {
        CreatureType creature = CreatureType::Unknown;
        ActionType action = ActionType::Unknown;
        std::string rawText;
        std::string normalizedText;
        std::vector<std::string> matchedKeywords;
    };

    struct AnimationCommandParseResult
    {
        bool recognized = false;
        AnimationCommand command;
        std::vector<std::string> warnings;
        std::string summary;
    };

    AnimationCommandParseResult ParseAnimationCommand(const std::string& text);
    const char* ToString(CreatureType creature);
    const char* ToString(ActionType action);
}
