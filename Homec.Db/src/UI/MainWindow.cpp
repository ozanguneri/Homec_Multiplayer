#include "MainWindow.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

#include "Diagnostics/DbLog.h"
#include "imgui.h"
#include "imgui_internal.h"

namespace Homec::Db
{
    namespace
    {
        ImGuiWindowFlags FixedPanelFlags()
        {
            return ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoResize |
                   ImGuiWindowFlags_NoCollapse |
                   ImGuiWindowFlags_NoSavedSettings;
        }

        const char* OrDash(const std::string& value)
        {
            return value.empty() ? "-" : value.c_str();
        }

        std::string FormatOptionalInt(int value)
        {
            return value < 0 ? "-" : std::to_string(value);
        }

        std::string ColumnTypeLabel(const DbColumnInfo& column)
        {
            return column.dataType.empty() ? column.udtName : column.dataType;
        }

        bool HasDatabaseDefault(const DbColumnInfo& column)
        {
            return !column.defaultValue.empty();
        }

        bool IsRequiredInputColumn(const DbColumnInfo& column)
        {
            return !column.isNullable && !HasDatabaseDefault(column);
        }

        const char* InsertValueHint(const DbColumnInfo& column)
        {
            if (IsRequiredInputColumn(column))
            {
                return "required";
            }

            if (column.isNullable && !HasDatabaseDefault(column))
            {
                return "NULL";
            }

            return "default";
        }

        bool BufferHasText(const std::array<char, 512>& buffer)
        {
            return buffer[0] != '\0';
        }

        void CopyToBuffer(std::array<char, 512>& buffer, const std::string& value)
        {
            buffer.fill('\0');
            const size_t copyLength = std::min(buffer.size() - 1, value.size());
            std::memcpy(buffer.data(), value.data(), copyLength);
        }
    }

    bool MainWindow::Initialize()
    {
        appRoot_ = PostgreSqlConnection::FindAppRoot();
        Log::Initialize(appRoot_);
        Log::Info("Startup", "Homec.Db initialized. AppRoot=" + appRoot_.string());

        schemaReader_ = std::make_unique<DatabaseSchemaReader>(connection_);
        scriptRunner_ = std::make_unique<SqlScriptRunner>(connection_);
        tableDataService_ = std::make_unique<TableDataService>(connection_);

        ConnectFromConfig();
        RefreshScripts();

        return true;
    }

    void MainWindow::ConnectFromConfig()
    {
        Log::Info("Connection", "Connecting from config.");
        connection_.Disconnect();

        if (!connection_.LoadConnectionStringFromConfig(appRoot_))
        {
            Log::Error("Connection", connection_.LastError());
            SetStatus(connection_.LastError(), false);
            tables_.clear();
            selectedTableRows_ = {};
            insertFields_.clear();
            editFields_.clear();
            orderColumnIndex_ = -1;
            orderDescending_ = false;
            return;
        }

        Log::Info("Connection", "Config loaded: " + connection_.ConfigPath().string());
        Log::Info("Connection", "Connection string: " + connection_.SafeConnectionLabel());

        if (!connection_.Connect())
        {
            Log::Error("Connection", connection_.LastError());
            SetStatus(connection_.LastError(), false);
            tables_.clear();
            selectedTableRows_ = {};
            insertFields_.clear();
            editFields_.clear();
            orderColumnIndex_ = -1;
            orderDescending_ = false;
            return;
        }

        Log::Info("Connection", "PostgreSQL connection opened.");

        std::string error;
        if (scriptRunner_ && !scriptRunner_->EnsureHistoryTable(error))
        {
            Log::Error("Scripts", error);
            SetStatus(error, false);
            return;
        }

        RefreshDatabase();
        SetStatus("Connected to existing PostgreSQL database.", true);
    }

    void MainWindow::RefreshDatabase()
    {
        if (!schemaReader_)
        {
            return;
        }

        const int previousSelectedTableIndex = selectedTableIndex_;

        std::string error;
        if (!schemaReader_->ReadPublicSchema(tables_, error))
        {
            Log::Error("Schema", error);
            SetStatus(error, false);
            tables_.clear();
            selectedTableIndex_ = -1;
            selectedTableRows_ = {};
            tableRowsIndex_ = -1;
            insertFields_.clear();
            insertFormTableIndex_ = -1;
            selectedRowIndex_ = -1;
            editFields_.clear();
            editFormTableIndex_ = -1;
            orderColumnIndex_ = -1;
            orderDescending_ = false;
            return;
        }

        Log::Info("Schema", "Loaded public schema tables: " + std::to_string(tables_.size()));

        if (selectedTableIndex_ >= static_cast<int>(tables_.size()))
        {
            selectedTableIndex_ = tables_.empty() ? -1 : 0;
        }
        if (selectedTableIndex_ < 0 && !tables_.empty())
        {
            selectedTableIndex_ = 0;
        }

        if (!HasSelectedTable())
        {
            selectedTableRows_ = {};
            tableRowsIndex_ = -1;
            insertFields_.clear();
            insertFormTableIndex_ = -1;
            selectedRowIndex_ = -1;
            editFields_.clear();
            editFormTableIndex_ = -1;
            insertMode_ = false;
            orderColumnIndex_ = -1;
            orderDescending_ = false;
            return;
        }

        if (previousSelectedTableIndex != selectedTableIndex_ || insertFormTableIndex_ != selectedTableIndex_)
        {
            insertMode_ = false;
            ResetInsertForm();
            selectedRowIndex_ = -1;
            ResetEditForm();
            orderColumnIndex_ = -1;
            orderDescending_ = false;
        }

        RefreshSelectedTableRows();
    }

