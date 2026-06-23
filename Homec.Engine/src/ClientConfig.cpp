#include "Homec/Engine/ClientConfig.h"

#include <fstream>
#include <nlohmann/json.hpp>

namespace Homec::Engine
{
    ClientConfig ClientConfig::Load(const std::string& path)
    {
        ClientConfig config;

        try
        {
            std::ifstream cfgFile(path);
            if (!cfgFile.is_open())
                return config;

            auto json = nlohmann::json::parse(cfgFile);
            if (json.contains("api_base_url") && json["api_base_url"].is_string())
                config.m_ApiBaseUrl = json["api_base_url"].get<std::string>();
        }
        catch (...)
        {
            config.m_ApiBaseUrl = DefaultApiBaseUrl;
        }

        return config;
    }
}
