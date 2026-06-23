#include "Homec/UI/GameUILayoutLoader.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>

using json = nlohmann::json;

namespace Homec::UI
{
    static float Clamp01(float value)
    {
        if (value < 0.0f) return 0.0f;
        if (value > 1.0f) return 1.0f;
        return value;
    }

    static GameUIColor ReadColorObject(const json& j, const GameUIColor& def)
    {
        GameUIColor c = def;
        if (!j.is_object()) return c;
        if (j.contains("r")) c.r = Clamp01(j["r"].get<float>());
        if (j.contains("g")) c.g = Clamp01(j["g"].get<float>());
        if (j.contains("b")) c.b = Clamp01(j["b"].get<float>());
        if (j.contains("a")) c.a = Clamp01(j["a"].get<float>());
        return c;
    }

    static int HexNibble(char ch)
    {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return 10 + ch - 'a';
        if (ch >= 'A' && ch <= 'F') return 10 + ch - 'A';
        return 0;
    }

    static unsigned char HexByte(const std::string& s, size_t offset)
    {
        return static_cast<unsigned char>((HexNibble(s[offset]) << 4) | HexNibble(s[offset + 1]));
    }

    static GameUIColor ReadColor(const json& j, const GameUIColor& def)
    {
        if (j.is_object()) return ReadColorObject(j, def);
        if (!j.is_string()) return def;

        std::string value = j.get<std::string>();
        if (!value.empty() && value[0] == '#') value.erase(0, 1);
        if (value.size() != 8 && value.size() != 6) return def;

        size_t offset = 0;
        unsigned char a = 255;
        if (value.size() == 8)
        {
            a = HexByte(value, 0);
            offset = 2;
        }

        const unsigned char r = HexByte(value, offset + 0);
        const unsigned char g = HexByte(value, offset + 2);
        const unsigned char b = HexByte(value, offset + 4);
        return {
            r / 255.0f,
            g / 255.0f,
            b / 255.0f,
            a / 255.0f
        };
    }

    static std::string Trim(std::string value)
    {
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.erase(value.begin());
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.pop_back();
        return value;
    }

    static std::string Lower(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return value;
    }

    static bool TryParseCssFloat(const std::string& value, float& out)
    {
        char* end = nullptr;
        out = std::strtof(value.c_str(), &end);
        return end != value.c_str();
    }

    static bool CssValueIsPercent(const std::string& value)
    {
        return value.find('%') != std::string::npos;
    }

    static bool TryParseCssColor(std::string value, GameUIColor& out)
    {
        value = Lower(Trim(value));
        const size_t important = value.find("!important");
        if (important != std::string::npos)
            value = Trim(value.substr(0, important));

        if (value == "transparent") { out = { 0.0f, 0.0f, 0.0f, 0.0f }; return true; }
        if (value == "black") { out = { 0.0f, 0.0f, 0.0f, 1.0f }; return true; }
        if (value == "white") { out = { 1.0f, 1.0f, 1.0f, 1.0f }; return true; }
        if (value == "red") { out = { 1.0f, 0.0f, 0.0f, 1.0f }; return true; }
        if (value == "green") { out = { 0.0f, 0.5f, 0.0f, 1.0f }; return true; }
        if (value == "blue") { out = { 0.0f, 0.0f, 1.0f, 1.0f }; return true; }
        if (value == "yellow") { out = { 1.0f, 1.0f, 0.0f, 1.0f }; return true; }

        if (!value.empty() && value[0] == '#') value.erase(0, 1);
        if (value.size() == 3)
            value = { value[0], value[0], value[1], value[1], value[2], value[2] };
        if (value.size() != 6 && value.size() != 8) return false;

        size_t offset = 0;
        unsigned char a = 255;
        if (value.size() == 8)
        {
            a = HexByte(value, 0);
            offset = 2;
        }
        out = {
            HexByte(value, offset + 0) / 255.0f,
            HexByte(value, offset + 2) / 255.0f,
            HexByte(value, offset + 4) / 255.0f,
            a / 255.0f
        };
        return true;
    }

    static std::string StripCssComments(std::string css)
    {
        for (size_t pos = css.find("/*"); pos != std::string::npos; pos = css.find("/*", pos))
        {
            size_t end = css.find("*/", pos + 2);
            css.erase(pos, end == std::string::npos ? std::string::npos : end - pos + 2);
        }

        return css;
    }

    static bool SelectorContainsPseudoState(std::string selector)
    {
        selector = Lower(Trim(selector));
        return selector.find(":hover") != std::string::npos
            || selector.find(":active") != std::string::npos
            || selector.find(":focus") != std::string::npos
            || selector.find("::after") != std::string::npos
            || selector.find("::before") != std::string::npos;
    }

