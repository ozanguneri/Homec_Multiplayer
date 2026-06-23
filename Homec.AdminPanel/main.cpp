#include <Windows.h>
#include <commdlg.h>
#include <timeapi.h>
#pragma comment(lib, "Winmm.lib")
#pragma comment(lib, "Comdlg32.lib")
#include <string>
#include <sstream>
#include <vector>
#include <filesystem>
#include <algorithm>
#include <array>
#include <random>
#include <fstream>
#include <iterator>
#include <map>
#include <cctype>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cmath>
#include <chrono>
#include <thread>
#include <nlohmann/json.hpp>

#include "Homec/Engine/DistanceVisibilityManager.h"
#include "Homec/Engine/CharacterData.h"
#include "Homec/Engine/HomecEngine.h"
#include "Homec/Engine/HttpClient.h"
#include "Homec/Engine/Input.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

using namespace Homec::Engine;
namespace fs = std::filesystem;

namespace
{
    void EnableHighDpiMode()
    {
        HMODULE user32 = ::GetModuleHandleW(L"user32.dll");
        if (user32)
        {
            using SetCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
            auto setCtx = reinterpret_cast<SetCtxFn>(
                ::GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
            if (setCtx && setCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
                return;
        }
        ::SetProcessDPIAware();
    }

    // Available exported map folders (scanned from <assets>/Maps/*/map.json).
    std::vector<std::string> g_MapNames;
    int                      g_CurrentMap = -1;

    void DbgF(const char* fmt, ...)
    {
        char buf[512];
        va_list args; va_start(args, fmt);
        vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        OutputDebugStringA(buf);
        OutputDebugStringA("\n");
    }

    std::string WideToUtf8(const std::wstring& value)
    {
        if (value.empty())
            return {};

        const int size = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
        if (size <= 0)
            return {};

        std::string result(size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
        return result;
    }

    std::wstring Utf8ToWide(const std::string& value)
    {
        if (value.empty())
            return {};

        const int size = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0);
        if (size <= 0)
            return {};

        std::wstring result(size, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), result.data(), size);
        return result;
    }

    // F-key edge detection (Input.h only exposes F5 globally)
    struct EdgeKey { int vk; bool prev = false; bool JustPressed() {
        bool now = (GetAsyncKeyState(vk) & 0x8000) != 0;
        bool fired = now && !prev; prev = now; return fired; } };

    EdgeKey g_H{ 'H' }, g_G{ 'G' }, g_F3{ VK_F3 }, g_F4{ VK_F4 }, g_F6{ VK_F6 }, g_NumPad5{ VK_NUMPAD5 }, g_NumLock{ VK_NUMLOCK };

    constexpr UINT kHomecAdminOpenSettingsMessage = WM_APP + 73;
    constexpr int  kSettingsPanelWidth = 720;
    constexpr float kSettingsPanelMinWidth = 360.0f;
    constexpr float kSettingsPanelWidthRatio = 0.42f;
    constexpr float kSettingsPanelMinHeight = 260.0f;
    constexpr int kAdminDefaultMaxFps = 60;
    constexpr int kAdminInactiveMaxFps = 30;
    constexpr int kAdminMinimizedMaxFps = 10;
    constexpr std::array<int, 3> kAdminMaxFpsOptions = { 144, 60, 30 };

    enum AdminSettingsControlId
    {
        IDC_SETTINGS_CLOSE = 4100,
        IDC_UI_SHOW_HUD,
        IDC_UI_SHOW_MINIMAP,
        IDC_UI_LAYOUT_HOTKEYS,
        IDC_MAP_PICKER_STARTUP,
        IDC_KEY_TOGGLE_BASE = 4300
    };

    struct AdminRenderDistanceSettings
    {
        float BuildingDistance = 900.0f;
        float TreeDistance = 450.0f;
        float BushDistance = 260.0f;
        float RockDistance = 320.0f;
        float NpcDistance = 220.0f;
        float CitizenDistance = 160.0f;
        float PlayerDistance = 260.0f;
        float SmallPropDistance = 240.0f;
        float GrassDistance = 180.0f;
        float FadeRange = 40.0f;
        float PreloadExtraDistance = 90.0f;
        float UnloadExtraDistance = 140.0f;
    };

    struct AdminPanelSettings
    {
        bool showHud = true;
        bool showMinimap = true;
        bool layoutHotkeys = true;
        bool hotkeysEnabled = true;
        bool showMapPickerOnStartup = true;
        bool selectedVegScaleHotkeys = false;
        int maxFps = kAdminDefaultMaxFps;
        std::string apiBaseUrl = "http://127.0.0.1:5000";
        AdminRenderDistanceSettings renderDistance;
        std::map<int, bool> keyEnabled;
    };

    struct KeyToggleSetting
    {
        int vk;
        const char* jsonKey;
        const wchar_t* label;
    };

    const std::vector<KeyToggleSetting> kKeyToggles = {
        { 'I', "I", L"I - Inventory / camera ratio up" },
        { 'P', "P", L"P - Extended map" },
        { 'U', "U", L"U - Stats panel" },
        { 'K', "K", L"K - Skills" },
        { 'N', "N", L"N - Minimap toggle" },
        { 'G', "G", L"G - Monster settings tab" },
        { 'J', "J", L"J - Slot editor / camera ratio down" },
        { 'B', "B", L"B - Horse mount editor" },
        { 'M', "M", L"M - Move selected vegetation" },
        { 'Q', "Q", L"Q - Rotate placement left" },
        { 'E', "E", L"E - Rotate placement right" },
        { 'R', "R", L"R - Attack / decal rotate" },
        { 'Z', "Z", L"Z - Ctrl+Z decal undo" },
        { 'O', "O", L"O - Camera look height up" },
        { 'L', "L", L"L - Camera look height down" },
        { '1', "1", L"1 - Editor mode/tab action" },
        { '2', "2", L"2 - Editor mode/tab action" },
        { VK_DELETE, "Delete", L"Delete - Editor delete" },
        { VK_ESCAPE, "Escape", L"Escape - Options / close overlays" },
        { VK_TAB, "Tab", L"Tab - Slot editor tab" },
        { VK_F1, "F1", L"F1 - Skill page 1" },
        { VK_F2, "F2", L"F2 - Skill page 2" },
        { VK_F3, "F3", L"F3 - Next map / skill page 3" },
        { VK_F4, "F4", L"F4 - List maps / skill page 4" },
        { VK_F5, "F5", L"F5 - Reload UI layouts / skill page 5" },
        { VK_F6, "F6", L"F6 - Splat layers / skill page 6" },
        { VK_F7, "F7", L"F7 - Skill page 7" },
        { VK_F8, "F8", L"F8 - Skill page 8" },
        { VK_F9, "F9", L"F9 - Camera edit mode" },
        { VK_NUMPAD2, "NumPad2", L"NumPad2 - Slot editor down" },
        { VK_NUMPAD5, "NumPad5", L"NumPad5 - Test PM" },
        { VK_NUMPAD8, "NumPad8", L"NumPad8 - Slot editor up" },
        { VK_NUMLOCK, "NumLock", L"NumLock - Test PM" }
    };

    AdminPanelSettings g_AdminSettings;
    fs::path g_AdminSettingsPath;
    HWND g_SettingsPanel = nullptr;
    HWND g_SettingsParent = nullptr;
    HINSTANCE g_AppInstance = nullptr;
    HomecEngine* g_SettingsEngine = nullptr;
    bool g_SettingsVisible = false;
    float g_SettingsPanelRuntimeWidth = 0.0f;
    float g_SettingsPanelRuntimeHeight = 0.0f;
    bool g_SettingsMouseCaptured = false;
    bool g_SelectMonsterSettingsTab = false;
    bool g_ImGuiReady = false;
    std::string g_EquipmentPreviewStatus;
    bool g_EquipmentPreviewStatusError = false;

    struct AdminMonsterTypeRow
    {
        long long id = 0;
        std::string code;
        std::string displayName;
        std::string modelDir;
        std::string modelFile;
        std::string texturePath;
        float modelRotation[3] = { 0.0f, 0.0f, 0.0f };
        std::string idleAnim;
        std::string runAnim;
        std::string attack1Anim;
        std::string attack2Anim;
        std::string deathAnim;
        float scale = 0.02f;
        int maxHp = 100;
        int attackDamage = 10;
        int defense = 0;
        int expReward = 1000;
        float respawnSeconds = 5.0f;
        bool enabled = true;
    };

    struct AdminMonsterSpawnRow
    {
        long long id = 0;
        long long monsterTypeId = 0;
        std::string monsterCode;
        std::string monsterName;
        std::string mapName;
        std::string spawnKey;
        std::string spawnGroup;
        double posX = 0.0;
        double posY = 0.0;
        double posZ = 0.0;
        float rotationY = 0.0f;
        bool enabled = true;
    };

    struct AdminLootTableRow
    {
        long long id = 0;
        std::string name;
        std::string description;
        int maxSlots = 6;
        bool enabled = true;
    };

    struct AdminLootEntryRow
    {
        long long id = 0;
        long long lootTableId = 0;
        long long itemTemplateId = 0;
        std::string itemName;
        int minQuantity = 1;
        int maxQuantity = 1;
        int dropChanceBps = 0;
        std::string rarity;
        int priority = 0;
        bool enabled = true;
    };

    struct AdminMonsterItemRow
    {
        long long id = 0;
        std::string name;
        int itemType = 0;
        int equipSlot = 0;
        int weaponDamage = 0;
        int defense = 0;
        int requiredLevel = 1;
    };

    struct AdminJobSkillRow
    {
        long long id = 0;
        std::string code;
        std::string name;
        int classType = 0;
        std::string className;
        int skillTreeType = 0;
        std::string skillTreeName;
        int baseDamage = 0;
        float damagePercent = 1.0f;
        float cooldown = 1.0f;
        float castRange = 1.5f;
        int requiredLevel = 1;
        int skillPointsRequired = 0;
        std::string animationPath;
        std::string iconPath;
        int effectType = 0;
        float effectChance = 0.0f;
        int effectBaseDamage = 0;
        float effectDamagePercent = 0.0f;
        float effectDuration = 0.0f;
        float effectTickInterval = 1.0f;
        bool enabled = true;
    };

    struct AdminSkillDbState
    {
        bool apiBufferReady = false;
        std::array<char, 160> apiBaseUrl{};
        std::string status = "Not loaded.";
        bool statusError = false;

        std::vector<AdminJobSkillRow> skills;
        int selectedSkill = -1;
        int classFilter = -1;

        long long editSkillId = 0;
        std::array<char, 96> skillCode{};
        std::array<char, 128> skillName{};
        int skillClassType = 0;
        int skillTreeType = 0;
        int skillBaseDamage = 0;
        float skillDamagePercent = 1.0f;
        float skillCooldown = 1.0f;
        float skillCastRange = 1.5f;
        int skillRequiredLevel = 1;
        int skillPointsRequired = 0;
        std::array<char, 260> skillAnimationPath{};
        std::array<char, 260> skillIconPath{};
        int skillEffectType = 0;
        float skillEffectChance = 0.0f;
        int skillEffectBaseDamage = 0;
        float skillEffectDamagePercent = 0.0f;
        float skillEffectDuration = 0.0f;
        float skillEffectTickInterval = 1.0f;
        bool skillEnabled = true;
    };

    struct AdminMonsterAssetFile
    {
        std::string relPath;
        std::string role;
    };

    struct AdminMonsterAssetFolder
    {
        std::string name;
        std::vector<AdminMonsterAssetFile> files;
    };

    struct AdminMonsterDbState
    {
        bool apiBufferReady = false;
        std::array<char, 160> apiBaseUrl{};
        std::string status = "Not loaded.";
        bool statusError = false;

        std::vector<AdminMonsterTypeRow> types;
        std::vector<AdminMonsterSpawnRow> spawns;
        std::vector<AdminLootTableRow> lootTables;
        std::vector<AdminLootEntryRow> drops;
        std::vector<AdminMonsterItemRow> items;
        std::vector<AdminMonsterAssetFolder> assetFolders;

        int selectedType = -1;
        int selectedSpawn = -1;
        int selectedLootTable = -1;
        int selectedDrop = -1;
        int selectedItem = -1;
        int selectedAssetFolder = -1;
        int selectedAssetFile = -1;
        bool assetsScanned = false;
        bool resetDbConfirm = false;

        long long editTypeId = 0;
        std::array<char, 96> typeCode{};
        std::array<char, 128> typeName{};
        std::array<char, 160> modelDir{};
        std::array<char, 160> modelFile{};
        std::array<char, 260> texturePath{};
        float typeModelRotation[3] = { 0.0f, 0.0f, 0.0f };
        std::array<char, 160> idleAnim{};
        std::array<char, 160> runAnim{};
        std::array<char, 160> attack1Anim{};
        std::array<char, 160> attack2Anim{};
        std::array<char, 160> deathAnim{};
        float typeScale = 0.02f;
        int typeMaxHp = 100;
        int typeAttack = 10;
        int typeDefense = 0;
        int typeExp = 1000;
        float typeRespawn = 5.0f;
        bool typeEnabled = true;

        long long editSpawnId = 0;
        int spawnTypeIndex = -1;
        std::array<char, 120> spawnMap{};
        std::array<char, 120> spawnKey{};
        std::array<char, 120> spawnGroup{};
        float spawnPos[3] = { 0.0f, 0.0f, 0.0f };
        float spawnRotationY = 0.0f;
        bool spawnEnabled = true;
        bool pickSpawnPosition = false;
        float nearbyRadius = 350.0f;

        long long editLootTableId = 0;
        std::array<char, 120> lootTableName{};
        std::array<char, 220> lootTableDescription{};
        int lootTableMaxSlots = 6;
        bool lootTableEnabled = true;

        long long editDropId = 0;
        int dropLootTableIndex = -1;
        int dropItemIndex = -1;
        int dropMinQty = 1;
        int dropMaxQty = 1;
        int dropChanceBps = 100;
        std::array<char, 48> dropRarity{};
        int dropPriority = 0;
        bool dropEnabled = true;
    };

    AdminMonsterDbState g_MonsterDb;
    AdminSkillDbState g_SkillDb;
    int g_TestCharacterId = 1;
    int g_TestLevelAmount = 1;
    std::string g_TestLevelStatus = "Ready.";
    bool g_TestLevelStatusError = false;
    int g_AdminRuntimeMode = 0; // 0=Offline, 1=Online monster sync
    std::string g_AdminRuntimeStatus = "Offline mode.";
    bool g_AdminRuntimeStatusError = false;
    std::string g_AdminApiToken;

    fs::path FindAssetsPath();
    bool AdminLoginForRuntime(std::string& outToken, std::string& outError);

    struct EquipmentPreviewSlotToggle
    {
        const char* id;
        const char* label;
        bool equipped = false;
    };

    std::array<EquipmentPreviewSlotToggle, 5> g_EquipmentPreviewSlots = {{
        { "head",  "Head",  false },
        { "chest", "Chest", false },
        { "legs",  "Legs",  false },
        { "hands", "Hands", false },
        { "feet",  "Feet",  false }
    }};

    constexpr std::array<const char*, 5> kWeaponEffectLabels = {{
        "None",
        "Fire",
        "Test Flame",
        "Glacier",
        "Lightning"
    }};

    void UpdateTitle(HWND hwnd);

    int NormalizeAdminMaxFps(int fps)
    {
        for (int option : kAdminMaxFpsOptions)
        {
            if (fps == option)
                return option;
        }
        return kAdminDefaultMaxFps;
    }

    bool IsAdminPanelForeground(HWND hwnd)
    {
        HWND foreground = GetForegroundWindow();
        if (!foreground)
            return false;
        if (foreground == hwnd || IsChild(hwnd, foreground))
            return true;

        for (HWND owner = GetWindow(foreground, GW_OWNER); owner; owner = GetWindow(owner, GW_OWNER))
        {
            if (owner == hwnd)
                return true;
        }
        return false;
    }

    int ResolveAdminFrameLimit(HWND hwnd, int configuredMaxFps)
    {
        int frameLimit = NormalizeAdminMaxFps(configuredMaxFps);
        if (IsIconic(hwnd))
            return (std::min)(frameLimit, kAdminMinimizedMaxFps);
        if (!IsAdminPanelForeground(hwnd))
            return (std::min)(frameLimit, kAdminInactiveMaxFps);
        return frameLimit;
    }

    void ApplyAdminPerformanceProfile(HomecEngine& engine)
    {
        if (auto* visibilityMgr = engine.GetVisibilityManager())
        {
            auto& settings = visibilityMgr->MutableSettings();
            // Admin panelde editor akiciligini korurken yakin cevreyi dolu
            // tutan daha dar, kategori-bazli mesafeler.
            const auto& profile = g_AdminSettings.renderDistance;
            settings.BuildingDistance = profile.BuildingDistance;
            settings.TreeDistance = profile.TreeDistance;
            settings.BushDistance = profile.BushDistance;
            settings.RockDistance = profile.RockDistance;
            settings.NpcDistance = profile.NpcDistance;
            settings.CitizenDistance = profile.CitizenDistance;
            settings.PlayerDistance = profile.PlayerDistance;
            settings.SmallPropDistance = profile.SmallPropDistance;
            settings.GrassDistance = profile.GrassDistance;
            settings.FadeRange = profile.FadeRange;
            settings.PreloadExtraDistance = profile.PreloadExtraDistance;
            settings.UnloadExtraDistance = profile.UnloadExtraDistance;
        }
    }

    void ResetAdminRenderDistanceSettings()
    {
        g_AdminSettings.renderDistance = AdminRenderDistanceSettings{};
    }

    void ClampAdminRenderDistanceSettings()
    {
        auto& dist = g_AdminSettings.renderDistance;
        dist.BuildingDistance = std::clamp(dist.BuildingDistance, 50.0f, 3000.0f);
        dist.TreeDistance = std::clamp(dist.TreeDistance, 50.0f, 3000.0f);
        dist.BushDistance = std::clamp(dist.BushDistance, 25.0f, 2000.0f);
        dist.RockDistance = std::clamp(dist.RockDistance, 25.0f, 2000.0f);
        dist.NpcDistance = std::clamp(dist.NpcDistance, 25.0f, 2000.0f);
        dist.CitizenDistance = std::clamp(dist.CitizenDistance, 25.0f, 2000.0f);
        dist.PlayerDistance = std::clamp(dist.PlayerDistance, 25.0f, 2000.0f);
        dist.SmallPropDistance = std::clamp(dist.SmallPropDistance, 25.0f, 2000.0f);
        dist.GrassDistance = std::clamp(dist.GrassDistance, 10.0f, 1500.0f);
        dist.FadeRange = std::clamp(dist.FadeRange, 1.0f, 500.0f);
        dist.PreloadExtraDistance = std::clamp(dist.PreloadExtraDistance, 0.0f, 1500.0f);
        dist.UnloadExtraDistance = std::clamp(dist.UnloadExtraDistance, 0.0f, 1500.0f);
    }

    bool GetDefaultKeyEnabled(int vk)
    {
        return vk != 'H';
    }

    bool GetKeyEnabled(int vk)
    {
        auto it = g_AdminSettings.keyEnabled.find(vk);
        return it == g_AdminSettings.keyEnabled.end() ? GetDefaultKeyEnabled(vk) : it->second;
    }

    void SetKeyEnabled(int vk, bool enabled)
    {
        g_AdminSettings.keyEnabled[vk] = enabled;
    }

    void EnsureDefaultKeySettings()
    {
        for (const auto& key : kKeyToggles)
        {
            if (g_AdminSettings.keyEnabled.find(key.vk) == g_AdminSettings.keyEnabled.end())
                g_AdminSettings.keyEnabled[key.vk] = GetDefaultKeyEnabled(key.vk);
        }
    }

    fs::path FindAdminSettingsPath()
    {
        fs::path dir = fs::current_path();
        for (int i = 0; i < 8; ++i)
        {
            fs::path projectDir = dir / "Homec.AdminPanel";
            if (fs::exists(projectDir / "Homec.AdminPanel.vcxproj"))
                return projectDir / "admin_panel_settings.json";
            if (!dir.has_parent_path())
                break;
            dir = dir.parent_path();
        }
        return fs::current_path() / "admin_panel_settings.json";
    }

    void SaveAdminSettings()
    {
        if (g_AdminSettingsPath.empty())
            g_AdminSettingsPath = FindAdminSettingsPath();
        EnsureDefaultKeySettings();
        ClampAdminRenderDistanceSettings();

        nlohmann::json root;
        root["ui"] = {
            { "showHud", g_AdminSettings.showHud },
            { "showMinimap", g_AdminSettings.showMinimap },
            { "layoutHotkeys", g_AdminSettings.layoutHotkeys }
        };
        root["hotkeys"] = {
            { "enabled", g_AdminSettings.hotkeysEnabled }
        };
        root["map"] = {
            { "showPickerOnStartup", g_AdminSettings.showMapPickerOnStartup }
        };
        root["editors"] = {
            { "selectedVegScaleHotkeys", g_AdminSettings.selectedVegScaleHotkeys }
        };
        root["performance"] = {
            { "maxFps", NormalizeAdminMaxFps(g_AdminSettings.maxFps) }
        };
        root["api"] = {
            { "baseUrl", g_AdminSettings.apiBaseUrl }
        };
        root["renderDistance"] = {
            { "building", g_AdminSettings.renderDistance.BuildingDistance },
            { "tree", g_AdminSettings.renderDistance.TreeDistance },
            { "bush", g_AdminSettings.renderDistance.BushDistance },
            { "rock", g_AdminSettings.renderDistance.RockDistance },
            { "npc", g_AdminSettings.renderDistance.NpcDistance },
            { "citizen", g_AdminSettings.renderDistance.CitizenDistance },
            { "player", g_AdminSettings.renderDistance.PlayerDistance },
            { "smallProp", g_AdminSettings.renderDistance.SmallPropDistance },
            { "grass", g_AdminSettings.renderDistance.GrassDistance },
            { "fadeRange", g_AdminSettings.renderDistance.FadeRange },
            { "preloadExtra", g_AdminSettings.renderDistance.PreloadExtraDistance },
            { "unloadExtra", g_AdminSettings.renderDistance.UnloadExtraDistance }
        };
        root["keys"] = nlohmann::json::object();
        for (const auto& key : kKeyToggles)
            root["keys"][key.jsonKey] = GetKeyEnabled(key.vk);

        std::error_code ec;
        fs::create_directories(g_AdminSettingsPath.parent_path(), ec);
        std::ofstream out(g_AdminSettingsPath, std::ios::trunc);
        if (out.is_open())
            out << root.dump(2);
    }

    void LoadAdminSettings()
    {
        g_AdminSettingsPath = FindAdminSettingsPath();
        std::ifstream in(g_AdminSettingsPath);
        if (!in.is_open())
        {
            SaveAdminSettings();
            return;
        }

        try
        {
            nlohmann::json root;
            in >> root;
            const auto& ui = root.value("ui", nlohmann::json::object());
            const auto& hotkeys = root.value("hotkeys", nlohmann::json::object());
            const auto& map = root.value("map", nlohmann::json::object());
            const auto& editors = root.value("editors", nlohmann::json::object());
            const auto& performance = root.value("performance", nlohmann::json::object());
            const auto& api = root.value("api", nlohmann::json::object());
            const auto& renderDistance = root.value("renderDistance", nlohmann::json::object());
            const auto& keys = root.value("keys", nlohmann::json::object());

            g_AdminSettings.showHud = ui.value("showHud", g_AdminSettings.showHud);
            g_AdminSettings.showMinimap = ui.value("showMinimap", g_AdminSettings.showMinimap);
            g_AdminSettings.layoutHotkeys = ui.value("layoutHotkeys", g_AdminSettings.layoutHotkeys);
            g_AdminSettings.hotkeysEnabled = hotkeys.value("enabled", g_AdminSettings.hotkeysEnabled);
            g_AdminSettings.showMapPickerOnStartup = map.value("showPickerOnStartup", g_AdminSettings.showMapPickerOnStartup);
            g_AdminSettings.selectedVegScaleHotkeys = editors.value("selectedVegScaleHotkeys", g_AdminSettings.selectedVegScaleHotkeys);
            g_AdminSettings.maxFps = NormalizeAdminMaxFps(performance.value("maxFps", g_AdminSettings.maxFps));
            g_AdminSettings.apiBaseUrl = api.value("baseUrl", g_AdminSettings.apiBaseUrl);
            g_AdminSettings.renderDistance.BuildingDistance = renderDistance.value("building", g_AdminSettings.renderDistance.BuildingDistance);
            g_AdminSettings.renderDistance.TreeDistance = renderDistance.value("tree", g_AdminSettings.renderDistance.TreeDistance);
            g_AdminSettings.renderDistance.BushDistance = renderDistance.value("bush", g_AdminSettings.renderDistance.BushDistance);
            g_AdminSettings.renderDistance.RockDistance = renderDistance.value("rock", g_AdminSettings.renderDistance.RockDistance);
            g_AdminSettings.renderDistance.NpcDistance = renderDistance.value("npc", g_AdminSettings.renderDistance.NpcDistance);
            g_AdminSettings.renderDistance.CitizenDistance = renderDistance.value("citizen", g_AdminSettings.renderDistance.CitizenDistance);
            g_AdminSettings.renderDistance.PlayerDistance = renderDistance.value("player", g_AdminSettings.renderDistance.PlayerDistance);
            g_AdminSettings.renderDistance.SmallPropDistance = renderDistance.value("smallProp", g_AdminSettings.renderDistance.SmallPropDistance);
            g_AdminSettings.renderDistance.GrassDistance = renderDistance.value("grass", g_AdminSettings.renderDistance.GrassDistance);
            g_AdminSettings.renderDistance.FadeRange = renderDistance.value("fadeRange", g_AdminSettings.renderDistance.FadeRange);
            g_AdminSettings.renderDistance.PreloadExtraDistance = renderDistance.value("preloadExtra", g_AdminSettings.renderDistance.PreloadExtraDistance);
            g_AdminSettings.renderDistance.UnloadExtraDistance = renderDistance.value("unloadExtra", g_AdminSettings.renderDistance.UnloadExtraDistance);
            ClampAdminRenderDistanceSettings();
            EnsureDefaultKeySettings();
            for (const auto& key : kKeyToggles)
            {
                bool enabled = keys.value(key.jsonKey, GetKeyEnabled(key.vk));
                if (std::string(key.jsonKey) == "F3")
                    enabled = keys.value(key.jsonKey, hotkeys.value("nextMapF3", enabled));
                else if (std::string(key.jsonKey) == "F4")
                    enabled = keys.value(key.jsonKey, hotkeys.value("listMapsF4", enabled));
                else if (std::string(key.jsonKey) == "F6")
                    enabled = keys.value(key.jsonKey, hotkeys.value("splatLayersF6", enabled));
                else if (std::string(key.jsonKey) == "NumPad5" || std::string(key.jsonKey) == "NumLock")
                    enabled = keys.value(key.jsonKey, hotkeys.value("testPrivateMessage", enabled));
                SetKeyEnabled(key.vk, enabled);
            }
        }
        catch (...)
        {
            g_AdminSettings = {};
            EnsureDefaultKeySettings();
            SaveAdminSettings();
        }
    }

    void ApplyAdminSettings(HomecEngine* engine)
    {
        if (!engine)
            return;
        engine->SetGameHudEnabled(g_AdminSettings.showHud);
        engine->SetMinimapEnabled(g_AdminSettings.showMinimap);
        engine->SetGameLayoutHotkeysEnabled(g_AdminSettings.layoutHotkeys);
        engine->SetSelectedVegetationScaleHotkeysEnabled(g_AdminSettings.selectedVegScaleHotkeys);
        g_AdminSettings.maxFps = NormalizeAdminMaxFps(g_AdminSettings.maxFps);
        if (auto* renderer = engine->GetRenderer())
            renderer->SetMaxFPS(g_AdminSettings.maxFps);
        EnsureDefaultKeySettings();
        for (const auto& key : kKeyToggles)
        {
            const bool enabled = g_AdminSettings.hotkeysEnabled && GetKeyEnabled(key.vk);
            Input::SetHotkeyEnabled(key.vk, key.vk == 'G' ? false : enabled);
        }
    }

    bool IsAdminHotkeyEnabled(int vk)
    {
        return g_AdminSettings.hotkeysEnabled && GetKeyEnabled(vk);
    }

    bool IsMapHotkeyEnabled(int vk)
    {
        return IsAdminHotkeyEnabled(vk);
    }

    HWND AddSettingsLabel(HWND parent, const wchar_t* text, int x, int y, int w, int h)
    {
        return CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE,
            x, y, w, h, parent, nullptr, g_AppInstance, nullptr);
    }