    void MainWindow::RefreshScripts()
    {
        if (!scriptRunner_)
        {
            return;
        }

        std::string error;
        if (!scriptRunner_->LoadScripts(appRoot_ / "Scripts", scripts_, error))
        {
            Log::Warn("Scripts", error);
            SetStatus(error, false);
            scripts_.clear();
            selectedScriptIndex_ = -1;
            return;
        }

        Log::Info("Scripts", "Loaded SQL scripts: " + std::to_string(scripts_.size()));

        if (selectedScriptIndex_ >= static_cast<int>(scripts_.size()))
        {
            selectedScriptIndex_ = scripts_.empty() ? -1 : 0;
        }
        if (selectedScriptIndex_ < 0 && !scripts_.empty())
        {
            selectedScriptIndex_ = 0;
        }
    }

    bool MainWindow::HasSelectedTable() const
    {
        return selectedTableIndex_ >= 0 && selectedTableIndex_ < static_cast<int>(tables_.size());
    }

    void MainWindow::RefreshSelectedTableRows()
    {
        if (!tableDataService_ || !HasSelectedTable())
        {
            selectedTableRows_ = {};
            tableRowsIndex_ = -1;
            selectedRowIndex_ = -1;
            ResetEditForm();
            return;
        }

        rowLimit_ = std::clamp(rowLimit_, 1, 1000);

        std::string error;
        const DbTableInfo& table = tables_[selectedTableIndex_];
        std::string orderColumnName;
        if (orderColumnIndex_ >= 0 && orderColumnIndex_ < static_cast<int>(table.columns.size()))
        {
            orderColumnName = table.columns[orderColumnIndex_].name;
        }
        else
        {
            orderColumnIndex_ = -1;
            orderDescending_ = false;
        }

        if (!tableDataService_->ReadRows(
            table,
            rowLimit_,
            selectedTableRows_,
            error,
            orderColumnName,
            orderDescending_))
        {
            tableRowsIndex_ = -1;
            Log::Error("Rows", error);
            SetStatus(error, false);
            return;
        }

        tableRowsIndex_ = selectedTableIndex_;
        if (selectedRowIndex_ >= static_cast<int>(selectedTableRows_.rows.size()))
        {
            selectedRowIndex_ = -1;
            ResetEditForm();
        }

        Log::Info("Rows", "Loaded " + std::to_string(selectedTableRows_.rows.size()) +
            " rows from " + table.DisplayName());
    }

    void MainWindow::ResetInsertForm()
    {
        insertFields_.clear();
        insertFormTableIndex_ = selectedTableIndex_;

        if (!HasSelectedTable())
        {
            return;
        }

        const DbTableInfo& table = tables_[selectedTableIndex_];
        insertFields_.reserve(table.columns.size());
        for (const DbColumnInfo& column : table.columns)
        {
            InsertFieldState state;
            state.include = false;
            state.useNull = false;
            state.value.fill('\0');
            insertFields_.push_back(state);
        }
    }

    void MainWindow::BeginInsertRow()
    {
        if (!HasSelectedTable())
        {
            return;
        }

        ResetInsertForm();
        insertMode_ = true;
        insertFocusPending_ = true;
        insertFocusColumnIndex_ = 0;
        selectedRowIndex_ = -1;
        ResetEditForm();

        const DbTableInfo& table = tables_[selectedTableIndex_];
        for (int index = 0; index < static_cast<int>(table.columns.size()); ++index)
        {
            if (IsRequiredInputColumn(table.columns[index]))
            {
                insertFocusColumnIndex_ = index;
                break;
            }
        }

        SetStatus("New row ready: fill fields, then Save Row.", true);
    }

    void MainWindow::CancelInsertRow()
    {
        insertMode_ = false;
        insertFocusPending_ = false;
        insertFocusColumnIndex_ = -1;
        ResetInsertForm();
        SetStatus("Insert cancelled.", true);
        Log::Info("Insert", "Insert cancelled.");
    }

