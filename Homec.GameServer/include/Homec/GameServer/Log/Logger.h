#pragma once

#include <string>
#include <fstream>
#include <mutex>
#include <iostream>

namespace Homec::GameServer::Log
{
    enum class LogLevel
    {
        Debug = 0,
        Info,
        Warn,
        Error
    };

    class Logger
    {
    public:
        static Logger& Instance()
        {
            static Logger instance;
            return instance;
        }

        Logger(const Logger&) = delete;
        Logger& operator=(const Logger&) = delete;

        bool Initialize(const std::string& filePath, LogLevel level)
        {
            std::lock_guard lock(m_Mutex);
            m_Level = level;
            if (!filePath.empty())
            {
                m_File.open(filePath, std::ios::out | std::ios::app);
                if (!m_File.is_open())
                {
                    std::cerr << "[Logger] WARNING: Cannot open log file '"
                              << filePath << "' — logging to stdout only.\n";
                }
            }
            m_Initialized = true;
            return true;
        }

        void Shutdown()
        {
            std::lock_guard lock(m_Mutex);
            if (m_File.is_open())
                m_File.close();
            m_Initialized = false;
        }

        void Log(LogLevel level, const std::string& category, const std::string& message)
        {
            if (level < m_Level)
                return;

            const char* levelStr = "";
            switch (level)
            {
            case LogLevel::Debug: levelStr = "DEBUG"; break;
            case LogLevel::Info:  levelStr = "INFO";  break;
            case LogLevel::Warn:  levelStr = "WARN";  break;
            case LogLevel::Error: levelStr = "ERROR"; break;
            }

            std::string line = std::string("[") + levelStr + "] [" + category + "] " + message;

            std::lock_guard lock(m_Mutex);
            std::cout << line << std::endl;
            if (m_Initialized && m_File.is_open())
            {
                m_File << line << std::endl;
            }
        }

    private:
        Logger() = default;
        ~Logger() { Shutdown(); }

        std::mutex    m_Mutex;
        std::ofstream m_File;
        LogLevel      m_Level = LogLevel::Info;
        bool          m_Initialized = false;
    };
}

#define LOG_DEBUG(category, message) ::Homec::GameServer::Log::Logger::Instance().Log(::Homec::GameServer::Log::LogLevel::Debug, category, message)
#define LOG_INFO(category, message)  ::Homec::GameServer::Log::Logger::Instance().Log(::Homec::GameServer::Log::LogLevel::Info,  category, message)
#define LOG_WARN(category, message)  ::Homec::GameServer::Log::Logger::Instance().Log(::Homec::GameServer::Log::LogLevel::Warn,  category, message)
#define LOG_ERROR(category, message) ::Homec::GameServer::Log::Logger::Instance().Log(::Homec::GameServer::Log::LogLevel::Error, category, message)
