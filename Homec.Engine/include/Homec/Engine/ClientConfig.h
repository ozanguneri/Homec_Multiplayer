#pragma once

#include <string>

namespace Homec::Engine
{
    class ClientConfig
    {
    public:
        static constexpr const char* DefaultConfigPath = "config.json";
        static constexpr const char* DefaultApiBaseUrl = "http://127.0.0.1:5000";

        static ClientConfig Load(const std::string& path = DefaultConfigPath);

        const std::string& ApiBaseUrl() const { return m_ApiBaseUrl; }

    private:
        std::string m_ApiBaseUrl = DefaultApiBaseUrl;
    };
}
