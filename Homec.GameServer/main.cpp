#ifdef _WIN32
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
#endif

#include "Homec/GameServer/GameServer.h"

#include <iostream>
#include <csignal>
#include <string>
#include <cstdlib>

static Homec::GameServer::GameServer* g_Server = nullptr;

void SignalHandler(int signal)
{
    std::cout << "\n[Signal] Caught signal " << signal << ", shutting down...\n";
    if (g_Server)
        g_Server->Stop();
}

// Cross-platform getenv wrapper.
// Windows: _dupenv_s avoids C4996; Linux: standard getenv.
static std::string GetEnvVar(const char* name)
{
#ifdef _WIN32
    char*  buf = nullptr;
    size_t len = 0;
    if (_dupenv_s(&buf, &len, name) == 0 && buf != nullptr)
    {
        std::string val(buf);
        free(buf);
        return val;
    }
    return "";
#else
    const char* v = std::getenv(name);
    return v ? std::string(v) : "";
#endif
}

static std::string EnvStr(const char* name, const std::string& defaultVal = "")
{
    std::string v = GetEnvVar(name);
    return v.empty() ? defaultVal : v;
}

static int EnvInt(const char* name, int defaultVal)
{
    std::string v = GetEnvVar(name);
    return v.empty() ? defaultVal : std::stoi(v);
}

static float EnvFloat(const char* name, float defaultVal)
{
    std::string v = GetEnvVar(name);
    return v.empty() ? defaultVal : std::stof(v);
}

