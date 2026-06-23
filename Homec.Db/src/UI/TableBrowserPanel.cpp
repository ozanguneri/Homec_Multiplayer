#include "TableBrowserPanel.h"

#include <algorithm>
#include <cctype>
#include <string>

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
    }

    bool TableBrowserPanel::Draw(const std::vector<DbTableInfo>& tables, int& selectedTableIndex)
    {
        bool changed = false;

        ImGui::InputTextWithHint("##TableFilter", "Filter tables", filter_, sizeof(filter_));
        ImGui::Spacing();

        const ImGuiTreeNodeFlags schemaFlags = ImGuiTreeNodeFlags_DefaultOpen |
                                               ImGuiTreeNodeFlags_OpenOnArrow |
                                               ImGuiTreeNodeFlags_SpanAvailWidth;

        if (ImGui::TreeNodeEx("public", schemaFlags))
        {
            for (int index = 0; index < static_cast<int>(tables.size()); ++index)
            {
                const DbTableInfo& table = tables[index];
                if (!MatchesFilter(table.tableName, filter_))
                {
                    continue;
                }

                const bool selected = selectedTableIndex == index;
                std::string label = table.tableName + "##table_" + std::to_string(index);
                if (ImGui::Selectable(label.c_str(), selected))
                {
                    selectedTableIndex = index;
                    changed = true;
                }

                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("%zu columns", table.columns.size());
                }
            }

            ImGui::TreePop();
        }

        return changed;
    }
}
