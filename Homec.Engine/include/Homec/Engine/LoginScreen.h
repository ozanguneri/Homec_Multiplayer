#pragma once
#include <string>
#include <xaudio2.h>

struct IMFSourceReader;

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;
    class NetworkClient;

    enum class LoginField
    {
        Username,
        Password,
        ServerIP
    };

    class HOMEC_ENGINE_API LoginScreen
    {
    public:
        LoginScreen();
        ~LoginScreen();

        bool Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH,
                        const std::string& apiBaseUrl = "http://127.0.0.1:5000");
        void Shutdown();

        void Update(float deltaTime);
        void Draw();

        bool IsLoggedIn() const { return m_LoggedIn; }
        const std::string& GetJWTToken() const { return m_JWTToken; }
        int GetAccountId() const { return m_AccountId; }
        int GetCharacterId() const { return m_CharacterId; }
        const std::wstring& GetUsername() const { return m_Username; }
        const std::wstring& GetServerIP() const { return m_ServerIP; }

        // Input yonlendirme
        void OnChar(wchar_t ch);
        void OnBackspace();
        void OnEnter();
        void OnTab();
        void OnEsc();

    private:
        void DrawBackground();
        void DrawLoginPanel();
        void DrawTextField(const std::wstring& label, const std::wstring& text,
                           float x, float y, float w, float h,
                           bool focused, bool isPassword,
                           const std::wstring& placeholder = L"");
        void DrawButton(const std::wstring& text, float x, float y, float w, float h,
                        bool hovered);
        void AttemptLogin();
        void LoadBackgroundImage();
        void LoadBackgroundVideo();
        void LoadBackgroundMusic();
        void StopMusic();
        void DecodeNextVideoFrame();

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem* m_UI = nullptr;

        int m_ViewportW = 0;
        int m_ViewportH = 0;

        // Login state
        bool m_LoggedIn = false;
        std::wstring m_Username;
        std::wstring m_Password;
        std::wstring m_ServerIP;
        LoginField m_ActiveField = LoginField::Username;

        // Animasyon
        float m_Timer = 0.0f;
        float m_BgZoom = 1.0f;
        float m_BgPanX = 0.0f;

        // Hata mesaji
        std::wstring m_ErrorMessage;
        float m_ErrorTimer = 0.0f;

        // Muzik
        IXAudio2SourceVoice* m_MusicVoice = nullptr;
        bool m_MusicPlaying = false;

        // Arka plan resmi yuklendi mi
        bool m_BgLoaded = false;

        // Video arka plan
        IMFSourceReader* m_VideoReader = nullptr;
        bool  m_VideoActive = false;
        UINT  m_VideoWidth  = 0;
        UINT  m_VideoHeight = 0;
        LONG  m_VideoStride = 0;
        float m_VideoFPS    = 30.0f;
        float m_VideoFrameAccum = 0.0f;

        // Buton hover
        bool m_LoginButtonHovered = false;

        // API Server auth sonuclari
        std::string m_JWTToken;
        int m_AccountId = 0;
        int m_CharacterId = 0;
        std::string m_ApiBaseUrl = "http://127.0.0.1:5000";
    };
}
