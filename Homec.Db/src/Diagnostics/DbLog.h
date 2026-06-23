#pragma once

#include <filesystem>
#include <string>

namespace Homec::Db::Log
{
    void Initialize(const std::filesystem::path& appRoot);
    void Info(const std::string& category, const std::string& message);
    void Warn(const std::string& category, const std::string& message);
    void Error(const std::string& category, const std::string& message);
    const std::filesystem::path& FilePath();
}
