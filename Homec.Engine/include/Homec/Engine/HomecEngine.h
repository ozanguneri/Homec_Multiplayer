#pragma once

#include <Windows.h>  // HWND için
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <cstdint>
#include <functional>
#include <DirectXMath.h>
#include <Homec/Engine/RemotePlayerManager.h>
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
    struct ServerPacket;
    class RemotePlayerManager;
    class GameDataManager;
    struct SkillData;
    class DisconnectDialog;
    class PauseMenu;
    class SettingsMenu;
    class SettingsManager;
    class LocalizationManager;
    class GameUIManager;
    class LootBoxSystem;
    class WorldObjectSystem;
    class GameUILayoutRuntime;
    struct MinimapMarker;
    class MonsterSystem;
    class CitizenSystem;
    class NpcSystem;
    class CombatLog;
    class GroundDecalSystem;
    class CharSelectScene;
    class CombatSystem;
    class DistanceVisibilityManager;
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

    struct ObjectSubFolder
    {
        std::string Name;                    // second-level folder name
        std::vector<ObjectFileInfo> Files;
        bool Expanded = false;
        int SelectedFile = -1;
    };

    struct ObjectFolder
    {
        std::string Name;                    // top-level folder name
        std::vector<ObjectFileInfo> Files;   // files directly under top-level folder
        std::vector<ObjectSubFolder> SubFolders;
        bool Expanded = false;
        int SelectedFile = -1;
    };

    struct FrameProfilerSnapshot
    {
        float Fps = 0.0f;
        float FrameMs = 0.0f;
        float PreFrameMs = 0.0f;
        float EditorUpdateMs = 0.0f;
        float SceneUpdateMs = 0.0f;
        float VisibilityMs = 0.0f;
        float SceneDrawMs = 0.0f;
        float DecalAndEffectsMs = 0.0f;
        float EditorUiMs = 0.0f;
        float GameUiMs = 0.0f;
        float OverlayMs = 0.0f;
        float PresentMs = 0.0f;
        int Samples = 0;
    };

    class HOMEC_ENGINE_API HomecEngine
    {
    public:
        HomecEngine();
        ~HomecEngine();

        bool Initialize(HWND hwnd, int width, int height, bool offlineMode = false);
        void Update(float deltaTime);
        void Shutdown();

        // Host (GameClient / AdminPanel) main loop renderer'a erisip VSync /
        // MaxFPS gibi ayarlari okumak ister (FPS limiter calismak icin).
        Homec::Renderer::DX11Renderer* GetRenderer() const { return m_Renderer; }

        // Distance + fade visibility manager (MMO-tarzi pop-in onleme).
        DistanceVisibilityManager* GetVisibilityManager() const { return m_VisibilityMgr; }

        // Harita degistirme (portal, komut vb.)
        bool ChangeMap(const std::string& mapName);
        void InjectDebugPrivateMessage(uint32_t senderId, const std::wstring& senderName, const std::wstring& message);
        bool ApplyOfflineLevelUpTest(int levels, std::wstring& outMessage);
        bool ApplyOfflineSkillCatalog(const std::vector<SkillData>& skills, std::wstring& outMessage);
        void SetGameHudEnabled(bool enabled);
        void SetMinimapEnabled(bool enabled);
        void SetGameLayoutHotkeysEnabled(bool enabled);
        void SetGameMode(int mode);
        int GetGameMode() const;
        void SetVegetationEditorOpen(bool open);
        void SetMonsterEditorOpen(bool open);
        void SetCitizenEditorOpen(bool open);
        void SetNpcEditorOpen(bool open);
        void SetAdminSettingsInputBlocked(bool blocked, float panelWidth = 0.0f)
        {
            m_AdminSettingsInputBlocked = blocked;
            m_AdminSettingsPanelWidth = blocked ? panelWidth : 0.0f;
        }
        void SetSelectedVegetationScaleHotkeysEnabled(bool enabled) { m_SelectedVegScaleHotkeysEnabled = enabled; }
        void ReloadObjectCatalog();
        void SaveObjectsAndScales();
        void SelectObjectCatalogFile(int catalogIdx, int subCatalogIdx, int fileIdx);
        void SetObjectCatalogFileScale(int catalogIdx, int subCatalogIdx, int fileIdx, float scale);
        void SaveDecalsFromSettings();
        void ReloadDecalsFromSettings();
        void SelectDecalTextureByPanelIndex(int panelIndex);
        void SetDecalBrushShapeFromSettings(int shape);
        void SetDecalBrushSprayFromSettings(bool enabled);
        void SetDecalSizeFromSettings(float size);
        void ReloadCitizenAssets();
        void ReloadCitizens();
        void SaveCitizens();
        void ReloadAnimals();
        void SaveAnimals();
        void ReloadNpcAssets();
        void ReloadNpcs();
        void SaveNpcs();
        void ReloadMonsterAssetsFromSettings() { ScanMonsterDirs(); }
        void ReloadMonstersFromSettings() { LoadMonsters(); }
        void SaveMonstersFromSettings() { SaveMonsters(); }
        bool SpawnMonsterPreviewFromSettings(
            long long spawnId,
            const std::string& modelDir,
            const std::string& modelFile,
            const std::string& texturePath,
            const std::string& idleAnim,
            const std::string& runAnim,
            const std::string& attack1Anim,
            const std::string& attack2Anim,
            const std::string& deathAnim,
            const DirectX::XMFLOAT3& position,
            const DirectX::XMFLOAT3& modelRotationOffset,
            float rotationY,
            float scale,
            int maxHp,
            int attackDamage,
            int defense,
            int expReward,
            float respawnSeconds,
            std::string& outMessage);
        bool RemoveMonsterPreviewSpawnFromSettings(long long spawnId, std::string& outMessage);
        void SetCitizensSimulationEnabled(bool enabled);
        void SetCitizenEditorInputBlocked(bool blocked) { m_CitizenEditorInputBlocked = blocked; }
        void SetCitizenRoamPointMode(bool enabled);
        void SetCitizenRoamPaintMode(bool enabled);
        void SetCitizenRoamPathMode(bool enabled);
        void SetCitizenRoamEraseMode(bool enabled);
        void SetCitizenRoamBrushRadius(float radius);
        void SetAnimalLocationPlaceMode(bool enabled);
        void SetAnimalLocationRadius(float radius);
        void SetCitizenPlaceModelIndex(int modelIndex, bool canMove = true);
        void SetAnimalPlaceModelIndex(int modelIndex);
        void RemoveLastCitizenRoamPoint();
        void ClearCitizenRoamPoints();
        void RemoveLastCitizenRoamArea();
        void ClearCitizenRoamAreas();
        void RemoveLastCitizenRoamPath();
        void ClearCitizenRoamPaths();
        void RemoveLastAnimalLocation();
        void ClearAnimalLocations();
        void SetSelectedCitizenIndex(int index);
        void RemoveSelectedCitizen();
        void SetCitizenCanMove(int index, bool enabled);
        void SetCitizenAllowSocial(int index, bool enabled);
        void SetCitizenWalkSpeed(int index, float speed);
        void SetCitizenScale(int index, float scale);
        void SetNpcPlaceModelIndex(int modelIndex);
        void SetSelectedNpcIndex(int index);
        void RemoveSelectedNpc();
        void SetNpcScale(int index, float scale);
        void SetNpcRotationDegrees(int index, float degrees);
        void SetNpcModelRotationOffset(int index, const DirectX::XMFLOAT3& degrees);
        bool ApplyOfflineEquipmentPreview(const std::string& jobName, std::wstring& outMessage);
        bool ApplyOfflineEquipmentPartPreview(const std::string& jobName, const std::string& slotName, bool equip, std::wstring& outMessage);
        bool SetWeaponEffectPreset(int preset);
        int GetWeaponEffectPreset() const;
        bool IsGameHudEnabled() const { return m_GameHudEnabled; }
        bool IsMinimapEnabled() const { return m_MinimapEnabled; }
        bool AreGameLayoutHotkeysEnabled() const { return m_GameLayoutHotkeysEnabled; }
        bool IsVegetationEditorOpen() const { return m_EditorOpen; }
        bool IsMonsterEditorOpen() const { return m_MonsterEditorOpen; }
        bool IsCitizenEditorOpen() const { return m_CitizenEditorOpen; }
        bool IsNpcEditorOpen() const { return m_NpcEditorOpen; }
        bool AreSelectedVegetationScaleHotkeysEnabled() const { return m_SelectedVegScaleHotkeysEnabled; }
        bool IsObjectPlaceMode() const { return m_GrassPlaceMode; }
        int GetPlacedObjectCount() const { return static_cast<int>(m_VegetationPlacements.size()); }
        int GetObjectCategoryCount() const;
        std::string GetObjectCategoryName(int catalogIdx) const;
        int GetObjectCategoryFileCount(int catalogIdx) const;
        int GetObjectCategorySubFolderCount(int catalogIdx) const;
        std::string GetObjectSubFolderName(int catalogIdx, int subCatalogIdx) const;
        int GetObjectSubFolderFileCount(int catalogIdx, int subCatalogIdx) const;
        std::string GetObjectFileName(int catalogIdx, int subCatalogIdx, int fileIdx) const;
        std::string GetObjectFilePath(int catalogIdx, int subCatalogIdx, int fileIdx) const;
        float GetObjectFileScale(int catalogIdx, int subCatalogIdx, int fileIdx) const;
        bool IsObjectFileSelected(int catalogIdx, int subCatalogIdx, int fileIdx) const;
        bool IsDecalPlaceMode() const { return m_DecalPlaceMode; }
        int GetActiveDecalTextureCount() const;
        std::string GetActiveDecalTextureName(int panelIndex) const;
        bool IsDecalTextureSelected(int panelIndex) const;
        int GetDecalPlacementCount() const;
        int GetDecalBrushShape() const { return m_DecalBrushShape; }
        bool IsDecalBrushSpray() const { return m_DecalBrushSpray; }
        float GetDecalSize() const { return m_DecalSize; }
        bool AreCitizensSimulationEnabled() const;
        int GetCitizenCount() const;
        int GetAnimalCount() const;
        int GetCitizenModelCount() const;
        int GetAnimalModelCount() const;
        int GetCitizenRoamAreaCount() const;
        int GetCitizenRoamPointCount() const;
        int GetCitizenRoamPathCount() const;
        int GetAnimalLocationCount() const;
        int GetSelectedCitizenIndex() const { return m_SelectedCitizenIdx; }
        int GetSelectedCitizenModelIndex() const { return m_SelectedCitizenModelIdx; }
        int GetSelectedAnimalModelIndex() const { return m_SelectedAnimalModelIdx; }
        bool IsCitizenRoamPointMode() const { return m_CitizenAddWaypointMode; }
        bool IsCitizenRoamPaintMode() const { return m_CitizenAddWaypointMode; }
        bool IsCitizenRoamPathMode() const { return m_CitizenRoamPathMode; }
        bool IsCitizenRoamEraseMode() const { return m_CitizenRoamEraseMode; }
        bool IsAnimalLocationPlaceMode() const { return m_AnimalLocationPlaceMode; }
        bool IsCitizenPlaceMode() const { return m_CitizenPlaceMode; }
        bool IsCitizenPlaceAnimal() const { return m_CitizenPlaceAnimal; }
        bool IsCitizenPlaceWalking() const { return m_CitizenPlaceCanMove; }
        float GetCitizenRoamBrushRadius() const { return m_CitizenRoamBrushRadius; }
        float GetAnimalLocationRadius() const { return m_AnimalLocationRadius; }
        std::string GetCitizenModelName(int index) const;
        std::string GetAnimalModelName(int index) const;
        std::string GetCitizenName(int index) const;
        bool GetCitizenIsAnimal(int index) const;
        bool GetCitizenCanMove(int index) const;
        bool GetCitizenAllowSocial(int index) const;
        float GetCitizenWalkSpeed(int index) const;
        float GetCitizenScale(int index) const;
        std::string GetCitizenStatusText() const;
        std::string GetAnimalStatusText() const;
        int GetNpcCount() const;
        int GetNpcModelCount() const;
        int GetSelectedNpcIndex() const { return m_SelectedNpcIdx; }
        int GetSelectedNpcModelIndex() const { return m_SelectedNpcModelIdx; }
        bool IsNpcPlaceMode() const { return m_NpcPlaceMode; }
        std::string GetNpcModelName(int index) const;
        std::string GetNpcName(int index) const;
        float GetNpcScale(int index) const;
        float GetNpcRotationDegrees(int index) const;
        DirectX::XMFLOAT3 GetNpcModelRotationOffset(int index) const;
        std::string GetNpcStatusText() const;
        void SetFrameProfilerVisible(bool visible) { m_FrameProfilerVisible = visible; }
        bool IsFrameProfilerVisible() const { return m_FrameProfilerVisible; }
        const FrameProfilerSnapshot& GetFrameProfilerSnapshot() const { return m_FrameProfilerSnapshot; }
        bool ConnectAdminMonsterSync(const std::string& jwtToken, const std::string& host, uint16_t port, std::string& outMessage);
        void DisconnectAdminMonsterSync(bool restoreOfflineMonsters = true);
        bool IsAdminMonsterSyncConnected() const;
        bool TryPickTerrainAtScreen(int screenX, int screenY, DirectX::XMFLOAT3& outPos);
        bool TryGetViewReferencePosition(DirectX::XMFLOAT3& outPos);
        void SetOverlayRenderCallback(std::function<void()> callback) { m_OverlayRenderCallback = std::move(callback); }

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
        void DrawSurvivalInteractionPrompt(const DirectX::XMMATRIX& viewProjection);
        void AccumulateFrameProfiler(const FrameProfilerSnapshot& frame, float deltaTime);
        void DrawFrameProfilerOverlay();
        void RefreshMinimapDynamicMarkers(float deltaTime, bool force = false);
        void RecreateMonsterSystem(bool loadOfflineMonsters);
        Entity* GetCachedPlayerEntity();
        Entity* GetCachedTerrainEntity();
        void InvalidateSceneEntityCaches();
        void PreloadLocalSkillAnimations();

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
        bool BakeMinimap(bool force = false);
        std::vector<int> GetActiveDecalTextureIndices() const;
        int ResolveDecalPanelTextureIndex(int panelIndex) const;

        // --- Monster Editor ---
        void UpdateMonsterEditor(float deltaTime);
        void DrawMonsterEditorUI();
        void SaveMonsters();
        void LoadMonsters();
        bool SpawnServerMonsterFromPacket(const ServerPacket& pkt);
        void RemoveServerMonsterEntity(uint32_t entityId);
        void AdjustServerMonsterIndexMap(int removedIndex);
        void ScanMonsterDirs();

        // --- Citizen path editor ---
        void UpdateCitizenEditor(float deltaTime);
        void DrawCitizenEditorUI();
        void LoadCitizens();
        void LoadAnimals();
        void SaveCitizenOrAnimalByIndex(int index);

        // --- NPC editor ---
        void UpdateNpcEditor(float deltaTime);
        void DrawNpcEditorUI();
        void LoadNpcs();

        // --- Horse Mount Editor ---
        void UpdateHorseMountEditor(float deltaTime);
        void DrawHorseMountEditorUI();
        bool LoadHorseMountConfig();
        void SaveHorseMountConfig();
        void EnsureHorseMountPreview();
        void ClearHorseMountPreview(bool placePlayerNearHorse);
        void AttachPlayerToHorsePreview();
        void DetachPlayerFromHorsePreview(bool placePlayerNearHorse);
        void SnapHorseToPlayer();
        bool TryGetTerrainHeightAtWorld(float worldX, float worldZ, float& outY) const;
        void SnapHorseMountToTerrain();
        void ApplyHorseMountRenderOffset();
        void CaptureHorseMountEditorTextInput();

        // /horse 1 / /horse 0: oyuncunun karakter modelini at modeline (ve geri) cevir.
        // Idle/run klipleri at klipleriyle degistirildigi icin var olan hareket sistemi
        // (Scene::Update -> animator->IsMoving) ata kosma/durma animasyonlarini otomatik surer.
        void SetPlayerHorseForm(bool enable);
        bool ReloadPlayerCharacterModel(const std::string& charName, std::wstring& outError);
        bool ReloadPlayerWeaponModel(const std::string& weaponName, std::wstring& outError);
        bool ApplyLocalPlayerEquipmentVisuals();

        AppState m_AppState = AppState::Login;
        LoginScreen*              m_LoginScreen              = nullptr;
        ServerSelectScreen*       m_ServerSelectScreen       = nullptr;
        CharacterSelectScreen*    m_CharacterSelectScreen    = nullptr;
        CharacterCreationScreen*  m_CharacterCreationScreen  = nullptr;

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        Scene* m_Scene = nullptr;
        Entity* m_CachedPlayerEntity = nullptr;
        Entity* m_CachedTerrainEntity = nullptr;
        UISystem* m_UI = nullptr;
        MapManager* m_MapManager = nullptr;
        GameConsole* m_Console = nullptr;
        DistanceVisibilityManager* m_VisibilityMgr = nullptr;

        // Host pencere boyut takibi: WndProc Input::WindowWidth/Height'i her
        // WM_SIZE'da gunceller (SIZE_MINIMIZED filtreli). Update'in basinda
        // bu degerleri son gordugumuz boyutla karsilastirip degisiklik varsa
        // m_Renderer->OnWindowResize'i bir kez tetikliyoruz — boylece su
        // reflection/refraction RTT'leri yeni cozunurlukte yeniden olusur ve
        // backbuffer'a stretch'lenmez. Half-res quality DX11Renderer tarafinda
        // m_WaterRTTQuality'den uretilir, dolayisiyla resize sonrasi korunur.
        int   m_LastSeenWindowW = 0;
        int   m_LastSeenWindowH = 0;

        // Vegetation editor state
        bool  m_EditorOpen       = false;
        bool  m_GrassPlaceMode   = false;
        float m_VegScale         = 0.01f;
        bool  m_HKeyWasDown      = false;
        bool  m_LClickWasDown    = false;
        bool  m_FrameMouseLButtonJustPressed = false;
        bool  m_DelKeyWasDown    = false;
        bool  m_Key1WasDown      = false;
        bool  m_Key2WasDown      = false;
        bool  m_VegMoveKeyWasDown = false;
        int   m_SelectedVegIndex     = -1;
        std::vector<int> m_SelectedVegIndices;
        bool  m_VegCircleSelectActive = false;
        int   m_VegCircleSelectStartX = 0;
        int   m_VegCircleSelectStartY = 0;
        int   m_VegCircleSelectCurrentX = 0;
        int   m_VegCircleSelectCurrentY = 0;
        bool  m_VegMoveMode = false;
        int   m_VegMoveIndex = -1;
        DirectX::XMFLOAT3 m_VegMoveOriginalPos = { 0.0f, 0.0f, 0.0f };
        bool  m_VegDuplicatePlaceMode = false;
        bool  m_VegDuplicateKeyWasDown = false;
        VegetationPlacement m_VegDuplicateTemplate{};
        bool  m_DeleteConfirmPending = false;
        bool  m_SelectedVegScaleHotkeysEnabled = false;
        bool  m_SelectedVegTransformDirty = false;
        int   m_ViewportW        = 0;
        int   m_ViewportH        = 0;
        bool  m_OfflineMode      = false;
        // /gamemode 1 admin/dev fly state. Mirrored to PlayerController::FlyMode.
        bool  m_AdminMode        = false;
        // /gamemode 2 top-down admin state. Keeps HUD suppression and player
        // camera behavior stable across map reloads.
        bool  m_AdminTopDownMode = false;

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

        // Admin horse mount editor (B key)
        bool  m_HorseMountEditorOpen = false;
        bool  m_BKeyWasDown          = false;
        bool  m_HorseMountAttached   = false;
        bool  m_HorseMountConfigLoaded = false;
        Entity* m_HorseMountEntity   = nullptr;
        Homec::Renderer::Model* m_HorseMountModel = nullptr;
        std::string m_HorseMountModelAsset = "Models/horse/horse_white.fbx";
        std::string m_HorseMountIdleAsset  = "Animations/Horse/horse_idle.fbx";
        std::string m_HorseMountWalkAsset  = "Animations/Horse/horse_walk.fbx";
        std::string m_HorseMountRunAsset   = "Animations/Horse/horse_run.fbx";
        std::string m_HorseMountActiveClip = "idle";
        DirectX::XMFLOAT3 m_HorseMountPosition = { 0.0f, 0.0f, 0.0f };
        DirectX::XMFLOAT3 m_HorseMountRotation = { 0.0f, 0.0f, 0.0f };
        float             m_HorseMountScale    = 0.13f;
        DirectX::XMFLOAT3 m_HorseMountSeatOffset = { 0.0f, 1.1f, -0.1f };
        DirectX::XMFLOAT3 m_HorseMountSeatRotation = { 0.0f, 0.0f, 0.0f };
        float m_HorseMountPanelX = -1.0f;
        float m_HorseMountPanelY = -1.0f;
        int m_HorseMountActiveInputField = -1;
        std::wstring m_HorseMountInputBuffer;
        std::wstring m_HorseMountPendingChars;
        bool m_HorseMountPendingBackspace = false;
        bool m_HorseMountPendingEnter = false;
        bool m_HorseMountPendingEscape = false;

        bool m_AdminSettingsInputBlocked = false;
        float m_AdminSettingsPanelWidth = 0.0f;

        // /horse komutu: oyuncu su anda at formunda mi?
        bool        m_PlayerInHorseForm   = false;
        // Horse formuna girmeden once oyuncunun kullandigi karakter klasoru (ornegin "hunter").
        // /horse 0 ile geri donerken modeli yeniden yuklemek icin kullanilir.
        std::string m_PlayerOriginalCharFolder = "hunter";
        // Horse formundan onceki oyuncu olcegi (genelde 0.02). At icin 0.0003 gibi bir deger
        // kullaniyoruz; horseMount.json'daki at olcegine paralel.
        float       m_PlayerOriginalScale     = 0.02f;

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
        int   m_ActiveSubCatalogIdx = -1;
        int   m_ActiveFileIdx     = -1;
        float m_CatalogScrollY    = 0.0f;
        int   m_CatScaleHoldCat   = -1;
        int   m_CatScaleHoldSubCat = -1;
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
        ObjectFileInfo* GetObjectFileBySelection(int catalogIdx, int subCatalogIdx, int fileIdx);
        const ObjectFileInfo* GetObjectFileBySelection(int catalogIdx, int subCatalogIdx, int fileIdx) const;
        ObjectFileInfo* GetActiveObjectFile();
        const ObjectFileInfo* GetActiveObjectFile() const;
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

        struct RemoteVisibilityCandidate
        {
            uint32_t EntityId = 0;
            float DistSq = 0.0f;
        };

        // Remote player entity'leri (entityId -> Entity*)
        std::unordered_map<uint32_t, Entity*> m_RemoteEntities;
        std::vector<RemotePlayerData> m_RemotePlayerSnapshotCache;
        std::vector<RemoteVisibilityCandidate> m_RemoteVisibilityCandidates;
        std::unordered_set<uint32_t> m_RemoteVisibleIdCache;
        std::vector<uint32_t> m_RemoteEntitiesToRemove;

        // Target / nameplate
        uint32_t m_SelectedEntityId         = 0;
        bool     m_TargetSelectClickWasDown = false;
        uint32_t m_LocalPlayerId            = 0;
        uint32_t m_PendingContainerObjectId = 0;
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
        LocalizationManager* m_LocalizationManager = nullptr;

        // Game UI panels (Inventory, Stats)
        GameUIManager*   m_GameUIManager   = nullptr;
        GameUILayoutRuntime* m_GameUILayoutRuntime = nullptr;
        LootBoxSystem*   m_LootBoxSystem   = nullptr;
        WorldObjectSystem* m_WorldObjectSystem = nullptr;
        bool             m_GameHudEnabled  = true;
        bool             m_MinimapEnabled  = true;
        bool             m_GameLayoutHotkeysEnabled = true;
        std::string      m_LastMinimapMapName;
        std::string      m_LastMinimapMapDirPath;
        std::vector<MinimapMarker> m_MinimapMarkerCache;
        float            m_MinimapMarkerRefreshTimer = 0.0f;
        bool             m_MinimapMarkerCacheDirty = true;
        bool             m_AdminExtendedMapKeyWasDown = false;

        // Monster system
        MonsterSystem*   m_MonsterSystem   = nullptr;
        CitizenSystem*   m_CitizenSystem   = nullptr;
        NpcSystem*       m_NpcSystem       = nullptr;
        CombatLog*       m_CombatLog       = nullptr;
        bool             m_RKeyWasDown     = false;
        bool             m_SurvivalBuildKeyWasDown = false;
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
        int   m_MonsterAttackDamage = 10;
        int   m_MonsterDefense     = 0;
        int   m_MonsterExpReward   = 1000;
        float m_MonsterRespawnTime = 5.0f;

        // Monster editor: secim ve silme
        int   m_SelectedMonsterIdx    = -1;
        bool  m_DelKeyWasDownM        = false;
        bool  m_MonsterDeleteConfirm  = false;
        bool  m_MonsterLClickWasDown  = false;
        std::unordered_map<long long, int> m_AdminDbSpawnMonsterIndices;
        std::unordered_map<uint32_t, int> m_ServerMonsterEntityIndices;
        bool m_AdminMonsterSyncOnline = false;

        // Citizen editor state
        bool  m_CitizenEditorOpen = false;
        bool  m_CitizenPlaceMode = false;
        bool  m_CitizenPlaceCanMove = true;
        bool  m_CitizenPlaceAnimal = false;
        bool  m_CitizenAddWaypointMode = false;
        bool  m_CitizenRoamPathMode = false;
        bool  m_CitizenRoamEraseMode = false;
        bool  m_AnimalLocationPlaceMode = false;
        bool  m_CitizenLClickWasDown = false;
        bool  m_CitizenMoveKeyWasDown = false;
        bool  m_CitizenDeleteConfirm = false;
        bool  m_CitizenPreviewHitValid = false;
        bool  m_CitizenEditorInputBlocked = false;
        bool  m_CitizenRoamPaintDirty = false;
        bool  m_CitizenRoamPaintHasLast = false;
        bool  m_CitizenTransformDirty = false;
        int   m_SelectedCitizenIdx = -1;
        int   m_SelectedCitizenModelIdx = 0;
        int   m_SelectedAnimalModelIdx = 0;
        int   m_SelectedCitizenLocationIdx = -1;
        int   m_SelectedAnimalLocationIdx = -1;
        int   m_SelectedCitizenPathIdx = -1;
        int   m_CitizenPathStartLocation = -1;
        int   m_CitizenMoveMode = 0; // 0 none, 1 citizen, 2 location, 3 path, 4 animal location
        int   m_CitizenMoveIndex = -1;
        DirectX::XMFLOAT3 m_CitizenMoveOriginalPos = { 0.0f, 0.0f, 0.0f };
        DirectX::XMFLOAT3 m_CitizenMoveOriginalPathA = { 0.0f, 0.0f, 0.0f };
        DirectX::XMFLOAT3 m_CitizenMoveOriginalPathB = { 0.0f, 0.0f, 0.0f };
        float m_CitizenPanelScrollY = 0.0f;
        float m_CitizenRoamBrushRadius = 5.0f;
        float m_AnimalLocationRadius = 4.0f;
        DirectX::XMFLOAT3 m_CitizenPreviewHitPos = { 0.0f, 0.0f, 0.0f };
        DirectX::XMFLOAT3 m_CitizenRoamPaintLastPos = { 0.0f, 0.0f, 0.0f };

        // NPC editor state
        bool  m_NpcEditorOpen = false;
        bool  m_NpcPlaceMode = false;
        bool  m_NpcLClickWasDown = false;
        bool  m_NpcMoveKeyWasDown = false;
        bool  m_NpcDeleteKeyWasDown = false;
        bool  m_NpcMoveMode = false;
        bool  m_NpcDeleteConfirm = false;
        bool  m_NpcPreviewHitValid = false;
        bool  m_NpcTransformDirty = false;
        int   m_SelectedNpcIdx = -1;
        int   m_SelectedNpcModelIdx = 0;
        DirectX::XMFLOAT3 m_NpcPreviewHitPos = { 0.0f, 0.0f, 0.0f };
        DirectX::XMFLOAT3 m_NpcMoveOriginalPos = { 0.0f, 0.0f, 0.0f };

        // Ground decal editor state
        GroundDecalSystem* m_DecalSystem       = nullptr;
        int   m_EditorTab            = 0;       // 0=Vegetation, 1=Decals
        bool  m_DecalPlaceMode       = false;
        int   m_SelectedDecalTexIdx  = -1;
        // Hunter referansi 0.03 -> 0.01 cekildigi icin decal fircasi da
        // ayni oranda (1/3) kucultuldu; boylece yol / zemin detaylarini
        // eski hissiyata yakin ama daha ince cizebiliriz.
        float m_DecalSize            = 0.666667f;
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
            std::vector<unsigned char> data;     // raw splat bytes (W*H*kSplatLayers)
            std::vector<std::string>   names;    // per-layer texture filenames
        };
        std::vector<SplatUndoEntry> m_SplatUndoStack;
        static constexpr size_t kSplatUndoMax = 16;

        // In-game custom cursor
        ID2D1Bitmap*  m_CursorBitmap = nullptr;
        bool m_FrameProfilerVisible = false;
        FrameProfilerSnapshot m_FrameProfilerAccumulator{};
        FrameProfilerSnapshot m_FrameProfilerSnapshot{};
        float m_FrameProfilerAccumSec = 0.0f;
        int m_FrameProfilerSampleCount = 0;

        std::function<void()> m_OverlayRenderCallback;
    };
}