    static std::string ExtractCssDeclarations(std::string css, bool includePseudoSelectors = true)
    {
        css = StripCssComments(css);

        std::string out;
        size_t pos = 0;
        bool foundBlock = false;
        while (true)
        {
            size_t open = css.find('{', pos);
            if (open == std::string::npos) break;
            size_t close = css.find('}', open + 1);
            if (close == std::string::npos) break;

            foundBlock = true;
            const std::string selector = css.substr(pos, open - pos);
            if (includePseudoSelectors || !SelectorContainsPseudoState(selector))
            {
                out += css.substr(open + 1, close - open - 1);
                out += '\n';
            }

            pos = close + 1;
        }

        if (foundBlock)
            return out;

        return css;
    }

    static void ApplyStyleCss(GameUIElement& e)
    {
        if (e.styleCss.empty()) return;

        std::string css = ExtractCssDeclarations(e.styleCss, false);
        if (css.empty()) return;
        std::replace(css.begin(), css.end(), '\n', ';');
        std::replace(css.begin(), css.end(), '\r', ';');

        std::stringstream ss(css);
        std::string declaration;
        while (std::getline(ss, declaration, ';'))
        {
            size_t colon = declaration.find(':');
            if (colon == std::string::npos) continue;

            const std::string prop = Lower(Trim(declaration.substr(0, colon)));
            std::string value = Trim(declaration.substr(colon + 1));
            const size_t important = value.find("!important");
            if (important != std::string::npos)
                value = Trim(value.substr(0, important));

            float f = 0.0f;
            GameUIColor color;
            if ((prop == "left" || prop == "x") && TryParseCssFloat(value, f)) e.x = f;
            else if ((prop == "top" || prop == "y") && TryParseCssFloat(value, f)) e.y = f;
            else if (prop == "width" && !CssValueIsPercent(value) && TryParseCssFloat(value, f)) e.width = (std::max)(1.0f, f);
            else if (prop == "height" && !CssValueIsPercent(value) && TryParseCssFloat(value, f)) e.height = (std::max)(1.0f, f);
            else if (prop == "z-index" && TryParseCssFloat(value, f)) e.zIndex = static_cast<int>(f);
            else if (prop == "font-size" && TryParseCssFloat(value, f)) e.fontSize = std::clamp(f, 6.0f, 96.0f);
            else if (prop == "border-radius" && TryParseCssFloat(value, f)) e.borderRadius = (std::max)(0.0f, f);
            else if (prop == "padding" && TryParseCssFloat(value, f)) e.padding = (std::max)(0.0f, f);
            else if (prop == "opacity" && TryParseCssFloat(value, f)) e.opacity = Clamp01(f);
            else if (prop == "image-opacity" && TryParseCssFloat(value, f)) e.imageOpacity = Clamp01(f);
            else if ((prop == "background" || prop == "background-color") && TryParseCssColor(value, color)) e.backgroundColor = color;
            else if ((prop == "foreground" || prop == "foreground-color") && TryParseCssColor(value, color)) e.foregroundColor = color;
            else if ((prop == "color" || prop == "text-color") && TryParseCssColor(value, color)) e.textColor = color;
            else if (prop == "border-color" && TryParseCssColor(value, color)) e.borderColor = color;
            else if (prop == "image-mode") e.imageMode = value;
            else if (prop == "texture" || prop == "background-image") e.texture = value;
            else if (prop == "display") e.visible = Lower(value) != "none";
        }
    }

    static void ApplyTextStyleCss(GameUIElement& e)
    {
        if (e.textStyleCss.empty()) return;

        std::string css = ExtractCssDeclarations(e.textStyleCss);
        std::replace(css.begin(), css.end(), '\n', ';');
        std::replace(css.begin(), css.end(), '\r', ';');

        std::stringstream ss(css);
        std::string declaration;
        while (std::getline(ss, declaration, ';'))
        {
            size_t colon = declaration.find(':');
            if (colon == std::string::npos) continue;

            const std::string prop = Lower(Trim(declaration.substr(0, colon)));
            const std::string value = Trim(declaration.substr(colon + 1));
            float f = 0.0f;
            GameUIColor color;

            if (prop == "font-size" && TryParseCssFloat(value, f)) e.fontSize = std::clamp(f, 6.0f, 96.0f);
            else if (prop == "padding" && TryParseCssFloat(value, f)) e.padding = (std::max)(0.0f, f);
            else if ((prop == "color" || prop == "text-color") && TryParseCssColor(value, color)) e.textColor = color;
        }
    }

