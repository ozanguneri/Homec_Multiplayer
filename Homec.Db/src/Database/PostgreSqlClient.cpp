#include "PostgreSqlClient.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <sstream>
#include <vector>

#include <nlohmann/json.hpp>

#include "Diagnostics/DbLog.h"

namespace Homec::Db::Pg
{
    namespace
    {
        HMODULE g_libpq = nullptr;
        std::string g_lastLoadError;

        using PQclearFn = void(__cdecl*)(PGresult*);
        using PQconnectdbFn = PGconn*(__cdecl*)(const char*);
        using PQfinishFn = void(__cdecl*)(PGconn*);
        using PQstatusFn = ConnStatusType(__cdecl*)(const PGconn*);
        using PQerrorMessageFn = char*(__cdecl*)(const PGconn*);
        using PQexecFn = PGresult*(__cdecl*)(PGconn*, const char*);
        using PQexecParamsFn = PGresult*(__cdecl*)(
            PGconn*,
            const char*,
            int,
            const unsigned int*,
            const char* const*,
            const int*,
            const int*,
            int);
        using PQresultStatusFn = ExecStatusType(__cdecl*)(const PGresult*);
        using PQresultErrorMessageFn = char*(__cdecl*)(const PGresult*);
        using PQntuplesFn = int(__cdecl*)(const PGresult*);
        using PQgetisnullFn = int(__cdecl*)(const PGresult*, int, int);
        using PQgetvalueFn = char*(__cdecl*)(const PGresult*, int, int);

        PQclearFn pPQclear = nullptr;
        PQconnectdbFn pPQconnectdb = nullptr;
        PQfinishFn pPQfinish = nullptr;
        PQstatusFn pPQstatus = nullptr;
        PQerrorMessageFn pPQerrorMessage = nullptr;
        PQexecFn pPQexec = nullptr;
        PQexecParamsFn pPQexecParams = nullptr;
        PQresultStatusFn pPQresultStatus = nullptr;
        PQresultErrorMessageFn pPQresultErrorMessage = nullptr;
        PQntuplesFn pPQntuples = nullptr;
        PQgetisnullFn pPQgetisnull = nullptr;
        PQgetvalueFn pPQgetvalue = nullptr;

        std::string WindowsErrorMessage(DWORD errorCode)
        {
            char* buffer = nullptr;
            const DWORD size = FormatMessageA(
                FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                nullptr,
                errorCode,
                MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                reinterpret_cast<char*>(&buffer),
                0,
                nullptr);

            std::string message = size > 0 && buffer ? std::string(buffer, size) : "unknown error";
            if (buffer)
            {
                LocalFree(buffer);
            }
            return message;
        }

        std::string LoadLibraryErrorMessage(const std::filesystem::path& candidate, DWORD errorCode)
        {
            std::string message = WindowsErrorMessage(errorCode);
            if (errorCode == ERROR_MOD_NOT_FOUND && std::filesystem::exists(candidate))
            {
                message += " libpq.dll exists, but one of its dependent DLLs was not found. "
                           "Install/copy the full PostgreSQL client bin directory or restore the vcpkg libpq package.";
            }
            else if (errorCode == ERROR_BAD_EXE_FORMAT)
            {
                message += " The DLL architecture does not match this x64 build.";
            }

            return message;
        }

        FARPROC Resolve(const char* name)
        {
            FARPROC proc = GetProcAddress(g_libpq, name);
            if (!proc)
            {
                g_lastLoadError = std::string("libpq.dll is missing exported function: ") + name;
            }
            return proc;
        }

        bool ResolveFunctions()
        {
            pPQclear = reinterpret_cast<PQclearFn>(Resolve("PQclear"));
            pPQconnectdb = reinterpret_cast<PQconnectdbFn>(Resolve("PQconnectdb"));
            pPQfinish = reinterpret_cast<PQfinishFn>(Resolve("PQfinish"));
            pPQstatus = reinterpret_cast<PQstatusFn>(Resolve("PQstatus"));
            pPQerrorMessage = reinterpret_cast<PQerrorMessageFn>(Resolve("PQerrorMessage"));
            pPQexec = reinterpret_cast<PQexecFn>(Resolve("PQexec"));
            pPQexecParams = reinterpret_cast<PQexecParamsFn>(Resolve("PQexecParams"));
            pPQresultStatus = reinterpret_cast<PQresultStatusFn>(Resolve("PQresultStatus"));
            pPQresultErrorMessage = reinterpret_cast<PQresultErrorMessageFn>(Resolve("PQresultErrorMessage"));
            pPQntuples = reinterpret_cast<PQntuplesFn>(Resolve("PQntuples"));
            pPQgetisnull = reinterpret_cast<PQgetisnullFn>(Resolve("PQgetisnull"));
            pPQgetvalue = reinterpret_cast<PQgetvalueFn>(Resolve("PQgetvalue"));

            return pPQclear &&
                   pPQconnectdb &&
                   pPQfinish &&
                   pPQstatus &&
                   pPQerrorMessage &&
                   pPQexec &&
                   pPQexecParams &&
                   pPQresultStatus &&
                   pPQresultErrorMessage &&
                   pPQntuples &&
                   pPQgetisnull &&
                   pPQgetvalue;
        }

