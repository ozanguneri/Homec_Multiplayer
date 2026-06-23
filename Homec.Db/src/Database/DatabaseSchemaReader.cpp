#include "DatabaseSchemaReader.h"

#include <cstdlib>
#include <map>
#include <utility>

namespace Homec::Db
{
    namespace
    {
        std::string PgString(PGresult* result, int row, int column)
        {
            if (!result || Pg::PQgetisnull(result, row, column))
            {
                return {};
            }

            return Pg::PQgetvalue(result, row, column);
        }

        int PgInt(PGresult* result, int row, int column, int fallback = -1)
        {
            const std::string value = PgString(result, row, column);
            return value.empty() ? fallback : std::atoi(value.c_str());
        }
    }

    DatabaseSchemaReader::DatabaseSchemaReader(PostgreSqlConnection& connection)
        : connection_(connection)
    {
    }

    bool DatabaseSchemaReader::ReadPublicSchema(std::vector<DbTableInfo>& tables, std::string& errorMessage)
    {
        tables.clear();
        errorMessage.clear();

        if (!connection_.IsConnected())
        {
            errorMessage = "PostgreSQL connection is not open.";
            return false;
        }

        constexpr const char* tableSql = R"SQL(
            SELECT table_schema, table_name
            FROM information_schema.tables
            WHERE table_schema = 'public'
              AND table_type = 'BASE TABLE'
            ORDER BY table_name;
        )SQL";

        PgResultPtr tableResult = connection_.Execute(tableSql);
        if (!tableResult || Pg::PQresultStatus(tableResult.get()) != Pg::PGRES_TUPLES_OK)
        {
            errorMessage = connection_.LastError();
            return false;
        }

        std::map<std::string, size_t> tableIndexByName;
        const int tableCount = Pg::PQntuples(tableResult.get());
        tables.reserve(static_cast<size_t>(tableCount));

        for (int row = 0; row < tableCount; ++row)
        {
            DbTableInfo table;
            table.schemaName = PgString(tableResult.get(), row, 0);
            table.tableName = PgString(tableResult.get(), row, 1);
            tableIndexByName[table.tableName] = tables.size();
            tables.push_back(std::move(table));
        }

        constexpr const char* columnSql = R"SQL(
            SELECT
                table_name,
                ordinal_position::text,
                column_name,
                data_type,
                udt_name,
                is_nullable,
                COALESCE(column_default, ''),
                COALESCE(character_maximum_length::text, ''),
                COALESCE(numeric_precision::text, ''),
                COALESCE(numeric_scale::text, '')
            FROM information_schema.columns
            WHERE table_schema = 'public'
            ORDER BY table_name, ordinal_position;
        )SQL";

        PgResultPtr columnResult = connection_.Execute(columnSql);
        if (!columnResult || Pg::PQresultStatus(columnResult.get()) != Pg::PGRES_TUPLES_OK)
        {
            errorMessage = connection_.LastError();
            return false;
        }

        const int columnCount = Pg::PQntuples(columnResult.get());
        for (int row = 0; row < columnCount; ++row)
        {
            const std::string tableName = PgString(columnResult.get(), row, 0);
            const auto tableIt = tableIndexByName.find(tableName);
            if (tableIt == tableIndexByName.end())
            {
                continue;
            }

            DbColumnInfo column;
            column.ordinalPosition = PgInt(columnResult.get(), row, 1, 0);
            column.name = PgString(columnResult.get(), row, 2);
            column.dataType = PgString(columnResult.get(), row, 3);
            column.udtName = PgString(columnResult.get(), row, 4);
            column.isNullable = PgString(columnResult.get(), row, 5) == "YES";
            column.defaultValue = PgString(columnResult.get(), row, 6);
            column.characterMaximumLength = PgInt(columnResult.get(), row, 7);
            column.numericPrecision = PgInt(columnResult.get(), row, 8);
            column.numericScale = PgInt(columnResult.get(), row, 9);

            tables[tableIt->second].columns.push_back(std::move(column));
        }

        return true;
    }
}