    static std::string WriteColor(const GameUIColor& c)
    {
        auto toByte = [](float value) -> int {
            value = Clamp01(value);
            return static_cast<int>(value * 255.0f + 0.5f);
        };

        std::ostringstream ss;
        ss << '#'
            << std::uppercase << std::hex << std::setfill('0')
            << std::setw(2) << toByte(c.a)
            << std::setw(2) << toByte(c.r)
            << std::setw(2) << toByte(c.g)
            << std::setw(2) << toByte(c.b);
        return ss.str();
    }

    static float ReadFloat(const json& j, const char* key, float def)
    {
        return j.contains(key) ? j[key].get<float>() : def;
    }

    static std::string ReadString(const json& j, const char* key, const std::string& def)
    {
        return j.contains(key) ? j[key].get<std::string>() : def;
    }

    static bool ReadBool(const json& j, const char* key, bool def)
    {
        return j.contains(key) ? j[key].get<bool>() : def;
    }

    static int ReadInt(const json& j, const char* key, int def)
    {
        return j.contains(key) ? j[key].get<int>() : def;
    }

    static GameUIElement ReadElement(const json& item)
    {
        GameUIElement e;
        e.id = ReadString(item, "id", e.id);
        e.type = ReadString(item, "type", e.type);
        e.name = ReadString(item, "name", e.name);
        e.text = ReadString(item, "text", e.text);
        e.anchor = ReadString(item, "anchor", e.anchor);
        e.texture = ReadString(item, "texture", e.texture);
        e.onClickAction = ReadString(item, "onClickAction", e.onClickAction);
        e.targetScreen = ReadString(item, "targetScreen", e.targetScreen);
        e.parentId = ReadString(item, "parentId", e.parentId);
        if (e.parentId.empty() && (e.type == "SkillSlot" || e.type == "SkillPageButton" || e.type == "SkillPageChanger" || e.type == "SkillButton"))
            e.parentId = e.targetScreen;
        e.x = ReadFloat(item, "x", e.x);
        e.y = ReadFloat(item, "y", e.y);
        e.width = ReadFloat(item, "width", e.width);
        e.height = ReadFloat(item, "height", e.height);
        e.fontSize = ReadFloat(item, "fontSize", e.fontSize);
        e.borderRadius = ReadFloat(item, "borderRadius", e.borderRadius);
        e.opacity = ReadFloat(item, "opacity", e.opacity);
        e.imageOpacity = ReadFloat(item, "imageOpacity", e.imageOpacity);
        e.padding = ReadFloat(item, "padding", e.padding);
        e.visible = ReadBool(item, "visible", e.visible);
        e.draggableInGame = ReadBool(item, "draggableInGame", e.draggableInGame);
        e.zIndex = ReadInt(item, "zIndex", e.zIndex);
        e.imageMode = ReadString(item, "imageMode", e.imageMode);
        e.styleCss = ReadString(item, "styleCss", e.styleCss);
        e.textStyleCss = ReadString(item, "textStyleCss", e.textStyleCss);

        if (item.contains("backgroundColor")) e.backgroundColor = ReadColor(item["backgroundColor"], e.backgroundColor);
        if (item.contains("foregroundColor")) e.foregroundColor = ReadColor(item["foregroundColor"], e.foregroundColor);
        if (item.contains("borderColor")) e.borderColor = ReadColor(item["borderColor"], e.borderColor);
        if (item.contains("textColor")) e.textColor = ReadColor(item["textColor"], e.textColor);
        ApplyStyleCss(e);
        ApplyTextStyleCss(e);
        return e;
    }

    static void WriteElement(json& item, const GameUIElement& e)
    {
        item["id"] = e.id;
        item["type"] = e.type;
        item["name"] = e.name;
        item["text"] = e.text;
        item["anchor"] = e.anchor;
        item["texture"] = e.texture;
        item["onClickAction"] = e.onClickAction;
        item["targetScreen"] = e.targetScreen;
        item["parentId"] = e.parentId;
        item["x"] = e.x;
        item["y"] = e.y;
        item["width"] = e.width;
        item["height"] = e.height;
        item["fontSize"] = e.fontSize;
        item["borderRadius"] = e.borderRadius;
        item["opacity"] = e.opacity;
        item["imageOpacity"] = e.imageOpacity;
        item["padding"] = e.padding;
        item["visible"] = e.visible;
        item["draggableInGame"] = e.draggableInGame;
        item["zIndex"] = e.zIndex;
        item["imageMode"] = e.imageMode;
        item["styleCss"] = e.styleCss;
        item["textStyleCss"] = e.textStyleCss;
        item["backgroundColor"] = WriteColor(e.backgroundColor);
        item["foregroundColor"] = WriteColor(e.foregroundColor);
        item["borderColor"] = WriteColor(e.borderColor);
        item["textColor"] = WriteColor(e.textColor);
    }