        std::optional<std::string> ReadJsonString(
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

        std::optional<std::filesystem::path> ReadConfiguredLibpqPath(
            const std::filesystem::path& appRoot,
            const std::filesystem::path& configPath)
        {
            std::ifstream input(configPath);
            if (!input)
            {
                return std::nullopt;
            }

            try
            {
                nlohmann::json json;
                input >> json;

                if (auto value = ReadJsonString(json, {"PostgreSqlClient", "LibpqPath"})) return value;
                if (auto value = ReadJsonString(json, {"PostgreSQLClient", "LibpqPath"})) return value;
                if (auto value = ReadJsonString(json, {"PostgreSql", "LibpqPath"})) return value;
                if (auto value = ReadJsonString(json, {"PostgreSQL", "LibpqPath"})) return value;
                if (auto value = ReadJsonString(json, {"Database", "LibpqPath"})) return value;
                if (auto value = ReadJsonString(json, {"libpqPath"})) return value;
            }
            catch (...)
            {
            }

            return std::nullopt;
        }

        std::optional<std::filesystem::path> NormalizeConfiguredPath(
            const std::filesystem::path& appRoot,
            std::optional<std::filesystem::path> configured)
        {
            if (!configured || configured->empty())
            {
                return std::nullopt;
            }

            return configured->is_absolute() ? configured : appRoot / *configured;
        }

        void AddCandidate(std::vector<std::filesystem::path>& candidates, std::filesystem::path candidate)
        {
            if (candidate.empty())
            {
                return;
            }

            if (candidate.filename().string() != "libpq.dll")
            {
                candidate /= "libpq.dll";
            }

            candidates.push_back(std::move(candidate));
        }

        void AddEnvCandidate(std::vector<std::filesystem::path>& candidates, const char* name)
        {
            char* value = nullptr;
            size_t length = 0;
            if (_dupenv_s(&value, &length, name) != 0 || !value || length == 0)
            {
                if (value)
                {
                    free(value);
                }
                return;
            }

            std::filesystem::path path(value);
            free(value);

            if (std::string(name) == "PGROOT" && path.filename().string() != "bin")
            {
                path /= "bin";
            }

            AddCandidate(candidates, path);
        }

        bool TryLoadLibrary(const std::filesystem::path& candidate, std::vector<std::string>& attempts)
        {
            const std::string candidateString = candidate.string();
            const bool bareDllName = candidateString == "libpq.dll";

            g_libpq = bareDllName
                ? LoadLibraryA(candidateString.c_str())
                : LoadLibraryExA(candidateString.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
            if (!g_libpq)
            {
                const std::string error = LoadLibraryErrorMessage(candidate, GetLastError());
                attempts.push_back(candidateString + " -> " + error);
                Log::Warn("libpq", candidateString + " -> " + error);
                return false;
            }

            if (ResolveFunctions())
            {
                attempts.push_back(candidateString + " -> loaded");
                Log::Info("libpq", candidateString + " -> loaded");
                return true;
            }

            attempts.push_back(candidateString + " -> " + g_lastLoadError);
            Log::Error("libpq", candidateString + " -> " + g_lastLoadError);
            FreeLibrary(g_libpq);
            g_libpq = nullptr;
            return false;
        }

        std::vector<std::filesystem::path> BuildCandidatePaths(const std::filesystem::path& appRoot)
        {
            std::vector<std::filesystem::path> candidates;
            if (auto configured = NormalizeConfiguredPath(appRoot, ReadConfiguredLibpqPath(appRoot, appRoot / "config.json")))
            {
                AddCandidate(candidates, *configured);
            }
            if (auto configured = NormalizeConfiguredPath(appRoot, ReadConfiguredLibpqPath(appRoot, appRoot / "appsettings.json")))
            {
                AddCandidate(candidates, *configured);
            }

            AddEnvCandidate(candidates, "HOMEC_LIBPQ_PATH");
            AddEnvCandidate(candidates, "LIBPQ_PATH");
            AddEnvCandidate(candidates, "PG_BIN");
            AddEnvCandidate(candidates, "PGROOT");

            candidates.emplace_back("libpq.dll");
            candidates.emplace_back(appRoot / "libpq.dll");
            candidates.emplace_back(appRoot / "bin" / "libpq.dll");
            candidates.emplace_back(appRoot / "ThirdParty" / "PostgreSQL" / "bin" / "libpq.dll");
            candidates.emplace_back(appRoot / "vcpkg_installed" / "x64-windows" / "bin" / "libpq.dll");

            if (appRoot.has_parent_path())
            {
                candidates.emplace_back(appRoot.parent_path() / "ThirdParty" / "PostgreSQL" / "bin" / "libpq.dll");
                candidates.emplace_back(appRoot.parent_path() / "vcpkg_installed" / "x64-windows" / "bin" / "libpq.dll");
            }

            for (const char* version : {"18", "17", "16", "15", "14"})
            {
                candidates.emplace_back(std::filesystem::path("C:/Program Files/PostgreSQL") / version / "bin" / "libpq.dll");
            }

            return candidates;
        }

        std::string FormatAttempts(const std::vector<std::string>& attempts)
        {
            if (attempts.empty())
            {
                return {};
            }

            std::ostringstream output;
            output << "\nTried:";
            const size_t maxAttempts = std::min<size_t>(attempts.size(), 10);
            for (size_t index = 0; index < maxAttempts; ++index)
            {
                output << "\n- " << attempts[index];
            }
            if (attempts.size() > maxAttempts)
            {
                output << "\n- ...";
            }
            return output.str();
        }
    }

    bool Load(const std::filesystem::path& appRoot)
    {
        if (g_libpq)
        {
            return true;
        }

        g_lastLoadError.clear();
        Log::Info("libpq", "Loading libpq from app root: " + appRoot.string());
        std::vector<std::string> attempts;
        for (const std::filesystem::path& candidate : BuildCandidatePaths(appRoot))
        {
            if (candidate.string() != "libpq.dll" && !std::filesystem::exists(candidate))
            {
                attempts.push_back(candidate.string() + " -> not found");
                continue;
            }

            if (TryLoadLibrary(candidate, attempts))
            {
                return true;
            }
        }

        g_lastLoadError =
            "libpq.dll could not be loaded. Install PostgreSQL client tools, add PostgreSQL bin to PATH, "
            "set PostgreSqlClient.LibpqPath in config.json, or place libpq.dll next to Homec.Db.exe." +
            FormatAttempts(attempts);
        return false;
    }

    bool IsLoaded()
    {
        return g_libpq != nullptr;
    }

    const std::string& LastLoadError()
    {
        return g_lastLoadError;
    }

    void PQclear(PGresult* result) { pPQclear(result); }
    PGconn* PQconnectdb(const char* conninfo) { return pPQconnectdb(conninfo); }
    void PQfinish(PGconn* conn) { pPQfinish(conn); }
    ConnStatusType PQstatus(const PGconn* conn) { return pPQstatus(conn); }
    char* PQerrorMessage(const PGconn* conn) { return pPQerrorMessage(conn); }
    PGresult* PQexec(PGconn* conn, const char* command) { return pPQexec(conn, command); }
    PGresult* PQexecParams(
        PGconn* conn,
        const char* command,
        int nParams,
        const unsigned int* paramTypes,
        const char* const* paramValues,
        const int* paramLengths,
        const int* paramFormats,
        int resultFormat)
    {
        return pPQexecParams(conn, command, nParams, paramTypes, paramValues, paramLengths, paramFormats, resultFormat);
    }
    ExecStatusType PQresultStatus(const PGresult* result) { return pPQresultStatus(result); }
    char* PQresultErrorMessage(const PGresult* result) { return pPQresultErrorMessage(result); }
    int PQntuples(const PGresult* result) { return pPQntuples(result); }
    int PQgetisnull(const PGresult* result, int row, int column) { return pPQgetisnull(result, row, column); }
    char* PQgetvalue(const PGresult* result, int row, int column) { return pPQgetvalue(result, row, column); }
}
