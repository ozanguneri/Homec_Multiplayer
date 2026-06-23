#include "Homec/UI/UILayoutLoader.h"
#include <nlohmann/json.hpp>
#include <fstream>

using json = nlohmann::json;

namespace Homec::UI
{
    // ---- helpers ----
    static UIColor ReadColor(const json& j, const UIColor& def = { 1.f, 1.f, 1.f, 1.f })
    {
        UIColor c = def;
        if (!j.is_object()) return c;
        if (j.contains("r")) c.r = j["r"].get<float>();
        if (j.contains("g")) c.g = j["g"].get<float>();
        if (j.contains("b")) c.b = j["b"].get<float>();
        if (j.contains("a")) c.a = j["a"].get<float>();
        return c;
    }

    static void WriteColor(json& j, const UIColor& c)
    {
        j["r"] = c.r;
        j["g"] = c.g;
        j["b"] = c.b;
        j["a"] = c.a;
    }

    static PanelLayout ReadPanel(const json& j, const PanelLayout& def = {})
    {
        PanelLayout p = def;
        if (!j.is_object()) return p;
        if (j.contains("width"))      p.width  = j["width"].get<float>();
        if (j.contains("height"))     p.height = j["height"].get<float>();
        if (j.contains("title"))      p.title  = j["title"].get<std::string>();
        if (j.contains("background")) p.texBackground = j["background"].get<std::string>();
        return p;
    }

    static void WritePanel(json& j, const PanelLayout& p)
    {
        j["width"]      = p.width;
        j["height"]     = p.height;
        j["title"]      = p.title;
        j["background"] = p.texBackground;
    }

    static OverlayLayout ReadOverlay(const json& j, const OverlayLayout& def = {})
    {
        OverlayLayout o = def;
        if (j.is_object()) o.color = ReadColor(j, def.color);
        return o;
    }

    static ButtonLayout ReadButton(const json& j, const ButtonLayout& def = {})
    {
        ButtonLayout b = def;
        if (!j.is_object()) return b;
        if (j.contains("width"))      b.width    = j["width"].get<float>();
        if (j.contains("height"))     b.height   = j["height"].get<float>();
        if (j.contains("fontSize"))   b.fontSize = j["fontSize"].get<float>();
        if (j.contains("hitInsetX"))  b.hitInsetX = j["hitInsetX"].get<float>();
        if (j.contains("hitInsetY"))  b.hitInsetY = j["hitInsetY"].get<float>();
        if (j.contains("label"))      b.label    = j["label"].get<std::string>();
        if (j.contains("labelColor")) b.labelColor = ReadColor(j["labelColor"], def.labelColor);
        if (j.contains("texNormal"))  b.texNormal  = j["texNormal"].get<std::string>();
        if (j.contains("texHover"))   b.texHover   = j["texHover"].get<std::string>();
        if (j.contains("texPressed")) b.texPressed = j["texPressed"].get<std::string>();

        // Guvenlik siniri: acikcа yanlis yazimlardan koruma (ornek: 120120 gibi typo)
        const float MAX_DIM = 2000.0f;
        if (b.width  > MAX_DIM) b.width  = def.width;
        if (b.height > MAX_DIM) b.height = def.height;
        if (b.fontSize > 200.0f) b.fontSize = def.fontSize;

        return b;
    }

    static void WriteButton(json& j, const ButtonLayout& b)
    {
        j["width"]    = b.width;
        j["height"]   = b.height;
        j["fontSize"] = b.fontSize;
        j["label"]    = b.label;
        WriteColor(j["labelColor"], b.labelColor);
        j["texNormal"]  = b.texNormal;
        j["texHover"]   = b.texHover;
        j["texPressed"] = b.texPressed;
    }

    static DebugLayout ReadDebug(const json& j, const DebugLayout& def = {})
    {
        DebugLayout d = def;
        if (!j.is_object()) return d;
        if (j.contains("showHitBoxes"))   d.showHitBoxes   = j["showHitBoxes"].get<bool>();
        if (j.contains("normalColor"))    d.normalColor    = ReadColor(j["normalColor"],  def.normalColor);
        if (j.contains("hoverColor"))     d.hoverColor     = ReadColor(j["hoverColor"],   def.hoverColor);
        if (j.contains("pressedColor"))   d.pressedColor   = ReadColor(j["pressedColor"], def.pressedColor);
        if (j.contains("borderColor"))    d.borderColor    = ReadColor(j["borderColor"],  def.borderColor);
        if (j.contains("showDrawBoxes"))  d.showDrawBoxes  = j["showDrawBoxes"].get<bool>();
        if (j.contains("drawAreaColor"))  d.drawAreaColor  = ReadColor(j["drawAreaColor"],  def.drawAreaColor);
        if (j.contains("drawAreaBorder")) d.drawAreaBorder = ReadColor(j["drawAreaBorder"], def.drawAreaBorder);
        return d;
    }

