#include "TableDataService.h"

#include <algorithm>
#include <sstream>

namespace Homec::Db
{
    namespace
    {
        std::string QuoteIdentifier(const std::string& identifier)
        {
            std::string quoted = "\"";
            for (char c : identifier)
            {
                if (c == '"')
                {
                    quoted += "\"\"";
                }
                else
                {
                    quoted += c;
                }
            }
            quoted += "\"";
            return quoted;
        }

        std::string QualifiedTableName(const DbTableInfo& table)
        {
            if (table.schemaName.empty())
            {
                return QuoteIdentifier(table.tableName);
            }

            return QuoteIdentifier(table.schemaName) + "." + QuoteIdentifier(table.tableName);
        }

        std::string ColumnList(const DbTableInfo& table)
        {
            std::ostringstream sql;
            for (size_t index = 0; index < table.columns.size(); ++index)
            {
                if (index > 0)
                {
                    sql << ", ";
                }
                sql << QuoteIdentifier(table.columns[index].name);
            }
            return sql.str();
        }

        bool HasColumn(const DbTableInfo& table, const std::string& columnName)
        {
            return std::any_of(
                table.columns.begin(),
                table.columns.end(),
                [&columnName](const DbColumnInfo& column)
                {
                    return column.name == columnName;
                });
        }

        bool IsResultTuplesOk(PGresult* result)
        {
            return result && Pg::PQresultStatus(result) == Pg::PGRES_TUPLES_OK;
        }
    }

    TableDataService::TableDataService(PostgreSqlConnection& connection)
        : connection_(connection)
    {
    }

    bool TableDataService::ReadRows(
        const DbTableInfo& table,
        int limit,
        DbTableRows& rows,
        std::string& errorMessage,
        const std::string& orderColumnName,
        bool orderDescending)
    {
        rows = {};
        rows.limit = limit;
        errorMessage.clear();

        if (!connection_.IsConnected())
        {
            errorMessage = "PostgreSQL connection is not open.";
            return false;
        }

        if (table.tableName.empty() || table.columns.empty())
        {
            errorMessage = "Table has no readable columns.";
            return false;
        }

        limit = std::clamp(limit, 1, 1000);

        std::ostringstream sql;
        sql << "SELECT ctid::text, " << ColumnList(table)
            << " FROM " << QualifiedTableName(table);

        if (!orderColumnName.empty())
        {
            if (!HasColumn(table, orderColumnName))
            {
                errorMessage = "Order column is not part of the selected table: " + orderColumnName;
                return false;
            }

            sql << " ORDER BY " << QuoteIdentifier(orderColumnName)
                << (orderDescending ? " DESC" : " ASC")
                << ", ctid";
        }
        else
        {
            sql << " ORDER BY ctid";
        }

        sql << " LIMIT " << limit << ";";

        PgResultPtr result = connection_.Execute(sql.str());
        if (!IsResultTuplesOk(result.get()))
        {
            errorMessage = connection_.LastError();
            return false;
        }

        rows.columns.reserve(table.columns.size());
        for (const DbColumnInfo& column : table.columns)
        {
            rows.columns.push_back(column.name);
        }

        const int rowCount = Pg::PQntuples(result.get());
        rows.rowIds.reserve(static_cast<size_t>(rowCount));
        rows.rows.reserve(static_cast<size_t>(rowCount));
        for (int rowIndex = 0; rowIndex < rowCount; ++rowIndex)
        {
            rows.rowIds.push_back(Pg::PQgetvalue(result.get(), rowIndex, 0));

            std::vector<DbCellValue> row;
            row.reserve(table.columns.size());

            for (int columnIndex = 0; columnIndex < static_cast<int>(table.columns.size()); ++columnIndex)
            {
                DbCellValue cell;
                const int resultColumnIndex = columnIndex + 1;
                cell.isNull = Pg::PQgetisnull(result.get(), rowIndex, resultColumnIndex) != 0;
                if (!cell.isNull)
                {
                    cell.value = Pg::PQgetvalue(result.get(), rowIndex, resultColumnIndex);
                }
                row.push_back(std::move(cell));
            }

            rows.rows.push_back(std::move(row));
        }

        return true;
    }

    bool TableDataService::InsertRow(
        const DbTableInfo& table,
        const std::vector<InsertColumnValue>& values,
        std::string& errorMessage)
    {
        errorMessage.clear();

        if (!connection_.IsConnected())
        {
            errorMessage = "PostgreSQL connection is not open.";
            return false;
        }

        std::vector<InsertColumnValue> included;
        for (const InsertColumnValue& value : values)
        {
            if (value.include)
            {
                included.push_back(value);
            }
        }

        std::ostringstream columnsSql;
        std::ostringstream valuesSql;
        std::vector<std::string> params;

        if (included.empty())
        {
            const std::string sql = "INSERT INTO " + QualifiedTableName(table) + " DEFAULT VALUES;";
            return connection_.ExecCommandParams(sql, params, errorMessage);
        }

        for (size_t index = 0; index < included.size(); ++index)
        {
            if (index > 0)
            {
                columnsSql << ", ";
                valuesSql << ", ";
            }

            columnsSql << QuoteIdentifier(included[index].columnName);
            if (included[index].useNull)
            {
                valuesSql << "NULL";
            }
            else
            {
                params.push_back(included[index].value);
                valuesSql << "$" << params.size();
            }
        }

        const std::string sql =
            "INSERT INTO " + QualifiedTableName(table) +
            " (" + columnsSql.str() + ") VALUES (" + valuesSql.str() + ");";

        return connection_.ExecCommandParams(sql, params, errorMessage);
    }

    bool TableDataService::UpdateRow(
        const DbTableInfo& table,
        const std::string& rowId,
        const std::vector<InsertColumnValue>& values,
        std::string& errorMessage)
    {
        errorMessage.clear();

        if (!connection_.IsConnected())
        {
            errorMessage = "PostgreSQL connection is not open.";
            return false;
        }

        if (rowId.empty())
        {
            errorMessage = "No row is selected for update.";
            return false;
        }

        std::vector<InsertColumnValue> included;
        for (const InsertColumnValue& value : values)
        {
            if (value.include)
            {
                included.push_back(value);
            }
        }

        if (included.empty())
        {
            errorMessage = "Edit at least one column before updating a row.";
            return false;
        }

        std::ostringstream setSql;
        std::vector<std::string> params;

        for (size_t index = 0; index < included.size(); ++index)
        {
            if (index > 0)
            {
                setSql << ", ";
            }

            setSql << QuoteIdentifier(included[index].columnName) << " = ";
            if (included[index].useNull)
            {
                setSql << "NULL";
            }
            else
            {
                params.push_back(included[index].value);
                setSql << "$" << params.size();
            }
        }

        params.push_back(rowId);
        const std::string sql =
            "UPDATE " + QualifiedTableName(table) +
            " SET " + setSql.str() +
            " WHERE ctid = $" + std::to_string(params.size()) + "::tid;";

        return connection_.ExecCommandParams(sql, params, errorMessage);
    }
}
