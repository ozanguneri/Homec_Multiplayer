#include "SqlScriptRunner.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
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

        std::string ToLower(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return value;
        }

        bool IsSqlFile(const std::filesystem::path& path)
        {
            return ToLower(path.extension().string()) == ".sql";
        }

        std::string ReadTextFile(const std::filesystem::path& path)
        {
            std::ifstream input(path, std::ios::binary);
            std::ostringstream buffer;
            buffer << input.rdbuf();
            return buffer.str();
        }

        bool IsBlank(const std::string& value)
        {
            return std::all_of(value.begin(), value.end(), [](unsigned char c) {
                return std::isspace(c) != 0;
            });
        }

        bool IsCommandResultOk(PGresult* result)
        {
            if (!result)
            {
                return false;
            }

            const Pg::ExecStatusType status = Pg::PQresultStatus(result);
            return status == Pg::PGRES_COMMAND_OK || status == Pg::PGRES_TUPLES_OK;
        }
    }

    SqlScriptRunner::SqlScriptRunner(PostgreSqlConnection& connection)
        : connection_(connection)
    {
    }

    bool SqlScriptRunner::EnsureHistoryTable(std::string& errorMessage)
    {
        errorMessage.clear();

        constexpr const char* sql = R"SQL(
            CREATE TABLE IF NOT EXISTS "DbScriptHistory" (
                "Id" BIGSERIAL PRIMARY KEY,
                "ScriptName" VARCHAR(250) NOT NULL UNIQUE,
                "ExecutedAt" TIMESTAMP NOT NULL DEFAULT NOW(),
                "Success" BOOLEAN NOT NULL,
                "ErrorMessage" TEXT NULL
            );
        )SQL";

        return connection_.ExecCommand(sql, errorMessage);
    }

    bool SqlScriptRunner::LoadHistory(std::map<std::string, HistoryEntry>& history, std::string& errorMessage)
    {
        history.clear();
        errorMessage.clear();

        if (!EnsureHistoryTable(errorMessage))
        {
            return false;
        }

        constexpr const char* sql = R"SQL(
            SELECT
                "ScriptName",
                to_char("ExecutedAt", 'YYYY-MM-DD HH24:MI:SS'),
                "Success",
                COALESCE("ErrorMessage", '')
            FROM "DbScriptHistory"
            ORDER BY "ExecutedAt" DESC;
        )SQL";

        PgResultPtr result = connection_.Execute(sql);
        if (!result || Pg::PQresultStatus(result.get()) != Pg::PGRES_TUPLES_OK)
        {
            errorMessage = connection_.LastError();
            return false;
        }

        const int rowCount = Pg::PQntuples(result.get());
        for (int row = 0; row < rowCount; ++row)
        {
            HistoryEntry entry;
            entry.executedAt = PgString(result.get(), row, 1);
            entry.success = PgString(result.get(), row, 2) == "t";
            entry.errorMessage = PgString(result.get(), row, 3);
            history[PgString(result.get(), row, 0)] = std::move(entry);
        }

        return true;
    }

    bool SqlScriptRunner::LoadScripts(
        const std::filesystem::path& scriptsRoot,
        std::vector<SqlScriptInfo>& scripts,
        std::string& errorMessage)
    {
        scripts.clear();
        scriptsRoot_ = scriptsRoot;
        errorMessage.clear();

        if (!std::filesystem::exists(scriptsRoot_))
        {
            errorMessage = "Scripts directory was not found: " + scriptsRoot_.string();
            return false;
        }

        std::vector<std::filesystem::path> paths;
        for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(scriptsRoot_))
        {
            if (!entry.is_regular_file() || !IsSqlFile(entry.path()))
            {
                continue;
            }

            const std::filesystem::path relative = std::filesystem::relative(entry.path(), scriptsRoot_);
            if (!relative.empty() && relative.begin()->string() == "Logs")
            {
                continue;
            }

            paths.push_back(entry.path());
        }

        std::sort(paths.begin(), paths.end(), [this](const std::filesystem::path& left, const std::filesystem::path& right) {
            return std::filesystem::relative(left, scriptsRoot_).generic_string() <
                   std::filesystem::relative(right, scriptsRoot_).generic_string();
        });

        std::map<std::string, HistoryEntry> history;
        if (connection_.IsConnected())
        {
            if (!LoadHistory(history, errorMessage))
            {
                return false;
            }
        }

        scripts.reserve(paths.size());
        for (const std::filesystem::path& path : paths)
        {
            SqlScriptInfo script;
            script.fullPath = path;
            script.name = std::filesystem::relative(path, scriptsRoot_).generic_string();
            script.content = ReadTextFile(path);

            const auto historyIt = history.find(script.name);
            if (historyIt != history.end())
            {
                script.hasHistory = true;
                script.success = historyIt->second.success;
                script.executedAt = historyIt->second.executedAt;
                script.errorMessage = historyIt->second.errorMessage;
            }

            scripts.push_back(std::move(script));
        }

        return true;
    }

    bool SqlScriptRunner::HasHistoryRecord(const std::string& scriptName, std::string& errorMessage)
    {
        errorMessage.clear();

        constexpr const char* sql = R"SQL(
            SELECT 1
            FROM "DbScriptHistory"
            WHERE "ScriptName" = $1
            LIMIT 1;
        )SQL";

        PgResultPtr result = connection_.ExecuteParams(sql, {scriptName});
        if (!result || Pg::PQresultStatus(result.get()) != Pg::PGRES_TUPLES_OK)
        {
            errorMessage = connection_.LastError();
            return true;
        }

        return Pg::PQntuples(result.get()) > 0;
    }

    bool SqlScriptRunner::InsertHistory(
        const std::string& scriptName,
        bool success,
        const std::string& errorMessage,
        std::string& insertError)
    {
        constexpr const char* sql = R"SQL(
            INSERT INTO "DbScriptHistory" ("ScriptName", "Success", "ErrorMessage")
            VALUES ($1, $2::boolean, NULLIF($3, ''));
        )SQL";

        return connection_.ExecCommandParams(
            sql,
            {scriptName, success ? "true" : "false", errorMessage},
            insertError);
    }

    SqlScriptRunResult SqlScriptRunner::RunScript(const SqlScriptInfo& script)
    {
        SqlScriptRunResult runResult;

        if (!connection_.IsConnected())
        {
            runResult.message = "PostgreSQL connection is not open.";
            return runResult;
        }

        if (script.name.empty())
        {
            runResult.message = "Script name is empty.";
            return runResult;
        }

        if (IsBlank(script.content))
        {
            runResult.message = "Script is empty: " + script.name;
            return runResult;
        }

        std::string error;
        if (!EnsureHistoryTable(error))
        {
            runResult.message = error;
            return runResult;
        }

        if (HasHistoryRecord(script.name, error))
        {
            runResult.message = error.empty()
                ? "Script has already been recorded and will not be run again: " + script.name
                : error;
            return runResult;
        }

        if (!connection_.ExecCommand("BEGIN", error))
        {
            runResult.message = error;
            return runResult;
        }

        PgResultPtr scriptResult = connection_.Execute(script.content);
        if (!scriptResult || !IsCommandResultOk(scriptResult.get()))
        {
            std::string scriptError = connection_.LastError();
            if (scriptError.empty() && scriptResult)
            {
                scriptError = Pg::PQresultErrorMessage(scriptResult.get());
            }
            if (scriptError.empty())
            {
                scriptError = "Script failed without a PostgreSQL error message.";
            }

            std::string rollbackError;
            connection_.ExecCommand("ROLLBACK", rollbackError);

            std::string historyError;
            if (!InsertHistory(script.name, false, scriptError, historyError) && !historyError.empty())
            {
                scriptError += "\nHistory insert failed: " + historyError;
            }

            runResult.message = scriptError;
            return runResult;
        }

        std::string historyError;
        if (!InsertHistory(script.name, true, "", historyError))
        {
            std::string rollbackError;
            connection_.ExecCommand("ROLLBACK", rollbackError);
            runResult.message = "Script was rolled back because history insert failed: " + historyError;
            return runResult;
        }

        if (!connection_.ExecCommand("COMMIT", error))
        {
            runResult.message = error;
            return runResult;
        }

        runResult.success = true;
        runResult.message = "Script executed successfully: " + script.name;
        return runResult;
    }
}
