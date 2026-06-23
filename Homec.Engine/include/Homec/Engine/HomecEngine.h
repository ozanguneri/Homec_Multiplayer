#pragma once

#include <Windows.h>  // HWND için
#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <DirectXMath.h>
#include <Homec/Engine/SelectionCircle.h>
#include <Homec/Engine/LoadingManager.h>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer
{
    class DX11Renderer;
    class Model;
}

namespace Homec::Engine
{
    class Scene;
    class Entity;
    class UISystem;
    class MapManager;
    class GameConsole;
    class LoginScreen;
    class ServerSelectScreen;
    class CharacterSelectScreen;
    class CharacterCreationScreen;
    class NetworkClient;
    class RemotePlayerManager;
    class GameDataManager;
    class DisconnectDialog;
    class PauseMenu;
    class SettingsMenu;
    class SettingsManager;
    class GameUIManager;
    class GameUILayoutRuntime;
    class MonsterSystem;
    class CombatLog;
    class GroundDecalSystem;
    class CharSelectScene;
    class CombatSystem;
}

struct ID2D1Bitmap;

namespace Homec::Engine
{
    enum class AppState
    {
        Login,
        ServerSelect,
        CharacterSelect,
        CharacterCreation,
        Game
    };

    enum class VegetationType { Grass, Bush, Tree, Rock, Decoration };
    enum class BushSubType { BushBig, BushCone, BushMedium, BushSmall, BushTall };
    enum class TreeSubType { Tree1, Tree2, Tree3, Tree4, Tree5 };
    enum class RockSubType { RockBig, RockMedium };

    struct VegetationPlacement
    {
        VegetationType Type;
        DirectX::XMFLOAT3 Position;
        float Rotation;
        float Scale;
        std::string ModelFile;
    };

    struct ObjectFileInfo
    {
        std::string Stem;      // display name (file stem)
        std::string RelPath;   // relative path from Objects/
        float Scale = 0.02f;
    };

    struct ObjectFolder
    {
        std::string Name;                    // top-level folder name
        std::vector<ObjectFileInfo> Files;
        bool Expanded = false;
        int SelectedFile = -1;
    };

    class HOMEC_ENGINE_API HomecEngine
    {
    public:
        HomecEngine();
        ~HomecEngine();

        bool Initialize(HWND hwnd, int width, int height, bool offlineMode = false);
        void Update(float deltaTime);
        void Shutdown();

        // Harita degistirme (portal, komut vb.)
        bool ChangeMap(const std::string& mapName);

        // True when /gamemode 1 was issued: gravity off, WASD/Space/Ctrl free-fly,
        // terrain Y clamping bypassed. Read by Scene to drive admin movement.
        bool IsAdminMode() const { return m_AdminMode; }

    private:
        void ProcessCommand(const std::wstring& command);

        // --- Login Screen ---
        void UpdateLogin(float deltaTime);
        void StartGame();

        // --- Server Select Screen ---
        void UpdateServerSelect(float deltaTime);

        // --- Character Select Screen ---
        void UpdateCharacterSelect(float deltaTime);

        // --- Character Creation Screen ---
        void UpdateCharacterCreation(float deltaTime);

        // --- Loading Screen ---
        void DrawLoadingScreen(float progress, const std::string& status, float deltaTime);

        // --- Remote Players ---
        void SyncRemotePlayerEntities();
        void HandleTargetSelection();
        void DrawNameplatesAndSelection();

        // --- Vegetation Editor ---
        void UpdateVegetationEditor(float deltaTime);
        void DrawVegetationEditorUI();
        void SaveVegetation();
        void LoadPreviewModel();
        void DrawGhostPreview(const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj);

        // --- Ground Decal Editor ---
        void UpdateDecalEditor(float deltaTime);
        void DrawDecalEditorUI();
        void SaveDecals();
        void LoadDecals();

