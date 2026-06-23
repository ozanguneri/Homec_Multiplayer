#pragma once

#include "../Models/DbTableInfo.h"
#include "../Models/DbTableRows.h"
#include "PostgreSqlConnection.h"

#include <string>
#include <vector>

namespace Homec::Db
{
    struct InsertColumnValue
    {
        std::string columnName;
        bool include = false;
        bool useNull = false;
        std::string value;
    };

    class TableDataService
    {
    public:
        explicit TableDataService(PostgreSqlConnection& connection);

        bool ReadRows(
            const DbTableInfo& table,
            int limit,
            DbTableRows& rows,
            std::string& errorMessage,
            const std::string& orderColumnName = {},
            bool orderDescending = false);
        bool InsertRow(const DbTableInfo& table, const std::vector<InsertColumnValue>& values, std::string& errorMessage);
        bool UpdateRow(const DbTableInfo& table, const std::string& rowId, const std::vector<InsertColumnValue>& values, std::string& errorMessage);

    private:
        PostgreSqlConnection& connection_;
    };
}
