#pragma once

#include <string>
#include <vector>

namespace Homec::Animation
{
    enum class LogLevel
    {
        Info,
        Warning,
        Error
    };

    struct LogEntry
    {
        LogLevel level = LogLevel::Info;
        std::string message;
    };

    class Logger
    {
    public:
        void Info(const std::string& message);
        void Warning(const std::string& message);
        void Error(const std::string& message);
        const std::vector<LogEntry>& Entries() const { return m_entries; }
        void Clear() { m_entries.clear(); }

    private:
        std::vector<LogEntry> m_entries;
    };
}
