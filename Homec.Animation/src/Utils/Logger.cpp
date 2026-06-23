#include "Logger.h"

namespace Homec::Animation
{
    void Logger::Info(const std::string& message) { m_entries.push_back({ LogLevel::Info, message }); }
    void Logger::Warning(const std::string& message) { m_entries.push_back({ LogLevel::Warning, message }); }
    void Logger::Error(const std::string& message) { m_entries.push_back({ LogLevel::Error, message }); }
}
