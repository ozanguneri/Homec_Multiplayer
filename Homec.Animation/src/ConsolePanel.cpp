#include "ConsolePanel.h"
#include "imgui.h"

namespace Homec::Animation::Editor
{
    void DrawConsolePanel(EditorState& state)
    {
        if (ImGui::Button("Clear"))
        {
            state.logger.Clear();
        }
        ImGui::Separator();
        for (const LogEntry& entry : state.logger.Entries())
        {
            ImVec4 color = entry.level == LogLevel::Error ? ImVec4(1.0f, 0.35f, 0.35f, 1.0f)
                : entry.level == LogLevel::Warning ? ImVec4(1.0f, 0.78f, 0.25f, 1.0f)
                : ImVec4(0.82f, 0.86f, 0.92f, 1.0f);
            ImGui::TextColored(color, "%s", entry.message.c_str());
        }
    }
}
