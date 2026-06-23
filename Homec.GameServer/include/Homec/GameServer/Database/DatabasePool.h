#pragma once
#include <string>
#include <vector>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <memory>
#include <functional>

// Forward declare libpq types to avoid header dependency
struct pg_conn;
typedef struct pg_conn PGconn;
struct pg_result;
typedef struct pg_result PGresult;

namespace Homec::GameServer::Database
{
    struct DBConfig
    {
        std::string Host = "127.0.0.1";
        uint16_t    Port = 5432;
        std::string Database = "homec_game";
        std::string User = "homec";
        std::string Password;
        uint32_t    PoolSize = 8;
    };

    // A single pooled PostgreSQL connection.
    class PooledConnection
    {
    public:
        PooledConnection() = default;
        ~PooledConnection();

        bool Connect(const DBConfig& config);
        void Disconnect();
        bool IsConnected() const;
        bool Reconnect(const DBConfig& config);

        PGconn* Raw() const { return m_Conn; }

    private:
        PGconn* m_Conn = nullptr;
        DBConfig m_Config;
    };

    // PostgreSQL connection pool with prepared statements.
    class DatabasePool
    {
    public:
        DatabasePool() = default;
        ~DatabasePool();

        bool Initialize(const DBConfig& config);
        void Shutdown();

        // Acquire a connection (blocks if pool is exhausted).
        PooledConnection* Acquire();
        void Release(PooledConnection* conn);

        // Convenience: execute a prepared statement
        struct QueryResult
        {
            bool Success = false;
            int  RowCount = 0;
            std::vector<std::vector<std::string>> Rows;
            std::string Error;
        };

        QueryResult Execute(const std::string& sql,
                            const std::vector<std::string>& params = {});

        QueryResult ExecutePrepared(const std::string& stmtName,
                                    const std::vector<std::string>& params);

        // Prepare a statement on all connections
        bool PrepareStatement(const std::string& name, const std::string& sql, int nParams);

    private:
        DBConfig m_Config;
        std::vector<std::unique_ptr<PooledConnection>> m_Pool;
        std::queue<PooledConnection*> m_Available;
        std::mutex m_Mutex;
        std::condition_variable m_CV;
    };

    // RAII connection guard
    class ScopedConnection
    {
    public:
        ScopedConnection(DatabasePool& pool)
            : m_Pool(pool), m_Conn(pool.Acquire()) {}

        ~ScopedConnection()
        {
            if (m_Conn) m_Pool.Release(m_Conn);
        }

        PooledConnection* operator->() { return m_Conn; }
        PooledConnection* Get() { return m_Conn; }

    private:
        DatabasePool& m_Pool;
        PooledConnection* m_Conn;
    };
}
