#include "Homec/GameServer/Database/DatabasePool.h"
#include "Homec/GameServer/Log/Logger.h"

// libpq header — install PostgreSQL client library
// If not available yet, this file will compile once libpq is installed.
// Download: https://www.postgresql.org/download/
// Include path: <PostgreSQL install>/include
// Lib path: <PostgreSQL install>/lib/libpq.lib
#ifdef HAS_LIBPQ
#include <libpq-fe.h>
#endif

namespace Homec::GameServer::Database
{
    PooledConnection::~PooledConnection()
    {
        Disconnect();
    }

    bool PooledConnection::Connect(const DBConfig& config)
    {
        m_Config = config;
#ifdef HAS_LIBPQ
        std::string connStr =
            "host=" + config.Host +
            " port=" + std::to_string(config.Port) +
            " dbname=" + config.Database +
            " user=" + config.User +
            " password=" + config.Password;

        m_Conn = PQconnectdb(connStr.c_str());
        if (PQstatus(m_Conn) != CONNECTION_OK)
        {
            LOG_ERROR("DB", "Connection failed: " + std::string(PQerrorMessage(m_Conn)));
            PQfinish(m_Conn);
            m_Conn = nullptr;
            return false;
        }

        LOG_INFO("DB", "Connected to PostgreSQL: " + config.Host + "/" + config.Database);
        return true;
#else
        LOG_WARN("DB", "libpq not available — DB connection skipped (define HAS_LIBPQ to enable)");
        return true; // Allow server to start without DB for development
#endif
    }

    void PooledConnection::Disconnect()
    {
#ifdef HAS_LIBPQ
        if (m_Conn)
        {
            PQfinish(m_Conn);
            m_Conn = nullptr;
        }
#endif
    }

    bool PooledConnection::IsConnected() const
    {
#ifdef HAS_LIBPQ
        return m_Conn && PQstatus(m_Conn) == CONNECTION_OK;
#else
        return true;
#endif
    }

    bool PooledConnection::Reconnect(const DBConfig& config)
    {
        Disconnect();
        return Connect(config);
    }

    // ---------- DatabasePool ----------

    DatabasePool::~DatabasePool()
    {
        Shutdown();
    }

    bool DatabasePool::Initialize(const DBConfig& config)
    {
        m_Config = config;

        for (uint32_t i = 0; i < config.PoolSize; i++)
        {
            auto conn = std::make_unique<PooledConnection>();
            if (!conn->Connect(config))
            {
                LOG_ERROR("DB", "Failed to create pool connection " + std::to_string(i));
                return false;
            }
            m_Available.push(conn.get());
            m_Pool.push_back(std::move(conn));
        }

        LOG_INFO("DB", "Connection pool initialized with " +
            std::to_string(config.PoolSize) + " connections");
        return true;
    }

    void DatabasePool::Shutdown()
    {
        std::lock_guard lock(m_Mutex);
        // Drain the available queue
        while (!m_Available.empty())
            m_Available.pop();
        m_Pool.clear();
    }

    PooledConnection* DatabasePool::Acquire()
    {
        std::unique_lock lock(m_Mutex);
        m_CV.wait(lock, [this] { return !m_Available.empty(); });

        auto* conn = m_Available.front();
        m_Available.pop();

        // Auto-reconnect if connection dropped
        if (!conn->IsConnected())
            conn->Reconnect(m_Config);

        return conn;
    }

    void DatabasePool::Release(PooledConnection* conn)
    {
        {
            std::lock_guard lock(m_Mutex);
            m_Available.push(conn);
        }
        m_CV.notify_one();
    }

    DatabasePool::QueryResult DatabasePool::Execute(const std::string& sql,
                                                     const std::vector<std::string>& params)
    {
        QueryResult result;
#ifdef HAS_LIBPQ
        ScopedConnection sc(*this);
        auto* conn = sc.Get();
        if (!conn || !conn->Raw())
        {
            result.Error = "No database connection";
            return result;
        }

        PGresult* res = nullptr;
        if (params.empty())
        {
            res = PQexec(conn->Raw(), sql.c_str());
        }
        else
        {
            std::vector<const char*> paramValues;
            for (auto& p : params)
                paramValues.push_back(p.c_str());

            res = PQexecParams(conn->Raw(), sql.c_str(),
                               static_cast<int>(params.size()),
                               nullptr, paramValues.data(),
                               nullptr, nullptr, 0);
        }

        if (!res)
        {
            result.Error = PQerrorMessage(conn->Raw());
            return result;
        }

        ExecStatusType status = PQresultStatus(res);
        if (status == PGRES_TUPLES_OK)
        {
            result.Success = true;
            result.RowCount = PQntuples(res);
            int cols = PQnfields(res);

            for (int r = 0; r < result.RowCount; r++)
            {
                std::vector<std::string> row;
                for (int c = 0; c < cols; c++)
                    row.emplace_back(PQgetvalue(res, r, c));
                result.Rows.push_back(std::move(row));
            }
        }
        else if (status == PGRES_COMMAND_OK)
        {
            result.Success = true;
            result.RowCount = 0;
        }
        else
        {
            result.Error = PQresultErrorMessage(res);
        }

        PQclear(res);
#else
        result.Success = true;
        result.Error = "libpq not available (stub)";
#endif
        return result;
    }

    DatabasePool::QueryResult DatabasePool::ExecutePrepared(const std::string& stmtName,
                                                             const std::vector<std::string>& params)
    {
        QueryResult result;
#ifdef HAS_LIBPQ
        ScopedConnection sc(*this);
        auto* conn = sc.Get();
        if (!conn || !conn->Raw())
        {
            result.Error = "No database connection";
            return result;
        }

        std::vector<const char*> paramValues;
        for (auto& p : params)
            paramValues.push_back(p.c_str());

        PGresult* res = PQexecPrepared(conn->Raw(), stmtName.c_str(),
                                        static_cast<int>(params.size()),
                                        paramValues.data(),
                                        nullptr, nullptr, 0);

        if (!res)
        {
            result.Error = PQerrorMessage(conn->Raw());
            return result;
        }

        ExecStatusType status = PQresultStatus(res);
        if (status == PGRES_TUPLES_OK)
        {
            result.Success = true;
            result.RowCount = PQntuples(res);
            int cols = PQnfields(res);

            for (int r = 0; r < result.RowCount; r++)
            {
                std::vector<std::string> row;
                for (int c = 0; c < cols; c++)
                    row.emplace_back(PQgetvalue(res, r, c));
                result.Rows.push_back(std::move(row));
            }
        }
        else if (status == PGRES_COMMAND_OK)
        {
            result.Success = true;
        }
        else
        {
            result.Error = PQresultErrorMessage(res);
        }

        PQclear(res);
#else
        result.Success = true;
        result.Error = "libpq not available (stub)";
#endif
        return result;
    }

    bool DatabasePool::PrepareStatement(const std::string& name,
                                         const std::string& sql, int nParams)
    {
#ifdef HAS_LIBPQ
        for (auto& poolConn : m_Pool)
        {
            if (!poolConn->Raw()) continue;

            PGresult* res = PQprepare(poolConn->Raw(), name.c_str(),
                                       sql.c_str(), nParams, nullptr);
            if (PQresultStatus(res) != PGRES_COMMAND_OK)
            {
                LOG_ERROR("DB", "PrepareStatement '" + name + "' failed: " +
                    PQresultErrorMessage(res));
                PQclear(res);
                return false;
            }
            PQclear(res);
        }
        LOG_INFO("DB", "Prepared statement: " + name);
#endif
        return true;
    }
}