    static void WriteDebug(json& j, const DebugLayout& d)
    {
        j["showHitBoxes"] = d.showHitBoxes;
        WriteColor(j["normalColor"],    d.normalColor);
        WriteColor(j["hoverColor"],     d.hoverColor);
        WriteColor(j["pressedColor"],   d.pressedColor);
        WriteColor(j["borderColor"],    d.borderColor);
        j["showDrawBoxes"] = d.showDrawBoxes;
        WriteColor(j["drawAreaColor"],  d.drawAreaColor);
        WriteColor(j["drawAreaBorder"], d.drawAreaBorder);
    }

    // ---- PauseMenu ----
    PauseMenuLayout UILayoutLoader::LoadPauseMenu(const std::string& jsonPath)
    {
        PauseMenuLayout layout;
        try
        {
            std::ifstream f(jsonPath);
            if (!f.is_open()) return layout;
            json j = json::parse(f);

            if (j.contains("panel"))   layout.panel   = ReadPanel(j["panel"], layout.panel);
            if (j.contains("overlay")) layout.overlay  = ReadOverlay(j["overlay"], layout.overlay);
            if (j.contains("debug"))   layout.debug    = ReadDebug(j["debug"], layout.debug);
            if (j.contains("buttonSpacing"))   layout.buttonSpacing   = j["buttonSpacing"].get<float>();
            if (j.contains("buttonStartOffY")) layout.buttonStartOffY = j["buttonStartOffY"].get<float>();

            if (j.contains("buttons") && j["buttons"].is_array())
            {
                layout.buttons.clear();
                for (auto& bj : j["buttons"])
                    layout.buttons.push_back(ReadButton(bj));
            }
        }
        catch (...) {}
        return layout;
    }

    void UILayoutLoader::SavePauseMenu(const std::string& jsonPath, const PauseMenuLayout& layout)
    {
        json j;
        WritePanel(j["panel"], layout.panel);
        WriteColor(j["overlay"], layout.overlay.color);
        WriteDebug(j["debug"], layout.debug);
        j["buttonSpacing"]   = layout.buttonSpacing;
        j["buttonStartOffY"] = layout.buttonStartOffY;

        j["buttons"] = json::array();
        for (auto& b : layout.buttons)
        {
            json bj;
            WriteButton(bj, b);
            j["buttons"].push_back(bj);
        }

        std::ofstream f(jsonPath);
        if (f.is_open()) f << j.dump(2);
    }