int main(int argc, char* argv[])
{
    std::signal(SIGINT, SignalHandler);
    std::signal(SIGTERM, SignalHandler);

    std::cout << R"(
  _   _                           ____
 | | | | ___  _ __ ___   ___  ___|  _ \ ___  ___  _ __
 | |_| |/ _ \| '_ ` _ \ / _ \/ __| |_) / _ \/ _ \| '__|
 |  _  | (_) | | | | | |  __/ (__|  _ <  __/  __/| |
 |_| |_|\___/|_| |_| |_|\___|\___|_| \_\___|\___||_|

  Homec Online - Game Server v1.0
)" << std::endl;

    Homec::GameServer::ServerConfig config;

    // ── 1. Defaults ──────────────────────────────────────────────────────────
    config.Network.BindAddress = "0.0.0.0";
    config.Network.Port        = 7777;
    config.Network.MaxConnections = 5000;
    config.Network.WorkerThreads  = 0;   // Auto

    config.Database.Host     = "127.0.0.1";
    config.Database.Port     = 5432;
    config.Database.Database = "homec_game";
    config.Database.User     = "homec";
    config.Database.Password = "";
    config.Database.PoolSize = 8;

    config.Redis.Host     = "127.0.0.1";
    config.Redis.Port     = 6379;
    config.Redis.Password = "";
    config.Redis.Database = 0;

    config.JWTSecretKey = "thCOlZpzkIBYrFuwVd/dzYQD6l+TJuzG1HNhCrlZA13rDrunpeigM+HycffxyFBtL1HrmAVz3wGyZFZHB7a6EA==";
    config.LogFilePath  = "gameserver.log";
    config.LogLevel     = Homec::GameServer::Log::LogLevel::Info;
    config.TickRate     = 20.0f;

    // ── 2. Environment variables (Docker / CI friendly) ───────────────────────
    // Priority: defaults < env vars < command-line args
    config.Network.Port        = static_cast<uint16_t>(EnvInt("GAMESERVER_PORT", config.Network.Port));
    config.Database.Host       = EnvStr("DB_HOST",     config.Database.Host);
    config.Database.Port       = static_cast<uint16_t>(EnvInt("DB_PORT", config.Database.Port));
    config.Database.Database   = EnvStr("DB_NAME",     config.Database.Database);
    config.Database.User       = EnvStr("DB_USER",     config.Database.User);
    config.Database.Password   = EnvStr("DB_PASSWORD", config.Database.Password);
    config.Redis.Host          = EnvStr("REDIS_HOST",  config.Redis.Host);
    config.Redis.Port          = static_cast<uint16_t>(EnvInt("REDIS_PORT", config.Redis.Port));
    config.Redis.Password      = EnvStr("REDIS_PASSWORD", config.Redis.Password);
    config.JWTSecretKey        = EnvStr("JWT_SECRET",  config.JWTSecretKey);
    config.ChannelId           = static_cast<uint32_t>(EnvInt("CHANNEL_ID", static_cast<int>(config.ChannelId)));
    config.AdvertiseIp         = EnvStr("ADVERTISE_IP", config.AdvertiseIp);
    config.TickRate            = EnvFloat("TICK_RATE",  config.TickRate);

    // ── 3. Command-line overrides (highest priority) ───────────────────────────
    for (int i = 1; i < argc; i++)
    {
        std::string arg = argv[i];
        if (arg == "--port" && i + 1 < argc)
            config.Network.Port = static_cast<uint16_t>(std::stoi(argv[++i]));
        else if (arg == "--db-host" && i + 1 < argc)
            config.Database.Host = argv[++i];
        else if (arg == "--db-name" && i + 1 < argc)
            config.Database.Database = argv[++i];
        else if (arg == "--db-user" && i + 1 < argc)
            config.Database.User = argv[++i];
        else if (arg == "--db-pass" && i + 1 < argc)
            config.Database.Password = argv[++i];
        else if (arg == "--redis-host" && i + 1 < argc)
            config.Redis.Host = argv[++i];
        else if (arg == "--redis-pass" && i + 1 < argc)
            config.Redis.Password = argv[++i];
        else if (arg == "--jwt-secret" && i + 1 < argc)
            config.JWTSecretKey = argv[++i];
        else if (arg == "--channel-id" && i + 1 < argc)
            config.ChannelId = static_cast<uint32_t>(std::stoi(argv[++i]));
        else if (arg == "--advertise-ip" && i + 1 < argc)
            config.AdvertiseIp = argv[++i];
        else if (arg == "--tick-rate" && i + 1 < argc)
            config.TickRate = std::stof(argv[++i]);
        else if (arg == "--debug")
            config.LogLevel = Homec::GameServer::Log::LogLevel::Debug;
        else if (arg == "--help")
        {
            std::cout << "Usage: HomecGameServer [options]\n"
                << "  --port <port>        TCP port (default: 7777)\n"
                << "  --db-host <host>     PostgreSQL host\n"
                << "  --db-name <name>     Database name\n"
                << "  --db-user <user>     Database user\n"
                << "  --db-pass <pass>     Database password\n"
                << "  --redis-host <host>  Redis host\n"
                << "  --redis-pass <pass>  Redis password\n"
                << "  --jwt-secret <key>   JWT secret key\n"
                << "  --channel-id <id>    DB channel id this process serves\n"
                << "  --advertise-ip <ip>  IP to register in DB\n"
                << "  --tick-rate <hz>     Game tick rate (default: 20)\n"
                << "  --debug              Enable debug logging\n"
                << "\nEnvironment variables (used when flag is not provided):\n"
                << "  GAMESERVER_PORT, DB_HOST, DB_PORT, DB_NAME, DB_USER, DB_PASSWORD\n"
                << "  REDIS_HOST, REDIS_PORT, REDIS_PASSWORD\n"
                << "  JWT_SECRET, CHANNEL_ID, ADVERTISE_IP, TICK_RATE\n";
            return 0;
        }
    }

    Homec::GameServer::GameServer server;
    g_Server = &server;

    if (!server.Initialize(config))
    {
        std::cerr << "[FATAL] Server initialization failed!\n";
        return 1;
    }

    server.Run();  // Blocking

    std::cout << "[Server] Goodbye.\n";
    return 0;
}
