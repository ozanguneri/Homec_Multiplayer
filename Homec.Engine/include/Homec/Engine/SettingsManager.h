#pragma once
#include "Export.h"
#include <Windows.h>
#include <string>
#include <functional>

namespace Homec::Renderer { class DX11Renderer; }
namespace Homec::Engine  { class Scene; }

namespace Homec::Engine
{
    // ---- Setting base types ----

    struct ToggleSetting
    {
        bool Value       = false;
        bool DefaultVal  = false;
        void Reset() { Value = DefaultVal; }
    };

    struct SliderSetting
    {
        float Value      = 0.5f;
        float DefaultVal = 0.5f;
        float Min        = 0.0f;
        float Max        = 1.0f;
        void Reset() { Value = DefaultVal; }
    };

    struct DropdownSetting
    {
        int   Index      = 0;
        int   DefaultIdx = 0;
        void Reset() { Index = DefaultIdx; }
    };

    // ---- All settings ----

    struct VideoSettings
    {
        DropdownSetting Resolution;    // index into resolution list
        DropdownSetting DisplayMode;   // 0=Fullscreen, 1=Borderless, 2=Windowed
        ToggleSetting   Fullscreen;    // kept for legacy compat (synced from DisplayMode)
        ToggleSetting   VSync;
        DropdownSetting FPSLimit;      // index into fps limit list
    };

    struct GraphicsSettings
    {
        // Preset
        DropdownSetting GraphicsPreset;      // 0=Low,1=Medium,2=High,3=Ultra

        // Advanced Graphics
        DropdownSetting ShadowQuality;       // 0=Low,1=Medium,2=High,3=Ultra
        DropdownSetting TextureQuality;      // 0=Low,1=Medium,2=High
        DropdownSetting ViewDistance;         // 0=Low,1=Medium,2=High
        DropdownSetting GrassDensity;        // 0=Low,1=Medium,2=High
        DropdownSetting AntiAliasing;        // 0=Off,1=FXAA,2=MSAA
        ToggleSetting   PostProcessing;
        ToggleSetting   AmbientOcclusion;

        // World / Environment
        DropdownSetting EnvironmentQuality;  // 0=Low,1=Medium,2=High
        DropdownSetting FoliageDistance;      // 0=Low,1=Medium,2=High
        DropdownSetting EffectsQuality;      // 0=Low,1=Medium,2=High

        // Character
        DropdownSetting CharacterDetail;     // 0=Low,1=Medium,2=High
        DropdownSetting AnimationQuality;    // 0=Low,1=High
        ToggleSetting   ShowOtherPlayerEffects;

        // Performance
        SliderSetting   RenderScale;         // 0.5 – 1.0
        SliderSetting   LODBias;             // 0.0 – 2.0
        SliderSetting   MaxVisiblePlayers;   // 5 – 50
    };

    struct AudioSettings
    {
        SliderSetting MasterVolume;   // 0.0 – 1.0
        SliderSetting MusicVolume;
        SliderSetting SFXVolume;
        SliderSetting UIVolume;
    };

    struct ControlsSettings
    {
        SliderSetting MouseSensitivity;  // 0.1 – 5.0
        SliderSetting CameraSpeed;       // 0.1 – 5.0
        ToggleSetting InvertY;
    };

    struct GameplaySettings
    {
        ToggleSetting AutoLoot;
        ToggleSetting AutoTarget;
        ToggleSetting ShowDamageNumbers;
        ToggleSetting Nameplates;
        DropdownSetting WeaponEffect; // 0=None, 1=Fire, 2=TestFlame, 3=Glacier, 4=Lightning
    };

    struct InterfaceSettings
    {
        SliderSetting UIScale;        // 0.5 – 2.0
        ToggleSetting ShowMinimap;
        SliderSetting ChatOpacity;    // 0.0 – 1.0
        std::string LanguageCode = "en";
    };

    // ---- Resolution / FPS / Display-mode presets ----

    struct ResolutionPreset
    {
        int Width;
        int Height;
        const wchar_t* Label;
    };

    struct FPSPreset
    {
        int   Limit;        // 0 = unlimited
        const wchar_t* Label;
    };

    struct DisplayModePreset
    {
        const wchar_t* Label;
    };

    // ---- Central manager ----

    class HOMEC_ENGINE_API SettingsManager
    {
    public:
        SettingsManager();
        ~SettingsManager() = default;

        // Engine system references (set once during init)
        void SetRenderer(Homec::Renderer::DX11Renderer* renderer) { m_Renderer = renderer; }
        void SetHwnd(HWND hwnd) { m_Hwnd = hwnd; }
        void SetScene(Scene* scene) { m_Scene = scene; }
        void SetLanguageApplyCallback(std::function<void(const std::string&)> callback)
        {
            m_OnLanguageApply = std::move(callback);
        }

        // Apply all current settings to the engine systems
        void ApplySettings();
        void ApplyGameplaySettings();

        // Reset everything to defaults
        void ResetToDefault();

        // Apply a graphics preset (sets individual graphics settings)
        void ApplyGraphicsPreset(int presetIdx);

        // Persistence
        bool SaveSettings(const std::string& filePath) const;
        bool LoadSettings(const std::string& filePath);

        // Get config file path (assets/Config/settings.json)
        std::string GetDefaultConfigPath() const;

        // ---- Public access to settings ----
        VideoSettings&      Video()      { return m_Video; }
        AudioSettings&      Audio()      { return m_Audio; }
        ControlsSettings&   Controls()   { return m_Controls; }
        GameplaySettings&   Gameplay()   { return m_Gameplay; }
        InterfaceSettings&  Interface()  { return m_Interface; }
        GraphicsSettings&   Graphics()   { return m_Graphics; }

        const VideoSettings&      Video()      const { return m_Video; }
        const AudioSettings&      Audio()      const { return m_Audio; }
        const ControlsSettings&   Controls()   const { return m_Controls; }
        const GameplaySettings&   Gameplay()   const { return m_Gameplay; }
        const InterfaceSettings&  Interface()  const { return m_Interface; }
        const GraphicsSettings&   Graphics()   const { return m_Graphics; }

        // Static presets
        static constexpr int RESOLUTION_COUNT = 5;
        static const ResolutionPreset Resolutions[RESOLUTION_COUNT];

        static constexpr int FPS_LIMIT_COUNT = 5;
        static const FPSPreset FPSLimits[FPS_LIMIT_COUNT];

        static constexpr int DISPLAY_MODE_COUNT = 3;
        static const DisplayModePreset DisplayModes[DISPLAY_MODE_COUNT];

    private:
        void InitDefaults();
        void ApplyVideo();
        void ApplyAudio();
        void ApplyControls();
        void ApplyGraphics();
        void ApplyGameplay();

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        HWND m_Hwnd = nullptr;
        Scene* m_Scene = nullptr;

        VideoSettings     m_Video;
        GraphicsSettings  m_Graphics;
        AudioSettings     m_Audio;
        ControlsSettings  m_Controls;
        GameplaySettings  m_Gameplay;
        InterfaceSettings m_Interface;
        std::function<void(const std::string&)> m_OnLanguageApply;
    };
}