    // ---- SettingsMenu ----
    SettingsMenuLayout UILayoutLoader::LoadSettingsMenu(const std::string& jsonPath)
    {
        SettingsMenuLayout layout;
        try
        {
            std::ifstream f(jsonPath);
            if (!f.is_open()) return layout;
            json j = json::parse(f);

            if (j.contains("panel"))   layout.panel   = ReadPanel(j["panel"], layout.panel);
            if (j.contains("overlay")) layout.overlay  = ReadOverlay(j["overlay"], layout.overlay);
            if (j.contains("debug"))   layout.debug    = ReadDebug(j["debug"], layout.debug);

            // Tabs
            if (j.contains("tabs") && j["tabs"].is_object())
            {
                auto& t = j["tabs"];
                if (t.contains("buttonWidth"))    layout.tabs.buttonWidth  = t["buttonWidth"].get<float>();
                if (t.contains("buttonHeight"))   layout.tabs.buttonHeight = t["buttonHeight"].get<float>();
                if (t.contains("spacing"))        layout.tabs.spacing      = t["spacing"].get<float>();
                if (t.contains("offsetY"))        layout.tabs.offsetY      = t["offsetY"].get<float>();
                if (t.contains("fontSize"))       layout.tabs.fontSize     = t["fontSize"].get<float>();
                if (t.contains("activeColor"))    layout.tabs.activeColor   = ReadColor(t["activeColor"], layout.tabs.activeColor);
                if (t.contains("inactiveColor"))  layout.tabs.inactiveColor = ReadColor(t["inactiveColor"], layout.tabs.inactiveColor);
                if (t.contains("labels") && t["labels"].is_array())
                {
                    layout.tabs.labels.clear();
                    for (auto& lbl : t["labels"])
                        layout.tabs.labels.push_back(lbl.get<std::string>());
                }
            }

            // Back button
            if (j.contains("backButton"))
                layout.backButton = ReadButton(j["backButton"], layout.backButton);
            if (j.contains("backButtonMarginBottom"))
                layout.backButtonMarginBottom = j["backButtonMarginBottom"].get<float>();

            // Content area
            if (j.contains("contentArea") && j["contentArea"].is_object())
            {
                auto& ca = j["contentArea"];
                if (ca.contains("marginX"))       layout.contentArea.marginX       = ca["marginX"].get<float>();
                if (ca.contains("offsetY"))       layout.contentArea.offsetY       = ca["offsetY"].get<float>();
                if (ca.contains("height"))        layout.contentArea.height        = ca["height"].get<float>();
                if (ca.contains("bgColor"))       layout.contentArea.bgColor       = ReadColor(ca["bgColor"], layout.contentArea.bgColor);
                if (ca.contains("borderColor"))   layout.contentArea.borderColor   = ReadColor(ca["borderColor"], layout.contentArea.borderColor);
                if (ca.contains("textMarginX"))   layout.contentArea.textMarginX   = ca["textMarginX"].get<float>();
                if (ca.contains("textMarginY"))   layout.contentArea.textMarginY   = ca["textMarginY"].get<float>();
                if (ca.contains("lineHeight"))    layout.contentArea.lineHeight    = ca["lineHeight"].get<float>();
                if (ca.contains("titleFontSize")) layout.contentArea.titleFontSize = ca["titleFontSize"].get<float>();
                if (ca.contains("itemFontSize"))  layout.contentArea.itemFontSize  = ca["itemFontSize"].get<float>();
                if (ca.contains("titleColor"))    layout.contentArea.titleColor    = ReadColor(ca["titleColor"], layout.contentArea.titleColor);
                if (ca.contains("itemColor"))     layout.contentArea.itemColor     = ReadColor(ca["itemColor"], layout.contentArea.itemColor);
            }
        }
        catch (...) {}
        return layout;
    }

    void UILayoutLoader::SaveSettingsMenu(const std::string& jsonPath, const SettingsMenuLayout& layout)
    {
        json j;
        WritePanel(j["panel"], layout.panel);
        WriteColor(j["overlay"], layout.overlay.color);

        // Tabs
        auto& t = j["tabs"];
        t["buttonWidth"]  = layout.tabs.buttonWidth;
        t["buttonHeight"] = layout.tabs.buttonHeight;
        t["spacing"]      = layout.tabs.spacing;
        t["offsetY"]      = layout.tabs.offsetY;
        t["fontSize"]     = layout.tabs.fontSize;
        WriteColor(t["activeColor"],   layout.tabs.activeColor);
        WriteColor(t["inactiveColor"], layout.tabs.inactiveColor);
        t["labels"] = json::array();
        for (auto& lbl : layout.tabs.labels)
            t["labels"].push_back(lbl);

        // Back button
        WriteButton(j["backButton"], layout.backButton);
        j["backButtonMarginBottom"] = layout.backButtonMarginBottom;

        // Content area
        auto& ca = j["contentArea"];
        ca["marginX"]       = layout.contentArea.marginX;
        ca["offsetY"]       = layout.contentArea.offsetY;
        ca["height"]        = layout.contentArea.height;
        WriteColor(ca["bgColor"],     layout.contentArea.bgColor);
        WriteColor(ca["borderColor"], layout.contentArea.borderColor);
        ca["textMarginX"]   = layout.contentArea.textMarginX;
        ca["textMarginY"]   = layout.contentArea.textMarginY;
        ca["lineHeight"]    = layout.contentArea.lineHeight;
        ca["titleFontSize"] = layout.contentArea.titleFontSize;
        ca["itemFontSize"]  = layout.contentArea.itemFontSize;
        WriteColor(ca["titleColor"], layout.contentArea.titleColor);
        WriteColor(ca["itemColor"],  layout.contentArea.itemColor);

        std::ofstream f(jsonPath);
        if (f.is_open()) f << j.dump(2);
    }

    UIColor UILayoutLoader::ParseColor(const void* /*jsonNode*/, const UIColor& def)
    {
        return def;
    }
}
