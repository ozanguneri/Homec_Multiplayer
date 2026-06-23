#pragma once

#include <filesystem>
#include <string>

struct PGconn;
struct PGresult;

namespace Homec::Db::Pg
{
    enum ConnStatusType
    {
        CONNECTION_OK = 0,
        CONNECTION_BAD = 1
    };

    enum ExecStatusType
    {
        PGRES_EMPTY_QUERY = 0,
        PGRES_COMMAND_OK = 1,
        PGRES_TUPLES_OK = 2,
        PGRES_COPY_OUT = 3,
        PGRES_COPY_IN = 4,
        PGRES_BAD_RESPONSE = 5,
        PGRES_NONFATAL_ERROR = 6,
        PGRES_FATAL_ERROR = 7
    };

    bool Load(const std::filesystem::path& appRoot);
    bool IsLoaded();
    const std::string& LastLoadError();

    void PQclear(PGresult* result);
    PGconn* PQconnectdb(const char* conninfo);
    void PQfinish(PGconn* conn);
    ConnStatusType PQstatus(const PGconn* conn);
    char* PQerrorMessage(const PGconn* conn);
    PGresult* PQexec(PGconn* conn, const char* command);
    PGresult* PQexecParams(
        PGconn* conn,
        const char* command,
        int nParams,
        const unsigned int* paramTypes,
        const char* const* paramValues,
        const int* paramLengths,
        const int* paramFormats,
        int resultFormat);
    ExecStatusType PQresultStatus(const PGresult* result);
    char* PQresultErrorMessage(const PGresult* result);
    int PQntuples(const PGresult* result);
    int PQgetisnull(const PGresult* result, int row, int column);
    char* PQgetvalue(const PGresult* result, int row, int column);
}
