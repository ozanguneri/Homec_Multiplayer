#include "AnimationCommand.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <string>
#include <vector>

namespace Homec::Animation
{
    namespace
    {
        void ReplaceAll(std::string& value, const std::string& from, const std::string& to)
        {
            if (from.empty())
            {
                return;
            }

            size_t position = 0;
            while ((position = value.find(from, position)) != std::string::npos)
            {
                value.replace(position, from.length(), to);
                position += to.length();
            }
        }

        std::string NormalizeText(std::string text)
        {
            ReplaceAll(text, "\xC3\x87", "c");
            ReplaceAll(text, "\xC3\xA7", "c");
            ReplaceAll(text, "\xC4\x9E", "g");
            ReplaceAll(text, "\xC4\x9F", "g");
            ReplaceAll(text, "\xC4\xB0", "i");
            ReplaceAll(text, "\xC4\xB1", "i");
            ReplaceAll(text, "\xC3\x96", "o");
            ReplaceAll(text, "\xC3\xB6", "o");
            ReplaceAll(text, "\xC5\x9E", "s");
            ReplaceAll(text, "\xC5\x9F", "s");
            ReplaceAll(text, "\xC3\x9C", "u");
            ReplaceAll(text, "\xC3\xBC", "u");

            std::string normalized;
            normalized.reserve(text.size());
            bool previousWasSpace = true;
            for (unsigned char ch : text)
            {
                if (ch < 128)
                {
                    if (std::isalnum(ch))
                    {
                        normalized.push_back(static_cast<char>(std::tolower(ch)));
                        previousWasSpace = false;
                    }
                    else if (!previousWasSpace)
                    {
                        normalized.push_back(' ');
                        previousWasSpace = true;
                    }
                }
                else if (!previousWasSpace)
                {
                    normalized.push_back(' ');
                    previousWasSpace = true;
                }
            }

            while (!normalized.empty() && normalized.back() == ' ')
            {
                normalized.pop_back();
            }

            return normalized;
        }

        std::vector<std::string> Tokenize(const std::string& text)
        {
            std::vector<std::string> tokens;
            size_t start = 0;
            while (start < text.size())
            {
                const size_t end = text.find(' ', start);
                if (end == std::string::npos)
                {
                    tokens.push_back(text.substr(start));
                    break;
                }
                if (end > start)
                {
                    tokens.push_back(text.substr(start, end - start));
                }
                start = end + 1;
            }
            return tokens;
        }

        bool ContainsKeyword(const std::vector<std::string>& tokens, std::initializer_list<const char*> keywords, std::string* matchedKeyword)
        {
            for (const char* keyword : keywords)
            {
                for (const std::string& token : tokens)
                {
                    if (token == keyword || token.find(keyword) != std::string::npos)
                    {
                        if (matchedKeyword)
                        {
                            *matchedKeyword = keyword;
                        }
                        return true;
                    }
                }
            }
            return false;
        }

        void AddMatchedKeyword(std::vector<std::string>& matchedKeywords, const std::string& keyword)
        {
            if (keyword.empty())
            {
                return;
            }
            if (std::find(matchedKeywords.begin(), matchedKeywords.end(), keyword) == matchedKeywords.end())
            {
                matchedKeywords.push_back(keyword);
            }
        }
    }

    AnimationCommandParseResult ParseAnimationCommand(const std::string& text)
    {
        AnimationCommandParseResult result;
        result.command.rawText = text;
        result.command.normalizedText = NormalizeText(text);

        if (result.command.normalizedText.empty())
        {
            result.summary = "Animation command is empty.";
            result.warnings.push_back("Type a creature/action prompt before applying the command.");
            return result;
        }

        const std::vector<std::string> tokens = Tokenize(result.command.normalizedText);

        std::string creatureKeyword;
        if (ContainsKeyword(tokens, { "frog", "kurbaga" }, &creatureKeyword))
        {
            result.command.creature = CreatureType::Frog;
            AddMatchedKeyword(result.command.matchedKeywords, creatureKeyword);
        }

        std::vector<std::pair<ActionType, std::string>> matchedActions;
        std::string actionKeyword;
        if (ContainsKeyword(tokens, { "attack", "saldiri" }, &actionKeyword))
        {
            matchedActions.push_back({ ActionType::Attack, actionKeyword });
        }
        if (ContainsKeyword(tokens, { "idle", "bekleme" }, &actionKeyword))
        {
            matchedActions.push_back({ ActionType::Idle, actionKeyword });
        }
        if (ContainsKeyword(tokens, { "walk", "walking", "yurume", "yuru" }, &actionKeyword))
        {
            matchedActions.push_back({ ActionType::Walk, actionKeyword });
        }
        if (ContainsKeyword(tokens, { "hit", "hasar" }, &actionKeyword))
        {
            matchedActions.push_back({ ActionType::HitReact, actionKeyword });
        }
        if (ContainsKeyword(tokens, { "death", "ol" }, &actionKeyword))
        {
            matchedActions.push_back({ ActionType::Death, actionKeyword });
        }
        if (ContainsKeyword(tokens, { "jump", "zipla" }, &actionKeyword))
        {
            matchedActions.push_back({ ActionType::Jump, actionKeyword });
        }

        if (!matchedActions.empty())
        {
            result.command.action = matchedActions.front().first;
            for (const auto& action : matchedActions)
            {
                AddMatchedKeyword(result.command.matchedKeywords, action.second);
            }
        }

        if (matchedActions.size() > 1)
        {
            result.warnings.push_back("Multiple action keywords matched. Using the first supported action.");
        }

        result.recognized = result.command.action != ActionType::Unknown;
        if (result.recognized)
        {
            result.summary = "Parsed command -> creature=" + std::string(ToString(result.command.creature))
                + ", action=" + ToString(result.command.action) + ".";
        }
        else if (result.command.creature != CreatureType::Unknown)
        {
            result.summary = "Recognized creature " + std::string(ToString(result.command.creature)) + ", but no supported action keyword was found.";
        }
        else
        {
            result.summary = "No supported creature/action keywords recognized.";
        }

        return result;
    }

    const char* ToString(CreatureType creature)
    {
        switch (creature)
        {
        case CreatureType::Frog:
            return "frog";
        case CreatureType::Unknown:
        default:
            return "unknown";
        }
    }

    const char* ToString(ActionType action)
    {
        switch (action)
        {
        case ActionType::Attack:
            return "attack";
        case ActionType::Idle:
            return "idle";
        case ActionType::Walk:
            return "walking";
        case ActionType::HitReact:
            return "hit-react";
        case ActionType::Death:
            return "death";
        case ActionType::Jump:
            return "jump";
        case ActionType::Unknown:
        default:
            return "unknown";
        }
    }
}
