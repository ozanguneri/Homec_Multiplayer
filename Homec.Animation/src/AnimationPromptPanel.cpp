#include "AnimationPromptPanel.h"

#include "Animation/AnimationCommand.h"

#include "imgui.h"

#include <string>

namespace Homec::Animation::Editor
{
    namespace
    {
        std::string JoinKeywords(const std::vector<std::string>& keywords)
        {
            std::string joined;
            for (size_t i = 0; i < keywords.size(); ++i)
            {
                if (!joined.empty())
                {
                    joined += ", ";
                }
                joined += keywords[i];
            }
            return joined;
        }
    }

    AnimationPromptAction DrawAnimationPromptPanel(EditorState& state)
    {
        AnimationPromptAction action = AnimationPromptAction::None;

        ImGui::TextWrapped("Rule-based first-pass animation generation for creature rigs.");
        ImGui::InputText("Animation Command", state.animationCommandText.data(), state.animationCommandText.size());
        ImGui::InputText("Generated Clip", state.generatedClipName.data(), state.generatedClipName.size());

        if (ImGui::Button("Apply Command"))
        {
            action = AnimationPromptAction::ApplyCommand;
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear"))
        {
            action = AnimationPromptAction::Clear;
        }

        if (ImGui::Button("Generate Frog Attack"))
        {
            action = AnimationPromptAction::GenerateFrogAttack;
        }
        ImGui::SameLine();
        if (ImGui::Button("Generate Idle"))
        {
            action = AnimationPromptAction::GenerateIdle;
        }
        ImGui::SameLine();
        if (ImGui::Button("Generate Walking"))
        {
            action = AnimationPromptAction::GenerateWalking;
        }

        const std::string promptText = state.animationCommandText.data();
        if (!promptText.empty())
        {
            const AnimationCommandParseResult preview = ParseAnimationCommand(promptText);
            ImGui::SeparatorText("Parser Preview");
            const ImVec4 color = preview.recognized
                ? ImVec4(0.46f, 0.82f, 0.55f, 1.0f)
                : ImVec4(0.94f, 0.72f, 0.25f, 1.0f);
            ImGui::TextColored(color, "%s", preview.summary.c_str());
            if (!preview.command.matchedKeywords.empty())
            {
                const std::string matched = JoinKeywords(preview.command.matchedKeywords);
                ImGui::TextWrapped("Matched: %s", matched.c_str());
            }
        }

        if (!state.lastCommandSummary.empty())
        {
            ImGui::SeparatorText("Last Result");
            ImGui::TextWrapped("%s", state.lastCommandSummary.c_str());
        }

        if (state.project.skeleton.bones.empty())
        {
            ImGui::SeparatorText("Status");
            ImGui::TextUnformatted("Load a rigged creature FBX before generating presets.");
        }

        return action;
    }
}
