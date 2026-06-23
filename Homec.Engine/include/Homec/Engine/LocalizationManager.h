#pragma once

#include "Export.h"
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Homec::Engine
{
    class HOMEC_ENGINE_API LocalizationManager
    {
    public:
        LocalizationManager() = default;
        ~LocalizationManager() = default;

        bool LoadFromFile(const std::wstring& filePath);
        bool LoadFromDirectory(const std::wstring& directoryPath, const std::string& defaultLanguage = "en");
        bool HasLanguage(const std::string& languageCode) const;
        void SetLanguage(const std::string& languageCode);

        const std::string& GetCurrentLanguage() const { return m_CurrentLanguageCode; }
        const std::string& GetDefaultLanguage() const { return m_DefaultLanguageCode; }

        std::wstring GetText(const std::string& key, const std::wstring& fallback = L"") const;
        std::wstring GetLanguageDisplayName(const std::string& languageCode) const;
        const std::vector<std::pair<std::string, std::wstring>>& GetAvailableLanguages() const
        {
            return m_AvailableLanguages;
        }

    private:
        using LanguageTable = std::unordered_map<std::string, std::wstring>;

        static std::wstring Utf8ToWide(const std::string& value);
        const LanguageTable* GetLanguageTable(const std::string& languageCode) const;

        std::wstring m_SourcePath;
        std::string m_DefaultLanguageCode = "en";
        std::string m_CurrentLanguageCode = "en";
        std::unordered_map<std::string, LanguageTable> m_Translations;
        std::unordered_map<std::string, std::wstring> m_LanguageDisplayNames;
        std::vector<std::pair<std::string, std::wstring>> m_AvailableLanguages;
    };
}
