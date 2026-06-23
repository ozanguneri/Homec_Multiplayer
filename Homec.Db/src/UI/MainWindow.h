#pragma once

#include "../Database/DatabaseSchemaReader.h"
#include "../Database/PostgreSqlConnection.h"
#include "../Database/SqlScriptRunner.h"
#include "../Database/TableDataService.h"
#include "ScriptRunnerPanel.h"
#include "TableBrowserPanel.h"

#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Homec::Db
{
    class MainWindow
    {
    public:
        bool Initialize();
        void Draw();

    private:
        struct InsertFieldState
        {
            bool include = false;
            bool useNull = false;
            std::array<char, 512> value{};
        };

        void ConnectFromConfig();
        void RefreshDatabase();
        void RefreshScripts();
        void RefreshSelectedTableRows();
        void ResetInsertForm();
        void ResetEditForm();
        void LoadEditFormFromRow(int rowIndex);
        void BeginInsertRow();
        void CancelInsertRow();
        void CancelEditRow();
        bool SaveInsertRow(const DbTableInfo& table);
        bool SaveEditRow(const DbTableInfo& table);
        void SetRowsOrder(int columnIndex, bool descending);
        void ClearRowsOrder();
        void DrawConnectionPanel();
        void DrawRowsPanel();
        void DrawSchemaPanel();
        void DrawRowsHeaderContextMenu(const DbTableInfo& table);
        void DrawInlineInsertRow(const DbTableInfo& table);
        void DrawInlineEditRow(const DbTableInfo& table, int rowIndex);
        void DrawInsertPanel();
        void DrawEditPanel();
        void DrawScriptsPanel();
        void DrawConfirmPopup();
        void SetStatus(std::string message, bool success);
        bool HasSelectedTable() const;
        bool HasSelectedRow() const;

        std::filesystem::path appRoot_;

        PostgreSqlConnection connection_;
        std::unique_ptr<DatabaseSchemaReader> schemaReader_;
        std::unique_ptr<SqlScriptRunner> scriptRunner_;
        std::unique_ptr<TableDataService> tableDataService_;

        std::vector<DbTableInfo> tables_;
        std::vector<SqlScriptInfo> scripts_;
        DbTableRows selectedTableRows_;
        std::vector<InsertFieldState> insertFields_;
        std::vector<InsertFieldState> editFields_;

        TableBrowserPanel tableBrowserPanel_;
        ScriptRunnerPanel scriptRunnerPanel_;

        int selectedTableIndex_ = -1;
        int tableRowsIndex_ = -1;
        int insertFormTableIndex_ = -1;
        int selectedRowIndex_ = -1;
        int editFormTableIndex_ = -1;
        int insertFocusColumnIndex_ = -1;
        int editFocusColumnIndex_ = -1;
        int rowLimit_ = 100;
        int orderColumnIndex_ = -1;
        int selectedScriptIndex_ = -1;
        int pendingScriptIndex_ = -1;

        std::string statusMessage_;
        bool statusSuccess_ = false;
        bool insertMode_ = false;
        bool orderDescending_ = false;
        bool insertFocusPending_ = false;
        bool editFocusPending_ = false;
    };
}
