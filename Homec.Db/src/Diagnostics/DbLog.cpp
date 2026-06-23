#include "Diagnostics/DbLog.h"

#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <system_error>

namespace Homec::Db::Log
{
    namespace
    {
        std::mutex g_mutex;
        std::filesystem::path g_filePath;

        std::string Timestamp()
        {
            const auto now = std::chrono::system_clock::now();
            const std::time_t rawTime = std::chrono::system_clock::to_time_t(now);

            std::tm localTime{};
            localtime_s(&localTime, &rawTime);

            std::ostringstream output;
            output << std::put_time(&localTime, "%Y-%m-%d %H:%M:%S");
            return output.str();
        }

        void Write(const char* level, const std::string& category, const std::string& message)
        {
            std::lock_guard<std::mutex> lock(g_mutex);

            if (g_filePath.empty())
            {
                const std::filesystem::path logRoot = std::filesystem::current_path() / "Scripts" / "Logs";
                std::error_code error;
                std::filesystem::create_directories(logRoot, error);
                g_filePath = logRoot / "Homec.Db.log";
            }

            std::ofstream output(g_filePath, std::ios::app);
            if (!output)
            {
                return;
            }

            output << Timestamp()
                   << " [" << level << "] "
                   << "[" << category << "] "
                   << message << '\n';
        }
    }

    void Initialize(const std::filesystem::path& appRoot)
    {
        std::lock_guard<std::mutex> lock(g_mutex);

        const std::filesystem::path logRoot = appRoot / "Scripts" / "Logs";
        std::error_code error;
        std::filesystem::create_directories(logRoot, error);

        g_filePath = logRoot / "Homec.Db.log";

        std::ofstream output(g_filePath, std::ios::app);
        if (output)
        {
            output << Timestamp() << " [INFO] [Log] Homec.Db log initialized. AppRoot="
                   << appRoot.string() << '\n';
        }
    }

    void Info(const std::string& category, const std::string& message)
    {
        Write("INFO", category, message);
    }

    void Warn(const std::string& category, const std::string& message)
    {
        Write("WARN", category, message);
    }

    void Error(const std::string& category, const std::string& message)
    {
        Write("ERROR", category, message);
    }

    const std::filesystem::path& FilePath()
    {
        return g_filePath;
    }
}
