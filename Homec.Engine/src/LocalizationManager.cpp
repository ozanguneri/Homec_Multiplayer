#include "Homec/Engine/LocalizationManager.h"

#include <Windows.h>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <fstream>

using json = nlohmann::json;

namespace Homec::Engine
{
    std::wstring LocalizationManager::Utf8ToWide(const std::string& value)
    {
        if (value.empty())
            return L"";

        const int length = MultiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            value.data(),
            static_cast<int>(value.size()),
            nullptr,
            0);

        if (length <= 0)
            return std::wstring(value.begin(), value.end());

        std::wstring result(static_cast<size_t>(length), L'\0');
        MultiByteToWideChar(
            CP_UTF8,
            0,
            value.data(),
            static_cast<int>(value.size()),
            result.data(),
            length);
        return result;
    }

    const LocalizationManager::LanguageTable* LocalizationManager::GetLanguageTable(const std::string& languageCode) const
    {
        const auto it = m_Translations.find(languageCode);
        if (it == m_Translations.end())
            return nullptr;

        return &it->second;
    }

    bool LocalizationManager::LoadFromFile(const std::wstring& filePath)
    {
        try
        {
            std::ifstream stream{ std::filesystem::path(filePath) };
            if (!stream.is_open())
                return false;

            const json root = json::parse(stream);
            const json languages = root.contains("languages") && root["languages"].is_object()
                ? root["languages"]
                : json::object();

            m_SourcePath = filePath;
            m_DefaultLanguageCode = root.value("defaultLanguage", std::string("en"));
            m_CurrentLanguageCode = m_DefaultLanguageCode;
            m_Translations.clear();
            m_LanguageDisplayNames.clear();
            m_AvailableLanguages.clear();

            for (auto it = languages.begin(); it != languages.end(); ++it)
            {
                if (!it.value().is_object())
                    continue;

                const std::string languageCode = it.key();
                const json languageData = it.value();

                const std::string displayNameUtf8 = languageData.value("displayName", languageCode);
                m_LanguageDisplayNames[languageCode] = Utf8ToWide(displayNameUtf8);
                m_AvailableLanguages.emplace_back(languageCode, m_LanguageDisplayNames[languageCode]);

                LanguageTable table;
                const json strings = languageData.contains("strings") && languageData["strings"].is_object()
                    ? languageData["strings"]
                    : json::object();

                for (auto stringIt = strings.begin(); stringIt != strings.end(); ++stringIt)
                {
                    if (!stringIt.value().is_string())
                        continue;

                    table.emplace(stringIt.key(), Utf8ToWide(stringIt.value().get<std::string>()));
                }

                m_Translations[languageCode] = std::move(table);
            }

            if (!HasLanguage(m_DefaultLanguageCode) && !m_AvailableLanguages.empty())
                m_DefaultLanguageCode = m_AvailableLanguages.front().first;

            if (!HasLanguage(m_CurrentLanguageCode))
                m_CurrentLanguageCode = m_DefaultLanguageCode;

            return !m_Translations.empty();
        }
        catch (...)
        {
            m_Translations.clear();
            m_LanguageDisplayNames.clear();
            m_AvailableLanguages.clear();
            m_DefaultLanguageCode = "en";
            m_CurrentLanguageCode = "en";
            return false;
        }
    }

    bool LocalizationManager::LoadFromDirectory(const std::wstring& directoryPath, const std::string& defaultLanguage)
    {
        namespace fs = std::filesystem;

        m_Translations.clear();
        m_LanguageDisplayNames.clear();
        m_AvailableLanguages.clear();
        m_DefaultLanguageCode = defaultLanguage;
        m_CurrentLanguageCode = defaultLanguage;

        const fs::path dir{ directoryPath };
        if (!fs::is_directory(dir))
            return false;

        bool any = false;
        for (const auto& entry : fs::directory_iterator(dir))
        {
            if (!entry.is_regular_file())
                continue;
            if (entry.path().extension() != L".json")
                continue;

            try
            {
                std::ifstream stream{ entry.path() };
                if (!stream.is_open())
                    continue;

                const json data = json::parse(stream);

                const std::string languageCode = entry.path().stem().string();
                const std::string displayNameUtf8 = data.value("displayName", languageCode);
                m_LanguageDisplayNames[languageCode] = Utf8ToWide(displayNameUtf8);
                m_AvailableLanguages.emplace_back(languageCode, m_LanguageDisplayNames[languageCode]);

                LanguageTable table;
                const json strings = data.contains("strings") && data["strings"].is_object()
                    ? data["strings"]
                    : json::object();

                for (auto it = strings.begin(); it != strings.end(); ++it)
                {
                    if (!it.value().is_string())
                        continue;
                    table.emplace(it.key(), Utf8ToWide(it.value().get<std::string>()));
                }

                m_Translations[languageCode] = std::move(table);
                any = true;
            }
            catch (...)
            {
                continue;
            }
        }

        if (!HasLanguage(m_DefaultLanguageCode) && !m_AvailableLanguages.empty())
        {
            m_DefaultLanguageCode = m_AvailableLanguages.front().first;
            m_CurrentLanguageCode = m_DefaultLanguageCode;
        }

        return any;
    }

    bool LocalizationManager::HasLanguage(const std::string& languageCode) const
    {
        return m_Translations.find(languageCode) != m_Translations.end();
    }

    void LocalizationManager::SetLanguage(const std::string& languageCode)
    {
        if (HasLanguage(languageCode))
        {
            m_CurrentLanguageCode = languageCode;
            return;
        }

        if (HasLanguage(m_DefaultLanguageCode))
        {
            m_CurrentLanguageCode = m_DefaultLanguageCode;
            return;
        }

        if (!m_AvailableLanguages.empty())
        {
            m_CurrentLanguageCode = m_AvailableLanguages.front().first;
            return;
        }

        m_CurrentLanguageCode = "en";
    }

    std::wstring LocalizationManager::GetText(const std::string& key, const std::wstring& fallback) const
    {
        const auto lookup = [&](const std::string& languageCode) -> const std::wstring*
        {
            const LanguageTable* table = GetLanguageTable(languageCode);
            if (!table)
                return nullptr;

            const auto it = table->find(key);
            if (it == table->end())
                return nullptr;

            return &it->second;
        };

        if (const std::wstring* current = lookup(m_CurrentLanguageCode))
            return *current;

        if (const std::wstring* fallbackText = lookup(m_DefaultLanguageCode))
            return *fallbackText;

        return fallback.empty() ? Utf8ToWide(key) : fallback;
    }

    std::wstring LocalizationManager::GetLanguageDisplayName(const std::string& languageCode) const
    {
        const auto it = m_LanguageDisplayNames.find(languageCode);
        if (it != m_LanguageDisplayNames.end())
            return it->second;

        return Utf8ToWide(languageCode);
    }
}