        // --- Monster Editor ---
        void UpdateMonsterEditor(float deltaTime);
        void DrawMonsterEditorUI();
        void SaveMonsters();
        void LoadMonsters();
        void ScanMonsterDirs();

        AppState m_AppState = AppState::Login;
        LoginScreen*              m_LoginScreen              = nullptr;
        ServerSelectScreen*       m_ServerSelectScreen       = nullptr;
        CharacterSelectScreen*    m_CharacterSelectScreen    = nullptr;
        CharacterCreationScreen*  m_CharacterCreationScreen  = nullptr;

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        Scene* m_Scene = nullptr;
        UISystem* m_UI = nullptr;
        MapManager* m_MapManager = nullptr;
        GameConsole* m_Console = nullptr;

        // Vegetation editor state
        bool  m_EditorOpen       = false;
        bool  m_GrassPlaceMode   = false;
        float m_VegScale         = 0.01f;
        bool  m_HKeyWasDown      = false;
        bool  m_LClickWasDown    = false;
        bool  m_DelKeyWasDown    = false;
        bool  m_Key1WasDown      = false;
        bool  m_Key2WasDown      = false;
        int   m_SelectedVegIndex     = -1;
        bool  m_DeleteConfirmPending = false;
        int   m_ViewportW        = 0;
        int   m_ViewportH        = 0;
        bool  m_OfflineMode      = false;
        // /gamemode 1 admin/dev fly state. Mirrored to PlayerController::FlyMode.
        bool  m_AdminMode        = false;

        // Admin terrain paint mode (/paint). Requires m_AdminMode.
        // Splat painting drives Renderer::Terrain::PaintSplat live in-game.
        bool  m_PaintModeActive  = false;
        int   m_PaintLayer       = 0;    // 0..3 (RGBA channels)
        int   m_PaintRadius      = 24;
        int   m_PaintShape       = 0;    // 0=Circle 1=Square 2=Diamond 3=Ellipse 4=Trapezoid
        bool  m_PaintSpray       = true;
        float m_PaintStrength    = 0.6f;
        int   m_PaintSeed        = 0;

        // CharSelect admin panel state
        bool  m_CharSelectAdminOpen  = false;
        bool  m_CharSelectHKeyWasDown = false;

        // Offline CharSelect slot admin (J key)
        bool  m_SlotEditorOpen = false;
        bool  m_JKeyWasDown = false;
        int   m_SlotEditorTab = 0;     // 0=Slots, 1=CameraSpots
        int   m_SlotEditorSel = -1;    // seçili slot/cam index
        bool  m_SlotLClickWas = false;
        bool  m_SlotTabKeyWas = false;
        bool  m_SlotNumPad2Was = false;
        bool  m_SlotNumPad8Was = false;

        // CharSelect preview: ana sahneye yerlestirilmis hunter modelleri
        struct SlotPreview { Entity* entity = nullptr; Homec::Renderer::Model* model = nullptr; };
        std::vector<SlotPreview> m_SlotPreviews;
        void SpawnSlotPreviewsInScene();   // charSlots + hunter modelleri ana sahneye ekle
        void ClearSlotPreviews();          // preview entity/model temizle
        void SyncSlotPreviewTransforms();  // editorden degisince entity transformlarini guncelle

