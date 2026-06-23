#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include "CharacterData.h"
#include "UIButton.h"

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace Homec::Renderer { class DX11Renderer; class Model; }

namespace Homec::Engine
{
    class UISystem;
    class Scene;
    class Entity;
    class CharSelectScene;

    enum class CharSelectAction
    {
        None,           // waiting for user
        StartGame,      // user clicked Start with a selected character
        CreateNew       // user clicked New Character
    };

    class HOMEC_ENGINE_API CharacterSelectScreen
    {
    public:
        CharacterSelectScreen()  = default;
        ~CharacterSelectScreen();

        bool Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH,
                        int serverId, int channelId,
                        const std::string& jwtToken,
                        const std::string& apiBaseUrl = "http://127.0.0.1:5000");
        void Shutdown();

        void Update(float deltaTime);
        void Draw();

        // Input forwarding (keyboard for potential future use)
        void OnChar(wchar_t ch);
        void OnBackspace();

        // Query result
        CharSelectAction     GetAction()            const { return m_Action; }
        const CharacterInfo& GetSelectedCharacter() const { return m_Characters[m_SelectedIndex]; }
        int                  GetSelectedIndex()     const { return m_SelectedIndex; }
        bool                 IsSlotsFull()           const { return (int)m_Characters.size() >= MAX_CHARACTERS_PER_SERVER; }
        int                  GetCharacterCount()    const { return (int)m_Characters.size(); }

        // Called from CharacterCreationScreen when a new character is added
        void AddCharacter(const CharacterInfo& info);

        // CharSelectScene erisimi (admin panel icin)
        CharSelectScene* GetCharSelectScene() const { return m_CharSelectScene; }

    private:
        void FetchCharacters();
        void InitButtons();

        void DrawBottomBar();
        void DrawCharacterInfo();
        void DrawFocusedUI();
        void DrawLoadingOverlay();
        void DrawTitle();

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem* m_UI = nullptr;
        int m_ViewportW = 0;
        int m_ViewportH = 0;

        std::string m_JwtToken;
        std::string m_ApiBaseUrl;
        int m_ServerId  = 0;
        int m_ChannelId = 0;

        // Character list (max 3)
        std::vector<CharacterInfo> m_Characters;
        int m_SelectedIndex = -1;

        // CharSelect 3D sahne (terrain + slot karakterleri)
        CharSelectScene* m_CharSelectScene = nullptr;
        int  m_FocusedSlot = -1;

        // UI Buttons (textured)
        UIButton m_CharButtons[MAX_CHARACTERS_PER_SERVER];
        UIButton m_NewCharButton;
        UIButton m_PlayButton;
        UIButton m_BackButton;
        bool m_ButtonsReady = false;

        // State
        CharSelectAction m_Action = CharSelectAction::None;
        float m_Timer  = 0.0f;
        bool  m_Loaded = false;
        int   m_LoadPhase = 0;
        float m_LoadProgress = 0.0f;
        float m_PanelFadeAlpha = 0.0f;
        std::string m_MapName = "CharSelect";
    };
}
