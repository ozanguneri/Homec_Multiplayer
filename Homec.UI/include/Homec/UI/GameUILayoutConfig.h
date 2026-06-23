#pragma once
#include <string>
#include <vector>

namespace Homec::UI
{
    struct GameUIColor
    {
        float r = 1.0f;
        float g = 1.0f;
        float b = 1.0f;
        float a = 1.0f;
    };

    struct GameUICanvas
    {
        float width = 1920.0f;
        float height = 1080.0f;
        GameUIColor backgroundColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    };

    struct GameUIElement
    {
        std::string id;
        std::string type;
        std::string name;
        std::string text;
        std::string anchor = "TopLeft";
        std::string texture;
        std::string onClickAction = "None";
        std::string targetScreen;
        std::string parentId;

        float x = 0.0f;
        float y = 0.0f;
        float width = 100.0f;
        float height = 32.0f;
        float fontSize = 14.0f;
        float borderRadius = 0.0f;
        float opacity = 1.0f;
        float imageOpacity = 1.0f;
        float padding = 0.0f;
        bool visible = true;
        bool draggableInGame = false;
        int zIndex = 0;
        std::string imageMode = "Stretch";
        std::string styleCss;
        std::string textStyleCss;

        GameUIColor backgroundColor = { 0.10f, 0.12f, 0.16f, 0.85f };
        GameUIColor foregroundColor = { 0.20f, 0.80f, 0.25f, 1.00f };
        GameUIColor borderColor = { 0.03f, 0.04f, 0.06f, 1.00f };
        GameUIColor textColor = { 1.00f, 1.00f, 1.00f, 1.00f };
    };

    struct GameUIScreen
    {
        std::string id;
        std::string name;
        bool startsVisible = false;
        bool modal = false;
        bool pausesGameInput = false;
        std::vector<GameUIElement> elements;
    };

    struct GameUIHotkey
    {
        std::string key;
        std::string action = "ToggleScreen";
        std::string targetScreen;
        std::string targetElement;
    };

    struct GameUILayout
    {
        int version = 1;
        std::string defaultScreen = "hud";
        GameUICanvas canvas;
        std::vector<GameUIScreen> screens;
        std::vector<GameUIHotkey> hotkeys;

        // Legacy convenience list. For new layouts, use screens[*].elements.
        std::vector<GameUIElement> elements;
    };
}
