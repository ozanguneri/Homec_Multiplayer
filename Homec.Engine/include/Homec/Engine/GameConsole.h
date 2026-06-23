#pragma once
#include <string>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Engine
{
    class HOMEC_ENGINE_API GameConsole
    {
    public:
        bool IsOpen() const { return m_Open; }
        void Open();
        void Close();

        void OnChar(wchar_t ch);
        void OnBackspace();

        // Enter basildiginda komutu dondurur, bossa false
        bool Submit(std::wstring& outCommand);

        const std::wstring& GetText() const { return m_InputText; }

        // Son komut sonucu (ekranda gosterilir)
        const std::wstring& GetResultText() const { return m_ResultText; }
        float GetResultTimer() const { return m_ResultTimer; }
        bool  IsResultError() const { return m_ResultIsError; }

        void SetResult(const std::wstring& text, bool isError = false);
        void UpdateTimer(float dt);

    private:
        bool m_Open = false;
        std::wstring m_InputText;

        std::wstring m_ResultText;
        float m_ResultTimer   = 0.0f;
        bool  m_ResultIsError = false;
    };
}