    GameUILayout GameUILayoutLoader::Load(const std::string& jsonPath)
    {
        GameUILayout layout;
        try
        {
            std::ifstream f(jsonPath);
            if (!f.is_open()) return layout;

            json j = json::parse(f);
            layout.version = ReadInt(j, "version", layout.version);
            layout.defaultScreen = ReadString(j, "defaultScreen", layout.defaultScreen);

            if (j.contains("canvas") && j["canvas"].is_object())
            {
                const auto& c = j["canvas"];
                layout.canvas.width = ReadFloat(c, "width", layout.canvas.width);
                layout.canvas.height = ReadFloat(c, "height", layout.canvas.height);
                if (c.contains("backgroundColor"))
                    layout.canvas.backgroundColor = ReadColor(c["backgroundColor"], layout.canvas.backgroundColor);
            }

            if (j.contains("elements") && j["elements"].is_array())
            {
                layout.elements.clear();
                for (const auto& item : j["elements"])
                {
                    if (!item.is_object()) continue;
                    layout.elements.push_back(ReadElement(item));
                }
            }

            if (j.contains("screens") && j["screens"].is_array())
            {
                layout.screens.clear();
                for (const auto& screenJson : j["screens"])
                {
                    if (!screenJson.is_object()) continue;

                    GameUIScreen screen;
                    screen.id = ReadString(screenJson, "id", screen.id);
                    screen.name = ReadString(screenJson, "name", screen.name);
                    screen.startsVisible = ReadBool(screenJson, "startsVisible", screen.startsVisible);
                    screen.modal = ReadBool(screenJson, "modal", screen.modal);
                    screen.pausesGameInput = ReadBool(screenJson, "pausesGameInput", screen.pausesGameInput);

                    if (screenJson.contains("elements") && screenJson["elements"].is_array())
                    {
                        for (const auto& item : screenJson["elements"])
                        {
                            if (item.is_object()) screen.elements.push_back(ReadElement(item));
                        }
                    }

                    layout.screens.push_back(screen);
                }
            }

            if (j.contains("hotkeys") && j["hotkeys"].is_array())
            {
                layout.hotkeys.clear();
                for (const auto& hotkeyJson : j["hotkeys"])
                {
                    if (!hotkeyJson.is_object()) continue;
                    GameUIHotkey hotkey;
                    hotkey.key = ReadString(hotkeyJson, "key", hotkey.key);
                    hotkey.action = ReadString(hotkeyJson, "action", hotkey.action);
                    hotkey.targetScreen = ReadString(hotkeyJson, "targetScreen", hotkey.targetScreen);
                    hotkey.targetElement = ReadString(hotkeyJson, "targetElement", hotkey.targetElement);
                    layout.hotkeys.push_back(hotkey);
                }
            }
        }
        catch (...) {}
        return layout;
    }

    void GameUILayoutLoader::Save(const std::string& jsonPath, const GameUILayout& layout)
    {
        json j;
        j["version"] = layout.version;
        j["defaultScreen"] = layout.defaultScreen;
        j["canvas"]["width"] = layout.canvas.width;
        j["canvas"]["height"] = layout.canvas.height;
        j["canvas"]["backgroundColor"] = WriteColor(layout.canvas.backgroundColor);

        j["screens"] = json::array();
        for (const auto& screen : layout.screens)
        {
            json screenJson;
            screenJson["id"] = screen.id;
            screenJson["name"] = screen.name;
            screenJson["startsVisible"] = screen.startsVisible;
            screenJson["modal"] = screen.modal;
            screenJson["pausesGameInput"] = screen.pausesGameInput;
            screenJson["elements"] = json::array();
            for (const auto& e : screen.elements)
            {
                json item;
                WriteElement(item, e);
                screenJson["elements"].push_back(item);
            }
            j["screens"].push_back(screenJson);
        }

        j["hotkeys"] = json::array();
        for (const auto& hotkey : layout.hotkeys)
        {
            json hotkeyJson;
            hotkeyJson["key"] = hotkey.key;
            hotkeyJson["action"] = hotkey.action;
            hotkeyJson["targetScreen"] = hotkey.targetScreen;
            hotkeyJson["targetElement"] = hotkey.targetElement;
            j["hotkeys"].push_back(hotkeyJson);
        }

        std::ofstream f(jsonPath);
        if (f.is_open()) f << j.dump(2);
    }
}
