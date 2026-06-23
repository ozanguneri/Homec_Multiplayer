#pragma once
#include <string>
#include <vector>

namespace Homec::UI
{
    struct UIColor
    {
        float r = 1.0f;
        float g = 1.0f;
        float b = 1.0f;
        float a = 1.0f;
    };

    struct ButtonLayout
    {
        float width      = 260.0f;
        float height     = 52.0f;
        float fontSize   = 18.0f;
        float hitInsetX  = 0.0f;   // hit alani sol+sag iceride bu kadar kuculur
        float hitInsetY  = 0.0f;   // hit alani ust+alt iceride bu kadar kuculur
        std::string label;
        UIColor labelColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        std::string texNormal  = "Buttons/btn_green_normal.png";
        std::string texHover   = "Buttons/btn_green_hover.png";
        std::string texPressed = "Buttons/btn_green_pressed.png";
    };

    struct PanelLayout
    {
        float width  = 420.0f;
        float height = 380.0f;
        std::string title;
        std::string texBackground = "Panels/menu_panel.png";
    };

    struct OverlayLayout
    {
        UIColor color = { 0.0f, 0.0f, 0.0f, 0.65f };
    };

    // Debug: buton hit-area gorselleştirmesi (JSON'dan konfigüre edilebilir)
    struct DebugLayout
    {
        bool    showHitBoxes       = false;
        UIColor normalColor        = { 0.0f, 0.5f, 1.0f, 0.25f };  // mavi
        UIColor hoverColor         = { 0.0f, 1.0f, 0.4f, 0.40f };  // yesil
        UIColor pressedColor       = { 1.0f, 0.3f, 0.0f, 0.50f };  // turuncu
        UIColor borderColor        = { 0.0f, 0.6f, 1.0f, 1.00f };  // parlak mavi cizgi

        bool    showDrawBoxes      = false;
        UIColor drawAreaColor      = { 1.0f, 0.8f, 0.0f, 0.12f };  // sari dolgu
        UIColor drawAreaBorder     = { 1.0f, 0.8f, 0.0f, 0.80f };  // sari cizgi
    };

    // ---- Pause Menu ----
    struct PauseMenuLayout
    {
        PanelLayout   panel   = { 420.0f, 380.0f, "Menu", "Panels/menu_panel.png" };
        OverlayLayout overlay;
        DebugLayout   debug;
        float buttonSpacing    = 3.0f;
        float buttonStartOffY  = 80.0f;
        std::vector<ButtonLayout> buttons;
    };

    // ---- Settings Menu ----
    struct TabLayout
    {
        float buttonWidth  = 120.0f;
        float buttonHeight = 38.0f;
        float spacing      = 6.0f;
        float offsetY      = 60.0f;
        float fontSize     = 14.0f;
        UIColor activeColor   = { 1.0f, 0.95f, 0.55f, 1.0f };
        UIColor inactiveColor = { 0.85f, 0.80f, 0.65f, 1.0f };
        std::vector<std::string> labels;
    };

    struct ContentAreaLayout
    {
        float marginX       = 30.0f;
        float offsetY       = 120.0f;
        float height        = 300.0f;
        UIColor bgColor     = { 0.03f, 0.02f, 0.01f, 0.5f };
        UIColor borderColor = { 0.35f, 0.28f, 0.10f, 0.6f };
        float textMarginX   = 20.0f;
        float textMarginY   = 20.0f;
        float lineHeight    = 28.0f;
        float titleFontSize = 20.0f;
        float itemFontSize  = 16.0f;
        UIColor titleColor  = { 0.95f, 0.85f, 0.45f, 1.0f };
        UIColor itemColor   = { 0.85f, 0.82f, 0.70f, 1.0f };
    };

    struct SettingsMenuLayout
    {
        PanelLayout   panel   = { 700.0f, 520.0f, "Settings", "Panels/settings_panel.png" };
        OverlayLayout overlay;
        DebugLayout   debug;
        TabLayout     tabs;
        ButtonLayout  backButton = { 200.0f, 46.0f, 18.0f, 0.0f, 0.0f, "Back",
                                     { 1.0f, 1.0f, 1.0f, 1.0f },
                                     "Buttons/btn_green_normal.png",
                                     "Buttons/btn_green_hover.png",
                                     "Buttons/btn_green_pressed.png" };
        float backButtonMarginBottom = 24.0f;
        ContentAreaLayout contentArea;
    };
}
