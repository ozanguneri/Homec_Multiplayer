#pragma once

#include <filesystem>
#include <string>

namespace Homec::Db
{
    struct SqlScriptInfo
    {
        std::string name;
        std::filesystem::path fullPath;
        std::string content;

        bool hasHistory = false;
        bool success = false;
        std::string executedAt;
        std::string errorMessage;
    };
}
