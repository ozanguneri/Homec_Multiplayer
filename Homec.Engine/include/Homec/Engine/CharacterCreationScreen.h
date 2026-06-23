#pragma once

#include <string>
#include <vector>
#include "CharacterData.h"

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

    enum class CreationResult
    {
        None,       // still editing
        Confirmed,  // user finalized the character
        Cancelled   // user pressed back
    };

    class HOMEC_ENGINE_API CharacterCreationScreen
    {
    public:
        CharacterCreationScreen()  = default;
        ~CharacterCreationScreen();

        bool Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH,
                        int serverId,
                        const std::string& jwtToken,
                        const std::string& apiBaseUrl = "http://127.0.0.1:5000");
        void Shutdown();

        void Update(float deltaTime);
        void Draw();

        // Input forwarding
        void OnChar(wchar_t ch);
        void OnBackspace();
        void OnEnter();

        CreationResult       GetResult()          const { return m_Result; }
        const CharacterInfo& GetCreatedCharacter() const { return m_CharInfo; }

        // CharSelectScene'i 3D arka plan olarak kullan (charSlots.json slot pozisyonu ile)
        void SetCharSelectScene(CharSelectScene* scene, int cameraSpotIndex = 1, int slotIndex = -1);

    private:
        void RefreshPreviewModel();
        void SubmitCharacter();

        void DrawBackground();
        void DrawNameInput();
        void DrawClassSelection();
        void DrawAppearanceOptions();
        void DrawActionButtons();

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem* m_UI = nullptr;
        int m_ViewportW = 0;
        int m_ViewportH = 0;

        std::string m_JwtToken;
        std::string m_ApiBaseUrl;
        int m_ServerId = 0;

        // Character being built
        CharacterInfo m_CharInfo;
        std::wstring  m_NameInput;
        int           m_ClassIndex = 0;
        int           m_HairIndex  = 0;
        int           m_ArmorIndex = 0;

        // Available options (expandable)
        static constexpr int HAIR_STYLE_COUNT = 4;
        static constexpr int ARMOR_SET_COUNT  = 3;

        // 3D preview (CharSelect haritasi uzerinde)
        Entity* m_PreviewEntity = nullptr;
        Homec::Renderer::Model* m_PreviewModel = nullptr;

        // CharSelectScene — kendi olusturulur veya disaridan enjekte edilir
        CharSelectScene* m_CharSelectScene         = nullptr;
        bool              m_OwnsCharSelectScene     = false;
        int               m_CharSelectCamSpot       = 1;
        int               m_CreationSlotIndex  = -1;

        // State
        CreationResult m_Result = CreationResult::None;
        float m_Timer = 0.0f;
        bool  m_NameFieldFocused = true;
        std::wstring m_ErrorMsg;
        float m_ErrorTimer = 0.0f;
    };
}
