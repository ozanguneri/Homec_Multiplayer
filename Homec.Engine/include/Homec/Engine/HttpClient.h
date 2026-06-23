#pragma once
#include <string>
#include <functional>
#include <cstdint>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Engine
{
    struct HOMEC_ENGINE_API HttpResponse
    {
        int StatusCode = 0;
        std::string Body;
        bool Success = false;
    };

    // Minimal HTTP client using WinHTTP.
    // Used by the game client to talk to the API server (login, register, etc).
    class HOMEC_ENGINE_API HttpClient
    {
    public:
        HttpClient() = default;
        ~HttpClient() = default;

        void SetBaseUrl(const std::string& baseUrl) { m_BaseUrl = baseUrl; }

        // Synchronous POST with JSON body and optional Bearer token.
        HttpResponse Post(const std::string& path, const std::string& jsonBody, const std::string& bearerToken = "");

        // Synchronous GET with optional Bearer token.
        HttpResponse Get(const std::string& path, const std::string& bearerToken = "");

    private:
        std::string m_BaseUrl = "http://127.0.0.1:5000";
    };
}