    bool MainWindow::SaveInsertRow(const DbTableInfo& table)
    {
        if (!HasSelectedTable())
        {
            return false;
        }

        if (insertFormTableIndex_ != selectedTableIndex_ || insertFields_.size() != table.columns.size())
        {
            ResetInsertForm();
        }

        std::vector<InsertColumnValue> values;
        values.reserve(table.columns.size());

        std::string validationError;
        for (int index = 0; index < static_cast<int>(table.columns.size()); ++index)
        {
            const DbColumnInfo& column = table.columns[index];
            InsertFieldState& field = insertFields_[index];
            if (field.useNull)
            {
                field.include = true;
            }

            if (IsRequiredInputColumn(column) &&
                (!field.include || field.useNull || !BufferHasText(field.value)))
            {
                validationError = "Required column must be filled before saving: " + column.name;
                insertFocusColumnIndex_ = index;
                insertFocusPending_ = true;
                break;
            }

            InsertColumnValue value;
            value.columnName = column.name;
            value.include = field.include;
            value.useNull = field.useNull;
            value.value = field.value.data();
            values.push_back(std::move(value));
        }

        if (!validationError.empty())
        {
            SetStatus(validationError, false);
            Log::Warn("Insert", validationError);
            return false;
        }

        std::string error;
        if (tableDataService_ && tableDataService_->InsertRow(table, values, error))
        {
            SetStatus("Inserted row into " + table.DisplayName(), true);
            Log::Info("Insert", "Inserted row into " + table.DisplayName());
            insertMode_ = false;
            ResetInsertForm();
            RefreshSelectedTableRows();
            return true;
        }

        SetStatus(error, false);
        Log::Error("Insert", error);
        return false;
    }

    bool MainWindow::HasSelectedRow() const
    {
        return HasSelectedTable() &&
               selectedRowIndex_ >= 0 &&
               selectedRowIndex_ < static_cast<int>(selectedTableRows_.rows.size()) &&
               selectedRowIndex_ < static_cast<int>(selectedTableRows_.rowIds.size());
    }

    void MainWindow::ResetEditForm()
    {
        editFields_.clear();
        editFormTableIndex_ = selectedTableIndex_;

        if (!HasSelectedRow())
        {
            return;
        }

        LoadEditFormFromRow(selectedRowIndex_);
    }

    void MainWindow::LoadEditFormFromRow(int rowIndex)
    {
        editFields_.clear();
        editFormTableIndex_ = selectedTableIndex_;
        selectedRowIndex_ = rowIndex;

        if (!HasSelectedRow())
        {
            selectedRowIndex_ = -1;
            return;
        }

        const DbTableInfo& table = tables_[selectedTableIndex_];
        const std::vector<DbCellValue>& row = selectedTableRows_.rows[selectedRowIndex_];

        editFields_.reserve(table.columns.size());
        for (int index = 0; index < static_cast<int>(table.columns.size()); ++index)
        {
            InsertFieldState state;
            state.include = false;
            state.useNull = index < static_cast<int>(row.size()) && row[index].isNull;
            state.value.fill('\0');
            if (index < static_cast<int>(row.size()) && !row[index].isNull)
            {
                CopyToBuffer(state.value, row[index].value);
            }
            editFields_.push_back(state);
        }

        editFocusPending_ = true;
        editFocusColumnIndex_ = table.columns.empty() ? -1 : 0;
        SetStatus("Editing row " + std::to_string(rowIndex + 1) + " in " + table.DisplayName(), true);
    }

    void MainWindow::CancelEditRow()
    {
        selectedRowIndex_ = -1;
        editFocusPending_ = false;
        editFocusColumnIndex_ = -1;
        ResetEditForm();
        SetStatus("Edit cancelled.", true);
        Log::Info("Update", "Edit cancelled.");
    }

    bool MainWindow::SaveEditRow(const DbTableInfo& table)
    {
        if (editFormTableIndex_ != selectedTableIndex_ || editFields_.size() != table.columns.size())
        {
            ResetEditForm();
        }

        if (!HasSelectedRow())
        {
            SetStatus("No row selected.", false);
            return false;
        }

        std::vector<InsertColumnValue> values;
        values.reserve(table.columns.size());

        for (int index = 0; index < static_cast<int>(table.columns.size()); ++index)
        {
            InsertColumnValue value;
            value.columnName = table.columns[index].name;
            value.include = editFields_[index].include;
            value.useNull = editFields_[index].useNull;
            value.value = editFields_[index].value.data();
            values.push_back(std::move(value));
        }

        const std::string rowId = selectedTableRows_.rowIds[selectedRowIndex_];
        std::string error;
        if (tableDataService_ && tableDataService_->UpdateRow(table, rowId, values, error))
        {
            SetStatus("Updated row in " + table.DisplayName(), true);
            Log::Info("Update", "Updated row " + rowId + " in " + table.DisplayName());
            selectedRowIndex_ = -1;
            ResetEditForm();
            RefreshSelectedTableRows();
            return true;
        }

        SetStatus(error, false);
        Log::Error("Update", error);
        return false;
    }

    void MainWindow::SetRowsOrder(int columnIndex, bool descending)
    {
        if (!HasSelectedTable())
        {
            return;
        }

        const DbTableInfo& table = tables_[selectedTableIndex_];
        if (columnIndex < 0 || columnIndex >= static_cast<int>(table.columns.size()))
        {
            return;
        }

        insertMode_ = false;
        insertFocusPending_ = false;
        insertFocusColumnIndex_ = -1;
        ResetInsertForm();
        selectedRowIndex_ = -1;
        editFocusPending_ = false;
        editFocusColumnIndex_ = -1;
        ResetEditForm();

        orderColumnIndex_ = columnIndex;
        orderDescending_ = descending;

        RefreshSelectedTableRows();

        const std::string direction = descending ? "DESC" : "ASC";
        SetStatus("Rows ordered by " + table.columns[columnIndex].name + " " + direction, true);
        Log::Info("Rows", "Order by " + table.DisplayName() + "." + table.columns[columnIndex].name + " " + direction);
    }

