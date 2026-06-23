#include "Homec/Engine/SettingsManager.h"
#include "Homec/Engine/AudioSystem.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/Scene.h"
#include "Homec/Engine/WeaponFlameComponent.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>

using json = nlohmann::json;
using namespace Homec::Engine;

// ---- Static presets ----

const ResolutionPreset SettingsManager::Resolutions[RESOLUTION_COUNT] = {
    { 1280,  720, L"1280x720"  },
    { 1600,  900, L"1600x900"  },
    { 1920, 1080, L"1920x1080" },
    { 2560, 1440, L"2560x1440" },
    { 3840, 2160, L"3840x2160" },
};

const FPSPreset SettingsManager::FPSLimits[FPS_LIMIT_COUNT] = {
    {  30, L"30"        },
    {  60, L"60"        },
    { 120, L"120"       },
    { 144, L"144"       },
    {   0, L"Unlimited" },
};

const DisplayModePreset SettingsManager::DisplayModes[DISPLAY_MODE_COUNT] = {
    { L"Fullscreen"       },
    { L"Borderless Window"},
    { L"Windowed"         },
};

// ---- Constructor ----

SettingsManager::SettingsManager()
{
    InitDefaults();
}

void SettingsManager::InitDefaults()
{
    // Video
    m_Video.Resolution.Index      = 1;  // 1600x900
    m_Video.Resolution.DefaultIdx = 1;
    m_Video.DisplayMode.Index     = 2;  // Windowed
    m_Video.DisplayMode.DefaultIdx = 2;
    m_Video.Fullscreen.Value      = false;
    m_Video.Fullscreen.DefaultVal = false;
    m_Video.VSync.Value           = true;
    m_Video.VSync.DefaultVal      = true;
    m_Video.FPSLimit.Index        = 1;  // 60
    m_Video.FPSLimit.DefaultIdx   = 1;

    // Graphics
    m_Graphics.GraphicsPreset     = { 2, 2 }; // High
    m_Graphics.ShadowQuality      = { 2, 2 }; // High
    m_Graphics.TextureQuality     = { 2, 2 }; // High
    m_Graphics.ViewDistance        = { 2, 2 }; // High
    m_Graphics.GrassDensity       = { 2, 2 }; // High
    m_Graphics.AntiAliasing       = { 0, 0 }; // Off
    m_Graphics.PostProcessing.Value      = false;
    m_Graphics.PostProcessing.DefaultVal = false;
    m_Graphics.AmbientOcclusion.Value      = false;
    m_Graphics.AmbientOcclusion.DefaultVal = false;

    m_Graphics.EnvironmentQuality = { 2, 2 }; // High
    m_Graphics.FoliageDistance     = { 2, 2 }; // High
    m_Graphics.EffectsQuality     = { 2, 2 }; // High

    m_Graphics.CharacterDetail    = { 2, 2 }; // High
    m_Graphics.AnimationQuality   = { 1, 1 }; // High
    m_Graphics.ShowOtherPlayerEffects.Value      = true;
    m_Graphics.ShowOtherPlayerEffects.DefaultVal = true;

    m_Graphics.RenderScale        = { 1.0f, 1.0f, 0.5f, 1.0f };
    m_Graphics.LODBias            = { 0.0f, 0.0f, 0.0f, 2.0f };
    m_Graphics.MaxVisiblePlayers  = { 50.0f, 50.0f, 5.0f, 50.0f };

    // Audio
    m_Audio.MasterVolume = { 0.8f, 0.8f, 0.0f, 1.0f };
    m_Audio.MusicVolume  = { 0.6f, 0.6f, 0.0f, 1.0f };
    m_Audio.SFXVolume    = { 1.0f, 1.0f, 0.0f, 1.0f };
    m_Audio.UIVolume     = { 0.8f, 0.8f, 0.0f, 1.0f };

    // Controls
    m_Controls.MouseSensitivity = { 1.0f, 1.0f, 0.1f, 5.0f };
    m_Controls.CameraSpeed      = { 1.0f, 1.0f, 0.1f, 5.0f };
    m_Controls.InvertY.Value      = false;
    m_Controls.InvertY.DefaultVal = false;

    // Gameplay
    m_Gameplay.AutoLoot.Value           = false;
    m_Gameplay.AutoLoot.DefaultVal      = false;
    m_Gameplay.AutoTarget.Value         = true;
    m_Gameplay.AutoTarget.DefaultVal    = true;
    m_Gameplay.ShowDamageNumbers.Value      = true;
    m_Gameplay.ShowDamageNumbers.DefaultVal = true;
    m_Gameplay.Nameplates.Value      = true;
    m_Gameplay.Nameplates.DefaultVal = true;
    m_Gameplay.WeaponEffect.Index = WeaponFlameComponent::WeaponEffectPresetNone;
    m_Gameplay.WeaponEffect.DefaultIdx = WeaponFlameComponent::WeaponEffectPresetNone;

    // Interface
    m_Interface.UIScale     = { 1.0f, 1.0f, 0.5f, 2.0f };
    m_Interface.ShowMinimap.Value      = true;
    m_Interface.ShowMinimap.DefaultVal = true;
    m_Interface.ChatOpacity = { 0.75f, 0.75f, 0.0f, 1.0f };
    m_Interface.LanguageCode = "en";
}

