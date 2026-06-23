#pragma once

#include <filesystem>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "PostgreSqlClient.h"

namespace Homec::Db
{
    struct PgResultDeleter
    {
        void operator()(PGresult* result) const;
    };

    using PgResultPtr = std::unique_ptr<PGresult, PgResultDeleter>;

    class PostgreSqlConnection
    {
    public:
        PostgreSqlConnection() = default;
        ~PostgreSqlConnection();

        PostgreSqlConnection(const PostgreSqlConnection&) = delete;
        PostgreSqlConnection& operator=(const PostgreSqlConnection&) = delete;

        bool LoadConnectionStringFromConfig(const std::filesystem::path& appRoot);
        void SetConnectionString(std::string connectionString);

        bool Connect();
        void Disconnect();

        bool IsConnected() const;
        PGconn* Handle() const { return connection_; }

        PgResultPtr Execute(const std::string& sql);
        PgResultPtr ExecuteParams(const std::string& sql, const std::vector<std::string>& params);

        bool ExecCommand(const std::string& sql, std::string& errorMessage);
        bool ExecCommandParams(const std::string& sql, const std::vector<std::string>& params, std::string& errorMessage);

        const std::string& ConnectionString() const { return connectionString_; }
        const std::filesystem::path& ConfigPath() const { return configPath_; }
        const std::string& LastError() const { return lastError_; }

        std::string SafeConnectionLabel() const;

        static std::filesystem::path FindAppRoot();

    private:
        static std::optional<std::string> ReadConnectionStringFile(const std::filesystem::path& path, std::string& errorMessage);
        static std::optional<std::string> FindStringValue(const nlohmann::json& json, std::initializer_list<const char*> path);

        std::string connectionString_;
        std::string lastError_;
        std::filesystem::path configPath_;
        PGconn* connection_ = nullptr;
    };
}