    void MainWindow::ClearRowsOrder()
    {
        orderColumnIndex_ = -1;
        orderDescending_ = false;
        selectedRowIndex_ = -1;
        ResetEditForm();
        RefreshSelectedTableRows();
        SetStatus("Row order reset to default.", true);
        Log::Info("Rows", "Order reset to default.");
    }

    void MainWindow::SetStatus(std::string message, bool success)
    {
        statusMessage_ = std::move(message);
        statusSuccess_ = success;
    }

    void MainWindow::DrawConnectionPanel()
    {
        ImGui::TextUnformatted("PostgreSQL");
        ImGui::SameLine();
        if (connection_.IsConnected())
        {
            ImGui::TextColored(ImVec4(0.38f, 0.86f, 0.48f, 1.0f), "Connected");
        }
        else
        {
            ImGui::TextColored(ImVec4(0.95f, 0.38f, 0.32f, 1.0f), "Disconnected");
        }

        ImGui::TextDisabled("Root: %s", appRoot_.string().c_str());
        ImGui::TextDisabled("Config: %s", connection_.ConfigPath().empty() ? "-" : connection_.ConfigPath().string().c_str());
        ImGui::TextDisabled("Log: %s", Log::FilePath().empty() ? "-" : Log::FilePath().string().c_str());
        ImGui::TextWrapped("%s", connection_.SafeConnectionLabel().c_str());

        if (ImGui::Button("Reconnect"))
        {
            ConnectFromConfig();
            RefreshScripts();
        }
        ImGui::SameLine();
        if (ImGui::Button("Refresh"))
        {
            RefreshDatabase();
            RefreshScripts();
        }

        if (!statusMessage_.empty())
        {
            const ImVec4 color = statusSuccess_
                ? ImVec4(0.38f, 0.86f, 0.48f, 1.0f)
                : ImVec4(0.95f, 0.38f, 0.32f, 1.0f);
            ImGui::TextColored(color, "%s", statusMessage_.c_str());
        }
    }

    void MainWindow::DrawInlineInsertRow(const DbTableInfo& table)
    {
        if (insertFormTableIndex_ != selectedTableIndex_ || insertFields_.size() != table.columns.size())
        {
            ResetInsertForm();
        }

        ImGui::TableNextRow();
        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(ImVec4(0.10f, 0.18f, 0.28f, 1.0f)));
        ImGui::TableSetColumnIndex(0);
        ImGui::TextColored(ImVec4(0.58f, 0.78f, 1.0f, 1.0f), "new");

