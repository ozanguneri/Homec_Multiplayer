#include "Homec/Engine/HttpClient.h"

#include <Windows.h>
#include <winhttp.h>
#include <string>
#include <vector>

#pragma comment(lib, "winhttp.lib")

namespace Homec::Engine
{
    // Parse "http://host:port" from base URL
    static bool ParseUrl(const std::string& url,
                         std::wstring& host, INTERNET_PORT& port, bool& isHttps)
    {
        isHttps = false;
        std::string work = url;

        if (work.rfind("https://", 0) == 0)
        {
            isHttps = true;
            work = work.substr(8);
        }
        else if (work.rfind("http://", 0) == 0)
        {
            work = work.substr(7);
        }

        // Remove trailing slash
        if (!work.empty() && work.back() == '/')
            work.pop_back();

        port = isHttps ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT;

        auto colonPos = work.find(':');
        std::string hostStr;
        if (colonPos != std::string::npos)
        {
            hostStr = work.substr(0, colonPos);
            port = static_cast<INTERNET_PORT>(std::stoi(work.substr(colonPos + 1)));
        }
        else
        {
            hostStr = work;
        }

        host.assign(hostStr.begin(), hostStr.end());
        return !host.empty();
    }

    static std::string ReadResponseBody(HINTERNET hRequest)
    {
        std::string body;
        DWORD bytesAvailable = 0;
        std::vector<char> buffer;

        do
        {
            bytesAvailable = 0;
            WinHttpQueryDataAvailable(hRequest, &bytesAvailable);
            if (bytesAvailable == 0) break;

            buffer.resize(bytesAvailable + 1, 0);
            DWORD bytesRead = 0;
            WinHttpReadData(hRequest, buffer.data(), bytesAvailable, &bytesRead);
            body.append(buffer.data(), bytesRead);
        } while (bytesAvailable > 0);

        return body;
    }

    HttpResponse HttpClient::Post(const std::string& path, const std::string& jsonBody, const std::string& bearerToken)
    {
        HttpResponse response;

        std::wstring host;
        INTERNET_PORT port;
        bool isHttps;
        if (!ParseUrl(m_BaseUrl, host, port, isHttps))
            return response;

        HINTERNET hSession = WinHttpOpen(L"HomecClient/1.0",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
        if (!hSession) return response;

        HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), port, 0);
        if (!hConnect) { WinHttpCloseHandle(hSession); return response; }

        std::wstring wPath(path.begin(), path.end());
        DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;

        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST",
            wPath.c_str(), nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!hRequest)
        {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return response;
        }

        // Content-Type header
        WinHttpAddRequestHeaders(hRequest,
            L"Content-Type: application/json\r\n",
            static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);

        // Bearer token (for [Authorize] endpoints)
        if (!bearerToken.empty())
        {
            std::wstring authHeader = L"Authorization: Bearer ";
            authHeader.append(bearerToken.begin(), bearerToken.end());
            authHeader += L"\r\n";
            WinHttpAddRequestHeaders(hRequest, authHeader.c_str(),
                static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);
        }

        BOOL sent = WinHttpSendRequest(hRequest,
            WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            const_cast<char*>(jsonBody.data()),
            static_cast<DWORD>(jsonBody.size()),
            static_cast<DWORD>(jsonBody.size()), 0);

        if (sent && WinHttpReceiveResponse(hRequest, nullptr))
        {
            DWORD statusCode = 0;
            DWORD size = sizeof(statusCode);
            WinHttpQueryHeaders(hRequest,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &size, nullptr);

            response.StatusCode = static_cast<int>(statusCode);
            response.Body = ReadResponseBody(hRequest);
            response.Success = (statusCode >= 200 && statusCode < 300);
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return response;
    }

    HttpResponse HttpClient::Get(const std::string& path, const std::string& bearerToken)
    {
        HttpResponse response;

        std::wstring host;
        INTERNET_PORT port;
        bool isHttps;
        if (!ParseUrl(m_BaseUrl, host, port, isHttps))
            return response;

        HINTERNET hSession = WinHttpOpen(L"HomecClient/1.0",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
        if (!hSession) return response;

        HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), port, 0);
        if (!hConnect) { WinHttpCloseHandle(hSession); return response; }

        std::wstring wPath(path.begin(), path.end());
        DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;

        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET",
            wPath.c_str(), nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!hRequest)
        {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return response;
        }

        if (!bearerToken.empty())
        {
            std::wstring authHeader = L"Authorization: Bearer ";
            authHeader.append(bearerToken.begin(), bearerToken.end());
            authHeader += L"\r\n";
            WinHttpAddRequestHeaders(hRequest, authHeader.c_str(),
                static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);
        }

        BOOL sent = WinHttpSendRequest(hRequest,
            WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            WINHTTP_NO_REQUEST_DATA, 0, 0, 0);

        if (sent && WinHttpReceiveResponse(hRequest, nullptr))
        {
            DWORD statusCode = 0;
            DWORD size = sizeof(statusCode);
            WinHttpQueryHeaders(hRequest,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &size, nullptr);

            response.StatusCode = static_cast<int>(statusCode);
            response.Body = ReadResponseBody(hRequest);
            response.Success = (statusCode >= 200 && statusCode < 300);
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return response;
    }
}
