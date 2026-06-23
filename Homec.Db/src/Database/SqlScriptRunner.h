#pragma once

#include "../Models/SqlScriptInfo.h"
#include "PostgreSqlConnection.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace Homec::Db
{
    struct SqlScriptRunResult
    {
        bool success = false;
        std::string message;
    };

    class SqlScriptRunner
    {
    public:
        explicit SqlScriptRunner(PostgreSqlConnection& connection);

        bool EnsureHistoryTable(std::string& errorMessage);
        bool LoadScripts(const std::filesystem::path& scriptsRoot, std::vector<SqlScriptInfo>& scripts, std::string& errorMessage);
        SqlScriptRunResult RunScript(const SqlScriptInfo& script);

        const std::filesystem::path& ScriptsRoot() const { return scriptsRoot_; }

    private:
        struct HistoryEntry
        {
            bool success = false;
            std::string executedAt;
            std::string errorMessage;
        };

        bool LoadHistory(std::map<std::string, HistoryEntry>& history, std::string& errorMessage);
        bool HasHistoryRecord(const std::string& scriptName, std::string& errorMessage);
        bool InsertHistory(const std::string& scriptName, bool success, const std::string& errorMessage, std::string& insertError);

        PostgreSqlConnection& connection_;
        std::filesystem::path scriptsRoot_;
    };
}