        struct SlotEntry { float pos[3]; float rotation; float scale; };
        struct CamEntry  { float pos[3]; float lookAt[3]; };
        std::vector<SlotEntry> m_SlotEntries;
        std::vector<CamEntry>  m_CamEntries;
        bool LoadCharSlots();
        void SaveCharSlots();
        void DrawSlotEditorUI();
        void DrawCameraSpheres();  // kamera noktalarini 3D kure olarak ana sahnede ciz
        VegetationType m_VegType = VegetationType::Grass;
        BushSubType m_BushSubType = BushSubType::BushBig;
        TreeSubType m_TreeSubType = TreeSubType::Tree1;
        RockSubType m_RockSubType = RockSubType::RockBig;
        int m_DecorationSubIndex = 0;
        std::vector<ObjectFolder> m_ObjectCatalog;
        int   m_ActiveCatalogIdx  = -1;
        int   m_ActiveFileIdx     = -1;
        float m_CatalogScrollY    = 0.0f;
        int   m_CatScaleHoldCat   = -1;
        int   m_CatScaleHoldFile  = -1;
        std::vector<std::string> m_DecorationFiles;
        std::vector<float> m_DecorationScales;       // her decoration için ayrı scale
        int   m_DecScaleHoldBtn  = 0;    // 1=plus, -1=minus, 0=basılı değil
        int   m_DecScaleHoldIdx  = -1;   // hangi decoration'ın scale'i tutuluyor
        float m_DecScaleHoldTime = 0.0f; // butona basılı tutulma süresi (saniye)
        void ScanDecorationFiles();
        void ScanObjectFolders();
        void LoadObjectScales();
        void SaveObjectScales();
        void CollectLoadedVegetation();
        std::vector<std::pair<VegetationPlacement, Entity*>> m_VegetationPlacements;
        int m_VegetationSnapshotSize = 0; // Editör açıldığındaki placement sayısı (İptal Et için)
        bool              m_PreviewHitValid = false;
        DirectX::XMFLOAT3 m_PreviewHitPos   = { 0.0f, 0.0f, 0.0f };

        // Ghost preview model (rendered at cursor during placement)
        Homec::Renderer::Model* m_PreviewModel = nullptr;
        std::string m_PreviewModelPath;
        float m_PlaceRotation = 0.0f;

        // Loading screen
        float m_LoadingTimer     = 0.0f;
        bool  m_LoadingBgReady   = false;
        float m_LoadingDisplayed = 0.0f; // smoothed/fake progress shown in the bar
        LoadingManager m_Loading; // hybrid real/fake progress driver

        // Network
        NetworkClient*       m_Network         = nullptr;
        RemotePlayerManager* m_RemotePlayers   = nullptr;
        GameDataManager*     m_GameData        = nullptr;
        DisconnectDialog*    m_DisconnectDialog = nullptr;
        bool                 m_PendingQuit      = false;
        std::string m_JwtToken;
        std::string m_ApiBaseUrl      = "http://127.0.0.1:5000";
        std::string m_GameServerHost  = "127.0.0.1";
        uint16_t    m_GameServerPort  = 7777;
        std::string m_CustomServerIP;   // Login ekranindan girilen ozel IP (bos = kullanilmaz)

        // Lokal oyuncu son gonderilen pozisyon (delta tespiti icin)
        float m_LastSentX = 0.0f;
        float m_LastSentY = 0.0f;
        float m_LastSentZ = 0.0f;
        float m_MoveSendTimer = 0.0f;

        // Remote player entity'leri (entityId -> Entity*)
        std::unordered_map<uint32_t, Entity*> m_RemoteEntities;

        // Target / nameplate
        uint32_t m_SelectedEntityId         = 0;
        bool     m_TargetSelectClickWasDown = false;
        std::wstring m_LocalPlayerName;

        // In-game selection circles (reusable component)
        SelectionCircle m_MonsterSelCircle;   // for selected monster
        SelectionCircle m_PlayerSelCircle;    // for selected remote player

        // Active server / channel (shown in HUD)
        std::wstring m_ActiveServerName;
        std::wstring m_ActiveChannelName;
        int m_ActiveServerId  = 0;
        int m_ActiveChannelId = 0;

        // Ping measurement
        int   m_PingMs        = -1;
        float m_PingSendTimer = 0.0f;

        // Pause & Settings menus
        PauseMenu*       m_PauseMenu       = nullptr;
        SettingsMenu*    m_SettingsMenu    = nullptr;
        SettingsManager* m_SettingsManager = nullptr;