// ---- Graphics Preset ----

void SettingsManager::ApplyGraphicsPreset(int presetIdx)
{
    // 0=Low, 1=Medium, 2=High, 3=Ultra
    switch (presetIdx)
    {
    case 0: // LOW
        m_Graphics.ShadowQuality.Index      = 0;
        m_Graphics.TextureQuality.Index     = 0;
        m_Graphics.ViewDistance.Index        = 0;
        m_Graphics.GrassDensity.Index       = 0;
        m_Graphics.AntiAliasing.Index       = 0;
        m_Graphics.PostProcessing.Value     = false;
        m_Graphics.AmbientOcclusion.Value   = false;
        m_Graphics.EnvironmentQuality.Index = 0;
        m_Graphics.FoliageDistance.Index     = 0;
        m_Graphics.EffectsQuality.Index     = 0;
        m_Graphics.CharacterDetail.Index    = 0;
        m_Graphics.AnimationQuality.Index   = 0;
        m_Graphics.RenderScale.Value        = 0.75f;
        m_Graphics.LODBias.Value            = 1.5f;
        m_Graphics.MaxVisiblePlayers.Value  = 15.0f;
        break;
    case 1: // MEDIUM
        m_Graphics.ShadowQuality.Index      = 1;
        m_Graphics.TextureQuality.Index     = 1;
        m_Graphics.ViewDistance.Index        = 1;
        m_Graphics.GrassDensity.Index       = 1;
        m_Graphics.AntiAliasing.Index       = 0;
        m_Graphics.PostProcessing.Value     = false;
        m_Graphics.AmbientOcclusion.Value   = false;
        m_Graphics.EnvironmentQuality.Index = 1;
        m_Graphics.FoliageDistance.Index     = 1;
        m_Graphics.EffectsQuality.Index     = 1;
        m_Graphics.CharacterDetail.Index    = 1;
        m_Graphics.AnimationQuality.Index   = 0;
        m_Graphics.RenderScale.Value        = 0.85f;
        m_Graphics.LODBias.Value            = 1.0f;
        m_Graphics.MaxVisiblePlayers.Value  = 30.0f;
        break;
    case 2: // HIGH
        m_Graphics.ShadowQuality.Index      = 2;
        m_Graphics.TextureQuality.Index     = 2;
        m_Graphics.ViewDistance.Index        = 2;
        m_Graphics.GrassDensity.Index       = 2;
        m_Graphics.AntiAliasing.Index       = 1;
        m_Graphics.PostProcessing.Value     = true;
        m_Graphics.AmbientOcclusion.Value   = false;
        m_Graphics.EnvironmentQuality.Index = 2;
        m_Graphics.FoliageDistance.Index     = 2;
        m_Graphics.EffectsQuality.Index     = 2;
        m_Graphics.CharacterDetail.Index    = 2;
        m_Graphics.AnimationQuality.Index   = 1;
        m_Graphics.RenderScale.Value        = 1.0f;
        m_Graphics.LODBias.Value            = 0.0f;
        m_Graphics.MaxVisiblePlayers.Value  = 50.0f;
        break;
    case 3: // ULTRA
        m_Graphics.ShadowQuality.Index      = 3;
        m_Graphics.TextureQuality.Index     = 2;
        m_Graphics.ViewDistance.Index        = 2;
        m_Graphics.GrassDensity.Index       = 2;
        m_Graphics.AntiAliasing.Index       = 2;
        m_Graphics.PostProcessing.Value     = true;
        m_Graphics.AmbientOcclusion.Value   = true;
        m_Graphics.EnvironmentQuality.Index = 2;
        m_Graphics.FoliageDistance.Index     = 2;
        m_Graphics.EffectsQuality.Index     = 2;
        m_Graphics.CharacterDetail.Index    = 2;
        m_Graphics.AnimationQuality.Index   = 1;
        m_Graphics.RenderScale.Value        = 1.0f;
        m_Graphics.LODBias.Value            = 0.0f;
        m_Graphics.MaxVisiblePlayers.Value  = 50.0f;
        break;
    }
}