        for (int index = 0; index < static_cast<int>(table.columns.size()); ++index)
        {
            const DbColumnInfo& column = table.columns[index];
            InsertFieldState& state = insertFields_[index];

            if (!state.include || !column.isNullable)
            {
                state.useNull = false;
            }
            if (state.useNull)
            {
                state.include = true;
            }

            ImGui::TableSetColumnIndex(index + 1);

            char valueId[64]{};
            std::snprintf(valueId, sizeof(valueId), "##inline_insert_value_%d", index);

            if (!state.useNull)
            {
                ImGui::SetNextItemWidth(-1.0f);
                if (insertFocusPending_ && index == insertFocusColumnIndex_)
                {
                    ImGui::SetKeyboardFocusHere();
                    insertFocusPending_ = false;
                }
                if (ImGui::InputTextWithHint(
                    valueId,
                    state.include ? "" : InsertValueHint(column),
                    state.value.data(),
                    state.value.size()))
                {
                    state.include = true;
                }
            }
            else
            {
                ImGui::TextDisabled("NULL");
            }
        }
    }

    void MainWindow::DrawInlineEditRow(const DbTableInfo& table, int rowIndex)
    {
        if (editFormTableIndex_ != selectedTableIndex_ || editFields_.size() != table.columns.size())
        {
            LoadEditFormFromRow(rowIndex);
        }

        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(ImVec4(0.19f, 0.16f, 0.08f, 1.0f)));
        ImGui::TableSetColumnIndex(0);
        ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.42f, 1.0f), "edit");

        for (int index = 0; index < static_cast<int>(table.columns.size()); ++index)
        {
            const DbColumnInfo& column = table.columns[index];
            InsertFieldState& state = editFields_[index];

            if (!column.isNullable && state.useNull)
            {
                state.useNull = false;
            }

            ImGui::TableSetColumnIndex(index + 1);

            char nullId[64]{};
            char valueId[64]{};
            std::snprintf(nullId, sizeof(nullId), "##inline_edit_null_%d", index);
            std::snprintf(valueId, sizeof(valueId), "##inline_edit_value_%d", index);

            if (column.isNullable)
            {
                if (ImGui::Checkbox(nullId, &state.useNull))
                {
                    state.include = true;
                    if (state.useNull)
                    {
                        state.value[0] = '\0';
                    }
                }
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("NULL");
                }
                ImGui::SameLine();
            }

            if (!state.useNull)
            {
                ImGui::SetNextItemWidth(-1.0f);
                if (editFocusPending_ && index == editFocusColumnIndex_)
                {
                    ImGui::SetKeyboardFocusHere();
                    editFocusPending_ = false;
                }
                if (ImGui::InputText(valueId, state.value.data(), state.value.size()))
                {
                    state.include = true;
                }
            }
            else
            {
                ImGui::TextDisabled("NULL");
            }
        }
    }

    void MainWindow::DrawRowsHeaderContextMenu(const DbTableInfo& table)
    {
        ImGuiTable* imguiTable = ImGui::GetCurrentTable();
        if (!imguiTable || !ImGui::TableBeginContextMenuPopup(imguiTable))
        {
            return;
        }

        const int dataColumnIndex = imguiTable->ContextPopupColumn - 1;
        if (dataColumnIndex >= 0 && dataColumnIndex < static_cast<int>(table.columns.size()))
        {
            const DbColumnInfo& column = table.columns[dataColumnIndex];
            ImGui::Separator();
            ImGui::TextDisabled("%s", column.name.c_str());

            const bool isAscending = orderColumnIndex_ == dataColumnIndex && !orderDescending_;
            const bool isDescending = orderColumnIndex_ == dataColumnIndex && orderDescending_;
            if (ImGui::MenuItem("Order By ASC", nullptr, isAscending))
            {
                SetRowsOrder(dataColumnIndex, false);
            }
            if (ImGui::MenuItem("Order By DESC", nullptr, isDescending))
            {
                SetRowsOrder(dataColumnIndex, true);
            }
            if (orderColumnIndex_ >= 0 && ImGui::MenuItem("Clear Order"))
            {
                ClearRowsOrder();
            }
        }

        ImGui::EndPopup();
    }

    void MainWindow::DrawRowsPanel()
    {
        if (!HasSelectedTable())
        {
            ImGui::TextDisabled("No table selected.");
            return;
        }

        const DbTableInfo& table = tables_[selectedTableIndex_];
        ImGui::Text("%s", table.DisplayName().c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%zu rows loaded", selectedTableRows_.rows.size());

        ImGui::SameLine();
        if (insertMode_)
        {
            if (ImGui::Button("Save Row"))
            {
                SaveInsertRow(table);
            }
            ImGui::SameLine();
            if (ImGui::Button("Clear"))
            {
                ResetInsertForm();
                insertFocusPending_ = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
            {
                CancelInsertRow();
            }
        }
        else if (HasSelectedRow())
        {
            if (ImGui::Button("Update Row"))
            {
                SaveEditRow(table);
            }
            ImGui::SameLine();
            if (ImGui::Button("Reload Row"))
            {
                LoadEditFormFromRow(selectedRowIndex_);
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
            {
                CancelEditRow();
            }
        }
        else if (ImGui::Button("Insert Row"))
        {
            BeginInsertRow();
        }

        ImGui::SetNextItemWidth(90.0f);
        if (ImGui::InputInt("Limit", &rowLimit_, 10, 100))
        {
            rowLimit_ = std::clamp(rowLimit_, 1, 1000);
        }
        ImGui::SameLine();
        if (ImGui::Button("Refresh Rows"))
        {
            RefreshSelectedTableRows();
        }

        if (tableRowsIndex_ != selectedTableIndex_)
        {
            RefreshSelectedTableRows();
        }

        if (insertMode_ && ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            CancelInsertRow();
        }
        else if (HasSelectedRow() && ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            CancelEditRow();
        }

        const ImGuiTableFlags flags = ImGuiTableFlags_Borders |
                                      ImGuiTableFlags_RowBg |
                                      ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollX |
                                      ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_SizingFixedFit;

        if (ImGui::BeginTable("RowsTable", static_cast<int>(selectedTableRows_.columns.size()) + 1, flags, ImVec2(0.0f, 0.0f)))
        {
            ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 56.0f);
            std::vector<std::string> headerLabels;
            headerLabels.reserve(selectedTableRows_.columns.size());
            for (int columnIndex = 0; columnIndex < static_cast<int>(selectedTableRows_.columns.size()); ++columnIndex)
            {
                headerLabels.push_back(selectedTableRows_.columns[columnIndex]);
                if (orderColumnIndex_ == columnIndex)
                {
                    headerLabels.back() += orderDescending_ ? " [DESC]" : " [ASC]";
                }
                ImGui::TableSetupColumn(headerLabels.back().c_str(), ImGuiTableColumnFlags_WidthFixed, 160.0f);
            }
            ImGui::TableHeadersRow();
            DrawRowsHeaderContextMenu(table);

            if (insertMode_)
            {
                DrawInlineInsertRow(table);
            }

            for (int rowIndex = 0; rowIndex < static_cast<int>(selectedTableRows_.rows.size()); ++rowIndex)
            {
                const std::vector<DbCellValue>& row = selectedTableRows_.rows[rowIndex];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);

                const bool isEditingRow = HasSelectedRow() && selectedRowIndex_ == rowIndex;
                if (isEditingRow)
                {
                    DrawInlineEditRow(table, rowIndex);
                    continue;
                }

                char rowLabel[32]{};
                std::snprintf(rowLabel, sizeof(rowLabel), "%d##row_%d", rowIndex + 1, rowIndex);
                ImGui::Selectable(
                    rowLabel,
                    selectedRowIndex_ == rowIndex,
                    ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap);

                char popupId[64]{};
                std::snprintf(popupId, sizeof(popupId), "RowMenu_%d", rowIndex);
                if (ImGui::BeginPopupContextItem(popupId))
                {
                    if (ImGui::MenuItem("Edit"))
                    {
                        if (insertMode_)
                        {
                            CancelInsertRow();
                        }
                        LoadEditFormFromRow(rowIndex);
                    }
                    ImGui::EndPopup();
                }

                for (int columnIndex = 0; columnIndex < static_cast<int>(row.size()); ++columnIndex)
                {
                    ImGui::TableSetColumnIndex(columnIndex + 1);
                    if (row[columnIndex].isNull)
                    {
                        ImGui::TextDisabled("NULL");
                    }
                    else
                    {
                        ImGui::TextUnformatted(row[columnIndex].value.c_str());
                    }
                }
            }

            ImGui::EndTable();
        }
    }

    void MainWindow::DrawSchemaPanel()
    {
        ImGui::TextUnformatted("Table Columns");

        if (!HasSelectedTable())
        {
            ImGui::TextDisabled("No table selected.");
            return;
        }

        const DbTableInfo& table = tables_[selectedTableIndex_];
        ImGui::Text("%s", table.DisplayName().c_str());
        ImGui::TextDisabled("%zu columns", table.columns.size());

        const ImGuiTableFlags flags = ImGuiTableFlags_Borders |
                                      ImGuiTableFlags_RowBg |
                                      ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_SizingStretchProp;

        if (ImGui::BeginTable("ColumnsTable", 7, flags, ImVec2(0.0f, 0.0f)))
        {
            ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 42.0f);
            ImGui::TableSetupColumn("Column");
            ImGui::TableSetupColumn("Type");
            ImGui::TableSetupColumn("Nullable", ImGuiTableColumnFlags_WidthFixed, 80.0f);
            ImGui::TableSetupColumn("Default");
            ImGui::TableSetupColumn("Length", ImGuiTableColumnFlags_WidthFixed, 70.0f);
            ImGui::TableSetupColumn("Numeric", ImGuiTableColumnFlags_WidthFixed, 90.0f);
            ImGui::TableHeadersRow();

            for (const DbColumnInfo& column : table.columns)
            {
                const std::string length = FormatOptionalInt(column.characterMaximumLength);
                const std::string numeric = column.numericPrecision < 0
                    ? "-"
                    : std::to_string(column.numericPrecision) + "," + FormatOptionalInt(column.numericScale);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Text("%d", column.ordinalPosition);
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(column.name.c_str());
                ImGui::TableSetColumnIndex(2);
                const std::string typeLabel = ColumnTypeLabel(column);
                ImGui::Text("%s", typeLabel.c_str());
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(column.isNullable ? "YES" : "NO");
                ImGui::TableSetColumnIndex(4);
                ImGui::TextUnformatted(OrDash(column.defaultValue));
                ImGui::TableSetColumnIndex(5);
                ImGui::TextUnformatted(length.c_str());
                ImGui::TableSetColumnIndex(6);
                ImGui::TextUnformatted(numeric.c_str());
            }

            ImGui::EndTable();
        }
    }

    void MainWindow::DrawInsertPanel()
    {
        if (!HasSelectedTable())
        {
            ImGui::TextDisabled("No table selected.");
            return;
        }

        const DbTableInfo& table = tables_[selectedTableIndex_];
        if (insertFormTableIndex_ != selectedTableIndex_ || insertFields_.size() != table.columns.size())
        {
            ResetInsertForm();
        }

        ImGui::Text("%s", table.DisplayName().c_str());
        if (!insertMode_)
        {
            ImGui::Spacing();
            if (ImGui::Button("Insert Row", ImVec2(140.0f, 0.0f)))
            {
                BeginInsertRow();
            }
            return;
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            CancelInsertRow();
            return;
        }

        ImGui::SameLine();
        if (ImGui::Button("Clear Form"))
        {
            ResetInsertForm();
            insertFocusPending_ = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
        {
            CancelInsertRow();
            return;
        }

        const ImGuiTableFlags flags = ImGuiTableFlags_Borders |
                                      ImGuiTableFlags_RowBg |
                                      ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_SizingStretchProp;

        if (ImGui::BeginTable("InsertFields", 6, flags, ImVec2(0.0f, -42.0f)))
        {
            ImGui::TableSetupColumn("Use", ImGuiTableColumnFlags_WidthFixed, 48.0f);
            ImGui::TableSetupColumn("Column", ImGuiTableColumnFlags_WidthFixed, 130.0f);
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 115.0f);
            ImGui::TableSetupColumn("Null", ImGuiTableColumnFlags_WidthFixed, 52.0f);
            ImGui::TableSetupColumn("Value");
            ImGui::TableSetupColumn("Default", ImGuiTableColumnFlags_WidthFixed, 150.0f);
            ImGui::TableHeadersRow();

            for (int index = 0; index < static_cast<int>(table.columns.size()); ++index)
            {
                const DbColumnInfo& column = table.columns[index];
                InsertFieldState& state = insertFields_[index];

                char useId[64]{};
                char nullId[64]{};
                char valueId[64]{};
                std::snprintf(useId, sizeof(useId), "##use_%d", index);
                std::snprintf(nullId, sizeof(nullId), "##null_%d", index);
                std::snprintf(valueId, sizeof(valueId), "##value_%d", index);

                if (!state.include || !column.isNullable)
                {
                    state.useNull = false;
                }
                if (state.useNull)
                {
                    state.include = true;
                }

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                if (ImGui::Checkbox(useId, &state.include) && !state.include)
                {
                    state.useNull = false;
                }

                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(column.name.c_str());

                ImGui::TableSetColumnIndex(2);
                const std::string typeLabel = ColumnTypeLabel(column);
                ImGui::TextUnformatted(typeLabel.c_str());

                ImGui::TableSetColumnIndex(3);
                if (state.include && column.isNullable)
                {
                    if (ImGui::Checkbox(nullId, &state.useNull) && state.useNull)
                    {
                        state.include = true;
                    }
                }
                else
                {
                    ImGui::TextDisabled("-");
                }

                ImGui::TableSetColumnIndex(4);
                if (!state.useNull)
                {
                    ImGui::SetNextItemWidth(-1.0f);
                    if (insertFocusPending_ && index == insertFocusColumnIndex_)
                    {
                        ImGui::SetKeyboardFocusHere();
                        insertFocusPending_ = false;
                    }
                    if (ImGui::InputTextWithHint(valueId, state.include ? "" : "default", state.value.data(), state.value.size()))
                    {
                        state.include = true;
                    }
                }
                else
                {
                    ImGui::TextDisabled("NULL");
                }

                ImGui::TableSetColumnIndex(5);
                ImGui::TextUnformatted(OrDash(column.defaultValue));
            }

            ImGui::EndTable();
        }

        if (ImGui::Button("Save Row"))
        {
            SaveInsertRow(table);
        }
    }

    void MainWindow::DrawEditPanel()
    {
        if (!HasSelectedTable())
        {
            ImGui::TextDisabled("No table selected.");
            return;
        }

        const DbTableInfo& table = tables_[selectedTableIndex_];
        if (editFormTableIndex_ != selectedTableIndex_ || editFields_.size() != table.columns.size())
        {
            ResetEditForm();
        }

        if (!HasSelectedRow())
        {
            ImGui::TextDisabled("No row selected.");
            return;
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            CancelEditRow();
            return;
        }

        ImGui::Text("%s", table.DisplayName().c_str());
        ImGui::TextDisabled("Row id: %s", selectedTableRows_.rowIds[selectedRowIndex_].c_str());
        ImGui::SameLine();
        if (ImGui::Button("Reload Row"))
        {
            LoadEditFormFromRow(selectedRowIndex_);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
        {
            CancelEditRow();
            return;
        }

        const ImGuiTableFlags flags = ImGuiTableFlags_Borders |
                                      ImGuiTableFlags_RowBg |
                                      ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_SizingStretchProp;

        if (ImGui::BeginTable("EditFields", 5, flags, ImVec2(0.0f, -42.0f)))
        {
            ImGui::TableSetupColumn("Use", ImGuiTableColumnFlags_WidthFixed, 48.0f);
            ImGui::TableSetupColumn("Column", ImGuiTableColumnFlags_WidthFixed, 140.0f);
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 115.0f);
            ImGui::TableSetupColumn("Null", ImGuiTableColumnFlags_WidthFixed, 52.0f);
            ImGui::TableSetupColumn("Value");
            ImGui::TableHeadersRow();

            for (int index = 0; index < static_cast<int>(table.columns.size()); ++index)
            {
                const DbColumnInfo& column = table.columns[index];
                InsertFieldState& state = editFields_[index];

                char useId[64]{};
                char nullId[64]{};
                char valueId[64]{};
                std::snprintf(useId, sizeof(useId), "##edit_use_%d", index);
                std::snprintf(nullId, sizeof(nullId), "##edit_null_%d", index);
                std::snprintf(valueId, sizeof(valueId), "##edit_value_%d", index);

                if (!column.isNullable && state.useNull)
                {
                    state.useNull = false;
                }
                if (state.useNull)
                {
                    state.include = true;
                }

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                if (ImGui::Checkbox(useId, &state.include) && !state.include)
                {
                    state.useNull = false;
                }

                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(column.name.c_str());

                ImGui::TableSetColumnIndex(2);
                const std::string typeLabel = ColumnTypeLabel(column);
                ImGui::TextUnformatted(typeLabel.c_str());

                ImGui::TableSetColumnIndex(3);
                if (column.isNullable)
                {
                    if (ImGui::Checkbox(nullId, &state.useNull) && state.useNull)
                    {
                        state.include = true;
                    }
                }
                else
                {
                    ImGui::TextDisabled("-");
                }

                ImGui::TableSetColumnIndex(4);
                if (!state.useNull)
                {
                    ImGui::SetNextItemWidth(-1.0f);
                    if (editFocusPending_ && index == editFocusColumnIndex_)
                    {
                        ImGui::SetKeyboardFocusHere();
                        editFocusPending_ = false;
                    }
                    if (ImGui::InputText(valueId, state.value.data(), state.value.size()))
                    {
                        state.include = true;
                    }
                }
                else
                {
                    ImGui::TextDisabled("NULL");
                }
            }

            ImGui::EndTable();
        }

        if (ImGui::Button("Update Row"))
        {
            std::vector<InsertColumnValue> values;
            values.reserve(table.columns.size());

            for (int index = 0; index < static_cast<int>(table.columns.size()); ++index)
            {
                InsertColumnValue value;
                value.columnName = table.columns[index].name;
                value.include = editFields_[index].include;
                value.useNull = editFields_[index].useNull;
                value.value = editFields_[index].value.data();
                values.push_back(std::move(value));
            }

            const std::string rowId = selectedTableRows_.rowIds[selectedRowIndex_];
            std::string error;
            if (tableDataService_ && tableDataService_->UpdateRow(table, rowId, values, error))
            {
                SetStatus("Updated row in " + table.DisplayName(), true);
                Log::Info("Update", "Updated row " + rowId + " in " + table.DisplayName());
                selectedRowIndex_ = -1;
                ResetEditForm();
                RefreshSelectedTableRows();
            }
            else
            {
                SetStatus(error, false);
                Log::Error("Update", error);
            }
        }
    }

    void MainWindow::DrawScriptsPanel()
    {
        ScriptRunnerDrawResult drawResult = scriptRunnerPanel_.Draw(
            scripts_,
            selectedScriptIndex_,
            scriptRunner_ ? scriptRunner_->ScriptsRoot() : std::filesystem::path{},
            connection_.IsConnected());
        if (drawResult.runRequested)
        {
            pendingScriptIndex_ = drawResult.scriptIndex;
            ImGui::OpenPopup("Confirm Script Run");
        }
    }

    void MainWindow::DrawConfirmPopup()
    {
        if (pendingScriptIndex_ < 0 || pendingScriptIndex_ >= static_cast<int>(scripts_.size()))
        {
            return;
        }

        const SqlScriptInfo& script = scripts_[pendingScriptIndex_];

        if (ImGui::BeginPopupModal("Confirm Script Run", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextWrapped("Run this SQL script against the current PostgreSQL database?");
            ImGui::Spacing();
            ImGui::Text("%s", script.name.c_str());

            if (ImGui::Button("Run", ImVec2(120.0f, 0.0f)))
            {
                SqlScriptRunResult result = scriptRunner_->RunScript(script);
                SetStatus(result.message, result.success);
                RefreshScripts();
                if (result.success)
                {
                    Log::Info("Scripts", result.message);
                    RefreshDatabase();
                }
                else
                {
                    Log::Error("Scripts", result.message);
                }

                pendingScriptIndex_ = -1;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)))
            {
                pendingScriptIndex_ = -1;
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
    }

    void MainWindow::Draw()
    {
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImVec2 workPos = viewport->WorkPos;
        const ImVec2 workSize = viewport->WorkSize;

        float leftWidth = std::clamp(workSize.x * 0.23f, 280.0f, 360.0f);
        if (workSize.x < 980.0f)
        {
            leftWidth = std::clamp(workSize.x * 0.28f, 240.0f, 300.0f);
        }
        const float centerWidth = std::max(260.0f, workSize.x - leftWidth);

        ImGui::SetNextWindowPos(workPos);
        ImGui::SetNextWindowSize(ImVec2(leftWidth, workSize.y));
        ImGui::Begin("Connection", nullptr, FixedPanelFlags());
        DrawConnectionPanel();
        ImGui::Separator();
        ImGui::Text("Schemas and Tables (%zu)", tables_.size());
        if (tableBrowserPanel_.Draw(tables_, selectedTableIndex_))
        {
            orderColumnIndex_ = -1;
            orderDescending_ = false;
            ResetInsertForm();
            selectedRowIndex_ = -1;
            ResetEditForm();
            RefreshSelectedTableRows();
        }
        ImGui::End();

        ImGui::SetNextWindowPos(ImVec2(workPos.x + leftWidth, workPos.y));
        ImGui::SetNextWindowSize(ImVec2(centerWidth, workSize.y));
        ImGui::Begin("Table Browser", nullptr, FixedPanelFlags());
        if (ImGui::BeginTabBar("TableBrowserTabs"))
        {
            if (ImGui::BeginTabItem("Rows"))
            {
                DrawRowsPanel();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Columns"))
            {
                DrawSchemaPanel();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Scripts"))
            {
                DrawScriptsPanel();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        DrawConfirmPopup();
        ImGui::End();
    }
}
