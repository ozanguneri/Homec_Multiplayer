#include "FileDialog.h"

#include <windows.h>
#include <commdlg.h>

#include <filesystem>

namespace Homec::Animation::Utils
{
    namespace
    {
        std::string Narrow(const wchar_t* text)
        {
            if (!text || !*text)
            {
                return {};
            }
            const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
            std::string result(static_cast<size_t>(size), '\0');
            WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
            if (!result.empty() && result.back() == '\0')
            {
                result.pop_back();
            }
            return result;
        }

        std::wstring Widen(const std::string& text)
        {
            if (text.empty())
            {
                return {};
            }
            const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
            std::wstring result(static_cast<size_t>(size), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, result.data(), size);
            if (!result.empty() && result.back() == L'\0')
            {
                result.pop_back();
            }
            return result;
        }
    }

    std::string OpenFileDialog(const wchar_t* filter)
    {
        wchar_t fileName[MAX_PATH]{};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.lpstrFile = fileName;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrFilter = filter;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        return GetOpenFileNameW(&ofn) ? Narrow(fileName) : std::string{};
    }

    std::string SaveFileDialog(const wchar_t* filter, const wchar_t* defaultExtension, const std::string& initialPath)
    {
        wchar_t fileName[MAX_PATH]{};
        std::wstring initialDirectory;
        if (!initialPath.empty())
        {
            const std::wstring wideInitialPath = Widen(initialPath);
            wcsncpy_s(fileName, wideInitialPath.c_str(), _TRUNCATE);

            const std::filesystem::path initialPathFs(initialPath);
            const std::filesystem::path parentDirectory = initialPathFs.parent_path();
            if (!parentDirectory.empty())
            {
                initialDirectory = Widen(parentDirectory.string());
            }
        }

        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.lpstrFile = fileName;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrFilter = filter;
        ofn.lpstrDefExt = defaultExtension;
        ofn.lpstrInitialDir = initialDirectory.empty() ? nullptr : initialDirectory.c_str();
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        return GetSaveFileNameW(&ofn) ? Narrow(fileName) : std::string{};
    }
}
