#pragma once

#include "Export.h"
#include "Homec/Engine/EngineRuntimeConfig.h"
#include <d2d1.h>
#include <DirectXMath.h>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include <Homec/UI/GameUILayoutConfig.h>

namespace Homec::Renderer
{
    class DX11Renderer;
}

namespace Homec::Engine
{
    class CombatLog;
    class GameDataManager;
    class LocalizationManager;
    class UISystem;
    struct SkillData;

    enum class MinimapMarkerType
    {
        Party,
        NPC,
        Monster,
        QuestMarker,
        Portal,
        RemotePlayer
    };

    struct MinimapMarker
    {
        DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
        MinimapMarkerType type = MinimapMarkerType::RemotePlayer;
        float radius = 1.0f;
    };

    class HOMEC_ENGINE_API GameUILayoutRuntime
    {
    public:
        GameUILayoutRuntime() = default;
        ~GameUILayoutRuntime();

        void Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui, int viewportW, int viewportH);
        void Shutdown();

        bool LoadLayout(const std::string& jsonPath);
        void ReloadLayout();
        void SetViewport(int viewportW, int viewportH);

        void HandleInput();
        void Draw();
        void SetMinimapPlayerWorld(const DirectX::XMFLOAT3& position, float yawRadians = 0.0f);
        void SetMinimapMap(const std::string& mapName, const std::string& mapDirPath);
        void ReloadMinimapMap(const std::string& mapName, const std::string& mapDirPath);
        void SetMinimapDynamicMarkers(const std::vector<MinimapMarker>& markers);
        void SetPlayerVitals(int currentHp, int totalHp, int currentMp, int totalMp);
        void SetTargetInfo(const std::wstring& name, int currentHp, int maxHp);
        void ClearTargetInfo();
        void SetLocalPlayerNickname(const std::wstring& nickname);
        void SetServerChannelLabel(const std::wstring& serverName, const std::wstring& channelName);
        void SetFps(float deltaTime) { m_CurrentFps = (deltaTime > 0.0f) ? static_cast<int>(1.0f / deltaTime + 0.5f) : 0; }
        void SetCombatLog(const CombatLog* combatLog);
        void SetGameData(GameDataManager* gameData) { m_GameData = gameData; }
        void SetLocalizationManager(LocalizationManager* localization) { m_Localization = localization; }
        void SetChatSubmitCallback(std::function<void(const std::wstring&)> callback);
        void SetPrivateMessageSubmitCallback(std::function<void(uint32_t, const std::wstring&)> callback);
        void SetSkillPointAllocateCallback(std::function<void(uint32_t)> callback);
        void SetSkillSlotAssignCallback(std::function<void(uint32_t, int32_t, int32_t)> callback);
        void SetSkillUseCallback(std::function<void(uint32_t)> callback);
        void SetHotkeysEnabled(bool enabled) { m_HotkeysEnabled = enabled; }
        void AddChatMessage(const std::wstring& sender, const std::wstring& message);
        void AddPrivateMessage(uint32_t senderId,
                               const std::wstring& senderName,
                               uint32_t receiverId,
                               const std::wstring& receiverName,
                               const std::wstring& message,
                               bool outgoing);
        void OpenPlayerContextMenu(uint32_t playerId, const std::wstring& playerName, float screenX, float screenY);
        void ClosePlayerContextMenu();
        bool IsChatInputActive() const { return m_ChatInputActive || m_PrivateMessageInputActive; }

        bool IsScreenVisible(const std::string& screenId) const;
        bool IsMouseOverVisibleElement() const;
        void DrawScreenById(const std::string& screenId);
        void ShowScreen(const std::string& screenId);
        void HideScreen(const std::string& screenId);
        void ToggleScreen(const std::string& screenId);
        void SetElementVisible(const std::string& elementId, bool visible);
        void ToggleElement(const std::string& elementId);

