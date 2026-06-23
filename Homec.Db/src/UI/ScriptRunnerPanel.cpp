#include "ScriptRunnerPanel.h"

#include <algorithm>
#include <cctype>

#include "imgui.h"

namespace Homec::Db
{
    namespace
    {
        std::string ToLower(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return value;
        }

        bool MatchesFilter(const std::string& value, const char* filter)
        {
            if (!filter || filter[0] == '\0')
            {
                return true;
            }

            return ToLower(value).find(ToLower(filter)) != std::string::npos;
        }

        const char* StatusPrefix(const SqlScriptInfo& script)
        {
            if (!script.hasHistory)
            {
                return "[pending] ";
            }

            return script.success ? "[done] " : "[failed] ";
        }
    }

    ScriptRunnerDrawResult ScriptRunnerPanel::Draw(
        const std::vector<SqlScriptInfo>& scripts,
        int& selectedScriptIndex,
        const std::filesystem::path& scriptsRoot,
        bool canRunScripts)
    {
        ScriptRunnerDrawResult result;

        if (selectedScriptIndex < 0 && !scripts.empty())
        {
            selectedScriptIndex = 0;
        }
        if (selectedScriptIndex >= static_cast<int>(scripts.size()))
        {
            selectedScriptIndex = scripts.empty() ? -1 : 0;
        }

        ImGui::TextUnformatted("SQL Scripts");
        ImGui::TextDisabled("%s", scriptsRoot.string().c_str());
        ImGui::InputTextWithHint("##ScriptFilter", "Filter scripts", filter_, sizeof(filter_));

        ImGui::BeginChild("ScriptList", ImVec2(0.0f, 210.0f), true);
        for (int index = 0; index < static_cast<int>(scripts.size()); ++index)
        {
            const SqlScriptInfo& script = scripts[index];
            if (!MatchesFilter(script.name, filter_))
            {
                continue;
            }

            std::string label = std::string(StatusPrefix(script)) + script.name + "##script_" + std::to_string(index);
            if (ImGui::Selectable(label.c_str(), selectedScriptIndex == index))
            {
                selectedScriptIndex = index;
            }
        }
        ImGui::EndChild();

        const bool hasSelection = selectedScriptIndex >= 0 && selectedScriptIndex < static_cast<int>(scripts.size());
        const SqlScriptInfo* selectedScript = hasSelection ? &scripts[selectedScriptIndex] : nullptr;
        const bool isAlreadyRecorded = selectedScript && selectedScript->hasHistory;
        const bool runDisabled = !selectedScript || isAlreadyRecorded || !canRunScripts;

        if (runDisabled)
        {
            ImGui::BeginDisabled();
        }

        if (ImGui::Button("Run Script", ImVec2(-1.0f, 0.0f)) && selectedScript)
        {
            result.runRequested = true;
            result.scriptIndex = selectedScriptIndex;
        }

        if (runDisabled)
        {
            ImGui::EndDisabled();
        }

        ImGui::Separator();

        if (!selectedScript)
        {
            ImGui::TextDisabled("No script selected.");
            return result;
        }

        if (selectedScript->hasHistory)
        {
            if (selectedScript->success)
            {
                ImGui::TextColored(ImVec4(0.38f, 0.86f, 0.48f, 1.0f), "Executed at %s", selectedScript->executedAt.c_str());
            }
            else
            {
                ImGui::TextColored(ImVec4(0.95f, 0.38f, 0.32f, 1.0f), "Failed at %s", selectedScript->executedAt.c_str());
                if (!selectedScript->errorMessage.empty())
                {
                    ImGui::TextWrapped("%s", selectedScript->errorMessage.c_str());
                }
            }
        }
        else
        {
            ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.35f, 1.0f), "Pending");
        }

        ImGui::TextDisabled("%s", selectedScript->fullPath.string().c_str());
        ImGui::BeginChild("ScriptPreview", ImVec2(0.0f, 0.0f), true, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::TextUnformatted(selectedScript->content.c_str());
        ImGui::EndChild();

        return result;
    }
}