        // Game UI panels (Inventory, Stats)
        GameUIManager*   m_GameUIManager   = nullptr;
        GameUILayoutRuntime* m_GameUILayoutRuntime = nullptr;

        // Monster system
        MonsterSystem*   m_MonsterSystem   = nullptr;
        CombatLog*       m_CombatLog       = nullptr;
        bool             m_RKeyWasDown     = false;
        float            m_AttackCooldown  = 0.0f;

        // Skill / Combat system
        CombatSystem*    m_CombatSystem    = nullptr;

        // Monster editor state
        bool  m_MonsterEditorOpen  = false;
        bool  m_MonsterPlaceMode   = false;
        bool  m_MKeyWasDown        = false;
        float m_MonsterScale       = 0.02f;
        int   m_SelectedMonsterDir = 0;
        std::vector<std::string> m_MonsterDirs;       // Monsters/ altindaki klasor isimleri
        std::vector<std::string> m_MonsterModelFiles;  // secili klasordeki .fbx dosyalari
        std::vector<std::string> m_MonsterAnimFiles;   // secili klasordeki anim dosyalari (Idle vb.)
        int   m_SelectedMonsterModelIdx = 0;
        bool  m_MonsterPreviewHitValid  = false;
        DirectX::XMFLOAT3 m_MonsterPreviewHitPos = { 0,0,0 };

        // Monster editor: yerlesim istatistikleri
        int   m_MonsterMaxHP       = 100;
        int   m_MonsterExpReward   = 1000;
        float m_MonsterRespawnTime = 5.0f;

        // Monster editor: secim ve silme
        int   m_SelectedMonsterIdx    = -1;
        bool  m_DelKeyWasDownM        = false;
        bool  m_MonsterDeleteConfirm  = false;
        bool  m_MonsterLClickWasDown  = false;

        // Ground decal editor state
        GroundDecalSystem* m_DecalSystem       = nullptr;
        int   m_EditorTab            = 0;       // 0=Vegetation, 1=Decals
        bool  m_DecalPlaceMode       = false;
        int   m_SelectedDecalTexIdx  = -1;
        float m_DecalSize            = 2.0f;
        float m_DecalRotation        = 0.0f;
        bool  m_DecalPreviewHitValid = false;
        DirectX::XMFLOAT3 m_DecalPreviewHitPos = { 0.0f, 0.0f, 0.0f };
        int   m_SelectedDecalIdx     = -1;
        bool  m_DecalDeleteConfirm   = false;
        bool  m_DecalLClickWasDown   = false;
        bool  m_DecalDelKeyWasDown   = false;
        bool  m_DecalKey1WasDown     = false;
        bool  m_DecalKey2WasDown     = false;
        int   m_DecalSpraySeed       = 0;       // top-down splat spray RNG seed (advanced once per stroke)
        int   m_DecalBrushShape      = 0;       // 0=Circle 1=Square 2=Diamond 3=Ellipse 4=Trapezoid
        float m_DecalBrushStrength   = 0.6f;    // 0..1 paint strength per stroke
        // Default OFF: stochastic spray (binary dots) is what produced the
        // "karincalanma" look while painting. Solid additive uses the radial
        // falloff and looks like a real paint dab.
        bool  m_DecalBrushSpray      = false;
        // Stroke / undo bookkeeping for splat painting.
        bool  m_DecalPaintStrokeActive = false;  // LMB held inside paint area
        int   m_DecalPaintActiveLayer  = -1;     // splat channel resolved at stroke start
        bool  m_DecalCtrlZWasDown      = false;  // edge-detect Ctrl+Z
        struct SplatUndoEntry {
            std::vector<unsigned char> data;     // raw splat bytes (W*H*4)
            std::string                names[4]; // per-layer texture filenames
        };
        std::vector<SplatUndoEntry> m_SplatUndoStack;
        static constexpr size_t kSplatUndoMax = 16;

        // In-game custom cursor
        ID2D1Bitmap*  m_CursorBitmap = nullptr;
    };
}