    private:
        void DrawScreen(const Homec::UI::GameUIScreen& screen);
        void DrawElement(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        void DrawChatBox(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        void DrawMessageListOverlay(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        void DrawPrivateMessageOverlay(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        void DrawCombatLogOverlay(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        void DrawSkillTray(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        void DrawMinimap(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        void DrawExtendedMap(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        void DrawSurvivalVitalsOverlay();
        void UpdateChatInput();
        void UpdatePrivateMessageInput();
        void DrawPlayerContextMenu();
        bool IsMouseOverElement(const Homec::UI::GameUIElement& element, float scaleX, float scaleY) const;
        void HandleMouseClick();
        bool TryBeginSkillDrag();
        void UpdateSkillDrag();
        void DrawSkillDragGhost();
        bool TryBeginElementDrag();
        void UpdateElementDrag();
        Homec::UI::GameUIElement* FindMutableElement(const std::string& screenId, const std::string& elementId);
        Homec::UI::GameUIElement* FindMutableElementAnyScreen(const std::string& elementId);
        void TranslateRuntimeElementChildren(const std::string& screenId, const std::string& parentId, float dx, float dy);
        void OpenPrivateMessageThread(uint32_t receiverId, const std::wstring& receiverName, bool clearInput, bool keepMessageListVisible = false);
        void ClosePrivateMessageThread(bool openMessageList);
        bool SubmitPrivateMessage();
        bool HandlePlayerContextMenuClick();
        bool HandleMessageListPanelClick(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        bool HandleSkillBarClick(const Homec::UI::GameUIElement& element, float scaleX, float scaleY);
        bool HandleElementClick(const Homec::UI::GameUIElement& element, const std::string& currentScreenId);
        void ChangeSkillPageFromControl(const Homec::UI::GameUIElement& element, int delta);
        void SetSkillPageForAllBars(int pageIndex);
        int GetSkillActivePage(const Homec::UI::GameUIElement& element) const;
        int GetCurrentHotbarPage() const;
        int GetSkillTreeTabIndex(const std::string& elementId) const;
        int32_t GetSkillTreeAllocatedPoints(int32_t skillTreeType) const;
        bool IsSkillUnlocked(const SkillData& skill) const;
        const SkillData* GetSkillForPointElement(const Homec::UI::GameUIElement& element) const;
        const SkillData* GetSkillForDisplayElement(const Homec::UI::GameUIElement& element) const;
        const SkillData* GetSkillForHotbarElement(const Homec::UI::GameUIElement& element) const;
        const SkillData* GetSkillForHotbarSlot(int32_t pageIndex, int32_t slotIndex) const;
        const SkillData* FindSkillById(int64_t skillId) const;
        int GetSkillPointIndexForElement(const std::string& elementId) const;
        int GetSkillSlotIndex(const std::string& elementId) const;
        int GetHotbarSlotIndex(const Homec::UI::GameUIElement& element) const;
        bool FindHotbarSlotAtMouse(int32_t& outPage, int32_t& outSlot) const;
        bool TryUseHotbarSlot(int32_t pageIndex, int32_t slotIndex);
        bool IsSkillPointAddButton(const std::string& elementId) const;
        bool IsSkillPointLabel(const std::string& elementId) const;
        ID2D1Bitmap* GetBitmap(const std::string& texture);
        std::wstring ResolveTexturePath(const std::string& texture) const;
        std::wstring ToWide(const std::string& value) const;
        std::wstring Localize(const char* key, const wchar_t* fallback) const;
        std::wstring FormatPlayerName(uint32_t playerId) const;

        struct PrivateMessageEntry
        {
            uint64_t sequence = 0;
            uint32_t senderId = 0;
            std::wstring senderName;
            uint32_t receiverId = 0;
            std::wstring receiverName;
            std::wstring message;
            bool outgoing = false;
        };

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem* m_UI = nullptr;
        GameDataManager* m_GameData = nullptr;
        LocalizationManager* m_Localization = nullptr;
        int m_ViewportW = EngineRuntimeConfig::DefaultViewportWidth;
        int m_ViewportH = EngineRuntimeConfig::DefaultViewportHeight;

        std::string m_LayoutPath;
        Homec::UI::GameUILayout m_Layout;
        std::map<std::string, bool> m_ScreenVisibility;
        std::map<std::string, uint64_t> m_ScreenActivationOrder;
        std::map<std::string, bool> m_ElementVisibilityCache;
        std::map<int, bool> m_KeyWasDown;
        std::map<std::string, std::wstring> m_TexturePathCache;
        std::map<std::wstring, ID2D1Bitmap*> m_BitmapCache;
        std::map<std::string, int> m_SkillActivePage;
        int m_ActiveSkillTreePage = 0;
        const CombatLog* m_CombatLog = nullptr;
        bool m_HotkeysEnabled = true;
        uint64_t m_NextScreenActivationOrder = 1;
        bool m_IsDraggingLayoutElement = false;
        std::string m_DraggingScreenId;
        std::string m_DraggingElementId;
        DirectX::XMFLOAT3 m_MinimapPlayerWorld = { 0.0f, 0.0f, 0.0f };
        float m_MinimapPlayerYaw = 0.0f;
        bool m_HasMinimapPlayerWorld = false;
        std::string m_MinimapMapName;
        std::string m_MinimapTexture;
        std::string m_ExtendedMapTexture;
        int m_CurrentHp = 0;
        int m_TotalHp = 0;
        int m_CurrentMp = 0;
        int m_TotalMp = 0;
        bool m_HasPlayerVitals = false;
        std::wstring m_TargetName;
        int m_TargetCurrentHp = 0;
        int m_TargetMaxHp = 0;
        float m_TargetDisplayedHp = 0.0f;
        uint64_t m_TargetHpSmoothTick = 0;
        bool m_HasTargetInfo = false;
        std::wstring m_LocalPlayerNickname = L"Survivor";
        std::wstring m_ServerChannelSourceName;
        std::wstring m_ServerChannelSourceChannel;
        std::wstring m_ServerChannelLabel = L"Local Co-op";
        std::function<void(const std::wstring&)> m_OnChatSubmit;
        std::function<void(uint32_t, const std::wstring&)> m_OnPrivateMessageSubmit;
        std::function<void(uint32_t)> m_OnSkillPointAllocate;
        std::function<void(uint32_t, int32_t, int32_t)> m_OnSkillSlotAssign;
        std::function<void(uint32_t)> m_OnSkillUse;
        bool m_IsDraggingSkill = false;
        uint32_t m_DraggingSkillId = 0;
        std::string m_DraggingSkillIconPath;
        bool m_ChatInputActive = false;
        bool m_SkipChatSubmitThisFrame = false;
        uint64_t m_ChatUiVisibleUntilTick = 0;
        std::wstring m_ChatDraft;
        std::vector<std::wstring> m_ChatMessages;
        int m_ChatScrollOffset = 0;
        int m_CombatLogScrollOffset = 0;
        size_t m_LastCombatLogEntryCount = 0;
        int m_MessageListScrollOffset = 0;
        bool m_PrivateMessageInputActive = false;
        std::wstring m_PrivateMessageDraft;
        int m_PrivateMessageScrollOffset = 0;
        uint32_t m_ActivePrivateReceiverId = 0;
        std::wstring m_ActivePrivateReceiverName;
        uint64_t m_PrivateMessageSequence = 0;
        std::vector<PrivateMessageEntry> m_PrivateMessages;
        bool m_HasUnreadPrivateMessages = false;
        bool m_PlayerContextMenuOpen = false;
        uint32_t m_ContextMenuPlayerId = 0;
        std::wstring m_ContextMenuPlayerName;
        float m_ContextMenuX = 0.0f;
        float m_ContextMenuY = 0.0f;
        float m_MinimapWorldLeft = EngineRuntimeConfig::DefaultMinimapWorldLeft;
        float m_MinimapWorldTop = EngineRuntimeConfig::DefaultMinimapWorldTop;
        float m_MinimapWorldWidth = EngineRuntimeConfig::DefaultMinimapWorldWidth;
        float m_MinimapWorldHeight = EngineRuntimeConfig::DefaultMinimapWorldHeight;
        bool m_HasMinimapWorldBounds = false;
        bool m_MinimapBakeMirrorX = false;
        int m_MinimapTextureWidth = 0;
        int m_MinimapTextureHeight = 0;
        std::vector<MinimapMarker> m_MinimapDynamicMarkers;
        int m_CurrentFps = 0;
    };
}