// ---- Apply ----

void SettingsManager::ApplySettings()
{
    ApplyVideo();
    ApplyGraphics();
    ApplyAudio();
    ApplyControls();
    ApplyGameplay();
    if (m_OnLanguageApply)
        m_OnLanguageApply(m_Interface.LanguageCode.empty() ? "en" : m_Interface.LanguageCode);
    OutputDebugStringA("[SettingsManager] All settings applied.\n");
}

void SettingsManager::ApplyGameplaySettings()
{
    ApplyGameplay();
}

void SettingsManager::ApplyVideo()
{
    if (!m_Renderer) return;

    // VSync
    m_Renderer->SetVSync(m_Video.VSync.Value);

    // Sync Fullscreen from DisplayMode for backward compat
    m_Video.Fullscreen.Value = (m_Video.DisplayMode.Index == 0);

    // Display Mode (Fullscreen / Borderless / Windowed)
    if (m_Hwnd)
    {
        DWORD style = GetWindowLong(m_Hwnd, GWL_STYLE);
        int idx = m_Video.Resolution.Index;
        if (idx < 0 || idx >= RESOLUTION_COUNT) idx = 1;

        MONITORINFO mi = { sizeof(mi) };
        GetMonitorInfo(MonitorFromWindow(m_Hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);

        switch (m_Video.DisplayMode.Index)
        {
        case 0: // Fullscreen
            SetWindowLong(m_Hwnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(m_Hwnd, HWND_TOP,
                mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            break;
        case 1: // Borderless Window
        {
            DWORD borderless = WS_POPUP | WS_VISIBLE;
            SetWindowLong(m_Hwnd, GWL_STYLE, borderless);
            SetWindowPos(m_Hwnd, HWND_TOP,
                mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            break;
        }
        case 2: // Windowed
        default:
        {
            int w = Resolutions[idx].Width;
            int h = Resolutions[idx].Height;
            SetWindowLong(m_Hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW);
            SetWindowPos(m_Hwnd, nullptr,
                200, 200, w, h,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED | SWP_NOZORDER);
            ShowWindow(m_Hwnd, SW_NORMAL);
            break;
        }
        }
    }

    OutputDebugStringA("[SettingsManager] Video settings applied.\n");
}

void SettingsManager::ApplyGraphics()
{
    if (!m_Scene) return;

    // Shadow quality → shadow map resolution: 512, 1024, 2048, 4096
    static const int shadowSizes[] = { 512, 1024, 2048, 4096 };
    int sqIdx = m_Graphics.ShadowQuality.Index;
    if (sqIdx < 0 || sqIdx > 3) sqIdx = 2;
    m_Scene->SetShadowMapSize(shadowSizes[sqIdx]);

    // View distance → culling distance squared
    static const float viewDistances[] = { 150.0f, 300.0f, 600.0f };
    int vdIdx = m_Graphics.ViewDistance.Index;
    if (vdIdx < 0 || vdIdx > 2) vdIdx = 2;
    m_Scene->SetViewDistance(viewDistances[vdIdx]);

    // Grass density multiplier: 0.3, 0.6, 1.0
    static const float grassMul[] = { 0.3f, 0.6f, 1.0f };
    int gdIdx = m_Graphics.GrassDensity.Index;
    if (gdIdx < 0 || gdIdx > 2) gdIdx = 2;
    m_Scene->SetGrassDensityMultiplier(grassMul[gdIdx]);

    // Render scale
    m_Scene->SetRenderScale(m_Graphics.RenderScale.Value);

    // Character detail LOD bias
    m_Scene->SetLODBias(m_Graphics.LODBias.Value);

    // Max visible players
    m_Scene->SetMaxVisiblePlayers(static_cast<int>(m_Graphics.MaxVisiblePlayers.Value));

    AnimationLODSettings animLOD{};
    int animIdx = m_Graphics.AnimationQuality.Index;
    if (animIdx < 0 || animIdx > 1) animIdx = 1;
    if (animIdx == 0)
    {
        animLOD.NearDistance = 35.0f;
        animLOD.MidDistance = 90.0f;
        animLOD.FarDistance = 180.0f;
        animLOD.MidUpdateInterval = 1.0f / 12.0f;
        animLOD.FarUpdateInterval = 1.0f / 4.0f;
        animLOD.MaxAccumulatedDelta = 0.30f;
    }
    else
    {
        animLOD.NearDistance = 55.0f;
        animLOD.MidDistance = 130.0f;
        animLOD.FarDistance = 260.0f;
        animLOD.MidUpdateInterval = 1.0f / 15.0f;
        animLOD.FarUpdateInterval = 1.0f / 6.0f;
        animLOD.MaxAccumulatedDelta = 0.25f;
    }
    m_Scene->SetAnimationLODSettings(animLOD);

    OutputDebugStringA("[SettingsManager] Graphics settings applied.\n");
}

void SettingsManager::ApplyAudio()
{
    AudioSystem::SetMasterVolume(m_Audio.MasterVolume.Value);
    OutputDebugStringA("[SettingsManager] Audio settings applied.\n");
}

void SettingsManager::ApplyControls()
{
    // Controls are read directly from SettingsManager by CameraComponent / PlayerController
    OutputDebugStringA("[SettingsManager] Controls settings applied.\n");
}

void SettingsManager::ApplyGameplay()
{
    if (!m_Scene)
        return;

    Entity* player = m_Scene->FindEntityByName("Player");
    if (!player)
        return;

    auto* weaponFlame = player->GetComponent<WeaponFlameComponent>();
    if (!weaponFlame)
        return;

    m_Gameplay.WeaponEffect.Index =
        WeaponFlameComponent::ClampWeaponEffectPreset(m_Gameplay.WeaponEffect.Index);
    weaponFlame->ApplyWeaponEffectPreset(m_Gameplay.WeaponEffect.Index);

    OutputDebugStringA("[SettingsManager] Gameplay settings applied.\n");
}

// ---- Reset ----

void SettingsManager::ResetToDefault()
{
    m_Video.Resolution.Reset();
    m_Video.DisplayMode.Reset();
    m_Video.Fullscreen.Reset();
    m_Video.VSync.Reset();
    m_Video.FPSLimit.Reset();

    m_Graphics.GraphicsPreset.Reset();
    m_Graphics.ShadowQuality.Reset();
    m_Graphics.TextureQuality.Reset();
    m_Graphics.ViewDistance.Reset();
    m_Graphics.GrassDensity.Reset();
    m_Graphics.AntiAliasing.Reset();
    m_Graphics.PostProcessing.Reset();
    m_Graphics.AmbientOcclusion.Reset();
    m_Graphics.EnvironmentQuality.Reset();
    m_Graphics.FoliageDistance.Reset();
    m_Graphics.EffectsQuality.Reset();
    m_Graphics.CharacterDetail.Reset();
    m_Graphics.AnimationQuality.Reset();
    m_Graphics.ShowOtherPlayerEffects.Reset();
    m_Graphics.RenderScale.Reset();
    m_Graphics.LODBias.Reset();
    m_Graphics.MaxVisiblePlayers.Reset();

    m_Audio.MasterVolume.Reset();
    m_Audio.MusicVolume.Reset();
    m_Audio.SFXVolume.Reset();
    m_Audio.UIVolume.Reset();

    m_Controls.MouseSensitivity.Reset();
    m_Controls.CameraSpeed.Reset();
    m_Controls.InvertY.Reset();

    m_Gameplay.AutoLoot.Reset();
    m_Gameplay.AutoTarget.Reset();
    m_Gameplay.ShowDamageNumbers.Reset();
    m_Gameplay.Nameplates.Reset();
    m_Gameplay.WeaponEffect.Reset();

    m_Interface.UIScale.Reset();
    m_Interface.ShowMinimap.Reset();
    m_Interface.ChatOpacity.Reset();
    m_Interface.LanguageCode = "en";

    OutputDebugStringA("[SettingsManager] Settings reset to defaults.\n");
}

// ---- Persistence ----

std::string SettingsManager::GetDefaultConfigPath() const
{
    if (!m_Renderer) return "settings.json";
    namespace fs = std::filesystem;
    fs::path assets = fs::path(m_Renderer->GetAssetsPath());
    fs::path configDir = assets / "Config";
    if (!fs::exists(configDir))
        fs::create_directories(configDir);
    return (configDir / "settings.json").string();
}

bool SettingsManager::SaveSettings(const std::string& filePath) const
{
    try
    {
        json j;

        // Video
        j["video"]["resolution"]   = m_Video.Resolution.Index;
        j["video"]["displayMode"]  = m_Video.DisplayMode.Index;
        j["video"]["fullscreen"]   = m_Video.Fullscreen.Value;
        j["video"]["vsync"]        = m_Video.VSync.Value;
        j["video"]["fpsLimit"]     = m_Video.FPSLimit.Index;

        // Graphics
        j["graphics"]["preset"]              = m_Graphics.GraphicsPreset.Index;
        j["graphics"]["shadowQuality"]       = m_Graphics.ShadowQuality.Index;
        j["graphics"]["textureQuality"]      = m_Graphics.TextureQuality.Index;
        j["graphics"]["viewDistance"]         = m_Graphics.ViewDistance.Index;
        j["graphics"]["grassDensity"]        = m_Graphics.GrassDensity.Index;
        j["graphics"]["antiAliasing"]        = m_Graphics.AntiAliasing.Index;
        j["graphics"]["postProcessing"]      = m_Graphics.PostProcessing.Value;
        j["graphics"]["ambientOcclusion"]    = m_Graphics.AmbientOcclusion.Value;
        j["graphics"]["environmentQuality"]  = m_Graphics.EnvironmentQuality.Index;
        j["graphics"]["foliageDistance"]      = m_Graphics.FoliageDistance.Index;
        j["graphics"]["effectsQuality"]      = m_Graphics.EffectsQuality.Index;
        j["graphics"]["characterDetail"]     = m_Graphics.CharacterDetail.Index;
        j["graphics"]["animationQuality"]    = m_Graphics.AnimationQuality.Index;
        j["graphics"]["showOtherPlayerFx"]   = m_Graphics.ShowOtherPlayerEffects.Value;
        j["graphics"]["renderScale"]         = m_Graphics.RenderScale.Value;
        j["graphics"]["lodBias"]             = m_Graphics.LODBias.Value;
        j["graphics"]["maxVisiblePlayers"]   = m_Graphics.MaxVisiblePlayers.Value;

        // Audio
        j["audio"]["masterVolume"] = m_Audio.MasterVolume.Value;
        j["audio"]["musicVolume"]  = m_Audio.MusicVolume.Value;
        j["audio"]["sfxVolume"]    = m_Audio.SFXVolume.Value;
        j["audio"]["uiVolume"]     = m_Audio.UIVolume.Value;

        // Controls
        j["controls"]["mouseSensitivity"] = m_Controls.MouseSensitivity.Value;
        j["controls"]["cameraSpeed"]      = m_Controls.CameraSpeed.Value;
        j["controls"]["invertY"]          = m_Controls.InvertY.Value;

        // Gameplay
        j["gameplay"]["autoLoot"]          = m_Gameplay.AutoLoot.Value;
        j["gameplay"]["autoTarget"]        = m_Gameplay.AutoTarget.Value;
        j["gameplay"]["showDamageNumbers"] = m_Gameplay.ShowDamageNumbers.Value;
        j["gameplay"]["nameplates"]        = m_Gameplay.Nameplates.Value;

        // Interface
        j["interface"]["uiScale"]      = m_Interface.UIScale.Value;
        j["interface"]["showMinimap"]   = m_Interface.ShowMinimap.Value;
        j["interface"]["chatOpacity"]   = m_Interface.ChatOpacity.Value;
        j["interface"]["language"]      = m_Interface.LanguageCode.empty() ? "en" : m_Interface.LanguageCode;

        std::ofstream f(filePath);
        if (!f.is_open()) return false;
        f << j.dump(2);
        OutputDebugStringA(("[SettingsManager] Settings saved to " + filePath + "\n").c_str());
        return true;
    }
    catch (...)
    {
        OutputDebugStringA("[SettingsManager] Failed to save settings!\n");
        return false;
    }
}

bool SettingsManager::LoadSettings(const std::string& filePath)
{
    try
    {
        std::ifstream f(filePath);
        if (!f.is_open()) return false;
        json j = json::parse(f);

        // Video
        if (j.contains("video"))
        {
            auto& v = j["video"];
            if (v.contains("resolution"))   m_Video.Resolution.Index   = v["resolution"].get<int>();
            if (v.contains("displayMode"))  m_Video.DisplayMode.Index  = v["displayMode"].get<int>();
            if (v.contains("fullscreen"))   m_Video.Fullscreen.Value   = v["fullscreen"].get<bool>();
            if (v.contains("vsync"))        m_Video.VSync.Value        = v["vsync"].get<bool>();
            if (v.contains("fpsLimit"))     m_Video.FPSLimit.Index     = v["fpsLimit"].get<int>();
        }

        // Graphics
        if (j.contains("graphics"))
        {
            auto& g = j["graphics"];
            if (g.contains("preset"))             m_Graphics.GraphicsPreset.Index     = g["preset"].get<int>();
            if (g.contains("shadowQuality"))      m_Graphics.ShadowQuality.Index      = g["shadowQuality"].get<int>();
            if (g.contains("textureQuality"))     m_Graphics.TextureQuality.Index     = g["textureQuality"].get<int>();
            if (g.contains("viewDistance"))        m_Graphics.ViewDistance.Index        = g["viewDistance"].get<int>();
            if (g.contains("grassDensity"))       m_Graphics.GrassDensity.Index       = g["grassDensity"].get<int>();
            if (g.contains("antiAliasing"))       m_Graphics.AntiAliasing.Index       = g["antiAliasing"].get<int>();
            if (g.contains("postProcessing"))     m_Graphics.PostProcessing.Value     = g["postProcessing"].get<bool>();
            if (g.contains("ambientOcclusion"))   m_Graphics.AmbientOcclusion.Value   = g["ambientOcclusion"].get<bool>();
            if (g.contains("environmentQuality")) m_Graphics.EnvironmentQuality.Index = g["environmentQuality"].get<int>();
            if (g.contains("foliageDistance"))     m_Graphics.FoliageDistance.Index    = g["foliageDistance"].get<int>();
            if (g.contains("effectsQuality"))     m_Graphics.EffectsQuality.Index     = g["effectsQuality"].get<int>();
            if (g.contains("characterDetail"))    m_Graphics.CharacterDetail.Index    = g["characterDetail"].get<int>();
            if (g.contains("animationQuality"))   m_Graphics.AnimationQuality.Index   = g["animationQuality"].get<int>();
            if (g.contains("showOtherPlayerFx"))  m_Graphics.ShowOtherPlayerEffects.Value = g["showOtherPlayerFx"].get<bool>();
            if (g.contains("renderScale"))        m_Graphics.RenderScale.Value        = g["renderScale"].get<float>();
            if (g.contains("lodBias"))            m_Graphics.LODBias.Value            = g["lodBias"].get<float>();
            if (g.contains("maxVisiblePlayers"))  m_Graphics.MaxVisiblePlayers.Value  = g["maxVisiblePlayers"].get<float>();
        }

        // Audio
        if (j.contains("audio"))
        {
            auto& a = j["audio"];
            if (a.contains("masterVolume")) m_Audio.MasterVolume.Value = a["masterVolume"].get<float>();
            if (a.contains("musicVolume"))  m_Audio.MusicVolume.Value  = a["musicVolume"].get<float>();
            if (a.contains("sfxVolume"))    m_Audio.SFXVolume.Value    = a["sfxVolume"].get<float>();
            if (a.contains("uiVolume"))     m_Audio.UIVolume.Value     = a["uiVolume"].get<float>();
        }

        // Controls
        if (j.contains("controls"))
        {
            auto& c = j["controls"];
            if (c.contains("mouseSensitivity")) m_Controls.MouseSensitivity.Value = c["mouseSensitivity"].get<float>();
            if (c.contains("cameraSpeed"))      m_Controls.CameraSpeed.Value      = c["cameraSpeed"].get<float>();
            if (c.contains("invertY"))          m_Controls.InvertY.Value          = c["invertY"].get<bool>();
        }

        // Gameplay
        if (j.contains("gameplay"))
        {
            auto& gp = j["gameplay"];
            if (gp.contains("autoLoot"))          m_Gameplay.AutoLoot.Value          = gp["autoLoot"].get<bool>();
            if (gp.contains("autoTarget"))        m_Gameplay.AutoTarget.Value        = gp["autoTarget"].get<bool>();
            if (gp.contains("showDamageNumbers")) m_Gameplay.ShowDamageNumbers.Value = gp["showDamageNumbers"].get<bool>();
            if (gp.contains("nameplates"))        m_Gameplay.Nameplates.Value        = gp["nameplates"].get<bool>();
        }

        m_Gameplay.WeaponEffect.Index = WeaponFlameComponent::WeaponEffectPresetNone;

        // Interface
        if (j.contains("interface"))
        {
            auto& i = j["interface"];
            if (i.contains("uiScale"))      m_Interface.UIScale.Value    = i["uiScale"].get<float>();
            if (i.contains("showMinimap"))   m_Interface.ShowMinimap.Value = i["showMinimap"].get<bool>();
            if (i.contains("chatOpacity"))   m_Interface.ChatOpacity.Value = i["chatOpacity"].get<float>();
            if (i.contains("language"))      m_Interface.LanguageCode      = i["language"].get<std::string>();
        }

        if (m_Interface.LanguageCode.empty())
            m_Interface.LanguageCode = "en";

        // Clamp values
        auto clampSlider = [](SliderSetting& s) { if (s.Value < s.Min) s.Value = s.Min; if (s.Value > s.Max) s.Value = s.Max; };
        clampSlider(m_Audio.MasterVolume);
        clampSlider(m_Audio.MusicVolume);
        clampSlider(m_Audio.SFXVolume);
        clampSlider(m_Audio.UIVolume);
        clampSlider(m_Controls.MouseSensitivity);
        clampSlider(m_Controls.CameraSpeed);
        clampSlider(m_Interface.UIScale);
        clampSlider(m_Interface.ChatOpacity);
        clampSlider(m_Graphics.RenderScale);
        clampSlider(m_Graphics.LODBias);
        clampSlider(m_Graphics.MaxVisiblePlayers);

        if (m_Video.Resolution.Index < 0 || m_Video.Resolution.Index >= RESOLUTION_COUNT)
            m_Video.Resolution.Index = 1;
        if (m_Video.FPSLimit.Index < 0 || m_Video.FPSLimit.Index >= FPS_LIMIT_COUNT)
            m_Video.FPSLimit.Index = 1;
        if (m_Video.DisplayMode.Index < 0 || m_Video.DisplayMode.Index >= DISPLAY_MODE_COUNT)
            m_Video.DisplayMode.Index = 2;

        OutputDebugStringA(("[SettingsManager] Settings loaded from " + filePath + "\n").c_str());
        return true;
    }
    catch (...)
    {
        OutputDebugStringA("[SettingsManager] Failed to load settings!\n");
        return false;
    }
}