    HWND AddSettingsToggle(HWND parent, int id, const wchar_t* text, int x, int y)
    {
        return CreateWindowExW(0, L"BUTTON", text,
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            x, y, kSettingsPanelWidth - 40, 24,
            parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_AppInstance, nullptr);
    }

    void SetToggleChecked(HWND panel, int id, bool checked)
    {
        HWND control = GetDlgItem(panel, id);
        if (control)
            SendMessageW(control, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
    }

    bool IsToggleChecked(HWND panel, int id)
    {
        HWND control = GetDlgItem(panel, id);
        return control && SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
    }

    void RefreshSettingsPanel(HWND panel)
    {
        SetToggleChecked(panel, IDC_UI_SHOW_HUD, g_AdminSettings.showHud);
        SetToggleChecked(panel, IDC_UI_SHOW_MINIMAP, g_AdminSettings.showMinimap);
        SetToggleChecked(panel, IDC_UI_LAYOUT_HOTKEYS, g_AdminSettings.layoutHotkeys);
        SetToggleChecked(panel, IDC_MAP_PICKER_STARTUP, g_AdminSettings.showMapPickerOnStartup);
        for (size_t i = 0; i < kKeyToggles.size(); ++i)
            SetToggleChecked(panel, IDC_KEY_TOGGLE_BASE + static_cast<int>(i), GetKeyEnabled(kKeyToggles[i].vk));
    }

    void PositionSettingsPanel(HWND parent)
    {
        if (!g_SettingsPanel || !parent)
            return;

        RECT rc{};
        GetClientRect(parent, &rc);
        POINT topLeft{ 0, 0 };
        ClientToScreen(parent, &topLeft);
        MoveWindow(
            g_SettingsPanel,
            topLeft.x,
            topLeft.y,
            kSettingsPanelWidth,
            rc.bottom - rc.top,
            TRUE);
    }

    float ComputeSettingsPanelWidth(float displayWidth)
    {
        const float minW = (std::min)(kSettingsPanelMinWidth, displayWidth);
        return std::clamp(displayWidth * kSettingsPanelWidthRatio, minW, displayWidth);
    }

    void EnsureSettingsPanelRuntimeSize(HWND parent)
    {
        RECT rc{};
        const bool hasClient = parent && GetClientRect(parent, &rc);
        const float displayWidth = hasClient ? static_cast<float>(rc.right - rc.left) : 1600.0f;
        const float displayHeight = hasClient ? static_cast<float>(rc.bottom - rc.top) : 900.0f;

        if (g_SettingsPanelRuntimeWidth <= 0.0f)
            g_SettingsPanelRuntimeWidth = ComputeSettingsPanelWidth(displayWidth);
        if (g_SettingsPanelRuntimeHeight <= 0.0f)
            g_SettingsPanelRuntimeHeight = displayHeight;

        g_SettingsPanelRuntimeWidth = std::clamp(
            g_SettingsPanelRuntimeWidth,
            (std::min)(kSettingsPanelMinWidth, displayWidth),
            displayWidth);
        g_SettingsPanelRuntimeHeight = std::clamp(
            g_SettingsPanelRuntimeHeight,
            (std::min)(kSettingsPanelMinHeight, displayHeight),
            displayHeight);
    }

    void ReadSettingsPanel(HWND panel)
    {
        g_AdminSettings.showHud = IsToggleChecked(panel, IDC_UI_SHOW_HUD);
        g_AdminSettings.showMinimap = IsToggleChecked(panel, IDC_UI_SHOW_MINIMAP);
        g_AdminSettings.layoutHotkeys = IsToggleChecked(panel, IDC_UI_LAYOUT_HOTKEYS);
        g_AdminSettings.showMapPickerOnStartup = IsToggleChecked(panel, IDC_MAP_PICKER_STARTUP);
        for (size_t i = 0; i < kKeyToggles.size(); ++i)
            SetKeyEnabled(kKeyToggles[i].vk, IsToggleChecked(panel, IDC_KEY_TOGGLE_BASE + static_cast<int>(i)));
    }

    LRESULT CALLBACK SettingsPanelProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        switch (msg)
        {
        case WM_COMMAND:
            if (LOWORD(wParam) == IDC_SETTINGS_CLOSE)
            {
                ShowWindow(hwnd, SW_HIDE);
                return 0;
            }

            if (HIWORD(wParam) == BN_CLICKED)
            {
                ReadSettingsPanel(hwnd);
                SaveAdminSettings();
                ApplyAdminSettings(g_SettingsEngine);
                UpdateTitle(g_SettingsParent);
                DbgF("[AdminPanel] Settings saved: %s", g_AdminSettingsPath.string().c_str());
                return 0;
            }
            break;

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE)
            {
                ShowWindow(hwnd, SW_HIDE);
                return 0;
            }
            break;
        }

        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    void CreateSettingsPanel(HWND parent, HINSTANCE hInstance, HomecEngine* engine)
    {
        g_AppInstance = hInstance;
        g_SettingsEngine = engine;
        g_SettingsParent = parent;
        if (g_SettingsPanel)
            return;

        WNDCLASSW wc = {};
        wc.lpfnWndProc = SettingsPanelProc;
        wc.hInstance = hInstance;
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = L"HomecAdminSettingsPanel";
        RegisterClassW(&wc);

        RECT rc{};
        GetClientRect(parent, &rc);
        POINT topLeft{ 0, 0 };
        ClientToScreen(parent, &topLeft);
        g_SettingsPanel = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT,
            wc.lpszClassName,
            L"Admin Settings",
            WS_POPUP | WS_BORDER,
            topLeft.x, topLeft.y, kSettingsPanelWidth, rc.bottom - rc.top,
            parent, nullptr, hInstance, nullptr);

