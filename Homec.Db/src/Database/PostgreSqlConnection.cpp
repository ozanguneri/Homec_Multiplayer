#include "PostgreSqlConnection.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <utility>

#include "Diagnostics/DbLog.h"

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

        bool LooksLikeAppRoot(const std::filesystem::path& path)
        {
            return std::filesystem::exists(path / "config.json") ||
                   std::filesystem::exists(path / "appsettings.json") ||
                   std::filesystem::exists(path / "Scripts");
        }

        std::optional<std::filesystem::path> SearchUp(std::filesystem::path start)
        {
            if (std::filesystem::is_regular_file(start))
            {
                start = start.parent_path();
            }

            for (std::filesystem::path current = std::filesystem::absolute(start);
                 !current.empty();
                 current = current.parent_path())
            {
                if (LooksLikeAppRoot(current))
                {
                    return current;
                }

                const std::filesystem::path nestedProject = current / "Homec.Db";
                if (LooksLikeAppRoot(nestedProject))
                {
                    return nestedProject;
                }

                if (current == current.root_path())
                {
                    break;
                }
            }

            return std::nullopt;
        }

        void MaskConnectionKeyword(std::string& connectionString, const std::string& key)
        {
            std::string lower = ToLower(connectionString);
            const std::string needle = ToLower(key) + "=";
            size_t pos = lower.find(needle);

            while (pos != std::string::npos)
            {
                const size_t valueStart = pos + needle.size();
                size_t valueEnd = connectionString.find_first_of(" ;", valueStart);
                if (valueEnd == std::string::npos)
                {
                    valueEnd = connectionString.size();
                }

                connectionString.replace(valueStart, valueEnd - valueStart, "******");
                lower = ToLower(connectionString);
                pos = lower.find(needle, valueStart + 6);
            }
        }

        bool IsResultOk(PGresult* result)
        {
            if (!result)
            {
                return false;
            }

            const Pg::ExecStatusType status = Pg::PQresultStatus(result);
            return status == Pg::PGRES_COMMAND_OK || status == Pg::PGRES_TUPLES_OK;
        }
    }

    void PgResultDeleter::operator()(PGresult* result) const
    {
        if (result)
        {
            Pg::PQclear(result);
        }
    }

    PostgreSqlConnection::~PostgreSqlConnection()
    {
        Disconnect();
    }

    std::filesystem::path PostgreSqlConnection::FindAppRoot()
    {
        if (auto fromCurrent = SearchUp(std::filesystem::current_path()))
        {
            return *fromCurrent;
        }

        char exePath[MAX_PATH]{};
        const DWORD length = GetModuleFileNameA(nullptr, exePath, MAX_PATH);
        if (length > 0)
        {
            if (auto fromExe = SearchUp(std::filesystem::path(exePath).parent_path()))
            {
                return *fromExe;
            }
        }

        return std::filesystem::current_path();
    }

    std::optional<std::string> PostgreSqlConnection::FindStringValue(
        const nlohmann::json& json,
        std::initializer_list<const char*> path)
    {
        const nlohmann::json* cursor = &json;
        for (const char* segment : path)
        {
            if (!cursor->is_object() || !cursor->contains(segment))
            {
                return std::nullopt;
            }
            cursor = &(*cursor)[segment];
        }

        if (!cursor->is_string())
        {
            return std::nullopt;
        }

        std::string value = cursor->get<std::string>();
        return value.empty() ? std::nullopt : std::optional<std::string>(value);
    }

    std::optional<std::string> PostgreSqlConnection::ReadConnectionStringFile(
        const std::filesystem::path& path,
        std::string& errorMessage)
    {
        std::ifstream input(path);
        if (!input)
        {
            errorMessage = "Config file could not be opened: " + path.string();
            return std::nullopt;
        }

        try
        {
            nlohmann::json json;
            input >> json;

            if (auto value = FindStringValue(json, {"ConnectionStrings", "PostgreSql"})) return value;
            if (auto value = FindStringValue(json, {"ConnectionStrings", "PostgreSQL"})) return value;
            if (auto value = FindStringValue(json, {"ConnectionStrings", "DefaultConnection"})) return value;
            if (auto value = FindStringValue(json, {"PostgreSql", "ConnectionString"})) return value;
            if (auto value = FindStringValue(json, {"PostgreSQL", "ConnectionString"})) return value;
            if (auto value = FindStringValue(json, {"Database", "ConnectionString"})) return value;
            if (auto value = FindStringValue(json, {"connectionString"})) return value;

            errorMessage = "No PostgreSQL connection string was found in: " + path.string();
        }
        catch (const std::exception& ex)
        {
            errorMessage = "Config file is not valid JSON: " + std::string(ex.what());
        }

        return std::nullopt;
    }

    bool PostgreSqlConnection::LoadConnectionStringFromConfig(const std::filesystem::path& appRoot)
    {
        lastError_.clear();

        const std::filesystem::path candidates[] = {
            appRoot / "config.json",
            appRoot / "appsettings.json"
        };

        for (const std::filesystem::path& path : candidates)
        {
            if (!std::filesystem::exists(path))
            {
                continue;
            }

            std::string error;
            if (auto connectionString = ReadConnectionStringFile(path, error))
            {
                connectionString_ = *connectionString;
                configPath_ = path;
                Log::Info("Config", "Loaded connection string from " + path.string());
                return true;
            }

            lastError_ = error;
        }

        if (lastError_.empty())
        {
            lastError_ = "config.json or appsettings.json was not found under: " + appRoot.string();
        }

        return false;
    }

    void PostgreSqlConnection::SetConnectionString(std::string connectionString)
    {
        connectionString_ = std::move(connectionString);
    }

    bool PostgreSqlConnection::Connect()
    {
        Disconnect();
        lastError_.clear();

        if (connectionString_.empty())
        {
            lastError_ = "PostgreSQL connection string is empty.";
            Log::Error("Connection", lastError_);
            return false;
        }

        if (!Pg::Load(FindAppRoot()))
        {
            lastError_ = Pg::LastLoadError();
            Log::Error("libpq", lastError_);
            return false;
        }

        Log::Info("Connection", "PQconnectdb begin: " + SafeConnectionLabel());
        connection_ = Pg::PQconnectdb(connectionString_.c_str());
        if (!connection_ || Pg::PQstatus(connection_) != Pg::CONNECTION_OK)
        {
            lastError_ = connection_ ? Pg::PQerrorMessage(connection_) : "PQconnectdb returned null.";
            Log::Error("Connection", lastError_);
            Disconnect();
            return false;
        }

        Log::Info("Connection", "PQconnectdb success.");
        return true;
    }

    void PostgreSqlConnection::Disconnect()
    {
        if (connection_)
        {
            Log::Info("Connection", "PostgreSQL connection closed.");
            Pg::PQfinish(connection_);
            connection_ = nullptr;
        }
    }

    bool PostgreSqlConnection::IsConnected() const
    {
        return connection_ && Pg::IsLoaded() && Pg::PQstatus(connection_) == Pg::CONNECTION_OK;
    }

    PgResultPtr PostgreSqlConnection::Execute(const std::string& sql)
    {
        lastError_.clear();

        if (!IsConnected())
        {
            lastError_ = "PostgreSQL connection is not open.";
            return nullptr;
        }

        PgResultPtr result(Pg::PQexec(connection_, sql.c_str()));
        if (!result)
        {
            lastError_ = Pg::PQerrorMessage(connection_);
            return nullptr;
        }

        if (!IsResultOk(result.get()))
        {
            const char* resultError = Pg::PQresultErrorMessage(result.get());
            lastError_ = resultError && resultError[0] ? resultError : Pg::PQerrorMessage(connection_);
        }

        return result;
    }

    PgResultPtr PostgreSqlConnection::ExecuteParams(const std::string& sql, const std::vector<std::string>& params)
    {
        lastError_.clear();

        if (!IsConnected())
        {
            lastError_ = "PostgreSQL connection is not open.";
            return nullptr;
        }

        std::vector<const char*> values;
        values.reserve(params.size());
        for (const std::string& param : params)
        {
            values.push_back(param.c_str());
        }

        PgResultPtr result(Pg::PQexecParams(
            connection_,
            sql.c_str(),
            static_cast<int>(values.size()),
            nullptr,
            values.empty() ? nullptr : values.data(),
            nullptr,
            nullptr,
            0));

        if (!result)
        {
            lastError_ = Pg::PQerrorMessage(connection_);
            return nullptr;
        }

        if (!IsResultOk(result.get()))
        {
            const char* resultError = Pg::PQresultErrorMessage(result.get());
            lastError_ = resultError && resultError[0] ? resultError : Pg::PQerrorMessage(connection_);
        }

        return result;
    }

    bool PostgreSqlConnection::ExecCommand(const std::string& sql, std::string& errorMessage)
    {
        PgResultPtr result = Execute(sql);
        if (!result || !IsResultOk(result.get()))
        {
            errorMessage = LastError();
            return false;
        }

        return true;
    }

    bool PostgreSqlConnection::ExecCommandParams(
        const std::string& sql,
        const std::vector<std::string>& params,
        std::string& errorMessage)
    {
        PgResultPtr result = ExecuteParams(sql, params);
        if (!result || !IsResultOk(result.get()))
        {
            errorMessage = LastError();
            return false;
        }

        return true;
    }

    std::string PostgreSqlConnection::SafeConnectionLabel() const
    {
        if (connectionString_.empty())
        {
            return "(empty)";
        }

        std::string masked = connectionString_;
        MaskConnectionKeyword(masked, "password");
        MaskConnectionKeyword(masked, "pwd");

        constexpr size_t maxLength = 180;
        if (masked.size() > maxLength)
        {
            masked.resize(maxLength);
            masked += "...";
        }

        return masked;
    }
}