        int y = 18;
        AddSettingsLabel(g_SettingsPanel, L"Admin Settings", 16, y, 220, 28);
        CreateWindowExW(0, L"BUTTON", L"X", WS_CHILD | WS_VISIBLE,
            kSettingsPanelWidth - 42, 14, 26, 26,
            g_SettingsPanel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SETTINGS_CLOSE)), hInstance, nullptr);

        y += 44;
        AddSettingsLabel(g_SettingsPanel, L"UI", 16, y, 280, 24);
        y += 28;
        AddSettingsToggle(g_SettingsPanel, IDC_UI_SHOW_HUD, L"ON  Game HUD", 18, y); y += 28;
        AddSettingsToggle(g_SettingsPanel, IDC_UI_SHOW_MINIMAP, L"ON  Minimap", 18, y); y += 28;
        AddSettingsToggle(g_SettingsPanel, IDC_UI_LAYOUT_HOTKEYS, L"ON  UI layout hotkeys", 18, y); y += 42;

        AddSettingsLabel(g_SettingsPanel, L"Keys", 16, y, 280, 24);
        y += 28;
        for (size_t i = 0; i < kKeyToggles.size(); ++i)
        {
            AddSettingsToggle(
                g_SettingsPanel,
                IDC_KEY_TOGGLE_BASE + static_cast<int>(i),
                kKeyToggles[i].label,
                18,
                y);
            y += 24;
        }
        y += 16;

        AddSettingsLabel(g_SettingsPanel, L"Map", 16, y, 280, 24);
        y += 28;
        AddSettingsToggle(g_SettingsPanel, IDC_MAP_PICKER_STARTUP, L"ON  Startup map picker", 18, y); y += 28;
        y += 14;

        std::wstring pathText = L"JSON: " + g_AdminSettingsPath.wstring();
        AddSettingsLabel(g_SettingsPanel, pathText.c_str(), 16, y, kSettingsPanelWidth - 32, 50);

        RefreshSettingsPanel(g_SettingsPanel);
        ApplyAdminSettings(engine);
        ShowWindow(g_SettingsPanel, SW_HIDE);
    }

    void ToggleSettingsPanel(HWND parent)
    {
        g_SettingsParent = parent;
        g_SettingsVisible = !g_SettingsVisible;
        if (g_SettingsVisible)
            EnsureSettingsPanelRuntimeSize(parent);
        else
        {
            g_SettingsMouseCaptured = false;
            if (GetCapture() == parent)
                ReleaseCapture();
        }
    }

    void OpenMonsterSettingsTab(HWND parent)
    {
        g_SettingsParent = parent;
        g_SettingsVisible = true;
        g_SelectMonsterSettingsTab = true;
        EnsureSettingsPanelRuntimeSize(parent);
    }

    float GetSettingsPanelWidth(HWND hwnd)
    {
        EnsureSettingsPanelRuntimeSize(hwnd);
        if (g_SettingsPanelRuntimeWidth <= 0.0f)
            return kSettingsPanelMinWidth;
        return g_SettingsPanelRuntimeWidth;
    }

    float GetSettingsPanelHeight(HWND hwnd)
    {
        EnsureSettingsPanelRuntimeSize(hwnd);
        if (g_SettingsPanelRuntimeHeight <= 0.0f)
            return kSettingsPanelMinHeight;
        return g_SettingsPanelRuntimeHeight;
    }

    bool IsClientPointInSettingsPanel(HWND hwnd, POINT pt)
    {
        if (!g_SettingsVisible || !hwnd)
            return false;

        RECT rc{};
        if (!GetClientRect(hwnd, &rc))
            return false;

        const LONG panelW = static_cast<LONG>(GetSettingsPanelWidth(hwnd));
        const LONG panelH = static_cast<LONG>((std::min)(GetSettingsPanelHeight(hwnd), static_cast<float>(rc.bottom)));
        return pt.x >= 0 && pt.x < panelW && pt.y >= 0 && pt.y < panelH;
    }

    bool IsScreenPointInSettingsPanel(HWND hwnd, POINT pt)
    {
        if (!ScreenToClient(hwnd, &pt))
            return false;
        return IsClientPointInSettingsPanel(hwnd, pt);
    }

    bool IsMouseMessage(UINT msg)
    {
        switch (msg)
        {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MBUTTONDBLCLK:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
        case WM_XBUTTONDBLCLK:
            return true;
        default:
            return false;
        }
    }

    bool IsMouseButtonDownMessage(UINT msg)
    {
        switch (msg)
        {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONDBLCLK:
            return true;
        default:
            return false;
        }
    }

    bool IsMouseButtonUpMessage(UINT msg)
    {
        switch (msg)
        {
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
        case WM_XBUTTONUP:
            return true;
        default:
            return false;
        }
    }

    bool IsMouseMessageInSettingsPanel(HWND hwnd, UINT msg, LPARAM lParam)
    {
        if (!IsMouseMessage(msg))
            return true;

        if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL)
        {
            POINTS pts = MAKEPOINTS(lParam);
            POINT pt{ pts.x, pts.y };
            return IsScreenPointInSettingsPanel(hwnd, pt);
        }

        POINTS pts = MAKEPOINTS(lParam);
        POINT pt{ pts.x, pts.y };
        return IsClientPointInSettingsPanel(hwnd, pt);
    }

    bool ShouldRouteMouseToSettings(HWND hwnd, UINT msg, LPARAM lParam)
    {
        if (!IsMouseMessage(msg))
            return true;

        if (g_SettingsMouseCaptured && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL)
            return true;

        return IsMouseMessageInSettingsPanel(hwnd, msg, lParam);
    }

    void ApplyAdminPanelImGuiStyle()
    {
        ImGui::StyleColorsDark();
        ImGuiStyle& s = ImGui::GetStyle();
        s.WindowRounding = 0.0f;
        s.ChildRounding = 6.0f;
        s.FrameRounding = 5.0f;
        s.GrabRounding = 5.0f;
        s.ScrollbarRounding = 6.0f;
        s.WindowPadding = ImVec2(14.0f, 12.0f);
        s.FramePadding = ImVec2(9.0f, 6.0f);
        s.ItemSpacing = ImVec2(8.0f, 8.0f);

        ImVec4* c = s.Colors;
        c[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.09f, 0.10f, 0.96f);
        c[ImGuiCol_ChildBg] = ImVec4(0.11f, 0.12f, 0.14f, 0.88f);
        c[ImGuiCol_FrameBg] = ImVec4(0.16f, 0.18f, 0.21f, 1.0f);
        c[ImGuiCol_FrameBgHovered] = ImVec4(0.22f, 0.25f, 0.29f, 1.0f);
        c[ImGuiCol_FrameBgActive] = ImVec4(0.12f, 0.38f, 0.35f, 1.0f);
        c[ImGuiCol_CheckMark] = ImVec4(0.23f, 0.95f, 0.72f, 1.0f);
        c[ImGuiCol_Header] = ImVec4(0.16f, 0.31f, 0.31f, 0.95f);
        c[ImGuiCol_HeaderHovered] = ImVec4(0.20f, 0.42f, 0.40f, 1.0f);
        c[ImGuiCol_HeaderActive] = ImVec4(0.22f, 0.50f, 0.47f, 1.0f);
        c[ImGuiCol_Tab] = ImVec4(0.13f, 0.15f, 0.18f, 1.0f);
        c[ImGuiCol_TabHovered] = ImVec4(0.20f, 0.42f, 0.40f, 1.0f);
        c[ImGuiCol_TabActive] = ImVec4(0.16f, 0.31f, 0.31f, 1.0f);
        c[ImGuiCol_Button] = ImVec4(0.16f, 0.18f, 0.21f, 1.0f);
        c[ImGuiCol_ButtonHovered] = ImVec4(0.22f, 0.25f, 0.29f, 1.0f);
        c[ImGuiCol_ButtonActive] = ImVec4(0.12f, 0.38f, 0.35f, 1.0f);
    }

    bool InitializeAdminImGui(HWND hwnd, HomecEngine& engine)
    {
        if (g_ImGuiReady)
            return true;

        auto* renderer = engine.GetRenderer();
        if (!renderer || !renderer->GetDevice() || !renderer->GetContext())
            return false;

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename = nullptr;

        ApplyAdminPanelImGuiStyle();

        if (!ImGui_ImplWin32_Init(hwnd))
            return false;
        if (!ImGui_ImplDX11_Init(renderer->GetDevice(), renderer->GetContext()))
            return false;

        g_ImGuiReady = true;
        return true;
    }

    void ShutdownAdminImGui()
    {
        if (!g_ImGuiReady)
            return;
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        g_ImGuiReady = false;
    }

    void DrawToggleRow(const char* id, const char* label, bool& value)
    {
        ImGui::PushID(id);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 46.0f);
        if (ImGui::Checkbox("##toggle", &value))
        {
            SaveAdminSettings();
            ApplyAdminSettings(g_SettingsEngine);
        }
        ImGui::PopID();
    }

    void DrawRenderDistanceRow(const char* label, float& value, float minValue, float maxValue)
    {
        float edited = value;
        if (ImGui::DragFloat(label, &edited, 5.0f, minValue, maxValue, "%.0f"))
        {
            value = std::clamp(edited, minValue, maxValue);
            SaveAdminSettings();
            if (g_SettingsEngine)
                ApplyAdminPerformanceProfile(*g_SettingsEngine);
        }
    }

    template <size_t N>
    void CopyToBuffer(std::array<char, N>& target, const std::string& value)
    {
        target.fill(0);
        const size_t copyLen = (std::min)(N - 1, value.size());
        if (copyLen > 0)
            std::memcpy(target.data(), value.data(), copyLen);
    }

    template <typename T>
    std::string BufferString(const T& buffer)
    {
        return std::string(buffer.data());
    }

    std::string CurrentAdminMapName()
    {
        if (g_CurrentMap >= 0 && g_CurrentMap < static_cast<int>(g_MapNames.size()))
            return g_MapNames[g_CurrentMap];
        return g_MapNames.empty() ? std::string("OakHollow") : g_MapNames.front();
    }

    std::string UrlEncode(const std::string& value)
    {
        std::string out;
        char hex[4] = {};
        for (unsigned char c : value)
        {
            if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
            {
                out.push_back(static_cast<char>(c));
            }
            else
            {
                std::snprintf(hex, sizeof(hex), "%%%02X", c);
                out += hex;
            }
        }
        return out;
    }

    void SetMonsterDbStatus(const std::string& message, bool error = false)
    {
        g_MonsterDb.status = message;
        g_MonsterDb.statusError = error;
        DbgF("[MonsterDB] %s", message.c_str());
    }

    void SetSkillDbStatus(const std::string& message, bool error = false)
    {
        g_SkillDb.status = message;
        g_SkillDb.statusError = error;
        DbgF("[SkillDB] %s", message.c_str());
    }

    const char* AdminClassName(int classType)
    {
        switch (classType)
        {
        case 0: return "Warrior";
        case 1: return "Hunter";
        case 2: return "Priest";
        case 3: return "Mage";
        default: return "Unknown";
        }
    }

    const char* AdminSkillEffectName(int effectType)
    {
        switch (effectType)
        {
        case 1: return "Bleed";
        case 2: return "Poison";
        case 3: return "Burn";
        default: return "None";
        }
    }

    const char* AdminSkillTreeName(int skillTreeType)
    {
        switch (skillTreeType)
        {
        case 0: return "Sword";
        case 1: return "Spear";
        case 2: return "Axe";
        case 3: return "Attack";
        case 4: return "Defence";
        default: return "Unknown";
        }
    }

    const char* AdminSkillClassFolder(int classType)
    {
        switch (classType)
        {
        case 0: return "warrior";
        case 1: return "hunter";
        case 2: return "priest";
        case 3: return "mage";
        default: return "warrior";
        }
    }

    std::string JsonString(const nlohmann::json& root, const char* key)
    {
        auto it = root.find(key);
        return it == root.end() || it->is_null() ? std::string() : it->get<std::string>();
    }

    enum class MonsterAssetTarget
    {
        Model,
        Idle,
        Run,
        Attack1,
        Attack2,
        Death
    };

    std::string LowerCopy(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }

    bool SelectFbxFile(const fs::path& initialDir, fs::path& outPath)
    {
        std::array<wchar_t, 4096> fileName{};
        std::wstring initialDirW = initialDir.wstring();

        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = g_SettingsParent;
        ofn.lpstrFile = fileName.data();
        ofn.nMaxFile = static_cast<DWORD>(fileName.size());
        ofn.lpstrFilter = L"FBX files (*.fbx)\0*.fbx;*.FBX\0All files (*.*)\0*.*\0";
        ofn.nFilterIndex = 1;
        ofn.lpstrInitialDir = initialDirW.empty() ? nullptr : initialDirW.c_str();
        ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

        if (!GetOpenFileNameW(&ofn))
            return false;

        outPath = fs::path(fileName.data());
        return true;
    }

    bool SelectTextureFile(const fs::path& initialDir, fs::path& outPath)
    {
        std::array<wchar_t, 4096> fileName{};
        std::wstring initialDirW = initialDir.wstring();

        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = g_SettingsParent;
        ofn.lpstrFile = fileName.data();
        ofn.nMaxFile = static_cast<DWORD>(fileName.size());
        ofn.lpstrFilter =
            L"Texture files (*.png;*.jpg;*.jpeg;*.dds;*.tga;*.bmp)\0*.png;*.PNG;*.jpg;*.JPG;*.jpeg;*.JPEG;*.dds;*.DDS;*.tga;*.TGA;*.bmp;*.BMP\0"
            L"All files (*.*)\0*.*\0";
        ofn.nFilterIndex = 1;
        ofn.lpstrInitialDir = initialDirW.empty() ? nullptr : initialDirW.c_str();
        ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

        if (!GetOpenFileNameW(&ofn))
            return false;

        outPath = fs::path(fileName.data());
        return true;
    }

    std::string GenericRelativePath(const fs::path& path, const fs::path& root)
    {
        std::error_code ec;
        fs::path rel = fs::relative(path, root, ec);
        if (ec || rel.empty())
            return path.filename().string();
        return rel.generic_string();
    }

    bool IsFbxFile(const fs::path& path)
    {
        return LowerCopy(path.extension().string()) == ".fbx";
    }

    std::string InferMonsterAssetRole(const fs::path& relPath)
    {
        const std::string stem = LowerCopy(relPath.stem().string());
        const std::string parent = LowerCopy(relPath.parent_path().generic_string());

        if (stem.find("idle") != std::string::npos)
            return "Idle";
        if (stem.find("walk") != std::string::npos || stem.find("run") != std::string::npos)
            return "Walk";
        if (stem.find("attack") != std::string::npos)
            return "Attack";
        if (stem.find("death") != std::string::npos ||
            stem.find("die") != std::string::npos ||
            stem.find("dead") != std::string::npos)
            return "Death";
        if (parent.find("mesh") != std::string::npos ||
            stem.find("t-pose") != std::string::npos ||
            stem.find("tpose") != std::string::npos ||
            stem.find("t_pose") != std::string::npos)
            return "Model";
        if (parent.find("animation") != std::string::npos)
            return "Anim";
        return "Model";
    }

    void ScanMonsterAssetsForEditor()
    {
        g_MonsterDb.assetFolders.clear();
        g_MonsterDb.selectedAssetFolder = -1;
        g_MonsterDb.selectedAssetFile = -1;

        const fs::path root = FindAssetsPath() / "Monsters";
        std::error_code ec;
        if (!fs::exists(root, ec) || !fs::is_directory(root, ec))
        {
            g_MonsterDb.assetsScanned = true;
            SetMonsterDbStatus("Monster asset root not found: " + root.string(), true);
            return;
        }

        std::vector<AdminMonsterAssetFolder> folders;
        for (const auto& dirEntry : fs::directory_iterator(root, ec))
        {
            if (ec || !dirEntry.is_directory())
                continue;

            AdminMonsterAssetFolder folder;
            folder.name = dirEntry.path().filename().string();

            std::error_code walkEc;
            for (const auto& fileEntry : fs::recursive_directory_iterator(
                     dirEntry.path(), fs::directory_options::skip_permission_denied, walkEc))
            {
                if (walkEc || !fileEntry.is_regular_file() || !IsFbxFile(fileEntry.path()))
                    continue;

                fs::path relPath = fs::path(GenericRelativePath(fileEntry.path(), dirEntry.path()));
                folder.files.push_back(AdminMonsterAssetFile{
                    relPath.generic_string(),
                    InferMonsterAssetRole(relPath)
                });
            }

            if (!folder.files.empty())
            {
                std::sort(folder.files.begin(), folder.files.end(),
                    [](const AdminMonsterAssetFile& a, const AdminMonsterAssetFile& b)
                    {
                        if (a.role != b.role)
                            return a.role < b.role;
                        return a.relPath < b.relPath;
                    });
                folders.push_back(std::move(folder));
            }
        }

        std::sort(folders.begin(), folders.end(),
            [](const AdminMonsterAssetFolder& a, const AdminMonsterAssetFolder& b)
            {
                return LowerCopy(a.name) < LowerCopy(b.name);
            });

        g_MonsterDb.assetFolders = std::move(folders);
        const std::string currentDir = BufferString(g_MonsterDb.modelDir);
        for (int i = 0; i < static_cast<int>(g_MonsterDb.assetFolders.size()); ++i)
        {
            if (g_MonsterDb.assetFolders[i].name == currentDir)
            {
                g_MonsterDb.selectedAssetFolder = i;
                break;
            }
        }
        if (g_MonsterDb.selectedAssetFolder < 0 && !g_MonsterDb.assetFolders.empty())
            g_MonsterDb.selectedAssetFolder = 0;

        g_MonsterDb.assetsScanned = true;
        SetMonsterDbStatus("Scanned " + std::to_string(g_MonsterDb.assetFolders.size()) + " monster asset folders.");
    }

    void FillMonsterAnimsFromFolder(const fs::path& folder);

    void UseMonsterAssetFolder(int folderIndex)
    {
        if (folderIndex < 0 || folderIndex >= static_cast<int>(g_MonsterDb.assetFolders.size()))
            return;

        const auto& folder = g_MonsterDb.assetFolders[folderIndex];
        CopyToBuffer(g_MonsterDb.modelDir, folder.name);
        if (BufferString(g_MonsterDb.typeCode).empty())
            CopyToBuffer(g_MonsterDb.typeCode, LowerCopy(folder.name));
        if (BufferString(g_MonsterDb.typeName).empty())
            CopyToBuffer(g_MonsterDb.typeName, folder.name);

        FillMonsterAnimsFromFolder(FindAssetsPath() / "Monsters" / folder.name);
        SetMonsterDbStatus("Monster directory selected: " + folder.name + ". Choose the mesh/model file next.");
    }

    void ApplyMonsterAssetFile(const AdminMonsterAssetFolder& folder, const AdminMonsterAssetFile& file, MonsterAssetTarget target)
    {
        if (target == MonsterAssetTarget::Model)
        {
            CopyToBuffer(g_MonsterDb.modelDir, folder.name);
            CopyToBuffer(g_MonsterDb.modelFile, file.relPath);
            CopyToBuffer(g_MonsterDb.idleAnim, "");
            CopyToBuffer(g_MonsterDb.runAnim, "");
            CopyToBuffer(g_MonsterDb.attack1Anim, "");
            CopyToBuffer(g_MonsterDb.attack2Anim, "");
            CopyToBuffer(g_MonsterDb.deathAnim, "");
            FillMonsterAnimsFromFolder(FindAssetsPath() / "Monsters" / folder.name);

            if (BufferString(g_MonsterDb.typeCode).empty())
                CopyToBuffer(g_MonsterDb.typeCode, LowerCopy(folder.name));
            if (BufferString(g_MonsterDb.typeName).empty())
                CopyToBuffer(g_MonsterDb.typeName, folder.name);

            SetMonsterDbStatus("Model selected: " + folder.name + "/" + file.relPath);
            return;
        }

        const std::string currentDir = BufferString(g_MonsterDb.modelDir);
        if (currentDir.empty())
            CopyToBuffer(g_MonsterDb.modelDir, folder.name);

        switch (target)
        {
        case MonsterAssetTarget::Idle:
            CopyToBuffer(g_MonsterDb.idleAnim, file.relPath);
            SetMonsterDbStatus("Idle animation selected: " + file.relPath);
            break;
        case MonsterAssetTarget::Run:
            CopyToBuffer(g_MonsterDb.runAnim, file.relPath);
            SetMonsterDbStatus("Walk animation selected: " + file.relPath);
            break;
        case MonsterAssetTarget::Attack1:
            CopyToBuffer(g_MonsterDb.attack1Anim, file.relPath);
            SetMonsterDbStatus("Attack 1 animation selected: " + file.relPath);
            break;
        case MonsterAssetTarget::Attack2:
            CopyToBuffer(g_MonsterDb.attack2Anim, file.relPath);
            SetMonsterDbStatus("Attack 2 animation selected: " + file.relPath);
            break;
        case MonsterAssetTarget::Death:
            CopyToBuffer(g_MonsterDb.deathAnim, file.relPath);
            SetMonsterDbStatus("Death animation selected: " + file.relPath);
            break;
        case MonsterAssetTarget::Model:
            break;
        }
    }

    bool TryGetMonsterAssetParts(const fs::path& selected, std::string& outMonsterDir, std::string& outAssetRelPath)
    {
        std::error_code ec;
        const fs::path monstersRoot = fs::weakly_canonical(FindAssetsPath() / "Monsters", ec);
        if (ec || monstersRoot.empty())
            return false;

        const fs::path selectedPath = fs::weakly_canonical(selected, ec);
        if (ec || selectedPath.empty())
            return false;

        fs::path rel = fs::relative(selectedPath, monstersRoot, ec);
        if (ec || rel.empty())
            return false;

        auto it = rel.begin();
        if (it == rel.end())
            return false;

        outMonsterDir = it->string();
        if (outMonsterDir.empty() || outMonsterDir == "." || outMonsterDir == "..")
            return false;

        fs::path assetRel;
        ++it;
        for (; it != rel.end(); ++it)
            assetRel /= *it;

        if (assetRel.empty())
            return false;

        outAssetRelPath = assetRel.generic_string();
        return true;
    }

    void FillMonsterAnimsFromFolder(const fs::path& folder)
    {
        std::error_code ec;
        if (!fs::exists(folder, ec) || !fs::is_directory(folder, ec))
            return;

        std::string idleFile;
        std::string runFile;
        std::string walkFile;
        std::string attack1File;
        std::string attack2File;
        std::string attackFallback;
        std::string deathFile;
        std::string tposeFile;

        for (const auto& entry : fs::recursive_directory_iterator(folder, ec))
        {
            if (ec || !entry.is_regular_file())
                continue;

            std::string ext = LowerCopy(entry.path().extension().string());
            if (ext != ".fbx")
                continue;

            const std::string file = GenericRelativePath(entry.path(), folder);
            const std::string stem = LowerCopy(entry.path().stem().string());

            if (stem.find("idle") != std::string::npos)
            {
                if (idleFile.empty()) idleFile = file;
                continue;
            }
            if (stem.find("run") != std::string::npos)
            {
                if (runFile.empty()) runFile = file;
                continue;
            }
            if (stem.find("walk") != std::string::npos)
            {
                if (walkFile.empty()) walkFile = file;
                continue;
            }
            if (stem.find("attack") != std::string::npos)
            {
                const bool isAttack1 =
                    stem.find("attack1") != std::string::npos ||
                    stem.find("attack_1") != std::string::npos ||
                    stem.find("attack-1") != std::string::npos;
                const bool isAttack2 =
                    stem.find("attack2") != std::string::npos ||
                    stem.find("attack_2") != std::string::npos ||
                    stem.find("attack-2") != std::string::npos;
                if (isAttack1 && attack1File.empty()) attack1File = file;
                else if (isAttack2 && attack2File.empty()) attack2File = file;
                else if (attackFallback.empty()) attackFallback = file;
                continue;
            }
            if (stem.find("death") != std::string::npos ||
                stem.find("die") != std::string::npos ||
                stem.find("dead") != std::string::npos)
            {
                if (deathFile.empty()) deathFile = file;
                continue;
            }
            if (stem.find("t-pose") != std::string::npos ||
                stem.find("tpose") != std::string::npos ||
                stem.find("t_pose") != std::string::npos)
            {
                if (tposeFile.empty()) tposeFile = file;
            }
        }

        if (idleFile.empty()) idleFile = tposeFile;
        if (runFile.empty()) runFile = walkFile;
        if (attack1File.empty()) attack1File = attackFallback;

        if (!idleFile.empty()) CopyToBuffer(g_MonsterDb.idleAnim, idleFile);
        if (!runFile.empty()) CopyToBuffer(g_MonsterDb.runAnim, runFile);
        if (!attack1File.empty()) CopyToBuffer(g_MonsterDb.attack1Anim, attack1File);
        if (!attack2File.empty()) CopyToBuffer(g_MonsterDb.attack2Anim, attack2File);
        if (!deathFile.empty()) CopyToBuffer(g_MonsterDb.deathAnim, deathFile);
    }

    void ApplyMonsterModelPath(const fs::path& selected)
    {
        std::string monsterDir;
        std::string assetRelPath;
        if (!TryGetMonsterAssetParts(selected, monsterDir, assetRelPath))
            return;

        CopyToBuffer(g_MonsterDb.modelDir, monsterDir);
        CopyToBuffer(g_MonsterDb.modelFile, assetRelPath);
        CopyToBuffer(g_MonsterDb.idleAnim, "");
        CopyToBuffer(g_MonsterDb.runAnim, "");
        CopyToBuffer(g_MonsterDb.attack1Anim, "");
        CopyToBuffer(g_MonsterDb.attack2Anim, "");
        CopyToBuffer(g_MonsterDb.deathAnim, "");
        FillMonsterAnimsFromFolder(FindAssetsPath() / "Monsters" / monsterDir);

        if (BufferString(g_MonsterDb.typeCode).empty())
            CopyToBuffer(g_MonsterDb.typeCode, LowerCopy(monsterDir));
        if (BufferString(g_MonsterDb.typeName).empty())
            CopyToBuffer(g_MonsterDb.typeName, monsterDir);

        SetMonsterDbStatus("Model selected: " + monsterDir + "/" + assetRelPath + ". Animations parsed.");
    }

    std::string MonsterAssetPathForCurrentDir(const fs::path& selected)
    {
        std::string selectedDir;
        std::string assetRelPath;
        if (TryGetMonsterAssetParts(selected, selectedDir, assetRelPath))
        {
            std::string currentDir = BufferString(g_MonsterDb.modelDir);
            if (currentDir.empty())
            {
                CopyToBuffer(g_MonsterDb.modelDir, selectedDir);
                currentDir = selectedDir;
            }
            if (selectedDir == currentDir)
                return assetRelPath;
        }
        return selected.filename().string();
    }

    std::string TexturePathForDb(const fs::path& selected)
    {
        std::error_code ec;
        const fs::path assetsRoot = fs::weakly_canonical(FindAssetsPath(), ec);
        if (!ec && !assetsRoot.empty())
        {
            const fs::path selectedPath = fs::weakly_canonical(selected, ec);
            if (!ec && !selectedPath.empty())
            {
                fs::path rel = fs::relative(selectedPath, assetsRoot, ec);
                if (!ec && !rel.empty())
                {
                    const std::string relText = rel.generic_string();
                    if (!relText.empty() && relText.rfind("..", 0) != 0)
                        return relText;
                }
            }
        }

        return selected.generic_string();
    }

    fs::path MonsterTextureInitialDir()
    {
        fs::path initialDir = FindAssetsPath();
        const std::string modelDir = BufferString(g_MonsterDb.modelDir);
        if (!modelDir.empty())
        {
            fs::path monsterDir = initialDir / "Monsters" / modelDir;
            std::error_code ec;
            if (fs::exists(monsterDir, ec) && fs::is_directory(monsterDir, ec))
                return monsterDir;
        }

        fs::path texturesDir = initialDir / "Textures";
        std::error_code ec;
        if (fs::exists(texturesDir, ec) && fs::is_directory(texturesDir, ec))
            return texturesDir;
        return initialDir;
    }

    void ChooseMonsterTexture()
    {
        fs::path selected;
        if (!SelectTextureFile(MonsterTextureInitialDir(), selected))
            return;

        const std::string texturePath = TexturePathForDb(selected);
        CopyToBuffer(g_MonsterDb.texturePath, texturePath);
        SetMonsterDbStatus("Texture selected: " + texturePath);
    }

    fs::path SkillAnimationInitialDir()
    {
        fs::path initialDir = FindAssetsPath() / "skills" / AdminSkillClassFolder(g_SkillDb.skillClassType);
        std::error_code ec;
        if (fs::exists(initialDir, ec) && fs::is_directory(initialDir, ec))
            return initialDir;

        initialDir = FindAssetsPath() / "skills";
        if (fs::exists(initialDir, ec) && fs::is_directory(initialDir, ec))
            return initialDir;

        return FindAssetsPath();
    }

    fs::path SkillIconInitialDir()
    {
        fs::path initialDir = FindAssetsPath() / "skills" / "icons";
        std::error_code ec;
        if (fs::exists(initialDir, ec) && fs::is_directory(initialDir, ec))
            return initialDir;

        initialDir = FindAssetsPath() / "skills";
        if (fs::exists(initialDir, ec) && fs::is_directory(initialDir, ec))
            return initialDir;

        return FindAssetsPath();
    }

    void ChooseSkillAnimation()
    {
        fs::path selected;
        if (!SelectFbxFile(SkillAnimationInitialDir(), selected))
            return;

        const std::string animationPath = TexturePathForDb(selected);
        CopyToBuffer(g_SkillDb.skillAnimationPath, animationPath);
        SetSkillDbStatus("Animation selected: " + animationPath);
    }

    void ChooseSkillIcon()
    {
        fs::path selected;
        if (!SelectTextureFile(SkillIconInitialDir(), selected))
            return;

        const std::string iconPath = TexturePathForDb(selected);
        CopyToBuffer(g_SkillDb.skillIconPath, iconPath);
        SetSkillDbStatus("Icon selected: " + iconPath);
    }

    void ChooseMonsterAsset(MonsterAssetTarget target)
    {
        fs::path initialDir = FindAssetsPath() / "Monsters";
        const std::string modelDir = BufferString(g_MonsterDb.modelDir);
        if (!modelDir.empty())
        {
            fs::path candidate = initialDir / modelDir;
            std::error_code ec;
            if (fs::exists(candidate, ec) && fs::is_directory(candidate, ec))
                initialDir = candidate;
        }

        fs::path selected;
        if (!SelectFbxFile(initialDir, selected))
            return;

        const std::string file = MonsterAssetPathForCurrentDir(selected);
        switch (target)
        {
        case MonsterAssetTarget::Model:
            ApplyMonsterModelPath(selected);
            break;
        case MonsterAssetTarget::Idle:
            CopyToBuffer(g_MonsterDb.idleAnim, file);
            SetMonsterDbStatus("Idle animation selected.");
            break;
        case MonsterAssetTarget::Run:
            CopyToBuffer(g_MonsterDb.runAnim, file);
            SetMonsterDbStatus("Walk animation selected.");
            break;
        case MonsterAssetTarget::Attack1:
            CopyToBuffer(g_MonsterDb.attack1Anim, file);
            SetMonsterDbStatus("Attack 1 animation selected.");
            break;
        case MonsterAssetTarget::Attack2:
            CopyToBuffer(g_MonsterDb.attack2Anim, file);
            SetMonsterDbStatus("Attack 2 animation selected.");
            break;
        case MonsterAssetTarget::Death:
            CopyToBuffer(g_MonsterDb.deathAnim, file);
            SetMonsterDbStatus("Death animation selected.");
            break;
        }
    }

    template <size_t N>
    void DrawAssetPickerRow(const char* label, std::array<char, N>& buffer, MonsterAssetTarget target, const char* buttonLabel)
    {
        ImGui::InputText(label, buffer.data(), buffer.size(), ImGuiInputTextFlags_ReadOnly);
        ImGui::SameLine();
        if (ImGui::SmallButton(buttonLabel))
            ChooseMonsterAsset(target);
    }

    void DrawTexturePathRow()
    {
        ImGui::InputText("Texture path", g_MonsterDb.texturePath.data(), g_MonsterDb.texturePath.size());
        ImGui::SameLine();
        if (ImGui::SmallButton("Choose##Texture"))
            ChooseMonsterTexture();
    }

    void DrawSkillAnimationPathRow()
    {
        ImGui::InputText("Animation path", g_SkillDb.skillAnimationPath.data(), g_SkillDb.skillAnimationPath.size());
        ImGui::SameLine();
        if (ImGui::SmallButton("Choose##SkillAnim"))
            ChooseSkillAnimation();
    }

    void DrawSkillIconPathRow()
    {
        ImGui::InputText("Icon path", g_SkillDb.skillIconPath.data(), g_SkillDb.skillIconPath.size());
        ImGui::SameLine();
        if (ImGui::SmallButton("Choose##SkillIcon"))
            ChooseSkillIcon();
    }

    void DrawMonsterAssetBrowser()
    {
        if (!g_MonsterDb.assetsScanned)
            ScanMonsterAssetsForEditor();

        ImGui::TextDisabled("Asset root: %s", (FindAssetsPath() / "Monsters").string().c_str());
        if (ImGui::Button("Rescan asset folders"))
            ScanMonsterAssetsForEditor();
        ImGui::SameLine();
        if (ImGui::Button("Use selected directory"))
            UseMonsterAssetFolder(g_MonsterDb.selectedAssetFolder);

        const float browserHeight = 260.0f;
        if (ImGui::BeginTable("MonsterAssetBrowser", 3,
            ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("Directories", ImGuiTableColumnFlags_WidthStretch, 0.9f);
            ImGui::TableSetupColumn("FBX files", ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableSetupColumn("Assign", ImGuiTableColumnFlags_WidthStretch, 1.1f);
            ImGui::TableHeadersRow();

            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::BeginChild("MonsterAssetFolders", ImVec2(0, browserHeight), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
            for (int i = 0; i < static_cast<int>(g_MonsterDb.assetFolders.size()); ++i)
            {
                const auto& folder = g_MonsterDb.assetFolders[i];
                std::string label = folder.name + " (" + std::to_string(folder.files.size()) + ")";
                if (ImGui::Selectable(label.c_str(), g_MonsterDb.selectedAssetFolder == i))
                {
                    g_MonsterDb.selectedAssetFolder = i;
                    g_MonsterDb.selectedAssetFile = -1;
                }
            }
            ImGui::EndChild();

            ImGui::TableSetColumnIndex(1);
            ImGui::BeginChild("MonsterAssetFiles", ImVec2(0, browserHeight), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
            const bool hasFolder =
                g_MonsterDb.selectedAssetFolder >= 0 &&
                g_MonsterDb.selectedAssetFolder < static_cast<int>(g_MonsterDb.assetFolders.size());
            if (hasFolder)
            {
                const auto& folder = g_MonsterDb.assetFolders[g_MonsterDb.selectedAssetFolder];
                for (int i = 0; i < static_cast<int>(folder.files.size()); ++i)
                {
                    const auto& file = folder.files[i];
                    std::string label = "[" + file.role + "] " + file.relPath;
                    if (ImGui::Selectable(label.c_str(), g_MonsterDb.selectedAssetFile == i))
                        g_MonsterDb.selectedAssetFile = i;
                }
            }
            else
            {
                ImGui::TextDisabled("No monster folder found.");
            }
            ImGui::EndChild();

            ImGui::TableSetColumnIndex(2);
            ImGui::BeginChild("MonsterAssetAssign", ImVec2(0, browserHeight), true);
            if (hasFolder &&
                g_MonsterDb.selectedAssetFile >= 0 &&
                g_MonsterDb.selectedAssetFile < static_cast<int>(g_MonsterDb.assetFolders[g_MonsterDb.selectedAssetFolder].files.size()))
            {
                const auto& folder = g_MonsterDb.assetFolders[g_MonsterDb.selectedAssetFolder];
                const auto& file = folder.files[g_MonsterDb.selectedAssetFile];
                ImGui::TextWrapped("%s", file.relPath.c_str());
                ImGui::TextDisabled("Detected role: %s", file.role.c_str());
                ImGui::Separator();
                if (ImGui::Button("Use as model", ImVec2(-1, 0)))
                    ApplyMonsterAssetFile(folder, file, MonsterAssetTarget::Model);
                if (ImGui::Button("Use as idle", ImVec2(-1, 0)))
                    ApplyMonsterAssetFile(folder, file, MonsterAssetTarget::Idle);
                if (ImGui::Button("Use as walk", ImVec2(-1, 0)))
                    ApplyMonsterAssetFile(folder, file, MonsterAssetTarget::Run);
                if (ImGui::Button("Use as attack 1", ImVec2(-1, 0)))
                    ApplyMonsterAssetFile(folder, file, MonsterAssetTarget::Attack1);
                if (ImGui::Button("Use as attack 2", ImVec2(-1, 0)))
                    ApplyMonsterAssetFile(folder, file, MonsterAssetTarget::Attack2);
                if (ImGui::Button("Use as death", ImVec2(-1, 0)))
                    ApplyMonsterAssetFile(folder, file, MonsterAssetTarget::Death);
            }
            else
            {
                ImGui::TextDisabled("Select a directory and FBX file.");
            }
            ImGui::Separator();
            ImGui::TextDisabled("Current");
            ImGui::TextWrapped("Dir: %s", BufferString(g_MonsterDb.modelDir).c_str());
            ImGui::TextWrapped("Model: %s", BufferString(g_MonsterDb.modelFile).c_str());
            ImGui::TextWrapped("Idle: %s", BufferString(g_MonsterDb.idleAnim).c_str());
            ImGui::TextWrapped("Walk: %s", BufferString(g_MonsterDb.runAnim).c_str());
            ImGui::EndChild();

            ImGui::EndTable();
        }
    }

    bool TryGetMonsterReferencePosition(DirectX::XMFLOAT3& outPos)
    {
        if (g_SettingsEngine && g_SettingsEngine->TryGetViewReferencePosition(outPos))
            return true;
        outPos = { g_MonsterDb.spawnPos[0], g_MonsterDb.spawnPos[1], g_MonsterDb.spawnPos[2] };
        return true;
    }

    struct NearbySpawnRow
    {
        int index = -1;
        float distance = 0.0f;
        bool hasDistance = false;
    };

    std::vector<NearbySpawnRow> BuildNearbySpawnRows()
    {
        std::vector<NearbySpawnRow> rows;
        DirectX::XMFLOAT3 ref{};
        const bool hasRef = TryGetMonsterReferencePosition(ref);
        const std::string currentMap = CurrentAdminMapName();
        const float radius = (std::max)(0.0f, g_MonsterDb.nearbyRadius);

        for (int i = 0; i < static_cast<int>(g_MonsterDb.spawns.size()); ++i)
        {
            const auto& row = g_MonsterDb.spawns[i];
            if (!currentMap.empty() && row.mapName != currentMap)
                continue;

            NearbySpawnRow item;
            item.index = i;
            item.hasDistance = hasRef;
            if (hasRef)
            {
                const float dx = static_cast<float>(row.posX) - ref.x;
                const float dy = static_cast<float>(row.posY) - ref.y;
                const float dz = static_cast<float>(row.posZ) - ref.z;
                item.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (radius > 0.0f && item.distance > radius)
                    continue;
            }
            rows.push_back(item);
        }

        std::sort(rows.begin(), rows.end(), [](const NearbySpawnRow& a, const NearbySpawnRow& b)
        {
            if (a.hasDistance != b.hasDistance) return a.hasDistance;
            if (a.hasDistance && b.hasDistance) return a.distance < b.distance;
            return a.index < b.index;
        });
        return rows;
    }

    HttpResponse MakeAdminAuthFailureResponse(const std::string& error)
    {
        HttpResponse response;
        response.StatusCode = 401;
        response.Success = false;
        response.Body = error;
        return response;
    }

    bool EnsureAdminApiToken(std::string& outToken, std::string& outError)
    {
        if (!g_AdminApiToken.empty())
        {
            outToken = g_AdminApiToken;
            return true;
        }

        if (!AdminLoginForRuntime(g_AdminApiToken, outError))
            return false;

        outToken = g_AdminApiToken;
        return true;
    }

    HttpResponse MonsterDbGet(const std::string& path)
    {
        std::string token;
        std::string error;
        if (!EnsureAdminApiToken(token, error))
            return MakeAdminAuthFailureResponse(error);

        HttpClient client;
        client.SetBaseUrl(g_AdminSettings.apiBaseUrl);
        auto response = client.Get(path, token);
        if (response.StatusCode == 401 || response.StatusCode == 403)
            g_AdminApiToken.clear();
        return response;
    }

    HttpResponse MonsterDbPost(const std::string& path, const nlohmann::json& body)
    {
        std::string token;
        std::string error;
        if (!EnsureAdminApiToken(token, error))
            return MakeAdminAuthFailureResponse(error);

        HttpClient client;
        client.SetBaseUrl(g_AdminSettings.apiBaseUrl);
        auto response = client.Post(path, body.dump(), token);
        if (response.StatusCode == 401 || response.StatusCode == 403)
            g_AdminApiToken.clear();
        return response;
    }

    HttpResponse SkillDbGet(const std::string& path)
    {
        std::string token;
        std::string error;
        if (!EnsureAdminApiToken(token, error))
            return MakeAdminAuthFailureResponse(error);

        HttpClient client;
        client.SetBaseUrl(g_AdminSettings.apiBaseUrl);
        auto response = client.Get(path, token);
        if (response.StatusCode == 401 || response.StatusCode == 403)
            g_AdminApiToken.clear();
        return response;
    }

    HttpResponse SkillDbPost(const std::string& path, const nlohmann::json& body)
    {
        std::string token;
        std::string error;
        if (!EnsureAdminApiToken(token, error))
            return MakeAdminAuthFailureResponse(error);

        HttpClient client;
        client.SetBaseUrl(g_AdminSettings.apiBaseUrl);
        auto response = client.Post(path, body.dump(), token);
        if (response.StatusCode == 401 || response.StatusCode == 403)
            g_AdminApiToken.clear();
        return response;
    }

    HttpResponse AdminDebugPost(const std::string& path, const nlohmann::json& body)
    {
        std::string token;
        std::string error;
        if (!EnsureAdminApiToken(token, error))
            return MakeAdminAuthFailureResponse(error);

        HttpClient client;
        client.SetBaseUrl(g_AdminSettings.apiBaseUrl);
        auto response = client.Post(path, body.dump(), token);
        if (response.StatusCode == 401 || response.StatusCode == 403)
            g_AdminApiToken.clear();
        return response;
    }

    void SetAdminRuntimeStatus(const std::string& message, bool error = false)
    {
        g_AdminRuntimeStatus = message;
        g_AdminRuntimeStatusError = error;
        DbgF("[AdminPanel] Runtime mode: %s", message.c_str());
    }

    std::string ApiHostFromBaseUrl(const std::string& baseUrl)
    {
        std::string work = baseUrl;
        if (work.rfind("http://", 0) == 0)
            work = work.substr(7);
        else if (work.rfind("https://", 0) == 0)
            work = work.substr(8);

        const size_t slash = work.find('/');
        if (slash != std::string::npos)
            work = work.substr(0, slash);

        if (!work.empty() && work.front() == '[')
        {
            const size_t end = work.find(']');
            if (end != std::string::npos)
                return work.substr(1, end - 1);
        }

        const size_t colon = work.find(':');
        if (colon != std::string::npos)
            work = work.substr(0, colon);

        return work.empty() ? "127.0.0.1" : work;
    }

    std::string EnvString(const char* name, const std::string& fallback)
    {
        char* value = nullptr;
        size_t len = 0;
        if (_dupenv_s(&value, &len, name) != 0 || value == nullptr)
            return fallback;

        std::string result(value);
        free(value);
        return result.empty() ? fallback : result;
    }

    bool AdminLoginForRuntime(std::string& outToken, std::string& outError)
    {
        HttpClient client;
        client.SetBaseUrl(g_AdminSettings.apiBaseUrl);
        const std::string username = EnvString("HOMEC_ADMIN_USERNAME", "admin");
        const std::string password = EnvString("HOMEC_ADMIN_PASSWORD", "admin123");

        auto response = client.Post("/api/auth/login", nlohmann::json{
            { "username", username },
            { "password", password }
        }.dump());

        if (!response.Success)
        {
            outError = "Login HTTP " + std::to_string(response.StatusCode) + ": " + response.Body;
            return false;
        }

        try
        {
            auto body = nlohmann::json::parse(response.Body);
            if (!body.value("success", false))
            {
                outError = body.value("error", "Admin login failed.");
                return false;
            }

            outToken = body.value("token", std::string{});
            if (outToken.empty())
            {
                outError = "Admin login returned an empty token.";
                return false;
            }
            return true;
        }
        catch (const std::exception& ex)
        {
            outError = std::string("Login response parse failed: ") + ex.what();
            return false;
        }
    }

    bool ResolveRuntimeGameEndpoint(const std::string& token, std::string& outHost, uint16_t& outPort, std::string& outError)
    {
        outHost = ApiHostFromBaseUrl(g_AdminSettings.apiBaseUrl);
        outPort = 7777;

        HttpClient client;
        client.SetBaseUrl(g_AdminSettings.apiBaseUrl);

        auto serversResponse = client.Get("/api/servers", token);
        if (!serversResponse.Success)
        {
            outError = "Server list HTTP " + std::to_string(serversResponse.StatusCode) +
                "; falling back to " + outHost + ":7777.";
            return true;
        }

        try
        {
            auto serversBody = nlohmann::json::parse(serversResponse.Body);
            if (!serversBody.value("success", false) ||
                !serversBody.contains("servers") ||
                !serversBody["servers"].is_array() ||
                serversBody["servers"].empty())
            {
                outError = "No server rows; falling back to " + outHost + ":7777.";
                return true;
            }

            const auto& server = serversBody["servers"][0];
            const int serverId = server.value("id", 1);
            std::string serverHost = server.value("ipAddress", outHost);
            int serverPort = server.value("port", static_cast<int>(outPort));
            if (serverHost.empty() || serverHost == "0.0.0.0")
                serverHost = outHost;
            if ((serverHost == "127.0.0.1" || serverHost == "localhost") && outHost != "127.0.0.1" && outHost != "localhost")
                serverHost = outHost;
            if (serverPort <= 0 || serverPort > 65535)
                serverPort = 7777;
            outHost = serverHost;
            outPort = static_cast<uint16_t>(serverPort);

            auto channelsResponse = client.Get("/api/servers/" + std::to_string(serverId) + "/channels", token);
            if (!channelsResponse.Success)
            {
                outError = "Channel list HTTP " + std::to_string(channelsResponse.StatusCode) +
                    "; using " + outHost + ":" + std::to_string(outPort) + ".";
                return true;
            }

            auto channelsBody = nlohmann::json::parse(channelsResponse.Body);
            if (channelsBody.value("success", false) &&
                channelsBody.contains("channels") &&
                channelsBody["channels"].is_array() &&
                !channelsBody["channels"].empty())
            {
                const auto& channel = channelsBody["channels"][0];
                std::string host = channel.value("ipAddress", outHost);
                int port = channel.value("port", static_cast<int>(outPort));
                if (host.empty() || host == "0.0.0.0")
                    host = outHost;
                if ((host == "127.0.0.1" || host == "localhost") && outHost != "127.0.0.1" && outHost != "localhost")
                    host = outHost;
                if (port <= 0 || port > 65535)
                    port = 7777;

                outHost = host;
                outPort = static_cast<uint16_t>(port);
                outError.clear();
                return true;
            }

            outError = "No channel rows; using " + outHost + ":" + std::to_string(outPort) + ".";
            return true;
        }
        catch (const std::exception& ex)
        {
            outError = std::string("Endpoint parse failed: ") + ex.what() +
                "; falling back to " + outHost + ":7777.";
            return true;
        }
    }

    void ApplyAdminRuntimeMode(int mode)
    {
        g_AdminRuntimeMode = mode;

        if (!g_SettingsEngine)
        {
            SetAdminRuntimeStatus("Engine is not ready.", true);
            g_AdminRuntimeMode = 0;
            return;
        }

        if (mode == 0)
        {
            g_SettingsEngine->DisconnectAdminMonsterSync(true);
            SetAdminRuntimeStatus("Offline mode. Local map monsters are used.");
            return;
        }

        SetAdminRuntimeStatus("Connecting to game server...");

        std::string token;
        std::string error;
        if (!AdminLoginForRuntime(token, error))
        {
            g_AdminRuntimeMode = 0;
            SetAdminRuntimeStatus(error, true);
            return;
        }

        std::string host;
        uint16_t port = 7777;
        std::string endpointWarning;
        ResolveRuntimeGameEndpoint(token, host, port, endpointWarning);

        std::string connectMessage;
        if (!g_SettingsEngine->ConnectAdminMonsterSync(token, host, port, connectMessage))
        {
            g_AdminRuntimeMode = 0;
            SetAdminRuntimeStatus(connectMessage, true);
            return;
        }

        std::string message = connectMessage + " Waiting for DB monsters.";
        if (!endpointWarning.empty())
            message += " " + endpointWarning;
        SetAdminRuntimeStatus(message);
    }

    void RunLevelUpTest()
    {
        if (g_TestCharacterId <= 0)
        {
            g_TestLevelStatus = "Character ID must be positive.";
            g_TestLevelStatusError = true;
            return;
        }

        g_TestLevelAmount = std::clamp(g_TestLevelAmount, 1, 10);
        const std::string path = "/api/admin/debug/characters/" +
            std::to_string(g_TestCharacterId) +
            "/level-up?levels=" +
            std::to_string(g_TestLevelAmount);

        auto response = AdminDebugPost(path, nlohmann::json::object());
        if (!response.Success)
        {
            g_TestLevelStatus = "HTTP " + std::to_string(response.StatusCode) + ": " + response.Body;
            g_TestLevelStatusError = true;
            return;
        }

        try
        {
            auto body = nlohmann::json::parse(response.Body);
            if (!body.value("success", false))
            {
                g_TestLevelStatus = body.value("message", "Level-up failed.");
                g_TestLevelStatusError = true;
                return;
            }

            const std::string nickname = body.value("nickname", std::string("Character"));
            const int oldLevel = body.value("oldLevel", 0);
            const int newLevel = body.value("newLevel", oldLevel);
            const int gained = body.value("levelsGained", 0);
            const int skillPoints = body.value("skillPoints", 0);
            const int statPoints = body.value("statPoints", 0);

            g_TestLevelStatus =
                nickname + ": Lv " + std::to_string(oldLevel) +
                " -> " + std::to_string(newLevel) +
                " (+" + std::to_string(gained) + "), skill_points=" +
                std::to_string(skillPoints) + ", stat_points=" +
                std::to_string(statPoints);
            g_TestLevelStatusError = false;
        }
        catch (const std::exception& ex)
        {
            g_TestLevelStatus = std::string("Invalid API response: ") + ex.what();
            g_TestLevelStatusError = true;
        }
    }

    void RunOfflineLevelUpTest()
    {
        if (!g_SettingsEngine)
        {
            g_TestLevelStatus = "Engine is not ready.";
            g_TestLevelStatusError = true;
            return;
        }

        g_TestLevelAmount = std::clamp(g_TestLevelAmount, 1, 10);
        std::wstring message;
        const bool ok = g_SettingsEngine->ApplyOfflineLevelUpTest(g_TestLevelAmount, message);
        g_TestLevelStatus = WideToUtf8(message);
        g_TestLevelStatusError = !ok;
    }

    AdminMonsterTypeRow ParseMonsterType(const nlohmann::json& item)
    {
        AdminMonsterTypeRow row;
        row.id = item.value("id", 0LL);
        auto jsonString = [](const nlohmann::json& root, const char* key)
        {
            auto it = root.find(key);
            return it == root.end() || it->is_null() ? std::string() : it->get<std::string>();
        };
        row.code = jsonString(item, "code");
        row.displayName = jsonString(item, "displayName");
        row.modelDir = jsonString(item, "modelDir");
        row.modelFile = jsonString(item, "modelFile");
        row.texturePath = jsonString(item, "texturePath");
        row.modelRotation[0] = item.value("modelRotationX", 0.0f);
        row.modelRotation[1] = item.value("modelRotationY", 0.0f);
        row.modelRotation[2] = item.value("modelRotationZ", 0.0f);
        row.idleAnim = jsonString(item, "idleAnim");
        row.runAnim = jsonString(item, "runAnim");
        row.attack1Anim = jsonString(item, "attack1Anim");
        row.attack2Anim = jsonString(item, "attack2Anim");
        row.deathAnim = jsonString(item, "deathAnim");
        row.scale = item.value("scale", 0.02f);
        row.maxHp = item.value("maxHp", 100);
        row.attackDamage = item.value("attackDamage", 10);
        row.defense = item.value("defense", 0);
        row.expReward = item.value("expReward", 1000);
        row.respawnSeconds = item.value("respawnSeconds", 5.0f);
        row.enabled = item.value("enabled", true);
        return row;
    }

    AdminMonsterSpawnRow ParseMonsterSpawn(const nlohmann::json& item)
    {
        AdminMonsterSpawnRow row;
        auto jsonString = [](const nlohmann::json& root, const char* key)
        {
            auto it = root.find(key);
            return it == root.end() || it->is_null() ? std::string() : it->get<std::string>();
        };
        row.id = item.value("id", 0LL);
        row.monsterTypeId = item.value("monsterTypeId", 0LL);
        row.monsterCode = jsonString(item, "monsterCode");
        row.monsterName = jsonString(item, "monsterName");
        row.mapName = jsonString(item, "mapName");
        row.spawnKey = jsonString(item, "spawnKey");
        row.spawnGroup = jsonString(item, "spawnGroup");
        row.posX = item.value("posX", 0.0);
        row.posY = item.value("posY", 0.0);
        row.posZ = item.value("posZ", 0.0);
        row.rotationY = item.value("rotationY", 0.0f);
        row.enabled = item.value("enabled", true);
        return row;
    }

    AdminLootTableRow ParseLootTable(const nlohmann::json& item)
    {
        AdminLootTableRow row;
        auto jsonString = [](const nlohmann::json& root, const char* key)
        {
            auto it = root.find(key);
            return it == root.end() || it->is_null() ? std::string() : it->get<std::string>();
        };
        row.id = item.value("id", 0LL);
        row.name = jsonString(item, "name");
        row.description = jsonString(item, "description");
        row.maxSlots = item.value("maxSlots", 6);
        row.enabled = item.value("enabled", true);
        return row;
    }

    AdminMonsterItemRow ParseMonsterItem(const nlohmann::json& item)
    {
        AdminMonsterItemRow row;
        auto jsonString = [](const nlohmann::json& root, const char* key)
        {
            auto it = root.find(key);
            return it == root.end() || it->is_null() ? std::string() : it->get<std::string>();
        };
        row.id = item.value("id", 0LL);
        row.name = jsonString(item, "name");
        row.itemType = item.value("itemType", 0);
        row.equipSlot = item.value("equipSlot", 0);
        row.weaponDamage = item.value("weaponDamage", 0);
        row.defense = item.value("defense", 0);
        row.requiredLevel = item.value("requiredLevel", 1);
        return row;
    }

    AdminLootEntryRow ParseLootEntry(const nlohmann::json& item)
    {
        AdminLootEntryRow row;
        auto jsonString = [](const nlohmann::json& root, const char* key)
        {
            auto it = root.find(key);
            return it == root.end() || it->is_null() ? std::string() : it->get<std::string>();
        };
        row.id = item.value("id", 0LL);
        row.lootTableId = item.value("lootTableId", 0LL);
        row.itemTemplateId = item.value("itemTemplateId", 0LL);
        row.itemName = jsonString(item, "itemName");
        row.minQuantity = item.value("minQuantity", 1);
        row.maxQuantity = item.value("maxQuantity", 1);
        row.dropChanceBps = item.value("dropChanceBps", 0);
        row.rarity = jsonString(item, "rarity");
        row.priority = item.value("priority", 0);
        row.enabled = item.value("enabled", true);
        return row;
    }

    AdminJobSkillRow ParseJobSkill(const nlohmann::json& item)
    {
        AdminJobSkillRow row;
        row.id = item.value("id", 0LL);
        row.code = JsonString(item, "code");
        row.name = JsonString(item, "name");
        row.classType = item.value("classType", 0);
        row.className = JsonString(item, "className");
        if (row.className.empty())
            row.className = AdminClassName(row.classType);
        row.skillTreeType = item.value("skillTreeType", 0);
        row.skillTreeName = JsonString(item, "skillTreeName");
        if (row.skillTreeName.empty())
            row.skillTreeName = AdminSkillTreeName(row.skillTreeType);
        row.baseDamage = item.value("baseDamage", 0);
        row.damagePercent = item.value("damagePercent", 1.0f);
        row.cooldown = item.value("cooldown", 1.0f);
        row.castRange = item.value("castRange", 1.5f);
        row.requiredLevel = item.value("requiredLevel", 1);
        row.skillPointsRequired = item.value("skillPointsRequired", 0);
        row.animationPath = JsonString(item, "animationPath");
        row.iconPath = JsonString(item, "iconPath");
        row.effectType = item.value("effectType", 0);
        row.effectChance = item.value("effectChance", 0.0f);
        row.effectBaseDamage = item.value("effectBaseDamage", 0);
        row.effectDamagePercent = item.value("effectDamagePercent", 0.0f);
        row.effectDuration = item.value("effectDuration", 0.0f);
        row.effectTickInterval = item.value("effectTickInterval", 1.0f);
        row.enabled = item.value("enabled", true);
        return row;
    }

    int FindMonsterTypeIndexById(long long id)
    {
        for (int i = 0; i < static_cast<int>(g_MonsterDb.types.size()); ++i)
            if (g_MonsterDb.types[i].id == id) return i;
        return -1;
    }

    int FindLootTableIndexById(long long id)
    {
        for (int i = 0; i < static_cast<int>(g_MonsterDb.lootTables.size()); ++i)
            if (g_MonsterDb.lootTables[i].id == id) return i;
        return -1;
    }

    int FindItemIndexById(long long id)
    {
        for (int i = 0; i < static_cast<int>(g_MonsterDb.items.size()); ++i)
            if (g_MonsterDb.items[i].id == id) return i;
        return -1;
    }

    void LoadMonsterTypeIntoEditor(const AdminMonsterTypeRow& row)
    {
        g_MonsterDb.editTypeId = row.id;
        CopyToBuffer(g_MonsterDb.typeCode, row.code);
        CopyToBuffer(g_MonsterDb.typeName, row.displayName);
        CopyToBuffer(g_MonsterDb.modelDir, row.modelDir);
        CopyToBuffer(g_MonsterDb.modelFile, row.modelFile);
        CopyToBuffer(g_MonsterDb.texturePath, row.texturePath);
        g_MonsterDb.typeModelRotation[0] = row.modelRotation[0];
        g_MonsterDb.typeModelRotation[1] = row.modelRotation[1];
        g_MonsterDb.typeModelRotation[2] = row.modelRotation[2];
        CopyToBuffer(g_MonsterDb.idleAnim, row.idleAnim);
        CopyToBuffer(g_MonsterDb.runAnim, row.runAnim);
        CopyToBuffer(g_MonsterDb.attack1Anim, row.attack1Anim);
        CopyToBuffer(g_MonsterDb.attack2Anim, row.attack2Anim);
        CopyToBuffer(g_MonsterDb.deathAnim, row.deathAnim);
        if (g_MonsterDb.assetsScanned)
        {
            g_MonsterDb.selectedAssetFile = -1;
            g_MonsterDb.selectedAssetFolder = -1;
            for (int i = 0; i < static_cast<int>(g_MonsterDb.assetFolders.size()); ++i)
            {
                if (g_MonsterDb.assetFolders[i].name == row.modelDir)
                {
                    g_MonsterDb.selectedAssetFolder = i;
                    break;
                }
            }
        }
        g_MonsterDb.typeScale = row.scale;
        g_MonsterDb.typeMaxHp = row.maxHp;
        g_MonsterDb.typeAttack = row.attackDamage;
        g_MonsterDb.typeDefense = row.defense;
        g_MonsterDb.typeExp = row.expReward;
        g_MonsterDb.typeRespawn = row.respawnSeconds;
        g_MonsterDb.typeEnabled = row.enabled;
    }

    void ResetMonsterTypeEditor()
    {
        LoadMonsterTypeIntoEditor(AdminMonsterTypeRow{});
        g_MonsterDb.editTypeId = 0;
        g_MonsterDb.selectedType = -1;
    }

    void LoadMonsterSpawnIntoEditor(const AdminMonsterSpawnRow& row)
    {
        g_MonsterDb.editSpawnId = row.id;
        g_MonsterDb.spawnTypeIndex = FindMonsterTypeIndexById(row.monsterTypeId);
        CopyToBuffer(g_MonsterDb.spawnMap, row.mapName.empty() ? CurrentAdminMapName() : row.mapName);
        CopyToBuffer(g_MonsterDb.spawnKey, row.spawnKey);
        CopyToBuffer(g_MonsterDb.spawnGroup, row.spawnGroup);
        g_MonsterDb.spawnPos[0] = static_cast<float>(row.posX);
        g_MonsterDb.spawnPos[1] = static_cast<float>(row.posY);
        g_MonsterDb.spawnPos[2] = static_cast<float>(row.posZ);
        g_MonsterDb.spawnRotationY = row.rotationY;
        g_MonsterDb.spawnEnabled = row.enabled;
    }

    void ResetMonsterSpawnEditor()
    {
        AdminMonsterSpawnRow row;
        row.mapName = CurrentAdminMapName();
        row.monsterTypeId = g_MonsterDb.selectedType >= 0 ? g_MonsterDb.types[g_MonsterDb.selectedType].id : 0;
        LoadMonsterSpawnIntoEditor(row);
        g_MonsterDb.editSpawnId = 0;
        g_MonsterDb.selectedSpawn = -1;
    }

    void ResetLootTableEditor()
    {
        g_MonsterDb.editLootTableId = 0;
        CopyToBuffer(g_MonsterDb.lootTableName, "");
        CopyToBuffer(g_MonsterDb.lootTableDescription, "");
        g_MonsterDb.lootTableMaxSlots = 6;
        g_MonsterDb.lootTableEnabled = true;
        g_MonsterDb.selectedLootTable = -1;
    }

    void LoadDropIntoEditor(const AdminLootEntryRow& row)
    {
        g_MonsterDb.editDropId = row.id;
        g_MonsterDb.dropLootTableIndex = FindLootTableIndexById(row.lootTableId);
        g_MonsterDb.dropItemIndex = FindItemIndexById(row.itemTemplateId);
        g_MonsterDb.dropMinQty = row.minQuantity;
        g_MonsterDb.dropMaxQty = row.maxQuantity;
        g_MonsterDb.dropChanceBps = row.dropChanceBps;
        CopyToBuffer(g_MonsterDb.dropRarity, row.rarity);
        g_MonsterDb.dropPriority = row.priority;
        g_MonsterDb.dropEnabled = row.enabled;
    }

    void ResetDropEditor()
    {
        g_MonsterDb.editDropId = 0;
        g_MonsterDb.dropLootTableIndex = g_MonsterDb.selectedLootTable;
        g_MonsterDb.dropItemIndex = g_MonsterDb.items.empty() ? -1 : 0;
        g_MonsterDb.dropMinQty = 1;
        g_MonsterDb.dropMaxQty = 1;
        g_MonsterDb.dropChanceBps = 100;
        CopyToBuffer(g_MonsterDb.dropRarity, "");
        g_MonsterDb.dropPriority = 0;
        g_MonsterDb.dropEnabled = true;
        g_MonsterDb.selectedDrop = -1;
    }

    void LoadSkillIntoEditor(const AdminJobSkillRow& row)
    {
        g_SkillDb.editSkillId = row.id;
        CopyToBuffer(g_SkillDb.skillCode, row.code);
        CopyToBuffer(g_SkillDb.skillName, row.name);
        g_SkillDb.skillClassType = std::clamp(row.classType, 0, 3);
        g_SkillDb.skillTreeType = std::clamp(row.skillTreeType, 0, 4);
        g_SkillDb.skillBaseDamage = row.baseDamage;
        g_SkillDb.skillDamagePercent = row.damagePercent;
        g_SkillDb.skillCooldown = row.cooldown;
        g_SkillDb.skillCastRange = row.castRange <= 0.0f ? 1.5f : row.castRange;
        g_SkillDb.skillRequiredLevel = row.requiredLevel;
        g_SkillDb.skillPointsRequired = row.skillPointsRequired;
        CopyToBuffer(g_SkillDb.skillAnimationPath, row.animationPath);
        CopyToBuffer(g_SkillDb.skillIconPath, row.iconPath);
        g_SkillDb.skillEffectType = std::clamp(row.effectType, 0, 3);
        g_SkillDb.skillEffectChance = std::clamp(row.effectChance, 0.0f, 1.0f);
        g_SkillDb.skillEffectBaseDamage = row.effectBaseDamage;
        g_SkillDb.skillEffectDamagePercent = row.effectDamagePercent;
        g_SkillDb.skillEffectDuration = row.effectDuration;
        g_SkillDb.skillEffectTickInterval = row.effectTickInterval <= 0.0f ? 1.0f : row.effectTickInterval;
        g_SkillDb.skillEnabled = row.enabled;
    }

    void ResetSkillEditor()
    {
        AdminJobSkillRow row;
        row.classType = g_SkillDb.classFilter >= 0 ? g_SkillDb.classFilter : 0;
        row.className = AdminClassName(row.classType);
        LoadSkillIntoEditor(row);
        g_SkillDb.editSkillId = 0;
        g_SkillDb.selectedSkill = -1;
    }

    std::vector<SkillData> BuildOfflineSkillCatalogFromRows()
    {
        std::vector<SkillData> skills;
        skills.reserve(g_SkillDb.skills.size());

        for (const auto& row : g_SkillDb.skills)
        {
            if (!row.enabled || row.id <= 0 || row.classType != 0)
                continue;

            SkillData skill;
            skill.SkillId = row.id;
            skill.Code = row.code;
            skill.Name = row.name;
            skill.ClassType = row.classType;
            skill.SkillTreeType = std::clamp(row.skillTreeType, 0, 4);
            skill.BaseDamage = row.baseDamage;
            skill.DamagePercent = row.damagePercent;
            skill.Cooldown = row.cooldown;
            skill.CastRange = row.castRange <= 0.0f ? 1.5f : row.castRange;
            skill.RequiredLevel = row.requiredLevel;
            skill.SkillPointsRequired = row.skillPointsRequired;
            skill.AnimationPath = row.animationPath;
            skill.IconPath = row.iconPath;
            skill.EffectType = row.effectType;
            skill.EffectChance = row.effectChance;
            skill.EffectBaseDamage = row.effectBaseDamage;
            skill.EffectDamagePercent = row.effectDamagePercent;
            skill.EffectDuration = row.effectDuration;
            skill.EffectTickInterval = row.effectTickInterval <= 0.0f ? 1.0f : row.effectTickInterval;
            skills.push_back(std::move(skill));
        }

        return skills;
    }

    void ApplySkillCatalogToOfflineEngine()
    {
        if (!g_SettingsEngine)
            return;

        auto skills = BuildOfflineSkillCatalogFromRows();
        if (skills.empty())
            return;

        std::wstring message;
        if (g_SettingsEngine->ApplyOfflineSkillCatalog(skills, message))
            SetSkillDbStatus(g_SkillDb.status + " " + WideToUtf8(message));
    }

    bool RefreshSkillDbSummary()
    {
        std::string path = "/api/admin/skills/summary";
        if (g_SkillDb.classFilter >= 0)
            path = "/api/admin/skills?classType=" + std::to_string(g_SkillDb.classFilter);

        auto response = SkillDbGet(path);
        if (!response.Success)
        {
            SetSkillDbStatus("Skill refresh failed. HTTP " + std::to_string(response.StatusCode), true);
            return false;
        }

        try
        {
            auto root = nlohmann::json::parse(response.Body);
            g_SkillDb.skills.clear();
            for (const auto& item : root.value("skills", nlohmann::json::array()))
                g_SkillDb.skills.push_back(ParseJobSkill(item));

            if (g_SkillDb.selectedSkill >= static_cast<int>(g_SkillDb.skills.size()))
                g_SkillDb.selectedSkill = -1;

            SetSkillDbStatus("Loaded " + std::to_string(g_SkillDb.skills.size()) + " skills.");
            ApplySkillCatalogToOfflineEngine();
            return true;
        }
        catch (const std::exception& ex)
        {
            SetSkillDbStatus(std::string("Skill JSON parse failed: ") + ex.what(), true);
            return false;
        }
    }

    bool PostSkillJson(const std::string& path, const nlohmann::json& body, const std::string& okMessage)
    {
        auto response = SkillDbPost(path, body);
        if (!response.Success)
        {
            SetSkillDbStatus(okMessage + " failed. HTTP " + std::to_string(response.StatusCode), true);
            return false;
        }
        SetSkillDbStatus(okMessage);
        return true;
    }

    void SaveSkillFromEditor()
    {
        nlohmann::json body = {
            { "id", g_SkillDb.editSkillId },
            { "code", BufferString(g_SkillDb.skillCode) },
            { "name", BufferString(g_SkillDb.skillName) },
            { "classType", g_SkillDb.skillClassType },
            { "skillTreeType", g_SkillDb.skillTreeType },
            { "baseDamage", g_SkillDb.skillBaseDamage },
            { "damagePercent", g_SkillDb.skillDamagePercent },
            { "cooldown", g_SkillDb.skillCooldown },
            { "castRange", g_SkillDb.skillCastRange },
            { "requiredLevel", g_SkillDb.skillRequiredLevel },
            { "skillPointsRequired", g_SkillDb.skillPointsRequired },
            { "animationPath", BufferString(g_SkillDb.skillAnimationPath) },
            { "iconPath", BufferString(g_SkillDb.skillIconPath) },
            { "effectType", g_SkillDb.skillEffectType },
            { "effectChance", g_SkillDb.skillEffectChance },
            { "effectBaseDamage", g_SkillDb.skillEffectBaseDamage },
            { "effectDamagePercent", g_SkillDb.skillEffectDamagePercent },
            { "effectDuration", g_SkillDb.skillEffectDuration },
            { "effectTickInterval", g_SkillDb.skillEffectTickInterval },
            { "enabled", g_SkillDb.skillEnabled }
        };

        auto response = SkillDbPost("/api/admin/skills/upsert", body);
        if (!response.Success)
        {
            SetSkillDbStatus("Skill save failed. HTTP " + std::to_string(response.StatusCode), true);
            return;
        }

        try
        {
            auto root = nlohmann::json::parse(response.Body);
            g_SkillDb.editSkillId = root.value("id", g_SkillDb.editSkillId);
        }
        catch (const std::exception&)
        {
        }

        const bool refreshed = RefreshSkillDbSummary();
        if (refreshed && g_SkillDb.editSkillId > 0)
        {
            for (int i = 0; i < static_cast<int>(g_SkillDb.skills.size()); ++i)
            {
                if (g_SkillDb.skills[i].id == g_SkillDb.editSkillId)
                {
                    g_SkillDb.selectedSkill = i;
                    LoadSkillIntoEditor(g_SkillDb.skills[i]);
                    break;
                }
            }
        }
        SetSkillDbStatus("Skill saved.");
    }

    void DisableSkillFromEditor()
    {
        if (g_SkillDb.editSkillId <= 0)
        {
            SetSkillDbStatus("Select a saved skill first.", true);
            return;
        }

        if (PostSkillJson("/api/admin/skills/delete/" + std::to_string(g_SkillDb.editSkillId), {}, "Skill disabled."))
            RefreshSkillDbSummary();
    }

    bool RefreshMonsterDbSummary()
    {
        const std::string mapName = CurrentAdminMapName();
        auto response = MonsterDbGet("/api/admin/monsters/summary?mapName=" + UrlEncode(mapName));
        if (!response.Success)
        {
            SetMonsterDbStatus("API refresh failed. HTTP " + std::to_string(response.StatusCode), true);
            return false;
        }

        try
        {
            auto root = nlohmann::json::parse(response.Body);
            g_MonsterDb.types.clear();
            g_MonsterDb.spawns.clear();
            g_MonsterDb.lootTables.clear();
            g_MonsterDb.items.clear();
            g_MonsterDb.drops.clear();

            for (const auto& item : root.value("types", nlohmann::json::array()))
                g_MonsterDb.types.push_back(ParseMonsterType(item));
            for (const auto& item : root.value("spawns", nlohmann::json::array()))
                g_MonsterDb.spawns.push_back(ParseMonsterSpawn(item));
            for (const auto& item : root.value("lootTables", nlohmann::json::array()))
                g_MonsterDb.lootTables.push_back(ParseLootTable(item));
            for (const auto& item : root.value("items", nlohmann::json::array()))
                g_MonsterDb.items.push_back(ParseMonsterItem(item));

            if (g_MonsterDb.selectedType >= static_cast<int>(g_MonsterDb.types.size()))
                g_MonsterDb.selectedType = -1;
            if (g_MonsterDb.selectedSpawn >= static_cast<int>(g_MonsterDb.spawns.size()))
                g_MonsterDb.selectedSpawn = -1;
            if (g_MonsterDb.selectedLootTable >= static_cast<int>(g_MonsterDb.lootTables.size()))
                g_MonsterDb.selectedLootTable = -1;

            SetMonsterDbStatus("Loaded " + std::to_string(g_MonsterDb.types.size()) +
                " types, " + std::to_string(g_MonsterDb.spawns.size()) + " spawns.");
            return true;
        }
        catch (const std::exception& ex)
        {
            SetMonsterDbStatus(std::string("API JSON parse failed: ") + ex.what(), true);
            return false;
        }
    }

    bool RefreshMonsterDrops()
    {
        if (g_MonsterDb.selectedType < 0 || g_MonsterDb.selectedType >= static_cast<int>(g_MonsterDb.types.size()))
        {
            SetMonsterDbStatus("Select a monster type first.", true);
            return false;
        }

        long long typeId = g_MonsterDb.types[g_MonsterDb.selectedType].id;
        auto response = MonsterDbGet("/api/admin/monsters/drops?monsterTypeId=" + std::to_string(typeId));
        if (!response.Success)
        {
            SetMonsterDbStatus("Drop refresh failed. HTTP " + std::to_string(response.StatusCode), true);
            return false;
        }

        try
        {
            auto root = nlohmann::json::parse(response.Body);
            g_MonsterDb.drops.clear();
            for (const auto& item : root.value("entries", nlohmann::json::array()))
                g_MonsterDb.drops.push_back(ParseLootEntry(item));
            if (g_MonsterDb.selectedDrop >= static_cast<int>(g_MonsterDb.drops.size()))
                g_MonsterDb.selectedDrop = -1;
            SetMonsterDbStatus("Loaded " + std::to_string(g_MonsterDb.drops.size()) + " drop entries.");
            return true;
        }
        catch (const std::exception& ex)
        {
            SetMonsterDbStatus(std::string("Drop JSON parse failed: ") + ex.what(), true);
            return false;
        }
    }

    bool PostMonsterJson(const std::string& path, const nlohmann::json& body, const std::string& okMessage)
    {
        auto response = MonsterDbPost(path, body);
        if (!response.Success)
        {
            SetMonsterDbStatus(okMessage + " failed. HTTP " + std::to_string(response.StatusCode), true);
            return false;
        }
        SetMonsterDbStatus(okMessage);
        return true;
    }

    void SaveMonsterTypeFromEditor()
    {
        nlohmann::json body = {
            { "id", g_MonsterDb.editTypeId },
            { "code", BufferString(g_MonsterDb.typeCode) },
            { "displayName", BufferString(g_MonsterDb.typeName) },
            { "modelDir", BufferString(g_MonsterDb.modelDir) },
            { "modelFile", BufferString(g_MonsterDb.modelFile) },
            { "texturePath", BufferString(g_MonsterDb.texturePath) },
            { "modelRotationX", g_MonsterDb.typeModelRotation[0] },
            { "modelRotationY", g_MonsterDb.typeModelRotation[1] },
            { "modelRotationZ", g_MonsterDb.typeModelRotation[2] },
            { "idleAnim", BufferString(g_MonsterDb.idleAnim) },
            { "runAnim", BufferString(g_MonsterDb.runAnim) },
            { "attack1Anim", BufferString(g_MonsterDb.attack1Anim) },
            { "attack2Anim", BufferString(g_MonsterDb.attack2Anim) },
            { "deathAnim", BufferString(g_MonsterDb.deathAnim) },
            { "scale", g_MonsterDb.typeScale },
            { "maxHp", g_MonsterDb.typeMaxHp },
            { "attackDamage", g_MonsterDb.typeAttack },
            { "defense", g_MonsterDb.typeDefense },
            { "expReward", g_MonsterDb.typeExp },
            { "respawnSeconds", g_MonsterDb.typeRespawn },
            { "enabled", g_MonsterDb.typeEnabled }
        };
        if (PostMonsterJson("/api/admin/monsters/types/upsert", body, "Monster type saved."))
            RefreshMonsterDbSummary();
    }

    bool ApplyMonsterSpawnToSceneFromEditor(std::string& outMessage)
    {
        if (!g_SettingsEngine)
        {
            outMessage = "engine is not ready.";
            return false;
        }
        if (g_MonsterDb.spawnTypeIndex < 0 || g_MonsterDb.spawnTypeIndex >= static_cast<int>(g_MonsterDb.types.size()))
        {
            outMessage = "monster type is not selected.";
            return false;
        }

        const std::string spawnMap = BufferString(g_MonsterDb.spawnMap);
        const std::string currentMap = CurrentAdminMapName();
        if (!spawnMap.empty() && !currentMap.empty() && spawnMap != currentMap)
        {
            outMessage = "spawn belongs to map '" + spawnMap + "', current map is '" + currentMap + "'.";
            return false;
        }

        const auto& type = g_MonsterDb.types[g_MonsterDb.spawnTypeIndex];
        const bool useEditedType = g_MonsterDb.editTypeId > 0 && g_MonsterDb.editTypeId == type.id;
        const std::string modelDir = useEditedType ? BufferString(g_MonsterDb.modelDir) : type.modelDir;
        const std::string modelFile = useEditedType ? BufferString(g_MonsterDb.modelFile) : type.modelFile;
        const std::string texturePath = useEditedType ? BufferString(g_MonsterDb.texturePath) : type.texturePath;
        const std::string idleAnim = useEditedType ? BufferString(g_MonsterDb.idleAnim) : type.idleAnim;
        const std::string runAnim = useEditedType ? BufferString(g_MonsterDb.runAnim) : type.runAnim;
        const std::string attack1Anim = useEditedType ? BufferString(g_MonsterDb.attack1Anim) : type.attack1Anim;
        const std::string attack2Anim = useEditedType ? BufferString(g_MonsterDb.attack2Anim) : type.attack2Anim;
        const std::string deathAnim = useEditedType ? BufferString(g_MonsterDb.deathAnim) : type.deathAnim;
        DirectX::XMFLOAT3 modelRotationOffset{
            useEditedType ? g_MonsterDb.typeModelRotation[0] : type.modelRotation[0],
            useEditedType ? g_MonsterDb.typeModelRotation[1] : type.modelRotation[1],
            useEditedType ? g_MonsterDb.typeModelRotation[2] : type.modelRotation[2]
        };
        DirectX::XMFLOAT3 pos{
            g_MonsterDb.spawnPos[0],
            g_MonsterDb.spawnPos[1],
            g_MonsterDb.spawnPos[2]
        };

        return g_SettingsEngine->SpawnMonsterPreviewFromSettings(
            g_MonsterDb.editSpawnId,
            modelDir,
            modelFile,
            texturePath,
            idleAnim,
            runAnim,
            attack1Anim,
            attack2Anim,
            deathAnim,
            pos,
            modelRotationOffset,
            g_MonsterDb.spawnRotationY,
            useEditedType ? g_MonsterDb.typeScale : type.scale,
            useEditedType ? g_MonsterDb.typeMaxHp : type.maxHp,
            useEditedType ? g_MonsterDb.typeAttack : type.attackDamage,
            useEditedType ? g_MonsterDb.typeDefense : type.defense,
            useEditedType ? g_MonsterDb.typeExp : type.expReward,
            useEditedType ? g_MonsterDb.typeRespawn : type.respawnSeconds,
            outMessage);
    }

    void SaveMonsterSpawnFromEditor()
    {
        if (g_MonsterDb.spawnTypeIndex < 0 || g_MonsterDb.spawnTypeIndex >= static_cast<int>(g_MonsterDb.types.size()))
        {
            SetMonsterDbStatus("Select a monster type for spawn.", true);
            return;
        }

        nlohmann::json body = {
            { "id", g_MonsterDb.editSpawnId },
            { "monsterTypeId", g_MonsterDb.types[g_MonsterDb.spawnTypeIndex].id },
            { "mapName", BufferString(g_MonsterDb.spawnMap) },
            { "spawnKey", BufferString(g_MonsterDb.spawnKey) },
            { "spawnGroup", BufferString(g_MonsterDb.spawnGroup) },
            { "posX", g_MonsterDb.spawnPos[0] },
            { "posY", g_MonsterDb.spawnPos[1] },
            { "posZ", g_MonsterDb.spawnPos[2] },
            { "rotationY", g_MonsterDb.spawnRotationY },
            { "enabled", g_MonsterDb.spawnEnabled }
        };
        auto response = MonsterDbPost("/api/admin/monsters/spawns/upsert", body);
        if (!response.Success)
        {
            SetMonsterDbStatus("Monster spawn save failed. HTTP " + std::to_string(response.StatusCode), true);
            return;
        }

        try
        {
            auto root = nlohmann::json::parse(response.Body);
            g_MonsterDb.editSpawnId = root.value("id", g_MonsterDb.editSpawnId);
        }
        catch (...)
        {
            SetMonsterDbStatus("Monster spawn saved, but response id could not be parsed.", true);
        }

        if (g_MonsterDb.editSpawnId > 0)
        {
            std::string sceneMessage;
            const bool spawnedInScene = ApplyMonsterSpawnToSceneFromEditor(sceneMessage);
            RefreshMonsterDbSummary();
            SetMonsterDbStatus(
                spawnedInScene
                    ? "Monster spawn saved and spawned in scene."
                    : "Monster spawn saved, but not shown: " + sceneMessage,
                !spawnedInScene);
        }
        else
        {
            RefreshMonsterDbSummary();
            SetMonsterDbStatus("Monster spawn saved, but no spawn id was returned.", true);
        }
    }

    void DeleteMonsterSpawnFromEditor()
    {
        if (g_MonsterDb.editSpawnId <= 0)
        {
            SetMonsterDbStatus("Select a saved spawn first.", true);
            return;
        }

        const long long spawnId = g_MonsterDb.editSpawnId;
        auto response = MonsterDbPost("/api/admin/monsters/spawns/delete/" + std::to_string(spawnId), {});
        if (!response.Success)
        {
            SetMonsterDbStatus("Spawn delete failed. HTTP " + std::to_string(response.StatusCode), true);
            return;
        }

        std::string sceneMessage;
        if (g_SettingsEngine)
            g_SettingsEngine->RemoveMonsterPreviewSpawnFromSettings(spawnId, sceneMessage);

        ResetMonsterSpawnEditor();
        RefreshMonsterDbSummary();
        SetMonsterDbStatus(sceneMessage.empty()
            ? "Monster spawn deleted."
            : "Monster spawn deleted. " + sceneMessage);
    }

    void ResetMonsterDbTables()
    {
        if (PostMonsterJson("/api/admin/monsters/reset", {}, "Monster DB tables reset."))
        {
            g_MonsterDb.types.clear();
            g_MonsterDb.spawns.clear();
            g_MonsterDb.drops.clear();
            g_MonsterDb.selectedType = -1;
            g_MonsterDb.selectedSpawn = -1;
            g_MonsterDb.selectedDrop = -1;
            ResetMonsterTypeEditor();
            ResetMonsterSpawnEditor();
            ResetDropEditor();
            RefreshMonsterDbSummary();
        }
        g_MonsterDb.resetDbConfirm = false;
    }

    void SaveLootTableFromEditor()
    {
        nlohmann::json body = {
            { "id", g_MonsterDb.editLootTableId },
            { "name", BufferString(g_MonsterDb.lootTableName) },
            { "description", BufferString(g_MonsterDb.lootTableDescription) },
            { "maxSlots", g_MonsterDb.lootTableMaxSlots },
            { "enabled", g_MonsterDb.lootTableEnabled }
        };
        if (PostMonsterJson("/api/admin/monsters/loot-tables/upsert", body, "Loot table saved."))
            RefreshMonsterDbSummary();
    }

    void LinkSelectedLootTable()
    {
        if (g_MonsterDb.selectedType < 0 || g_MonsterDb.selectedLootTable < 0)
        {
            SetMonsterDbStatus("Select monster type and loot table first.", true);
            return;
        }
        nlohmann::json body = {
            { "monsterTypeId", g_MonsterDb.types[g_MonsterDb.selectedType].id },
            { "lootTableId", g_MonsterDb.lootTables[g_MonsterDb.selectedLootTable].id },
            { "enabled", true }
        };
        if (PostMonsterJson("/api/admin/monsters/loot-tables/link", body, "Loot table linked."))
            RefreshMonsterDrops();
    }

    void SaveDropFromEditor()
    {
        if (g_MonsterDb.dropLootTableIndex < 0 || g_MonsterDb.dropLootTableIndex >= static_cast<int>(g_MonsterDb.lootTables.size()) ||
            g_MonsterDb.dropItemIndex < 0 || g_MonsterDb.dropItemIndex >= static_cast<int>(g_MonsterDb.items.size()))
        {
            SetMonsterDbStatus("Select loot table and item first.", true);
            return;
        }

        nlohmann::json body = {
            { "id", g_MonsterDb.editDropId },
            { "lootTableId", g_MonsterDb.lootTables[g_MonsterDb.dropLootTableIndex].id },
            { "itemTemplateId", g_MonsterDb.items[g_MonsterDb.dropItemIndex].id },
            { "minQuantity", g_MonsterDb.dropMinQty },
            { "maxQuantity", g_MonsterDb.dropMaxQty },
            { "dropChanceBps", g_MonsterDb.dropChanceBps },
            { "rarity", BufferString(g_MonsterDb.dropRarity) },
            { "priority", g_MonsterDb.dropPriority },
            { "enabled", g_MonsterDb.dropEnabled }
        };
        if (PostMonsterJson("/api/admin/monsters/drops/upsert", body, "Drop entry saved."))
            RefreshMonsterDrops();
    }

    void DrawSkillDbAdminPanel()
    {
        if (!g_SkillDb.apiBufferReady)
        {
            CopyToBuffer(g_SkillDb.apiBaseUrl, g_AdminSettings.apiBaseUrl);
            ResetSkillEditor();
            g_SkillDb.apiBufferReady = true;
        }

        ImGui::BeginChild("SkillDbScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
        ImGui::InputText("API##SkillApi", g_SkillDb.apiBaseUrl.data(), g_SkillDb.apiBaseUrl.size());
        ImGui::SameLine();
        if (ImGui::Button("Apply##SkillApi"))
        {
            g_AdminSettings.apiBaseUrl = BufferString(g_SkillDb.apiBaseUrl);
            SaveAdminSettings();
            SetSkillDbStatus("API base saved.");
        }
        if (ImGui::Button("Refresh Skills"))
            RefreshSkillDbSummary();
        ImGui::SameLine();
        if (ImGui::Button("New Skill"))
            ResetSkillEditor();
        ImGui::SameLine();
        if (ImGui::Button("Load Offline HUD"))
            ApplySkillCatalogToOfflineEngine();

        ImGui::PushStyleColor(ImGuiCol_Text,
            g_SkillDb.statusError ? ImVec4(1.0f, 0.35f, 0.35f, 1.0f) : ImVec4(0.55f, 0.9f, 0.65f, 1.0f));
        ImGui::TextWrapped("%s", g_SkillDb.status.c_str());
        ImGui::PopStyleColor();

        ImGui::Separator();
        const char* filterLabel = g_SkillDb.classFilter < 0 ? "All jobs" : AdminClassName(g_SkillDb.classFilter);
        if (ImGui::BeginCombo("Job filter", filterLabel))
        {
            if (ImGui::Selectable("All jobs", g_SkillDb.classFilter < 0))
            {
                g_SkillDb.classFilter = -1;
                RefreshSkillDbSummary();
            }
            for (int i = 0; i < 4; ++i)
            {
                if (ImGui::Selectable(AdminClassName(i), g_SkillDb.classFilter == i))
                {
                    g_SkillDb.classFilter = i;
                    RefreshSkillDbSummary();
                }
            }
            ImGui::EndCombo();
        }

        if (ImGui::BeginTable("SkillAdminLayout", 2,
            ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
        {
            ImGui::TableSetupColumn("Skills", ImGuiTableColumnFlags_WidthFixed, 250.0f);
            ImGui::TableSetupColumn("Editor", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableNextRow();

            ImGui::TableSetColumnIndex(0);
            ImGui::BeginChild("SkillList", ImVec2(0, 520), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
            for (int i = 0; i < static_cast<int>(g_SkillDb.skills.size()); ++i)
            {
                const auto& row = g_SkillDb.skills[i];
                std::string label = row.name + "##skill" + std::to_string(row.id);
                if (ImGui::Selectable(label.c_str(), g_SkillDb.selectedSkill == i))
                {
                    g_SkillDb.selectedSkill = i;
                    LoadSkillIntoEditor(row);
                }
                ImGui::SameLine();
                ImGui::TextDisabled("%s / %s", AdminClassName(row.classType), AdminSkillTreeName(row.skillTreeType));
                if (!row.enabled)
                    ImGui::TextDisabled("disabled");
                ImGui::TextDisabled("Lv %d | %d pt | %.0f%% dmg",
                    row.requiredLevel,
                    row.skillPointsRequired,
                    row.damagePercent * 100.0f);
                if (row.effectType > 0)
                {
                    ImGui::TextDisabled("%s %.0f%% | %.1fs / %.1fs",
                        AdminSkillEffectName(row.effectType),
                        row.effectChance * 100.0f,
                        row.effectDuration,
                        row.effectTickInterval);
                }
                ImGui::Separator();
            }
            if (g_SkillDb.skills.empty())
                ImGui::TextDisabled("No skill rows loaded.");
            ImGui::EndChild();

            ImGui::TableSetColumnIndex(1);
            ImGui::BeginChild("SkillEditor", ImVec2(0, 520), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
            ImGui::TextDisabled("Skill identity");
            ImGui::InputText("Code", g_SkillDb.skillCode.data(), g_SkillDb.skillCode.size());
            ImGui::InputText("Name", g_SkillDb.skillName.data(), g_SkillDb.skillName.size());

            if (ImGui::BeginCombo("Job", AdminClassName(g_SkillDb.skillClassType)))
            {
                for (int i = 0; i < 4; ++i)
                {
                    if (ImGui::Selectable(AdminClassName(i), g_SkillDb.skillClassType == i))
                        g_SkillDb.skillClassType = i;
                }
                ImGui::EndCombo();
            }

            if (ImGui::BeginCombo("Skill tree", AdminSkillTreeName(g_SkillDb.skillTreeType)))
            {
                for (int i = 0; i < 5; ++i)
                {
                    if (ImGui::Selectable(AdminSkillTreeName(i), g_SkillDb.skillTreeType == i))
                        g_SkillDb.skillTreeType = i;
                }
                ImGui::EndCombo();
            }

            ImGui::Separator();
            ImGui::TextDisabled("Damage and unlock");
            ImGui::InputInt("Base damage", &g_SkillDb.skillBaseDamage);
            ImGui::DragFloat("Damage percent", &g_SkillDb.skillDamagePercent, 0.01f, 0.0f, 20.0f, "%.2f");
            ImGui::SameLine();
            ImGui::TextDisabled("%.0f%%", g_SkillDb.skillDamagePercent * 100.0f);
            ImGui::DragFloat("Cooldown sec", &g_SkillDb.skillCooldown, 0.05f, 0.0f, 300.0f, "%.2f");
            ImGui::DragFloat("Cast range", &g_SkillDb.skillCastRange, 0.1f, 0.1f, 100.0f, "%.1f");
            ImGui::InputInt("Required level", &g_SkillDb.skillRequiredLevel);
            ImGui::InputInt("Skill points", &g_SkillDb.skillPointsRequired);

            ImGui::Separator();
            ImGui::TextDisabled("Status effect");
            if (ImGui::BeginCombo("Effect type", AdminSkillEffectName(g_SkillDb.skillEffectType)))
            {
                for (int i = 0; i < 4; ++i)
                {
                    if (ImGui::Selectable(AdminSkillEffectName(i), g_SkillDb.skillEffectType == i))
                        g_SkillDb.skillEffectType = i;
                }
                ImGui::EndCombo();
            }
            ImGui::DragFloat("Effect chance", &g_SkillDb.skillEffectChance, 0.01f, 0.0f, 1.0f, "%.2f");
            ImGui::SameLine();
            ImGui::TextDisabled("%.0f%%", g_SkillDb.skillEffectChance * 100.0f);
            ImGui::InputInt("Tick flat damage", &g_SkillDb.skillEffectBaseDamage);
            ImGui::DragFloat("Tick AP percent", &g_SkillDb.skillEffectDamagePercent, 0.01f, 0.0f, 5.0f, "%.2f");
            ImGui::SameLine();
            ImGui::TextDisabled("%.0f%%", g_SkillDb.skillEffectDamagePercent * 100.0f);
            ImGui::DragFloat("Effect duration", &g_SkillDb.skillEffectDuration, 0.1f, 0.0f, 120.0f, "%.1f sec");
            ImGui::DragFloat("Tick interval", &g_SkillDb.skillEffectTickInterval, 0.1f, 0.1f, 30.0f, "%.1f sec");

            ImGui::Separator();
            ImGui::TextDisabled("Presentation");
            DrawSkillAnimationPathRow();
            DrawSkillIconPathRow();
            ImGui::Checkbox("Skill enabled", &g_SkillDb.skillEnabled);

            ImGui::Separator();
            if (ImGui::Button("Save Skill"))
                SaveSkillFromEditor();
            ImGui::SameLine();
            if (g_SkillDb.editSkillId > 0 && ImGui::Button("Disable Skill"))
                DisableSkillFromEditor();
            ImGui::EndChild();

            ImGui::EndTable();
        }

        ImGui::EndChild();
    }

    void DrawMonsterDbAdminPanel()
    {
        if (!g_MonsterDb.apiBufferReady)
        {
            CopyToBuffer(g_MonsterDb.apiBaseUrl, g_AdminSettings.apiBaseUrl);
            ResetMonsterTypeEditor();
            ResetMonsterSpawnEditor();
            ResetLootTableEditor();
            ResetDropEditor();
            g_MonsterDb.apiBufferReady = true;
        }

        ImGui::BeginChild("MonsterDbScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
        ImGui::InputText("API", g_MonsterDb.apiBaseUrl.data(), g_MonsterDb.apiBaseUrl.size());
        ImGui::SameLine();
        if (ImGui::Button("Apply"))
        {
            g_AdminSettings.apiBaseUrl = BufferString(g_MonsterDb.apiBaseUrl);
            SaveAdminSettings();
            SetMonsterDbStatus("API base saved.");
        }
        if (ImGui::Button("Refresh DB"))
            RefreshMonsterDbSummary();
        ImGui::SameLine();
        if (ImGui::Button("Rescan Assets"))
            ScanMonsterAssetsForEditor();
        ImGui::SameLine();
        if (!g_MonsterDb.resetDbConfirm)
        {
            if (ImGui::Button("Reset Monster DB"))
                g_MonsterDb.resetDbConfirm = true;
        }
        else
        {
            ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.28f, 1.0f), "Confirm reset?");
            ImGui::SameLine();
            if (ImGui::Button("Yes, reset"))
                ResetMonsterDbTables();
            ImGui::SameLine();
            if (ImGui::Button("Cancel reset"))
                g_MonsterDb.resetDbConfirm = false;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Map: %s", CurrentAdminMapName().c_str());
        ImGui::PushStyleColor(ImGuiCol_Text,
            g_MonsterDb.statusError ? ImVec4(1.0f, 0.35f, 0.35f, 1.0f) : ImVec4(0.55f, 0.9f, 0.65f, 1.0f));
        ImGui::TextWrapped("%s", g_MonsterDb.status.c_str());
        ImGui::PopStyleColor();

        ImGui::Separator();
        if (ImGui::CollapsingHeader("Monster Types", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (ImGui::Button("New Type"))
                ResetMonsterTypeEditor();

            if (ImGui::CollapsingHeader("Asset Browser", ImGuiTreeNodeFlags_DefaultOpen))
                DrawMonsterAssetBrowser();

            ImGui::BeginChild("MonsterTypeList", ImVec2(0, 130), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
            for (int i = 0; i < static_cast<int>(g_MonsterDb.types.size()); ++i)
            {
                const auto& row = g_MonsterDb.types[i];
                std::string label = row.code + "  [" + std::to_string(row.id) + "]";
                if (!row.enabled) label += " disabled";
                if (ImGui::Selectable(label.c_str(), g_MonsterDb.selectedType == i))
                {
                    g_MonsterDb.selectedType = i;
                    LoadMonsterTypeIntoEditor(row);
                    ResetMonsterSpawnEditor();
                    RefreshMonsterDrops();
                }
            }
            ImGui::EndChild();

            ImGui::InputText("Code", g_MonsterDb.typeCode.data(), g_MonsterDb.typeCode.size());
            ImGui::InputText("Name", g_MonsterDb.typeName.data(), g_MonsterDb.typeName.size());
            ImGui::InputText("Model dir", g_MonsterDb.modelDir.data(), g_MonsterDb.modelDir.size(), ImGuiInputTextFlags_ReadOnly);
            DrawAssetPickerRow("Model file", g_MonsterDb.modelFile, MonsterAssetTarget::Model, "Choose##Model");
            DrawTexturePathRow();
            DrawAssetPickerRow("Idle anim", g_MonsterDb.idleAnim, MonsterAssetTarget::Idle, "Choose##Idle");
            DrawAssetPickerRow("Walk anim", g_MonsterDb.runAnim, MonsterAssetTarget::Run, "Choose##Walk");
            DrawAssetPickerRow("Attack 1", g_MonsterDb.attack1Anim, MonsterAssetTarget::Attack1, "Choose##Attack1");
            DrawAssetPickerRow("Attack 2", g_MonsterDb.attack2Anim, MonsterAssetTarget::Attack2, "Choose##Attack2");
            DrawAssetPickerRow("Death", g_MonsterDb.deathAnim, MonsterAssetTarget::Death, "Choose##Death");
            ImGui::DragFloat3("Model rot offset", g_MonsterDb.typeModelRotation, 1.0f, 0.0f, 0.0f, "%.1f deg");
            if (ImGui::Button("Reset rot"))
            {
                g_MonsterDb.typeModelRotation[0] = 0.0f;
                g_MonsterDb.typeModelRotation[1] = 0.0f;
                g_MonsterDb.typeModelRotation[2] = 0.0f;
            }
            ImGui::SameLine();
            if (ImGui::Button("X +90")) g_MonsterDb.typeModelRotation[0] += 90.0f;
            ImGui::SameLine();
            if (ImGui::Button("Y +90")) g_MonsterDb.typeModelRotation[1] += 90.0f;
            ImGui::SameLine();
            if (ImGui::Button("Z +90")) g_MonsterDb.typeModelRotation[2] += 90.0f;
            ImGui::DragFloat("Scale", &g_MonsterDb.typeScale, 0.001f, 0.001f, 10.0f, "%.3f");
            ImGui::InputInt("HP", &g_MonsterDb.typeMaxHp);
            ImGui::InputInt("Attack", &g_MonsterDb.typeAttack);
            ImGui::InputInt("Defense", &g_MonsterDb.typeDefense);
            ImGui::InputInt("EXP", &g_MonsterDb.typeExp);
            ImGui::DragFloat("Respawn sec", &g_MonsterDb.typeRespawn, 0.25f, 0.0f, 3600.0f, "%.2f");
            ImGui::Checkbox("Type enabled", &g_MonsterDb.typeEnabled);
            if (ImGui::Button("Save Type"))
                SaveMonsterTypeFromEditor();
            ImGui::SameLine();
            if (g_MonsterDb.editTypeId > 0 && ImGui::Button("Disable Type"))
            {
                if (PostMonsterJson("/api/admin/monsters/types/delete/" + std::to_string(g_MonsterDb.editTypeId), {}, "Monster type disabled."))
                    RefreshMonsterDbSummary();
            }
        }

        ImGui::Separator();
        if (ImGui::CollapsingHeader("Spawns", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (ImGui::Button("New Spawn"))
                ResetMonsterSpawnEditor();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(120.0f);
            ImGui::DragFloat("Nearby radius", &g_MonsterDb.nearbyRadius, 10.0f, 0.0f, 5000.0f, "%.0f");

            const auto nearbyRows = BuildNearbySpawnRows();
            ImGui::TextDisabled("Nearby spawns: %d", static_cast<int>(nearbyRows.size()));
            ImGui::BeginChild("MonsterSpawnList", ImVec2(0, 170), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
            if (nearbyRows.empty())
            {
                ImGui::TextDisabled("No spawn found near the current view. Increase radius or refresh DB.");
            }
            else if (ImGui::BeginTable("NearbyMonsterSpawns", 4,
                ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable))
            {
                ImGui::TableSetupColumn("Near", ImGuiTableColumnFlags_WidthFixed, 54.0f);
                ImGui::TableSetupColumn("Monster", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Pos", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableHeadersRow();

                for (const auto& item : nearbyRows)
                {
                    if (item.index < 0 || item.index >= static_cast<int>(g_MonsterDb.spawns.size()))
                        continue;

                    const auto& row = g_MonsterDb.spawns[item.index];
                    char distanceText[32] = "-";
                    if (item.hasDistance)
                        std::snprintf(distanceText, sizeof(distanceText), "%.0f", item.distance);
                    char posText[96]{};
                    std::snprintf(posText, sizeof(posText), "%.0f, %.0f, %.0f", row.posX, row.posY, row.posZ);

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::PushID(item.index);
                    if (ImGui::Selectable(distanceText, g_MonsterDb.selectedSpawn == item.index, ImGuiSelectableFlags_SpanAllColumns))
                    {
                        g_MonsterDb.selectedSpawn = item.index;
                        LoadMonsterSpawnIntoEditor(row);
                    }
                    ImGui::PopID();
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextUnformatted(row.monsterCode.empty() ? "-" : row.monsterCode.c_str());
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextUnformatted(row.spawnKey.empty() ? "-" : row.spawnKey.c_str());
                    ImGui::TableSetColumnIndex(3);
                    ImGui::TextUnformatted(posText);
                    if (!row.enabled)
                    {
                        ImGui::SameLine();
                        ImGui::TextDisabled("off");
                    }
                }
                ImGui::EndTable();
            }
            ImGui::EndChild();

            if (ImGui::BeginCombo("Spawn type",
                g_MonsterDb.spawnTypeIndex >= 0 && g_MonsterDb.spawnTypeIndex < static_cast<int>(g_MonsterDb.types.size())
                    ? g_MonsterDb.types[g_MonsterDb.spawnTypeIndex].code.c_str()
                    : "Select"))
            {
                for (int i = 0; i < static_cast<int>(g_MonsterDb.types.size()); ++i)
                {
                    if (ImGui::Selectable(g_MonsterDb.types[i].code.c_str(), g_MonsterDb.spawnTypeIndex == i))
                        g_MonsterDb.spawnTypeIndex = i;
                }
                ImGui::EndCombo();
            }
            ImGui::InputText("Map", g_MonsterDb.spawnMap.data(), g_MonsterDb.spawnMap.size());
            ImGui::InputText("Spawn key", g_MonsterDb.spawnKey.data(), g_MonsterDb.spawnKey.size());
            ImGui::InputText("Group", g_MonsterDb.spawnGroup.data(), g_MonsterDb.spawnGroup.size());
            if (ImGui::Button(g_MonsterDb.pickSpawnPosition ? "Click terrain..." : "Pick from scene"))
            {
                g_MonsterDb.pickSpawnPosition = true;
                SetMonsterDbStatus("Click terrain in the scene to set spawn position.");
            }
            if (g_MonsterDb.pickSpawnPosition)
            {
                ImGui::SameLine();
                if (ImGui::Button("Cancel pick"))
                {
                    g_MonsterDb.pickSpawnPosition = false;
                    SetMonsterDbStatus("Spawn position pick cancelled.");
                }
            }
            ImGui::DragFloat3("Position", g_MonsterDb.spawnPos, 0.1f);
            ImGui::DragFloat("Rotation Y", &g_MonsterDb.spawnRotationY, 1.0f);
            ImGui::Checkbox("Spawn enabled", &g_MonsterDb.spawnEnabled);
            if (ImGui::Button("Save Spawn"))
                SaveMonsterSpawnFromEditor();
            ImGui::SameLine();
            if (ImGui::Button("Spawn in scene"))
            {
                std::string sceneMessage;
                const bool ok = ApplyMonsterSpawnToSceneFromEditor(sceneMessage);
                SetMonsterDbStatus(ok ? sceneMessage : "Spawn not shown: " + sceneMessage, !ok);
            }
            ImGui::SameLine();
            if (g_MonsterDb.editSpawnId > 0 && ImGui::Button("Delete Spawn"))
                DeleteMonsterSpawnFromEditor();
        }

        ImGui::Separator();
        if (ImGui::CollapsingHeader("Drops", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (ImGui::Button("Refresh Drops"))
                RefreshMonsterDrops();
            ImGui::SameLine();
            if (ImGui::Button("New Loot Table"))
                ResetLootTableEditor();
            ImGui::SameLine();
            if (ImGui::Button("New Drop"))
                ResetDropEditor();

            ImGui::BeginChild("LootTableList", ImVec2(0, 90), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
            for (int i = 0; i < static_cast<int>(g_MonsterDb.lootTables.size()); ++i)
            {
                const auto& row = g_MonsterDb.lootTables[i];
                std::string label = row.name + " [" + std::to_string(row.id) + "]";
                if (ImGui::Selectable(label.c_str(), g_MonsterDb.selectedLootTable == i))
                {
                    g_MonsterDb.selectedLootTable = i;
                    g_MonsterDb.editLootTableId = row.id;
                    CopyToBuffer(g_MonsterDb.lootTableName, row.name);
                    CopyToBuffer(g_MonsterDb.lootTableDescription, row.description);
                    g_MonsterDb.lootTableMaxSlots = row.maxSlots;
                    g_MonsterDb.lootTableEnabled = row.enabled;
                    g_MonsterDb.dropLootTableIndex = i;
                }
            }
            ImGui::EndChild();

            ImGui::InputText("Loot table", g_MonsterDb.lootTableName.data(), g_MonsterDb.lootTableName.size());
            ImGui::InputText("Description", g_MonsterDb.lootTableDescription.data(), g_MonsterDb.lootTableDescription.size());
            ImGui::InputInt("Max slots", &g_MonsterDb.lootTableMaxSlots);
            ImGui::Checkbox("Loot table enabled", &g_MonsterDb.lootTableEnabled);
            if (ImGui::Button("Save Loot Table"))
                SaveLootTableFromEditor();
            ImGui::SameLine();
            if (ImGui::Button("Link To Selected Type"))
                LinkSelectedLootTable();

            ImGui::BeginChild("DropEntryList", ImVec2(0, 120), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
            for (int i = 0; i < static_cast<int>(g_MonsterDb.drops.size()); ++i)
            {
                const auto& row = g_MonsterDb.drops[i];
                std::string label = row.itemName + "  " + std::to_string(row.dropChanceBps / 100.0f) + "%";
                if (!row.enabled) label += " disabled";
                if (ImGui::Selectable(label.c_str(), g_MonsterDb.selectedDrop == i))
                {
                    g_MonsterDb.selectedDrop = i;
                    LoadDropIntoEditor(row);
                }
            }
            ImGui::EndChild();

            if (ImGui::BeginCombo("Drop loot table",
                g_MonsterDb.dropLootTableIndex >= 0 && g_MonsterDb.dropLootTableIndex < static_cast<int>(g_MonsterDb.lootTables.size())
                    ? g_MonsterDb.lootTables[g_MonsterDb.dropLootTableIndex].name.c_str()
                    : "Select"))
            {
                for (int i = 0; i < static_cast<int>(g_MonsterDb.lootTables.size()); ++i)
                    if (ImGui::Selectable(g_MonsterDb.lootTables[i].name.c_str(), g_MonsterDb.dropLootTableIndex == i))
                        g_MonsterDb.dropLootTableIndex = i;
                ImGui::EndCombo();
            }
            if (ImGui::BeginCombo("Item",
                g_MonsterDb.dropItemIndex >= 0 && g_MonsterDb.dropItemIndex < static_cast<int>(g_MonsterDb.items.size())
                    ? g_MonsterDb.items[g_MonsterDb.dropItemIndex].name.c_str()
                    : "Select"))
            {
                for (int i = 0; i < static_cast<int>(g_MonsterDb.items.size()); ++i)
                    if (ImGui::Selectable(g_MonsterDb.items[i].name.c_str(), g_MonsterDb.dropItemIndex == i))
                        g_MonsterDb.dropItemIndex = i;
                ImGui::EndCombo();
            }
            ImGui::InputInt("Min qty", &g_MonsterDb.dropMinQty);
            ImGui::InputInt("Max qty", &g_MonsterDb.dropMaxQty);
            ImGui::SliderInt("Drop chance bps", &g_MonsterDb.dropChanceBps, 0, 10000);
            ImGui::TextDisabled("%.2f%%", g_MonsterDb.dropChanceBps / 100.0f);
            ImGui::InputText("Rarity", g_MonsterDb.dropRarity.data(), g_MonsterDb.dropRarity.size());
            ImGui::InputInt("Priority", &g_MonsterDb.dropPriority);
            ImGui::Checkbox("Drop enabled", &g_MonsterDb.dropEnabled);
            if (ImGui::Button("Save Drop"))
                SaveDropFromEditor();
            ImGui::SameLine();
            if (g_MonsterDb.editDropId > 0 && ImGui::Button("Disable Drop"))
            {
                if (PostMonsterJson("/api/admin/monsters/drops/delete/" + std::to_string(g_MonsterDb.editDropId), {}, "Drop entry disabled."))
                    RefreshMonsterDrops();
            }
        }

        ImGui::EndChild();
    }

    bool HandleMonsterSpawnPickClick(HWND hwnd, POINT pt)
    {
        if (!g_MonsterDb.pickSpawnPosition)
            return false;
        if (IsClientPointInSettingsPanel(hwnd, pt))
            return false;

        if (!g_SettingsEngine)
        {
            g_MonsterDb.pickSpawnPosition = false;
            SetMonsterDbStatus("Engine is not ready for terrain pick.", true);
            return true;
        }

        DirectX::XMFLOAT3 picked{};
        if (!g_SettingsEngine->TryPickTerrainAtScreen(pt.x, pt.y, picked))
        {
            SetMonsterDbStatus("Terrain was not hit. Try another point.", true);
            return true;
        }

        g_MonsterDb.spawnPos[0] = picked.x;
        g_MonsterDb.spawnPos[1] = picked.y;
        g_MonsterDb.spawnPos[2] = picked.z;
        g_MonsterDb.pickSpawnPosition = false;
        SetMonsterDbStatus("Spawn position picked from scene.");
        return true;
    }

    void DrawAdminSettingsImGui()
    {
        if (!g_ImGuiReady)
            return;

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        if (g_SettingsVisible)
        {
            ImGuiIO& io = ImGui::GetIO();
            EnsureSettingsPanelRuntimeSize(g_SettingsParent);
            const float minW = (std::min)(kSettingsPanelMinWidth, io.DisplaySize.x);
            const float maxW = io.DisplaySize.x;
            const float minH = (std::min)(kSettingsPanelMinHeight, io.DisplaySize.y);
            g_SettingsPanelRuntimeWidth = std::clamp(g_SettingsPanelRuntimeWidth, minW, maxW);
            g_SettingsPanelRuntimeHeight = std::clamp(g_SettingsPanelRuntimeHeight, minH, io.DisplaySize.y);

            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
            ImGui::SetNextWindowSizeConstraints(ImVec2(minW, minH), ImVec2(maxW, io.DisplaySize.y));
            ImGui::SetNextWindowSize(
                ImVec2(g_SettingsPanelRuntimeWidth, g_SettingsPanelRuntimeHeight),
                ImGuiCond_Appearing);

            ImGuiWindowFlags flags =
                ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_NoCollapse |
                ImGuiWindowFlags_NoSavedSettings;

            bool open = true;
            if (ImGui::Begin("Admin Settings", &open, flags))
            {
                const ImVec2 currentSize = ImGui::GetWindowSize();
                g_SettingsPanelRuntimeWidth = currentSize.x;
                g_SettingsPanelRuntimeHeight = currentSize.y;

                ImGui::TextDisabled("Changes are saved to JSON immediately.");
                ImGui::Separator();

                if (ImGui::BeginTabBar("AdminSettingsTabs"))
                {
                    if (ImGui::BeginTabItem("UI"))
                    {
                        ImGui::BeginChild("UISettingsScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                        if (g_AdminRuntimeMode == 1 &&
                            g_SettingsEngine &&
                            !g_SettingsEngine->IsAdminMonsterSyncConnected())
                        {
                            g_SettingsEngine->DisconnectAdminMonsterSync(true);
                            g_AdminRuntimeMode = 0;
                            SetAdminRuntimeStatus("Online connection lost. Offline mode restored.", true);
                        }

                        const char* runtimeModes[] = { "Offline", "Online" };
                        g_AdminRuntimeMode = std::clamp(g_AdminRuntimeMode, 0, 1);
                        ImGui::SetNextItemWidth(180.0f);
                        if (ImGui::BeginCombo("Mode", runtimeModes[g_AdminRuntimeMode]))
                        {
                            for (int i = 0; i < 2; ++i)
                            {
                                const bool selected = g_AdminRuntimeMode == i;
                                if (ImGui::Selectable(runtimeModes[i], selected))
                                    ApplyAdminRuntimeMode(i);
                                if (selected)
                                    ImGui::SetItemDefaultFocus();
                            }
                            ImGui::EndCombo();
                        }
                        if (g_AdminRuntimeStatusError)
                            ImGui::TextColored(ImVec4(1.0f, 0.36f, 0.30f, 1.0f), "%s", g_AdminRuntimeStatus.c_str());
                        else
                            ImGui::TextDisabled("%s", g_AdminRuntimeStatus.c_str());
                        ImGui::Separator();

                        DrawToggleRow("showHud", "Game HUD", g_AdminSettings.showHud);
                        DrawToggleRow("showMinimap", "Minimap", g_AdminSettings.showMinimap);
                        DrawToggleRow("layoutHotkeys", "UI layout hotkeys", g_AdminSettings.layoutHotkeys);
                        {
                            g_AdminSettings.maxFps = NormalizeAdminMaxFps(g_AdminSettings.maxFps);
                            std::string preview = std::to_string(g_AdminSettings.maxFps) + " FPS";
                            if (ImGui::BeginCombo("Max FPS", preview.c_str()))
                            {
                                for (int option : kAdminMaxFpsOptions)
                                {
                                    const bool selected = g_AdminSettings.maxFps == option;
                                    std::string label = std::to_string(option) + " FPS";
                                    if (ImGui::Selectable(label.c_str(), selected))
                                    {
                                        g_AdminSettings.maxFps = option;
                                        SaveAdminSettings();
                                        ApplyAdminSettings(g_SettingsEngine);
                                    }
                                    if (selected)
                                        ImGui::SetItemDefaultFocus();
                                }
                                ImGui::EndCombo();
                            }
                        }

                        if (g_SettingsEngine)
                        {
                            bool profilerVisible = g_SettingsEngine->IsFrameProfilerVisible();
                            if (ImGui::Checkbox("Frame profiler overlay", &profilerVisible))
                                g_SettingsEngine->SetFrameProfilerVisible(profilerVisible);

                            const auto& profiler = g_SettingsEngine->GetFrameProfilerSnapshot();
                            ImGui::Text("Frame %.2f ms (%.0f FPS)", profiler.FrameMs, profiler.Fps);
                            ImGui::Text("Scene draw %.2f | Scene update %.2f", profiler.SceneDrawMs, profiler.SceneUpdateMs);
                            ImGui::Text("Visibility %.2f | Decals/effects %.2f", profiler.VisibilityMs, profiler.DecalAndEffectsMs);
                            ImGui::Text("Editor UI %.2f | Game UI %.2f | Present %.2f", profiler.EditorUiMs, profiler.GameUiMs, profiler.PresentMs);
                        }

                        ImGui::Separator();
                        ImGui::TextDisabled("Game mode");
                        if (g_SettingsEngine)
                        {
                            const int gameMode = g_SettingsEngine->GetGameMode();
                            auto gameModeButton = [&](const char* label, int mode)
                            {
                                const bool active = gameMode == mode;
                                if (active)
                                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.46f, 0.42f, 1.0f));
                                if (ImGui::Button(label))
                                    g_SettingsEngine->SetGameMode(mode);
                                if (active)
                                    ImGui::PopStyleColor();
                            };

                            gameModeButton("0 Normal", 0);
                            ImGui::SameLine();
                            gameModeButton("1 Fly", 1);
                            ImGui::SameLine();
                            gameModeButton("2 Top-down", 2);
                        }
                        else
                        {
                            ImGui::TextDisabled("Engine is not ready.");
                        }

                        ImGui::Separator();
                        ImGui::TextDisabled("Render distances");
                        auto& dist = g_AdminSettings.renderDistance;
                        DrawRenderDistanceRow("Buildings", dist.BuildingDistance, 50.0f, 3000.0f);
                        DrawRenderDistanceRow("Trees", dist.TreeDistance, 50.0f, 3000.0f);
                        DrawRenderDistanceRow("Bushes", dist.BushDistance, 25.0f, 2000.0f);
                        DrawRenderDistanceRow("Rocks", dist.RockDistance, 25.0f, 2000.0f);
                        DrawRenderDistanceRow("NPCs", dist.NpcDistance, 25.0f, 2000.0f);
                        DrawRenderDistanceRow("Citizens", dist.CitizenDistance, 25.0f, 2000.0f);
                        DrawRenderDistanceRow("Players", dist.PlayerDistance, 25.0f, 2000.0f);
                        DrawRenderDistanceRow("Small props", dist.SmallPropDistance, 25.0f, 2000.0f);
                        DrawRenderDistanceRow("Grass", dist.GrassDistance, 10.0f, 1500.0f);
                        DrawRenderDistanceRow("Fade range", dist.FadeRange, 1.0f, 500.0f);
                        DrawRenderDistanceRow("Preload extra", dist.PreloadExtraDistance, 0.0f, 1500.0f);
                        DrawRenderDistanceRow("Unload extra", dist.UnloadExtraDistance, 0.0f, 1500.0f);
                        if (ImGui::Button("Reset render distances"))
                        {
                            ResetAdminRenderDistanceSettings();
                            SaveAdminSettings();
                            if (g_SettingsEngine)
                                ApplyAdminPerformanceProfile(*g_SettingsEngine);
                        }

                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Editors"))
                    {
                        ImGui::BeginChild("EditorSettingsScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                        ImGui::TextDisabled("Open editor tools without pressing H or G.");
                        ImGui::Spacing();

                        if (g_SettingsEngine)
                        {
                            bool vegetationOpen = g_SettingsEngine->IsVegetationEditorOpen();
                            if (ImGui::Checkbox("Vegetation / Decal editor", &vegetationOpen))
                                g_SettingsEngine->SetVegetationEditorOpen(vegetationOpen);

                            bool npcOpen = g_SettingsEngine->IsNpcEditorOpen();
                            if (ImGui::Checkbox("NPC editor", &npcOpen))
                                g_SettingsEngine->SetNpcEditorOpen(npcOpen);

							ImGui::Separator();
							ImGui::TextDisabled("Selected object controls");
							ImGui::BulletText("Q / E rotates the selected vegetation object.");
							ImGui::BulletText("Num + / Num - scales the selected vegetation object.");

							ImGui::Spacing();
							if (ImGui::Button("Close editors"))
                            {
                                g_SettingsEngine->SetVegetationEditorOpen(false);
                                g_SettingsEngine->SetMonsterEditorOpen(false);
                                g_SettingsEngine->SetNpcEditorOpen(false);
                            }
                        }
                        else
                        {
                            ImGui::TextDisabled("Engine is not ready.");
                        }

                        ImGui::Separator();
                        ImGui::TextDisabled("Monster controls are under Monster.");
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    ImGuiTabItemFlags monsterTabFlags = g_SelectMonsterSettingsTab ? ImGuiTabItemFlags_SetSelected : 0;
                    if (ImGui::BeginTabItem("Monster", nullptr, monsterTabFlags))
                    {
                        g_SelectMonsterSettingsTab = false;
                        DrawMonsterDbAdminPanel();
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Skills"))
                    {
                        DrawSkillDbAdminPanel();
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Test"))
                    {
                        ImGui::BeginChild("TestSettingsScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                        ImGui::TextDisabled("Character progression test");
                        ImGui::SetNextItemWidth(160.0f);
                        if (ImGui::InputInt("Character ID", &g_TestCharacterId))
                            g_TestCharacterId = (std::max)(1, g_TestCharacterId);

                        ImGui::SetNextItemWidth(120.0f);
                        if (ImGui::InputInt("Levels", &g_TestLevelAmount))
                            g_TestLevelAmount = std::clamp(g_TestLevelAmount, 1, 10);

                        if (ImGui::Button("Offline +1 Level"))
                        {
                            g_TestLevelAmount = 1;
                            RunOfflineLevelUpTest();
                        }
                        ImGui::SameLine();
                        if (ImGui::Button("Offline Apply"))
                            RunOfflineLevelUpTest();

                        ImGui::Separator();
                        ImGui::TextDisabled("DB/API test");
                        if (ImGui::Button("DB +1 Level"))
                        {
                            g_TestLevelAmount = 1;
                            RunLevelUpTest();
                        }
                        ImGui::SameLine();
                        if (ImGui::Button("DB Apply"))
                            RunLevelUpTest();

                        ImGui::Spacing();
                        if (g_TestLevelStatusError)
                            ImGui::TextColored(ImVec4(1.0f, 0.36f, 0.30f, 1.0f), "%s", g_TestLevelStatus.c_str());
                        else
                            ImGui::TextWrapped("%s", g_TestLevelStatus.c_str());

                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Objects"))
                    {
                        ImGui::BeginChild("ObjectSettingsScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                        if (g_SettingsEngine)
                        {
                            bool editorOpen = g_SettingsEngine->IsVegetationEditorOpen();
                            if (ImGui::Checkbox("Show scene object overlay", &editorOpen))
                                g_SettingsEngine->SetVegetationEditorOpen(editorOpen);

                            ImGui::Text("Placed objects: %d", g_SettingsEngine->GetPlacedObjectCount());
                            ImGui::Text("Categories: %d", g_SettingsEngine->GetObjectCategoryCount());

                            if (ImGui::Button("Rescan objects"))
                                g_SettingsEngine->ReloadObjectCatalog();
                            ImGui::SameLine();
                            if (ImGui::Button("Save objects"))
                                g_SettingsEngine->SaveObjectsAndScales();

                            if (g_SettingsEngine->IsObjectPlaceMode())
                                ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.72f, 1.0f), "Click terrain outside Settings to place once.");

                            ImGui::Separator();

                            auto drawObjectFile = [](int catIdx, int subIdx, int fileIdx)
                            {
                                ImGui::PushID(catIdx * 100000 + (subIdx + 1) * 1000 + fileIdx);
                                std::string name = g_SettingsEngine->GetObjectFileName(catIdx, subIdx, fileIdx);
                                if (name.empty())
                                    name = "Object";
                                const bool selected = g_SettingsEngine->IsObjectFileSelected(catIdx, subIdx, fileIdx);
                                if (ImGui::Selectable(name.c_str(), selected))
                                    g_SettingsEngine->SelectObjectCatalogFile(catIdx, subIdx, fileIdx);

                                std::string path = g_SettingsEngine->GetObjectFilePath(catIdx, subIdx, fileIdx);
                                if (!path.empty())
                                    ImGui::TextDisabled("%s", path.c_str());

                                float scale = g_SettingsEngine->GetObjectFileScale(catIdx, subIdx, fileIdx);
                                ImGui::SetNextItemWidth(140.0f);
                                if (ImGui::DragFloat("Scale", &scale, 0.001f, 0.001f, 10.0f, "%.3f"))
                                    g_SettingsEngine->SetObjectCatalogFileScale(catIdx, subIdx, fileIdx, scale);
                                ImGui::Separator();
                                ImGui::PopID();
                            };

                            const int categoryCount = g_SettingsEngine->GetObjectCategoryCount();
                            for (int ci = 0; ci < categoryCount; ++ci)
                            {
                                std::string category = g_SettingsEngine->GetObjectCategoryName(ci);
                                if (category.empty())
                                    category = "Category";
                                if (ImGui::TreeNode(category.c_str()))
                                {
                                    const int directCount = g_SettingsEngine->GetObjectCategoryFileCount(ci);
                                    for (int fi = 0; fi < directCount; ++fi)
                                        drawObjectFile(ci, -1, fi);

                                    const int subCount = g_SettingsEngine->GetObjectCategorySubFolderCount(ci);
                                    for (int si = 0; si < subCount; ++si)
                                    {
                                        std::string subName = g_SettingsEngine->GetObjectSubFolderName(ci, si);
                                        if (subName.empty())
                                            subName = "Folder";
                                        if (ImGui::TreeNode(subName.c_str()))
                                        {
                                            const int fileCount = g_SettingsEngine->GetObjectSubFolderFileCount(ci, si);
                                            for (int fi = 0; fi < fileCount; ++fi)
                                                drawObjectFile(ci, si, fi);
                                            ImGui::TreePop();
                                        }
                                    }

                                    ImGui::TreePop();
                                }
                            }
                        }
                        else
                        {
                            ImGui::TextDisabled("Engine is not ready.");
                        }
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Decals"))
                    {
                        ImGui::BeginChild("DecalSettingsScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                        if (g_SettingsEngine)
                        {
                            bool editorOpen = g_SettingsEngine->IsVegetationEditorOpen();
                            if (ImGui::Checkbox("Show decal scene overlay", &editorOpen))
                                g_SettingsEngine->SetVegetationEditorOpen(editorOpen);

                            ImGui::Text("Placement decals: %d", g_SettingsEngine->GetDecalPlacementCount());
                            ImGui::Text("Active textures: %d", g_SettingsEngine->GetActiveDecalTextureCount());

                            if (ImGui::Button("Save decals"))
                                g_SettingsEngine->SaveDecalsFromSettings();
                            ImGui::SameLine();
                            if (ImGui::Button("Reload decals"))
                                g_SettingsEngine->ReloadDecalsFromSettings();

                            ImGui::Separator();
                            ImGui::TextDisabled("Brush");
                            int shape = g_SettingsEngine->GetDecalBrushShape();
                            const char* shapeNames[] = { "Circle", "Square", "Diamond", "Ellipse", "Trapezoid" };
                            for (int i = 0; i < 5; ++i)
                            {
                                if (i > 0)
                                    ImGui::SameLine();
                                if (ImGui::RadioButton(shapeNames[i], shape == i))
                                {
                                    shape = i;
                                    g_SettingsEngine->SetDecalBrushShapeFromSettings(i);
                                }
                            }

                            bool spray = g_SettingsEngine->IsDecalBrushSpray();
                            if (ImGui::Checkbox("Spray", &spray))
                                g_SettingsEngine->SetDecalBrushSprayFromSettings(spray);

                            float decalSize = g_SettingsEngine->GetDecalSize();
                            if (ImGui::DragFloat("Brush size", &decalSize, 0.05f, 0.166667f, 24.0f, "%.3f"))
                                g_SettingsEngine->SetDecalSizeFromSettings(decalSize);

                            ImGui::Separator();
                            ImGui::TextDisabled("Textures");
                            const int texCount = g_SettingsEngine->GetActiveDecalTextureCount();
                            if (texCount == 0)
                            {
                                ImGui::TextWrapped("No active decal textures. Use F6 / splat layer setup first.");
                            }
                            else
                            {
                                ImGui::BeginChild("DecalTextureList", ImVec2(0, 260), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                                for (int i = 0; i < texCount; ++i)
                                {
                                    std::string texName = g_SettingsEngine->GetActiveDecalTextureName(i);
                                    if (texName.empty())
                                        texName = "Texture";
                                    if (ImGui::Selectable(texName.c_str(), g_SettingsEngine->IsDecalTextureSelected(i)))
                                        g_SettingsEngine->SelectDecalTextureByPanelIndex(i);
                                }
                                ImGui::EndChild();
                            }

                            if (g_SettingsEngine->IsDecalPlaceMode())
                                ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.72f, 1.0f), "Close Settings, then paint on terrain with the selected decal.");
                        }
                        else
                        {
                            ImGui::TextDisabled("Engine is not ready.");
                        }
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Equipment"))
                    {
                        ImGui::BeginChild("EquipmentPreviewScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                        ImGui::TextDisabled("Offline Hunter equipment preview.");
                        ImGui::Spacing();

                        if (g_SettingsEngine)
                        {
                            ImGui::TextDisabled("Weapon");
                            int weaponEffectPreset = g_SettingsEngine->GetWeaponEffectPreset();
                            if (weaponEffectPreset < 0 ||
                                weaponEffectPreset >= static_cast<int>(kWeaponEffectLabels.size()))
                            {
                                weaponEffectPreset = 0;
                            }

                            if (ImGui::BeginCombo("Weapon effect", kWeaponEffectLabels[weaponEffectPreset]))
                            {
                                for (int i = 0; i < static_cast<int>(kWeaponEffectLabels.size()); ++i)
                                {
                                    const bool selected = (weaponEffectPreset == i);
                                    if (ImGui::Selectable(kWeaponEffectLabels[i], selected))
                                    {
                                        const bool ok = g_SettingsEngine->SetWeaponEffectPreset(i);
                                        g_EquipmentPreviewStatus =
                                            ok
                                                ? std::string("Weapon effect: ") + kWeaponEffectLabels[i]
                                                : std::string("Weapon effect queued, player weapon effect component is not ready.");
                                        g_EquipmentPreviewStatusError = !ok;
                                        DbgF("[AdminPanel] %s", g_EquipmentPreviewStatus.c_str());
                                    }
                                    if (selected)
                                        ImGui::SetItemDefaultFocus();
                                }
                                ImGui::EndCombo();
                            }

                            ImGui::Separator();
                            ImGui::TextDisabled("Equipment");
                            if (ImGui::Button("Apply Hunter equipment"))
                            {
                                std::wstring message;
                                const bool ok = g_SettingsEngine->ApplyOfflineEquipmentPreview("hunter", message);
                                g_EquipmentPreviewStatus = WideToUtf8(message);
                                g_EquipmentPreviewStatusError = !ok;
                                if (ok)
                                {
                                    for (auto& slot : g_EquipmentPreviewSlots)
                                        slot.equipped = true;
                                }
                                DbgF("[AdminPanel] %s", g_EquipmentPreviewStatus.c_str());
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Clear equipment"))
                            {
                                std::wstring message;
                                const bool ok = g_SettingsEngine->ApplyOfflineEquipmentPreview("clear", message);
                                g_EquipmentPreviewStatus = WideToUtf8(message);
                                g_EquipmentPreviewStatusError = !ok;
                                if (ok)
                                {
                                    for (auto& slot : g_EquipmentPreviewSlots)
                                        slot.equipped = false;
                                }
                                DbgF("[AdminPanel] %s", g_EquipmentPreviewStatus.c_str());
                            }

                            ImGui::Separator();
                            ImGui::TextDisabled("Parts");
                            for (auto& slot : g_EquipmentPreviewSlots)
                            {
                                bool equipped = slot.equipped;
                                if (ImGui::Checkbox(slot.label, &equipped))
                                {
                                    std::wstring message;
                                    const bool ok = g_SettingsEngine->ApplyOfflineEquipmentPartPreview("hunter", slot.id, equipped, message);
                                    g_EquipmentPreviewStatus = WideToUtf8(message);
                                    g_EquipmentPreviewStatusError = !ok;
                                    if (ok)
                                        slot.equipped = equipped;
                                    DbgF("[AdminPanel] %s", g_EquipmentPreviewStatus.c_str());
                                }
                            }

                            if (!g_EquipmentPreviewStatus.empty())
                            {
                                ImGui::Separator();
                                const ImVec4 color = g_EquipmentPreviewStatusError
                                    ? ImVec4(1.0f, 0.35f, 0.25f, 1.0f)
                                    : ImVec4(0.55f, 0.95f, 0.55f, 1.0f);
                                ImGui::TextColored(color, "%s", g_EquipmentPreviewStatus.c_str());
                            }
                        }
                        else
                        {
                            ImGui::TextDisabled("Engine is not ready.");
                        }

                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Citizens"))
                    {
                        ImGui::BeginChild("CitizenSettingsScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                        if (g_SettingsEngine)
                        {
                            bool editorOpen = g_SettingsEngine->IsCitizenEditorOpen();
                            if (ImGui::Checkbox("Show citizen scene overlay", &editorOpen))
                                g_SettingsEngine->SetCitizenEditorOpen(editorOpen);

                            bool simEnabled = g_SettingsEngine->AreCitizensSimulationEnabled();
                            if (ImGui::Checkbox("Runtime walking and social pauses", &simEnabled))
                                g_SettingsEngine->SetCitizensSimulationEnabled(simEnabled);

                            ImGui::Separator();
                            const int citizenCount = g_SettingsEngine->GetCitizenCount();
                            int humanCitizenCount = 0;
                            int standingCitizenCount = 0;
                            int walkingCitizenCount = 0;
                            for (int i = 0; i < citizenCount; ++i)
                            {
                                if (g_SettingsEngine->GetCitizenIsAnimal(i))
                                    continue;
                                ++humanCitizenCount;
                                if (g_SettingsEngine->GetCitizenCanMove(i))
                                    ++walkingCitizenCount;
                                else
                                    ++standingCitizenCount;
                            }
                            ImGui::Text("Placed citizens: %d", humanCitizenCount);
                            ImGui::Text("Standing citizens: %d", standingCitizenCount);
                            ImGui::Text("Walking citizens: %d", walkingCitizenCount);
                            ImGui::Text("Roam locations: %d", g_SettingsEngine->GetCitizenRoamAreaCount());
                            ImGui::Text("Roam paths: %d", g_SettingsEngine->GetCitizenRoamPathCount());
                            ImGui::Text("Legacy roam points: %d", g_SettingsEngine->GetCitizenRoamPointCount());
                            ImGui::Text("Available models: %d", g_SettingsEngine->GetCitizenModelCount());

                            if (ImGui::Button("Save citizens.json"))
                                g_SettingsEngine->SaveCitizens();
                            ImGui::SameLine();
                            if (ImGui::Button("Reload JSON"))
                                g_SettingsEngine->ReloadCitizens();
                            if (ImGui::Button("Scan citizen assets"))
                                g_SettingsEngine->ReloadCitizenAssets();

                            ImGui::Separator();
                            ImGui::TextDisabled("Roam locations and paths");
                            bool roamMode = g_SettingsEngine->IsCitizenRoamPaintMode();
                            bool pathMode = g_SettingsEngine->IsCitizenRoamPathMode();
                            bool eraseMode = g_SettingsEngine->IsCitizenRoamEraseMode();
                            if (roamMode)
                                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.42f, 0.06f, 1.0f));
                            if (ImGui::Button("Place location"))
                                g_SettingsEngine->SetCitizenRoamPaintMode(true);
                            if (roamMode)
                                ImGui::PopStyleColor();
                            ImGui::SameLine();
                            if (pathMode)
                                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.08f, 0.36f, 0.55f, 1.0f));
                            if (ImGui::Button("Draw path"))
                                g_SettingsEngine->SetCitizenRoamPathMode(true);
                            if (pathMode)
                                ImGui::PopStyleColor();
                            ImGui::SameLine();
                            if (eraseMode)
                                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.12f, 0.08f, 1.0f));
                            if (ImGui::Button("Erase"))
                                g_SettingsEngine->SetCitizenRoamEraseMode(true);
                            if (eraseMode)
                                ImGui::PopStyleColor();
                            if (roamMode || pathMode || eraseMode)
                            {
                                ImGui::SameLine();
                                ImGui::TextColored(
                                    eraseMode ? ImVec4(1.0f, 0.28f, 0.16f, 1.0f) :
                                        (pathMode ? ImVec4(0.32f, 0.9f, 1.0f, 1.0f) : ImVec4(1.0f, 0.84f, 0.18f, 1.0f)),
                                    eraseMode ? "Erase active" : (pathMode ? "Path active" : "Location active"));
                            }

                            float roamBrushRadius = g_SettingsEngine->GetCitizenRoamBrushRadius();
                            if (ImGui::DragFloat("Location radius", &roamBrushRadius, 0.25f, 0.75f, 40.0f, "%.2f"))
                                g_SettingsEngine->SetCitizenRoamBrushRadius(roamBrushRadius);

                            if (ImGui::Button("Remove last location"))
                                g_SettingsEngine->RemoveLastCitizenRoamArea();
                            ImGui::SameLine();
                            if (ImGui::Button("Remove last path"))
                                g_SettingsEngine->RemoveLastCitizenRoamPath();
                            if (g_SettingsEngine->GetCitizenRoamPathCount() > 0)
                            {
                                ImGui::SameLine();
                                if (ImGui::Button("Clear paths"))
                                    g_SettingsEngine->ClearCitizenRoamPaths();
                            }
                            if (g_SettingsEngine->GetCitizenRoamPointCount() > 0)
                            {
                                if (ImGui::Button("Remove legacy point"))
                                    g_SettingsEngine->RemoveLastCitizenRoamPoint();
                                ImGui::SameLine();
                                if (ImGui::Button("Clear legacy points"))
                                    g_SettingsEngine->ClearCitizenRoamPoints();
                            }
                            if (roamMode || pathMode || eraseMode)
                                ImGui::TextColored(
                                    eraseMode ? ImVec4(1.0f, 0.28f, 0.16f, 1.0f) :
                                        (pathMode ? ImVec4(0.32f, 0.9f, 1.0f, 1.0f) : ImVec4(1.0f, 0.84f, 0.18f, 1.0f)),
                                    eraseMode ? "Erase locations and connected paths on the scene." :
                                        (pathMode ? "Click locations to connect paths. Empty clicks create and chain a location." :
                                                    "Click terrain to place yellow citizen locations."));

                            ImGui::Separator();
                            ImGui::TextDisabled("Citizens");
                            int selectedCitizen = g_SettingsEngine->GetSelectedCitizenIndex();
                            auto drawCitizenList = [&](const char* title, const char* childId, bool moving)
                            {
                                ImGui::Text("%s", title);
                                if (ImGui::BeginChild(childId, ImVec2(0, 92), true, ImGuiWindowFlags_AlwaysVerticalScrollbar))
                                {
                                    for (int i = 0; i < citizenCount; ++i)
                                    {
                                        if (g_SettingsEngine->GetCitizenIsAnimal(i))
                                            continue;
                                        if (g_SettingsEngine->GetCitizenCanMove(i) != moving)
                                            continue;
                                        std::string label = g_SettingsEngine->GetCitizenName(i);
                                        if (label.empty())
                                            label = "Citizen";
                                        label += " #" + std::to_string(i + 1);
                                        if (ImGui::Selectable(label.c_str(), selectedCitizen == i))
                                        {
                                            g_SettingsEngine->SetSelectedCitizenIndex(i);
                                            selectedCitizen = i;
                                        }
                                    }
                                }
                                ImGui::EndChild();
                            };
                            drawCitizenList("Standing citizens", "StandingCitizenList", false);
                            drawCitizenList("Walking citizens", "WalkingCitizenList", true);

                            if (selectedCitizen >= 0 && selectedCitizen < citizenCount &&
                                !g_SettingsEngine->GetCitizenIsAnimal(selectedCitizen))
                            {
                                bool canMove = g_SettingsEngine->GetCitizenCanMove(selectedCitizen);
                                ImGui::TextDisabled("Behavior");
                                const bool standingActive = !canMove;
                                if (standingActive)
                                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.42f, 0.34f, 0.12f, 1.0f));
                                if (ImGui::Button("Standing"))
                                {
                                    g_SettingsEngine->SetCitizenCanMove(selectedCitizen, false);
                                    g_SettingsEngine->SetCitizenAllowSocial(selectedCitizen, false);
                                    canMove = false;
                                }
                                if (standingActive)
                                    ImGui::PopStyleColor();
                                ImGui::SameLine();
                                const bool walkingActive = canMove;
                                if (walkingActive)
                                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.38f, 0.32f, 1.0f));
                                if (ImGui::Button("Walking"))
                                {
                                    g_SettingsEngine->SetCitizenCanMove(selectedCitizen, true);
                                    g_SettingsEngine->SetCitizenAllowSocial(selectedCitizen, true);
                                    canMove = true;
                                }
                                if (walkingActive)
                                    ImGui::PopStyleColor();

                                bool social = g_SettingsEngine->GetCitizenAllowSocial(selectedCitizen);
                                if (ImGui::Checkbox("Can interact socially", &social))
                                    g_SettingsEngine->SetCitizenAllowSocial(selectedCitizen, social);

                                float speed = g_SettingsEngine->GetCitizenWalkSpeed(selectedCitizen);
                                if (ImGui::DragFloat("Walk speed", &speed, 0.05f, 0.2f, 4.0f, "%.2f"))
                                    g_SettingsEngine->SetCitizenWalkSpeed(selectedCitizen, speed);

                                float scale = g_SettingsEngine->GetCitizenScale(selectedCitizen);
                                if (ImGui::DragFloat("Scale", &scale, 0.001f, 0.001f, 1.0f, "%.3f"))
                                    g_SettingsEngine->SetCitizenScale(selectedCitizen, scale);

                                if (ImGui::Button("Delete selected citizen"))
                                    g_SettingsEngine->RemoveSelectedCitizen();
                            }
                            else
                            {
                                ImGui::TextDisabled("Select a human citizen in the scene or from the list.");
                            }

                            ImGui::Separator();
                            ImGui::TextDisabled("Models");
                            const int modelCount = g_SettingsEngine->GetCitizenModelCount();
                            const int selectedModel = g_SettingsEngine->GetSelectedCitizenModelIndex();
                            const bool placingModel = g_SettingsEngine->IsCitizenPlaceMode() &&
                                !g_SettingsEngine->IsCitizenPlaceAnimal();
                            const bool placingWalking = g_SettingsEngine->IsCitizenPlaceWalking();
                            if (ImGui::BeginChild("CitizenModelList", ImVec2(0, 190), true, ImGuiWindowFlags_AlwaysVerticalScrollbar))
                            {
                                for (int i = 0; i < modelCount; ++i)
                                {
                                    std::string modelName = g_SettingsEngine->GetCitizenModelName(i);
                                    if (modelName.empty())
                                        modelName = "Model";
                                    ImGui::PushID(i);
                                    ImGui::TextUnformatted(modelName.c_str());
                                    if (ImGui::SmallButton("Place standing"))
                                        g_SettingsEngine->SetCitizenPlaceModelIndex(i, false);
                                    ImGui::SameLine();
                                    if (ImGui::SmallButton("Place walking"))
                                        g_SettingsEngine->SetCitizenPlaceModelIndex(i, true);
                                    if (placingModel && selectedModel == i)
                                    {
                                        ImGui::SameLine();
                                        ImGui::TextColored(
                                            placingWalking ? ImVec4(0.45f, 1.0f, 0.72f, 1.0f) : ImVec4(1.0f, 0.84f, 0.18f, 1.0f),
                                            placingWalking ? "Walking placement" : "Standing placement");
                                    }
                                    ImGui::Separator();
                                    ImGui::PopID();
                                }
                            }
                            ImGui::EndChild();
                            if (placingModel)
                                ImGui::TextColored(
                                    placingWalking ? ImVec4(0.45f, 1.0f, 0.72f, 1.0f) : ImVec4(1.0f, 0.84f, 0.18f, 1.0f),
                                    placingWalking
                                        ? "Click terrain outside Settings to place a walking citizen."
                                        : "Click terrain outside Settings to place a standing citizen.");

                            ImGui::Separator();
                            std::string status = g_SettingsEngine->GetCitizenStatusText();
                            if (!status.empty())
                                ImGui::TextWrapped("%s", status.c_str());
                        }
                        else
                        {
                            ImGui::TextDisabled("Engine is not ready.");
                        }
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Animals"))
                    {
                        ImGui::BeginChild("AnimalSettingsScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                        if (g_SettingsEngine)
                        {
                            bool editorOpen = g_SettingsEngine->IsCitizenEditorOpen();
                            if (ImGui::Checkbox("Show animal scene overlay", &editorOpen))
                                g_SettingsEngine->SetCitizenEditorOpen(editorOpen);

                            bool simEnabled = g_SettingsEngine->AreCitizensSimulationEnabled();
                            if (ImGui::Checkbox("Runtime animal walking", &simEnabled))
                                g_SettingsEngine->SetCitizensSimulationEnabled(simEnabled);

                            ImGui::Separator();
                            const int citizenCount = g_SettingsEngine->GetCitizenCount();
                            const int animalCount = g_SettingsEngine->GetAnimalCount();
                            int walkingAnimalCount = 0;
                            int standingAnimalCount = 0;
                            for (int i = 0; i < citizenCount; ++i)
                            {
                                if (!g_SettingsEngine->GetCitizenIsAnimal(i))
                                    continue;
                                if (g_SettingsEngine->GetCitizenCanMove(i))
                                    ++walkingAnimalCount;
                                else
                                    ++standingAnimalCount;
                            }
                            ImGui::Text("Placed animals: %d", animalCount);
                            ImGui::Text("Walking animals: %d", walkingAnimalCount);
                            ImGui::Text("Standing animals: %d", standingAnimalCount);
                            ImGui::Text("Animal locations: %d", g_SettingsEngine->GetAnimalLocationCount());
                            ImGui::Text("Available animal models: %d", g_SettingsEngine->GetAnimalModelCount());

                            if (ImGui::Button("Save animals.json"))
                                g_SettingsEngine->SaveAnimals();
                            ImGui::SameLine();
                            if (ImGui::Button("Reload animals JSON"))
                                g_SettingsEngine->ReloadAnimals();
                            if (ImGui::Button("Scan animal assets"))
                                g_SettingsEngine->ReloadCitizenAssets();

                            ImGui::Separator();
                            ImGui::TextDisabled("Animal locations");
                            bool locationMode = g_SettingsEngine->IsAnimalLocationPlaceMode();
                            if (locationMode)
                                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.95f, 0.64f, 0.12f, 0.70f));
                            if (ImGui::Button(locationMode ? "Location placing on" : "Place location"))
                                g_SettingsEngine->SetAnimalLocationPlaceMode(!locationMode);
                            if (locationMode)
                                ImGui::PopStyleColor();
                            ImGui::SameLine();
                            if (ImGui::Button("Remove last location"))
                                g_SettingsEngine->RemoveLastAnimalLocation();
                            if (g_SettingsEngine->GetAnimalLocationCount() > 0)
                            {
                                ImGui::SameLine();
                                if (ImGui::Button("Clear animal locations"))
                                    g_SettingsEngine->ClearAnimalLocations();
                            }
                            float animalLocationRadius = g_SettingsEngine->GetAnimalLocationRadius();
                            if (ImGui::DragFloat("Animal location radius", &animalLocationRadius, 0.25f, 0.75f, 40.0f, "%.2f"))
                                g_SettingsEngine->SetAnimalLocationRadius(animalLocationRadius);

                            ImGui::Separator();
                            ImGui::TextDisabled("Animals");
                            int selectedCitizen = g_SettingsEngine->GetSelectedCitizenIndex();
                            if (ImGui::BeginChild("AnimalList", ImVec2(0, 150), true, ImGuiWindowFlags_AlwaysVerticalScrollbar))
                            {
                                for (int i = 0; i < citizenCount; ++i)
                                {
                                    if (!g_SettingsEngine->GetCitizenIsAnimal(i))
                                        continue;
                                    std::string label = g_SettingsEngine->GetCitizenName(i);
                                    if (label.empty())
                                        label = "Animal";
                                    label += " #" + std::to_string(i + 1);
                                    if (ImGui::Selectable(label.c_str(), selectedCitizen == i))
                                    {
                                        g_SettingsEngine->SetSelectedCitizenIndex(i);
                                        selectedCitizen = i;
                                    }
                                }
                            }
                            ImGui::EndChild();

                            if (selectedCitizen >= 0 && selectedCitizen < citizenCount &&
                                g_SettingsEngine->GetCitizenIsAnimal(selectedCitizen))
                            {
                                bool canMove = g_SettingsEngine->GetCitizenCanMove(selectedCitizen);
                                if (ImGui::Checkbox("Can walk", &canMove))
                                    g_SettingsEngine->SetCitizenCanMove(selectedCitizen, canMove);

                                float speed = g_SettingsEngine->GetCitizenWalkSpeed(selectedCitizen);
                                if (ImGui::DragFloat("Walk speed", &speed, 0.05f, 0.2f, 4.0f, "%.2f"))
                                    g_SettingsEngine->SetCitizenWalkSpeed(selectedCitizen, speed);

                                float scale = g_SettingsEngine->GetCitizenScale(selectedCitizen);
                                if (ImGui::DragFloat("Scale", &scale, 0.0005f, 0.001f, 0.2f, "%.4f"))
                                    g_SettingsEngine->SetCitizenScale(selectedCitizen, scale);

                                if (ImGui::Button("Delete selected animal"))
                                    g_SettingsEngine->RemoveSelectedCitizen();
                            }
                            else
                            {
                                ImGui::TextDisabled("Select an animal in the scene or from the list.");
                            }

                            ImGui::Separator();
                            ImGui::TextDisabled("Animal FBX files");
                            const int modelCount = g_SettingsEngine->GetAnimalModelCount();
                            const int selectedModel = g_SettingsEngine->GetSelectedAnimalModelIndex();
                            const bool placingAnimal = g_SettingsEngine->IsCitizenPlaceMode() &&
                                g_SettingsEngine->IsCitizenPlaceAnimal();
                            if (ImGui::BeginChild("AnimalModelList", ImVec2(0, 190), true, ImGuiWindowFlags_AlwaysVerticalScrollbar))
                            {
                                for (int i = 0; i < modelCount; ++i)
                                {
                                    std::string modelName = g_SettingsEngine->GetAnimalModelName(i);
                                    if (modelName.empty())
                                        modelName = "<missing fbx>";
                                    ImGui::PushID(i);
                                    const bool selectedFbx = placingAnimal && selectedModel == i;
                                    if (ImGui::Selectable(modelName.c_str(), selectedFbx))
                                        g_SettingsEngine->SetAnimalPlaceModelIndex(i);
                                    if (selectedFbx)
                                    {
                                        ImGui::SameLine();
                                        ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.72f, 1.0f), "placing");
                                    }
                                    ImGui::PopID();
                                }
                            }
                            ImGui::EndChild();
                            if (placingAnimal)
                                ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.72f, 1.0f),
                                    "Click terrain outside Settings to place an animal.");

                            ImGui::Separator();
                            std::string status = g_SettingsEngine->GetAnimalStatusText();
                            if (!status.empty())
                                ImGui::TextWrapped("%s", status.c_str());
                        }
                        else
                        {
                            ImGui::TextDisabled("Engine is not ready.");
                        }
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("NPCs"))
                    {
                        ImGui::BeginChild("NpcSettingsScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                        if (g_SettingsEngine)
                        {
                            bool editorOpen = g_SettingsEngine->IsNpcEditorOpen();
                            if (ImGui::Checkbox("Show NPC scene overlay", &editorOpen))
                                g_SettingsEngine->SetNpcEditorOpen(editorOpen);

                            ImGui::Separator();
                            const int npcCount = g_SettingsEngine->GetNpcCount();
                            const int modelCount = g_SettingsEngine->GetNpcModelCount();
                            ImGui::Text("Placed NPCs: %d", npcCount);
                            ImGui::Text("Available models: %d", modelCount);

                            if (ImGui::Button("Save npcs.json"))
                                g_SettingsEngine->SaveNpcs();
                            ImGui::SameLine();
                            if (ImGui::Button("Reload JSON##NpcReload"))
                                g_SettingsEngine->ReloadNpcs();
                            if (ImGui::Button("Scan NPC assets"))
                                g_SettingsEngine->ReloadNpcAssets();

                            ImGui::Separator();
                            ImGui::TextDisabled("Placed NPCs");
                            int selectedNpc = g_SettingsEngine->GetSelectedNpcIndex();
                            if (ImGui::BeginChild("NpcPlacedList", ImVec2(0, 150), true, ImGuiWindowFlags_AlwaysVerticalScrollbar))
                            {
                                for (int i = 0; i < npcCount; ++i)
                                {
                                    std::string label = g_SettingsEngine->GetNpcName(i);
                                    if (label.empty())
                                        label = "Npc";
                                    label += " #" + std::to_string(i + 1);
                                    if (ImGui::Selectable(label.c_str(), selectedNpc == i))
                                    {
                                        g_SettingsEngine->SetSelectedNpcIndex(i);
                                        selectedNpc = i;
                                    }
                                }
                            }
                            ImGui::EndChild();

                            if (selectedNpc >= 0 && selectedNpc < npcCount)
                            {
                                float scale = g_SettingsEngine->GetNpcScale(selectedNpc);
                                if (ImGui::DragFloat("Scale##NpcScale", &scale, 0.001f, 0.001f, 1.0f, "%.3f"))
                                    g_SettingsEngine->SetNpcScale(selectedNpc, scale);

                                float rotation = g_SettingsEngine->GetNpcRotationDegrees(selectedNpc);
                                if (ImGui::DragFloat("Rotation Y##NpcRotation", &rotation, 1.0f, 0.0f, 360.0f, "%.0f"))
                                    g_SettingsEngine->SetNpcRotationDegrees(selectedNpc, rotation);

                                DirectX::XMFLOAT3 modelRotation = g_SettingsEngine->GetNpcModelRotationOffset(selectedNpc);
                                float modelRotationOffset[3] = { modelRotation.x, modelRotation.y, modelRotation.z };
                                if (ImGui::DragFloat3("Model rot offset##NpcModelRotationOffset", modelRotationOffset, 1.0f, -180.0f, 180.0f, "%.0f deg"))
                                {
                                    g_SettingsEngine->SetNpcModelRotationOffset(selectedNpc, {
                                        modelRotationOffset[0],
                                        modelRotationOffset[1],
                                        modelRotationOffset[2]
                                    });
                                }

                                if (ImGui::Button("Delete selected NPC"))
                                    g_SettingsEngine->RemoveSelectedNpc();

                                ImGui::TextDisabled("M moves selected NPC in scene. Q/E rotates selected NPC.");
                            }
                            else
                            {
                                ImGui::TextDisabled("Select an NPC in the scene or from the list.");
                            }

                            ImGui::Separator();
                            ImGui::TextDisabled("Models");
                            const int selectedModel = g_SettingsEngine->GetSelectedNpcModelIndex();
                            const bool placingNpc = g_SettingsEngine->IsNpcPlaceMode();
                            if (ImGui::BeginChild("NpcModelList", ImVec2(0, 230), true, ImGuiWindowFlags_AlwaysVerticalScrollbar))
                            {
                                for (int i = 0; i < modelCount; ++i)
                                {
                                    std::string modelName = g_SettingsEngine->GetNpcModelName(i);
                                    if (modelName.empty())
                                        modelName = "Npc model";
                                    ImGui::PushID(i);
                                    ImGui::TextUnformatted(modelName.c_str());
                                    if (ImGui::SmallButton("Place T-Pose + Idle"))
                                        g_SettingsEngine->SetNpcPlaceModelIndex(i);
                                    if (placingNpc && selectedModel == i)
                                    {
                                        ImGui::SameLine();
                                        ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.78f, 1.0f), "Placement active");
                                    }
                                    ImGui::Separator();
                                    ImGui::PopID();
                                }
                            }
                            ImGui::EndChild();

                            if (placingNpc)
                                ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.78f, 1.0f), "Click terrain outside Settings to place a T-Pose + Idle NPC.");

                            ImGui::Separator();
                            std::string status = g_SettingsEngine->GetNpcStatusText();
                            if (!status.empty())
                                ImGui::TextWrapped("%s", status.c_str());
                        }
                        else
                        {
                            ImGui::TextDisabled("Engine is not ready.");
                        }
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Keys"))
                    {
                        ImGui::BeginChild("KeySettingsScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                        ImGui::TextDisabled("Turn individual hotkeys on or off.");
                        ImGui::Spacing();
                        DrawToggleRow("allHotkeys", "All hotkeys", g_AdminSettings.hotkeysEnabled);
                        ImGui::Separator();

                        for (const auto& key : kKeyToggles)
                        {
                            bool enabled = GetKeyEnabled(key.vk);
                            const std::string label = WideToUtf8(key.label);
                            if (ImGui::Checkbox(label.c_str(), &enabled))
                            {
                                SetKeyEnabled(key.vk, enabled);
                                SaveAdminSettings();
                                ApplyAdminSettings(g_SettingsEngine);
                            }
                        }
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Map"))
                    {
                        ImGui::BeginChild("MapSettingsScroll", ImVec2(0, 0), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                        DrawToggleRow("showPickerOnStartup", "Startup map picker", g_AdminSettings.showMapPickerOnStartup);
                        ImGui::TextDisabled("F3/F4/F6 are controlled under Keys.");
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    ImGui::EndTabBar();
                }
            }
            ImGui::End();

            if (!open)
                g_SettingsVisible = false;
        }

        ImGui::Render();
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }

    constexpr int kSplatLayerCount = 8;
    std::array<HWND, kSplatLayerCount> g_SplatCombos = {};
    std::array<std::string, kSplatLayerCount> g_SplatLayerNames = {};
    std::array<float, kSplatLayerCount> g_SplatLayerCoverage = {};
    std::vector<std::string> g_GroundTextureNames;
    bool g_SplatDialogDone = false;
    bool g_SplatDialogSaved = false;

    struct TestPrivateMessageSender
    {
        uint32_t id;
        const wchar_t* name;
    };

    void SendRandomPrivateMessage(HomecEngine& engine)
    {
        static const std::array<TestPrivateMessageSender, 6> kSenders = {{
            { 2001u, L"Eldrin" },
            { 2002u, L"Mira" },
            { 2003u, L"Kael" },
            { 2004u, L"Rhea" },
            { 2005u, L"Torin" },
            { 2006u, L"Sera" }
        }};
        static const std::array<const wchar_t*, 8> kMessages = {{
            L"Where are you right now?",
            L"Meet me near the town gate.",
            L"I found a rare drop for you.",
            L"Can you check the message panel?",
            L"Party invite coming in a minute.",
            L"Need help with a quick quest?",
            L"I am testing private messages.",
            L"Ping me when you are ready."
        }};
        static std::mt19937 rng(static_cast<unsigned int>(GetTickCount()));

        std::uniform_int_distribution<size_t> senderDist(0, kSenders.size() - 1);
        std::uniform_int_distribution<size_t> messageDist(0, kMessages.size() - 1);
        const auto& sender = kSenders[senderDist(rng)];
        const std::wstring message = kMessages[messageDist(rng)];

        engine.InjectDebugPrivateMessage(sender.id, sender.name, message);

        const std::wstring senderName(sender.name);
        const std::string senderNameUtf8 = WideToUtf8(senderName);
        const std::string messageUtf8 = WideToUtf8(message);
        DbgF("[AdminPanel] Test PM from %s: %s", senderNameUtf8.c_str(), messageUtf8.c_str());
    }

    bool IsConsoleToggleKey(WPARAM wParam, LPARAM lParam)
    {
        BYTE keyState[256] = {};
        if (!GetKeyboardState(keyState))
            return false;

        WCHAR translated[4] = {};
        const UINT scanCode = (lParam >> 16) & 0xFF;
        const int count = ToUnicode(static_cast<UINT>(wParam), scanCode, keyState, translated, 4, 0);
        if (count != 1)
            return false;

        const wchar_t ch = translated[0];
        return ch == L'"' || ch == L'\'' || ch == L'`';
    }

    // Mirrors MapManager::FindAssetsPath: walk up looking for Homec.Renderer/assets.
    fs::path FindAssetsPath()
    {
        fs::path dir = fs::current_path();
        for (int i = 0; i < 8; ++i)
        {
            fs::path cand = dir / "Homec.Renderer" / "assets";
            if (fs::exists(cand) && fs::is_directory(cand)) return cand;
            if (!dir.has_parent_path()) break;
            dir = dir.parent_path();
        }
        return fs::current_path().parent_path() / "Homec.Renderer" / "assets";
    }

    void ScanExportedMaps()
    {
        g_MapNames.clear();
        fs::path mapsDir = FindAssetsPath() / "Maps";
        if (!fs::exists(mapsDir)) return;
        std::error_code ec;
        for (auto& entry : fs::directory_iterator(mapsDir, ec))
        {
            if (!entry.is_directory()) continue;
            if (!fs::exists(entry.path() / "map.json")) continue;
            g_MapNames.push_back(entry.path().filename().string());
        }
        std::sort(g_MapNames.begin(), g_MapNames.end());
    }

    fs::path CurrentMapDir()
    {
        if (g_CurrentMap < 0 || g_CurrentMap >= (int)g_MapNames.size())
            return {};
        return FindAssetsPath() / "Maps" / g_MapNames[g_CurrentMap];
    }

    void AppendTextureNamesFromDir(const fs::path& dir)
    {
        if (!fs::exists(dir)) return;

        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(dir, ec))
        {
            if (!entry.is_regular_file()) continue;
            std::string ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext == ".png" || ext == ".jpg" || ext == ".jpeg")
                g_GroundTextureNames.push_back(entry.path().filename().string());
        }
    }

    void ScanGroundTextures()
    {
        g_GroundTextureNames.clear();
        fs::path texturesDir = FindAssetsPath() / "Textures";
        AppendTextureNamesFromDir(texturesDir / "Ground");
        AppendTextureNamesFromDir(texturesDir / "FloorTiles");
        std::sort(g_GroundTextureNames.begin(), g_GroundTextureNames.end());
        g_GroundTextureNames.erase(
            std::unique(g_GroundTextureNames.begin(), g_GroundTextureNames.end()),
            g_GroundTextureNames.end());
    }

    void ReadSplatLayers(const fs::path& mapDir)
    {
        g_SplatLayerNames.fill({});
        std::ifstream in(mapDir / "decals_layers.json");
        if (!in.is_open()) return;

        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        size_t key = text.find("\"layers\"");
        size_t open = (key == std::string::npos) ? std::string::npos : text.find('[', key);
        size_t close = (open == std::string::npos) ? std::string::npos : text.find(']', open);
        if (open == std::string::npos || close == std::string::npos) return;

        int layer = 0;
        for (size_t pos = open + 1; pos < close && layer < kSplatLayerCount;)
        {
            size_t q0 = text.find('"', pos);
            if (q0 == std::string::npos || q0 >= close) break;
            std::string value;
            bool escaped = false;
            size_t q1 = q0 + 1;
            for (; q1 < close; ++q1)
            {
                char ch = text[q1];
                if (escaped)
                {
                    value.push_back(ch);
                    escaped = false;
                }
                else if (ch == '\\')
                {
                    escaped = true;
                }
                else if (ch == '"')
                {
                    break;
                }
                else
                {
                    value.push_back(ch);
                }
            }
            if (q1 >= close) break;
            g_SplatLayerNames[layer++] = value;
            pos = q1 + 1;
        }
    }

    bool WriteSplatLayers(const fs::path& mapDir)
    {
        if (mapDir.empty()) return false;
        std::ofstream out(mapDir / "decals_layers.json", std::ios::trunc);
        if (!out.is_open()) return false;

        out << "{\n  \"layers\": [\n";
        for (int i = 0; i < kSplatLayerCount; ++i)
        {
            out << "    \"";
            for (char ch : g_SplatLayerNames[i])
            {
                if (ch == '"' || ch == '\\') out << '\\';
                out << ch;
            }
            out << "\"";
            if (i + 1 < kSplatLayerCount) out << ",";
            out << "\n";
        }
        out << "  ]\n}\n";
        return true;
    }

    void ReadSplatCoverage(const fs::path& mapDir)
    {
        g_SplatLayerCoverage.fill(0.0f);
        fs::path binFile = mapDir / "decals_splat.bin";
        if (!fs::exists(binFile)) return;

        std::ifstream in(binFile, std::ios::binary);
        if (!in.is_open()) return;

        int32_t width = 0;
        int32_t height = 0;
        in.read(reinterpret_cast<char*>(&width), sizeof(width));
        in.read(reinterpret_cast<char*>(&height), sizeof(height));
        if (!in || width <= 0 || height <= 0) return;

        const uintmax_t fileSize = fs::file_size(binFile);
        const size_t headerSize = sizeof(width) + sizeof(height);
        if (fileSize <= headerSize) return;

        const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
        const size_t payloadSize = static_cast<size_t>(fileSize - headerSize);
        if (pixelCount == 0 || payloadSize % pixelCount != 0) return;

        const size_t bytesPerPixel = payloadSize / pixelCount;
        std::vector<unsigned char> data(payloadSize);
        in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (in.gcount() != static_cast<std::streamsize>(data.size())) return;

        for (int layer = 0; layer < kSplatLayerCount; ++layer)
        {
            if (static_cast<size_t>(layer) >= bytesPerPixel) break;
            size_t painted = 0;
            for (size_t p = 0; p < pixelCount; ++p)
            {
                if (data[p * bytesPerPixel + layer] != 0)
                    ++painted;
            }
            g_SplatLayerCoverage[layer] = (pixelCount > 0)
                ? (100.0f * static_cast<float>(painted) / static_cast<float>(pixelCount))
                : 0.0f;
        }
    }

    void AddComboString(HWND combo, const std::string& value)
    {
        std::wstring w(value.begin(), value.end());
        SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)w.c_str());
    }

    int FindTextureOptionIndex(const std::string& value)
    {
        if (value.empty()) return 0;
        for (size_t i = 0; i < g_GroundTextureNames.size(); ++i)
            if (g_GroundTextureNames[i] == value) return (int)i + 1;
        return -1;
    }

    LRESULT CALLBACK SplatLayerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        switch (msg)
        {
        case WM_COMMAND:
            if (HIWORD(wParam) == BN_CLICKED && LOWORD(wParam) == 2001)
            {
                for (int i = 0; i < kSplatLayerCount; ++i)
                {
                    int sel = (int)SendMessageW(g_SplatCombos[i], CB_GETCURSEL, 0, 0);
                    if (sel <= 0)
                    {
                        g_SplatLayerNames[i].clear();
                    }
                    else if (sel - 1 < (int)g_GroundTextureNames.size())
                    {
                        g_SplatLayerNames[i] = g_GroundTextureNames[sel - 1];
                    }
                    else
                    {
                        wchar_t buf[MAX_PATH] = {};
                        SendMessageW(g_SplatCombos[i], CB_GETLBTEXT, sel, (LPARAM)buf);
                        std::wstring w(buf);
                        g_SplatLayerNames[i] = std::string(w.begin(), w.end());
                    }
                }
                g_SplatDialogSaved = true;
                g_SplatDialogDone = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (HIWORD(wParam) == BN_CLICKED && LOWORD(wParam) == 2002)
            {
                g_SplatDialogDone = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_CLOSE:
            g_SplatDialogDone = true;
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            g_SplatDialogDone = true;
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    bool ShowSplatLayerDialog(HINSTANCE hInstance, HWND owner)
    {
        fs::path mapDir = CurrentMapDir();
        if (mapDir.empty()) return false;

        ScanGroundTextures();
        ReadSplatLayers(mapDir);
        ReadSplatCoverage(mapDir);
        g_SplatDialogDone = false;
        g_SplatDialogSaved = false;

        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = SplatLayerProc;
        wc.hInstance = hInstance;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"HomecAdminSplatLayers";
        RegisterClassExW(&wc);

        const int W = 650, H = 390;
        RECT ownerRect{};
        GetWindowRect(owner, &ownerRect);
        int sx = ownerRect.left + 48;
        int sy = ownerRect.top + 48;

        std::wstring title = L"Splat Layers - ";
        if (g_CurrentMap >= 0 && g_CurrentMap < (int)g_MapNames.size())
        {
            std::wstring mapName(g_MapNames[g_CurrentMap].begin(), g_MapNames[g_CurrentMap].end());
            title += mapName;
        }

        HWND dlg = CreateWindowExW(
            WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
            wc.lpszClassName, title.c_str(),
            WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
            sx, sy, W, H, owner, nullptr, hInstance, nullptr);

        HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        HWND label = CreateWindowExW(0, L"STATIC", L"Choose the texture assigned to each terrain splat channel:",
            WS_CHILD | WS_VISIBLE, 16, 14, 590, 20, dlg, nullptr, hInstance, nullptr);
        SendMessageW(label, WM_SETFONT, (WPARAM)font, TRUE);

        static const wchar_t* channelNames[kSplatLayerCount] = {
            L"Layer 0  Tex0.R", L"Layer 1  Tex0.G", L"Layer 2  Tex0.B", L"Layer 3  Tex0.A",
            L"Layer 4  Tex1.R", L"Layer 5  Tex1.G", L"Layer 6  Tex1.B", L"Layer 7  Tex1.A"
        };

        for (int i = 0; i < kSplatLayerCount; ++i)
        {
            int y = 46 + i * 31;
            HWND rowLabel = CreateWindowExW(0, L"STATIC", channelNames[i],
                WS_CHILD | WS_VISIBLE, 16, y + 4, 110, 20, dlg, nullptr, hInstance, nullptr);
            SendMessageW(rowLabel, WM_SETFONT, (WPARAM)font, TRUE);

            g_SplatCombos[i] = CreateWindowExW(0, L"COMBOBOX", nullptr,
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                132, y, 350, 260, dlg, (HMENU)(2100 + i), hInstance, nullptr);
            SendMessageW(g_SplatCombos[i], WM_SETFONT, (WPARAM)font, TRUE);
            AddComboString(g_SplatCombos[i], "");
            for (const auto& texName : g_GroundTextureNames)
                AddComboString(g_SplatCombos[i], texName);

            int sel = FindTextureOptionIndex(g_SplatLayerNames[i]);
            if (sel < 0)
            {
                AddComboString(g_SplatCombos[i], g_SplatLayerNames[i]);
                sel = (int)g_GroundTextureNames.size() + 1;
            }
            SendMessageW(g_SplatCombos[i], CB_SETCURSEL, sel, 0);

            wchar_t statText[48] = {};
            swprintf_s(statText, L"%.1f%% painted", g_SplatLayerCoverage[i]);
            HWND statLabel = CreateWindowExW(0, L"STATIC", statText,
                WS_CHILD | WS_VISIBLE, 494, y + 4, 120, 20, dlg, nullptr, hInstance, nullptr);
            SendMessageW(statLabel, WM_SETFONT, (WPARAM)font, TRUE);
        }

        HWND save = CreateWindowExW(0, L"BUTTON", L"Save and Reload",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
            382, 320, 120, 28, dlg, (HMENU)2001, hInstance, nullptr);
        SendMessageW(save, WM_SETFONT, (WPARAM)font, TRUE);
        HWND cancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            516, 320, 96, 28, dlg, (HMENU)2002, hInstance, nullptr);
        SendMessageW(cancel, WM_SETFONT, (WPARAM)font, TRUE);

        SetForegroundWindow(dlg);
        SetFocus(g_SplatCombos[0]);

        MSG m;
        while (!g_SplatDialogDone && GetMessageW(&m, nullptr, 0, 0))
        {
            if (!IsDialogMessageW(dlg, &m))
            {
                TranslateMessage(&m);
                DispatchMessage(&m);
            }
        }

        UnregisterClassW(wc.lpszClassName, hInstance);
        return g_SplatDialogSaved && WriteSplatLayers(mapDir);
    }

    // ---- Map picker dialog (shown before engine init / fullscreen) ----
    HWND        g_PickerCombo  = nullptr;
    HWND        g_PickerStart  = nullptr;
    HWND        g_PickerCancel = nullptr;
    std::string g_PickedMap;
    bool        g_PickerDone   = false;
    bool        g_PickerCancelled = false;

    LRESULT CALLBACK MapPickerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        switch (msg)
        {
        case WM_COMMAND:
            if ((HWND)lParam == g_PickerStart && HIWORD(wParam) == BN_CLICKED)
            {
                int sel = (int)SendMessageW(g_PickerCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < (int)g_MapNames.size())
                    g_PickedMap = g_MapNames[sel];
                g_PickerDone = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if ((HWND)lParam == g_PickerCancel && HIWORD(wParam) == BN_CLICKED)
            {
                g_PickerCancelled = true;
                g_PickerDone = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (HIWORD(wParam) == CBN_DBLCLK && (HWND)lParam == g_PickerCombo)
            {
                int sel = (int)SendMessageW(g_PickerCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < (int)g_MapNames.size())
                    g_PickedMap = g_MapNames[sel];
                g_PickerDone = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_CLOSE:
            g_PickerCancelled = true;
            g_PickerDone = true;
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            g_PickerDone = true;
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    // Returns selected map name, or empty string if user cancelled / no maps.
    std::string ShowMapPickerDialog(HINSTANCE hInstance)
    {
        if (g_MapNames.empty())
            return {};

        WNDCLASSEXW wc = {};
        wc.cbSize        = sizeof(wc);
        wc.style         = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc   = MapPickerProc;
        wc.hInstance     = hInstance;
        wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"HomecAdminMapPicker";
        RegisterClassExW(&wc);

        const int W = 380, H = 170;
        const int sx = (GetSystemMetrics(SM_CXSCREEN) - W) / 2;
        const int sy = (GetSystemMetrics(SM_CYSCREEN) - H) / 2;

        HWND dlg = CreateWindowExW(
            WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
            wc.lpszClassName, L"Homec Admin Panel - Select Map",
            WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
            sx, sy, W, H,
            nullptr, nullptr, hInstance, nullptr);

        HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

        HWND label = CreateWindowExW(0, L"STATIC", L"Choose a map to load:",
            WS_CHILD | WS_VISIBLE,
            16, 14, 340, 20, dlg, nullptr, hInstance, nullptr);
        SendMessageW(label, WM_SETFONT, (WPARAM)font, TRUE);

        g_PickerCombo = CreateWindowExW(0, L"COMBOBOX", nullptr,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            16, 38, 340, 240, dlg, (HMENU)1001, hInstance, nullptr);
        SendMessageW(g_PickerCombo, WM_SETFONT, (WPARAM)font, TRUE);

        int defaultIndex = 0;
        for (size_t i = 0; i < g_MapNames.size(); ++i)
        {
            std::wstring w(g_MapNames[i].begin(), g_MapNames[i].end());
            SendMessageW(g_PickerCombo, CB_ADDSTRING, 0, (LPARAM)w.c_str());
            if (g_MapNames[i] == "HomeTown") defaultIndex = (int)i;
        }
        SendMessageW(g_PickerCombo, CB_SETCURSEL, defaultIndex, 0);

        g_PickerStart = CreateWindowExW(0, L"BUTTON", L"Start",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
            180, 90, 80, 28, dlg, (HMENU)1002, hInstance, nullptr);
        SendMessageW(g_PickerStart, WM_SETFONT, (WPARAM)font, TRUE);

        g_PickerCancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            276, 90, 80, 28, dlg, (HMENU)1003, hInstance, nullptr);
        SendMessageW(g_PickerCancel, WM_SETFONT, (WPARAM)font, TRUE);

        SetForegroundWindow(dlg);
        SetFocus(g_PickerCombo);

        MSG m;
        while (!g_PickerDone && GetMessageW(&m, nullptr, 0, 0))
        {
            if (!IsDialogMessageW(dlg, &m))
            {
                TranslateMessage(&m);
                DispatchMessage(&m);
            }
        }

        UnregisterClassW(wc.lpszClassName, hInstance);
        return g_PickerCancelled ? std::string{} : g_PickedMap;
    }

    void UpdateTitle(HWND hwnd)
    {
        std::wstringstream ss;
        ss << L"Homec Admin Panel | ";
        if (g_CurrentMap >= 0 && g_CurrentMap < (int)g_MapNames.size())
        {
            const auto& n = g_MapNames[g_CurrentMap];
            ss << L"Map: " << std::wstring(n.begin(), n.end())
               << L" (" << (g_CurrentMap + 1) << L"/" << (int)g_MapNames.size() << L")";
        }
        else
        {
            ss << L"<no map>";
        }
        ss << L" | H=/settings  G=Monster  \" = console";
        if (g_AdminSettings.hotkeysEnabled)
            ss << L" | F3=Next map  F4=List  F6=Splat layers  F9=Camera edit  NumPad5/NumLock=Test PM";
        else
            ss << L" | Admin hotkeys OFF";
        SetWindowTextW(hwnd, ss.str().c_str());
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (g_MonsterDb.pickSpawnPosition && msg == WM_SETCURSOR)
    {
        SetCursor(LoadCursor(nullptr, IDC_CROSS));
        return TRUE;
    }

    if (msg == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT)
    {
        POINT pt{};
        GetCursorPos(&pt);
        if (g_SettingsVisible && IsScreenPointInSettingsPanel(hwnd, pt))
            SetCursor(LoadCursor(nullptr, IDC_ARROW));
        else
            SetCursor(nullptr);
        return TRUE;
    }

    if (g_MonsterDb.pickSpawnPosition && msg == WM_LBUTTONDOWN)
    {
        POINTS pts = MAKEPOINTS(lParam);
        POINT pt{ pts.x, pts.y };
        if (HandleMonsterSpawnPickClick(hwnd, pt))
            return 0;
    }

    if (g_SettingsVisible && g_ImGuiReady && ShouldRouteMouseToSettings(hwnd, msg, lParam))
    {
        const bool mouseMessage = IsMouseMessage(msg);
        if (mouseMessage &&
            IsMouseButtonDownMessage(msg) &&
            IsMouseMessageInSettingsPanel(hwnd, msg, lParam))
        {
            g_SettingsMouseCaptured = true;
            SetCapture(hwnd);
        }

        const LRESULT imguiHandled = ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam);
        const bool settingsDragMessage =
            g_SettingsMouseCaptured &&
            mouseMessage &&
            msg != WM_MOUSEWHEEL &&
            msg != WM_MOUSEHWHEEL;

        if (mouseMessage && IsMouseButtonUpMessage(msg))
        {
            g_SettingsMouseCaptured = false;
            if (GetCapture() == hwnd)
                ReleaseCapture();
        }

        if (imguiHandled || settingsDragMessage)
            return 0;
    }

    switch (msg)
    {
    case kHomecAdminOpenSettingsMessage:
        ToggleSettingsPanel(hwnd);
        return 0;

    case WM_LBUTTONDOWN:
        {
            POINTS pts = MAKEPOINTS(lParam);
            POINT pt{ pts.x, pts.y };
            if (IsClientPointInSettingsPanel(hwnd, pt))
                return 0;
        }
        Input::MouseLButtonJustPressed = true;
        return 0;

    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED)
        {
            Input::WindowWidth  = LOWORD(lParam);
            Input::WindowHeight = HIWORD(lParam);
            if (g_SettingsPanel)
                PositionSettingsPanel(hwnd);
        }
        return 0;

    case WM_MOVE:
        if (g_SettingsPanel)
            PositionSettingsPanel(hwnd);
        return 0;

    case WM_CAPTURECHANGED:
        if (reinterpret_cast<HWND>(lParam) != hwnd)
            g_SettingsMouseCaptured = false;
        return 0;

    case WM_MOUSEWHEEL:
        {
            POINTS pts = MAKEPOINTS(lParam);
            POINT pt{ pts.x, pts.y };
            if (IsScreenPointInSettingsPanel(hwnd, pt))
                return 0;
        }
        Input::AddScrollDelta(GET_WHEEL_DELTA_WPARAM(wParam));
        return 0;

    case WM_DESTROY:
        if (g_SettingsPanel)
        {
            DestroyWindow(g_SettingsPanel);
            g_SettingsPanel = nullptr;
        }
        PostQuitMessage(0);
        return 0;

    case WM_KEYDOWN:
        if (!Input::ConsoleOpen && IsConsoleToggleKey(wParam, lParam))
        {
            Input::ConsoleToggleJustPressed = true;
            Input::SuppressNextChar = true;
            return 0;
        }
        if (wParam == 'V' && (GetKeyState(VK_CONTROL) & 0x8000))
        {
            Input::CtrlVJustPressed = true;
            return 0;
        }
        if (wParam == 'C' && (GetKeyState(VK_CONTROL) & 0x8000))
        {
            Input::CtrlCJustPressed = true;
            return 0;
        }
        if (wParam == VK_RETURN)
        {
            Input::EnterJustPressed = true;
            return 0;
        }
        if (wParam == VK_ESCAPE)
        {
            Input::EscJustPressed = true;
            return 0;
        }
        if (wParam == VK_BACK)
        {
            Input::BackspaceJustPressed = true;
            return 0;
        }
        if (wParam == VK_TAB)
        {
            Input::TabJustPressed = true;
            return 0;
        }
        if (wParam == VK_F5)
        {
            if (Input::IsHotkeyEnabled(VK_F5))
                Input::F5JustPressed = true;
            return 0;
        }
        break;

    case WM_CHAR:
        if (Input::SuppressNextChar)
        {
            Input::SuppressNextChar = false;
            return 0;
        }

        if (wParam >= 32)
        {
            Input::PushChar(static_cast<wchar_t>(wParam));
            return 0;
        }
        break;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow)
{
    EnableHighDpiMode();
    g_AppInstance = hInstance;
    LoadAdminSettings();

    // ---- Show map picker before creating the main window / fullscreen engine ----
    ScanExportedMaps();
    std::string pickedMap;
    if (!g_MapNames.empty())
    {
        if (g_AdminSettings.showMapPickerOnStartup)
        {
            pickedMap = ShowMapPickerDialog(hInstance);
        }
        else
        {
            pickedMap = g_MapNames.front();
            auto it = std::find(g_MapNames.begin(), g_MapNames.end(), "HomeTown");
            if (it != g_MapNames.end())
                pickedMap = *it;
        }

        if (pickedMap.empty())
        {
            DbgF("[AdminPanel] Map selection cancelled. Exiting.");
            return 0;
        }
    }
    else
    {
        DbgF("[AdminPanel] No exported maps found under <assets>/Maps/. "
             "Use the Terrain Editor to export a map folder first.");
    }

    WNDCLASSEX wc = {
        sizeof(WNDCLASSEX), CS_CLASSDC, WndProc, 0L, 0L,
        GetModuleHandle(NULL), NULL, NULL, NULL, NULL,
        L"HomecAdminPanel", NULL
    };
    RegisterClassEx(&wc);

    MONITORINFO monitorInfo = { sizeof(monitorInfo) };
    GetMonitorInfo(MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &monitorInfo);

    const int monW = monitorInfo.rcMonitor.right  - monitorInfo.rcMonitor.left;
    const int monH = monitorInfo.rcMonitor.bottom - monitorInfo.rcMonitor.top;
    const int targetW = 1920;
    const int targetH = 1080;
    const int windowWidth  = (monW < targetW) ? monW : targetW;
    const int windowHeight = (monH < targetH) ? monH : targetH;
    const int windowX = monitorInfo.rcMonitor.left + (monW - windowWidth)  / 2;
    const int windowY = monitorInfo.rcMonitor.top  + (monH - windowHeight) / 2;

    HWND hwnd = CreateWindowEx(
        WS_EX_APPWINDOW,
        wc.lpszClassName,
        L"Homec Admin Panel - Offline",
        WS_POPUP,
        windowX, windowY, windowWidth, windowHeight,
        nullptr, nullptr, wc.hInstance, nullptr
    );

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    HomecEngine engine;
    if (!engine.Initialize(hwnd, windowWidth, windowHeight, true))
        return -1;
    ApplyAdminPerformanceProfile(engine);
    g_SettingsEngine = &engine;
    ApplyAdminSettings(&engine);
    if (InitializeAdminImGui(hwnd, engine))
        engine.SetOverlayRenderCallback(DrawAdminSettingsImGui);

    // ---- Load the map selected in the picker dialog ----
    if (!g_MapNames.empty() && !pickedMap.empty())
    {
        int pick = -1;
        for (size_t i = 0; i < g_MapNames.size(); ++i)
            if (g_MapNames[i] == pickedMap) { pick = (int)i; break; }
        if (pick < 0) pick = 0;

        if (engine.ChangeMap(g_MapNames[pick]))
        {
            g_CurrentMap = pick;
            DbgF("[AdminPanel] Loaded map '%s'", g_MapNames[pick].c_str());
        }
        else
        {
            DbgF("[AdminPanel] ChangeMap('%s') failed", g_MapNames[pick].c_str());
        }
    }
    UpdateTitle(hwnd);

    // Admin panel aktifken 60 FPS; arka planda/minimizeyken daha dusuk.
    // VSync kapali; limiter host loop tarafinda uygulanir.
    if (auto* renderer = engine.GetRenderer())
    {
        renderer->SetVSync(false);
        renderer->SetMaxFPS(NormalizeAdminMaxFps(g_AdminSettings.maxFps));
    }

    MSG msg = {};
    LARGE_INTEGER freq, prev, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);

    // Windows default timer çözünürlüğü 15.6ms; 1ms'ye çekerek sleep_until'un
    // erken/geç uyanma sapmasını minimize ediyoruz.
    timeBeginPeriod(1);

    auto nextFrameTime = std::chrono::steady_clock::now();

    while (msg.message != WM_QUIT)
    {
        // Tüm bekleyen mesajları drain et
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT) break;
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        if (msg.message == WM_QUIT) break;

        // ---- Admin FPS limiter ----
        // Active window uses renderer cap; background/minimized windows are lower.
        int maxFps = NormalizeAdminMaxFps(g_AdminSettings.maxFps);
        if (auto* r = engine.GetRenderer())
            maxFps = ResolveAdminFrameLimit(hwnd, r->GetMaxFPS());

        if (maxFps > 0)
        {
            const auto frameDuration =
                std::chrono::nanoseconds(static_cast<long long>(1e9 / maxFps));
            auto nowTp = std::chrono::steady_clock::now();
            if (nowTp < nextFrameTime)
            {
                std::this_thread::sleep_until(nextFrameTime);
            }
            nextFrameTime += frameDuration;
            // Alt-tab / donma sonrasi burst engelle (max 1 frame back-log)
            auto nowAfter = std::chrono::steady_clock::now();
            if (nextFrameTime < nowAfter)
                nextFrameTime = nowAfter;
        }
        else
        {
            nextFrameTime = std::chrono::steady_clock::now();
        }

        QueryPerformanceCounter(&now);
        float deltaTime = float(now.QuadPart - prev.QuadPart) / freq.QuadPart;
        prev = now;

        // ---- Map cycling hotkeys ----
        if (Input::IsWindowFocused() && !Input::ConsoleOpen)
        {
            if (g_H.JustPressed())
                ToggleSettingsPanel(hwnd);

            if (IsAdminHotkeyEnabled('G') && !g_SettingsVisible && g_G.JustPressed())
                OpenMonsterSettingsTab(hwnd);

            if (IsMapHotkeyEnabled(VK_F3) && g_F3.JustPressed() && !g_MapNames.empty())
            {
                int next = (g_CurrentMap + 1) % (int)g_MapNames.size();
                if (engine.ChangeMap(g_MapNames[next]))
                {
                    g_CurrentMap = next;
                    DbgF("[AdminPanel] Loaded map '%s'", g_MapNames[next].c_str());
                    UpdateTitle(hwnd);
                }
            }
            if (IsMapHotkeyEnabled(VK_F4) && g_F4.JustPressed())
            {
                ScanExportedMaps();
                DbgF("[AdminPanel] Available exported maps (%zu):", g_MapNames.size());
                for (size_t i = 0; i < g_MapNames.size(); ++i)
                    DbgF("    [%zu] %s%s", i, g_MapNames[i].c_str(),
                         (int)i == g_CurrentMap ? "  <current>" : "");
            }
            if (IsMapHotkeyEnabled(VK_F6) && g_F6.JustPressed() && g_CurrentMap >= 0 && g_CurrentMap < (int)g_MapNames.size())
            {
                if (ShowSplatLayerDialog(hInstance, hwnd))
                {
                    const std::string mapName = g_MapNames[g_CurrentMap];
                    DbgF("[AdminPanel] Splat layers saved for '%s'", mapName.c_str());
                    engine.ChangeMap(mapName);
                    UpdateTitle(hwnd);
                }
                else
                {
                    DbgF("[AdminPanel] Splat layer editor closed without changes.");
                }
            }
            if (!Input::ConsoleOpen &&
                ((IsAdminHotkeyEnabled(VK_NUMPAD5) && g_NumPad5.JustPressed()) ||
                 (IsAdminHotkeyEnabled(VK_NUMLOCK) && g_NumLock.JustPressed())))
                SendRandomPrivateMessage(engine);
        }

        engine.SetAdminSettingsInputBlocked(g_SettingsVisible, g_SettingsVisible ? GetSettingsPanelWidth(hwnd) : 0.0f);
        engine.Update(deltaTime);
    }

    timeEndPeriod(1);
    engine.SetOverlayRenderCallback(nullptr);
    ShutdownAdminImGui();
    g_SettingsEngine = nullptr;
    engine.Shutdown();
    UnregisterClass(wc.lpszClassName, wc.hInstance);
    return 0;
}
