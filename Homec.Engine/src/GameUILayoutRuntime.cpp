#include "Homec/Engine/GameUILayoutRuntime.h"

#include "Homec/Engine/CombatLog.h"
#include "Homec/Engine/GameDataManager.h"
#include "Homec/Engine/InputBindingResolver.h"
#include "Homec/Engine/Input.h"
#include "Homec/Engine/LocalizationManager.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <Homec/UI/GameUILayoutLoader.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

using Homec::UI::GameUIElement;
using Homec::UI::GameUIScreen;
using json = nlohmann::json;

namespace Homec::Engine
{
    static std::string LowerAscii(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }
    static float Clamp01(float value)
    {
        return std::clamp(value, 0.0f, 1.0f);
    }
    static std::string TrimAscii(std::string value)
    {
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.erase(value.begin());
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.pop_back();
        return value;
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
    static std::string ExtractCssDeclarationsForSelector(const std::string& cssInput, const std::string& selectorToken)
    {
        std::string css = StripCssComments(cssInput);
        const std::string token = LowerAscii(selectorToken);

        std::string out;
        size_t pos = 0;
        while (true)
        {
            size_t open = css.find('{', pos);
            if (open == std::string::npos) break;

            size_t close = css.find('}', open + 1);
            if (close == std::string::npos) break;

            const std::string selector = LowerAscii(css.substr(pos, open - pos));
            if (selector.find(token) != std::string::npos)
            {
                out += css.substr(open + 1, close - open - 1);
                out += '\n';
            }

            pos = close + 1;
        }

        return out;
    }
    static bool TryGetCssProperty(const std::string& css, const std::string& key, std::string& value)
    {
        std::string normalized = css;
        std::replace(normalized.begin(), normalized.end(), '\n', ';');
        std::replace(normalized.begin(), normalized.end(), '\r', ';');

        std::stringstream ss(normalized);
        std::string declaration;
        const std::string loweredKey = LowerAscii(key);
        bool found = false;
        while (std::getline(ss, declaration, ';'))
        {
            size_t colon = declaration.find(':');
            if (colon == std::string::npos) continue;

            const std::string prop = LowerAscii(TrimAscii(declaration.substr(0, colon)));
            if (prop != loweredKey) continue;

            value = TrimAscii(declaration.substr(colon + 1));
            found = true;
        }

        return found;
    }
    static bool TryGetCssFloat(const std::string& css, const std::string& key, float& value)
    {
        std::string raw;
        if (!TryGetCssProperty(css, key, raw))
            return false;

        char* end = nullptr;
        value = std::strtof(raw.c_str(), &end);
        return end != raw.c_str();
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
    static bool TryParseRgbColor(std::string value, Homec::UI::GameUIColor& out)
    {
        value = LowerAscii(TrimAscii(value));

        const size_t open = value.find('(');
        const size_t close = value.find(')', open == std::string::npos ? 0 : open + 1);
        if (open == std::string::npos || close == std::string::npos)
            return false;

        const std::string fn = TrimAscii(value.substr(0, open));
        if (fn != "rgb" && fn != "rgba")
            return false;

        std::stringstream ss(value.substr(open + 1, close - open - 1));
        std::string part;
        std::vector<float> components;
        while (std::getline(ss, part, ','))
        {
            part = TrimAscii(part);
            if (part.empty())
                return false;

            char* end = nullptr;
            const float component = std::strtof(part.c_str(), &end);
            if (end == part.c_str())
                return false;

            components.push_back(component);
        }

        if ((fn == "rgb" && components.size() != 3) || (fn == "rgba" && components.size() != 4))
            return false;

        out = {
            Clamp01(components[0] / 255.0f),
            Clamp01(components[1] / 255.0f),
            Clamp01(components[2] / 255.0f),
            Clamp01(fn == "rgba" ? components[3] : 1.0f)
        };
        return true;
    }
    static bool TryParseHexColor(std::string value, Homec::UI::GameUIColor& out)
    {
        value = TrimAscii(value);
        if (value.empty() || value[0] != '#')
            return false;

        value.erase(value.begin());
        if (value.size() == 3)
            value = { value[0], value[0], value[1], value[1], value[2], value[2] };
        if (value.size() != 6 && value.size() != 8)
            return false;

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
    static bool TryExtractEmbeddedColorToken(const std::string& value, std::string& token)
    {
        const std::string lower = LowerAscii(value);

        size_t open = lower.find("rgba(");
        if (open != std::string::npos)
        {
            size_t close = lower.find(')', open + 5);
            if (close != std::string::npos)
            {
                token = value.substr(open, close - open + 1);
                return true;
            }
        }

        open = lower.find("rgb(");
        if (open != std::string::npos)
        {
            size_t close = lower.find(')', open + 4);
            if (close != std::string::npos)
            {
                token = value.substr(open, close - open + 1);
                return true;
            }
        }

        open = value.find('#');
        if (open != std::string::npos)
        {
            size_t end = open + 1;
            while (end < value.size() && std::isxdigit(static_cast<unsigned char>(value[end])))
                ++end;

            const size_t length = end - open;
            if (length == 4 || length == 7 || length == 9)
            {
                token = value.substr(open, length);
                return true;
            }
        }

        return false;
    }
    static bool TryParseCssColor(std::string value, Homec::UI::GameUIColor& out)
    {
        value = LowerAscii(TrimAscii(value));
        const size_t important = value.find("!important");
        if (important != std::string::npos)
            value = TrimAscii(value.substr(0, important));

        if (value == "transparent") { out = { 0.0f, 0.0f, 0.0f, 0.0f }; return true; }
        if (value == "black") { out = { 0.0f, 0.0f, 0.0f, 1.0f }; return true; }
        if (value == "white") { out = { 1.0f, 1.0f, 1.0f, 1.0f }; return true; }
        if (value == "red") { out = { 1.0f, 0.0f, 0.0f, 1.0f }; return true; }
        if (value == "green") { out = { 0.0f, 0.5f, 0.0f, 1.0f }; return true; }
        if (value == "blue") { out = { 0.0f, 0.0f, 1.0f, 1.0f }; return true; }
        if (value == "yellow") { out = { 1.0f, 1.0f, 0.0f, 1.0f }; return true; }

        if (TryParseRgbColor(value, out) || TryParseHexColor(value, out))
            return true;

        std::string embedded;
        if (TryExtractEmbeddedColorToken(value, embedded))
            return TryParseCssColor(embedded, out);

        return false;
    }
    static bool TryReadCssColor(const std::string& css, const std::string& key, Homec::UI::GameUIColor& out)
    {
        std::string value;
        return TryGetCssProperty(css, key, value) && TryParseCssColor(value, out);
    }
    static bool TryReadScaleTransform(const std::string& css, float& scale)
    {
        std::string transform;
        if (!TryGetCssProperty(css, "transform", transform))
            return false;

        transform = LowerAscii(transform);
        const size_t scalePos = transform.find("scale(");
        if (scalePos == std::string::npos)
            return false;

        const char* start = transform.c_str() + scalePos + 6;
        char* end = nullptr;
        const float parsed = std::strtof(start, &end);
        if (end == start)
            return false;

        scale = std::clamp(parsed, 0.1f, 3.0f);
        return true;
    }
    struct InteractionStyleState
    {
        bool hasOverlayBackground = false;
        Homec::UI::GameUIColor overlayBackground = { 0.0f, 0.0f, 0.0f, 0.0f };
        bool hasOverlayBorder = false;
        Homec::UI::GameUIColor overlayBorder = { 0.0f, 0.0f, 0.0f, 0.0f };
        bool hasBorderRadius = false;
        float borderRadius = 0.0f;
        bool hasScale = false;
        float scale = 1.0f;
        bool hasOpacity = false;
        float opacity = 1.0f;
        bool hasImageOpacity = false;
        float imageOpacity = 1.0f;
    };
    static void MergeInteractionStyle(const std::string& css, InteractionStyleState& state)
    {
        Homec::UI::GameUIColor color;
        if (TryReadCssColor(css, "background", color) || TryReadCssColor(css, "background-color", color))
        {
            state.hasOverlayBackground = true;
            state.overlayBackground = color;
        }

        if (TryReadCssColor(css, "border-color", color) || TryReadCssColor(css, "border", color))
        {
            state.hasOverlayBorder = true;
            state.overlayBorder = color;
        }
        else if (!state.hasOverlayBorder && TryReadCssColor(css, "box-shadow", color))
        {
            state.hasOverlayBorder = true;
            state.overlayBorder = color;
        }

        float f = 0.0f;
        if (TryGetCssFloat(css, "border-radius", f))
        {
            state.hasBorderRadius = true;
            state.borderRadius = (std::max)(0.0f, f);
        }

        if (TryReadScaleTransform(css, f))
        {
            state.hasScale = true;
            state.scale = f;
        }

        if (TryGetCssFloat(css, "opacity", f))
        {
            state.hasOpacity = true;
            state.opacity = Clamp01(f);
        }

        if (TryGetCssFloat(css, "image-opacity", f))
        {
            state.hasImageOpacity = true;
            state.imageOpacity = Clamp01(f);
        }
    }
    static InteractionStyleState ResolveInteractionStyle(const Homec::UI::GameUIElement& element, bool hovered, bool pressed)
    {
        InteractionStyleState state;

        if (hovered)
            MergeInteractionStyle(ExtractCssDeclarationsForSelector(element.styleCss, ":hover"), state);

        if (pressed)
            MergeInteractionStyle(ExtractCssDeclarationsForSelector(element.styleCss, ":active"), state);

        return state;
    }
    static void DrawRoundedFill(Homec::Renderer::DX11Renderer* renderer, float x, float y, float w, float h, float radius, const Homec::UI::GameUIColor& color, float opacity)
    {
        ID2D1RenderTarget* rt = renderer ? renderer->GetD2DRenderTarget() : nullptr;
        if (!rt) return;

        ID2D1SolidColorBrush* brush = nullptr;
        rt->CreateSolidColorBrush(D2D1::ColorF(color.r, color.g, color.b, color.a * opacity), &brush);
        if (!brush) return;
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), radius, radius), brush);
        brush->Release();
    }

    static void DrawRoundedBorder(Homec::Renderer::DX11Renderer* renderer, float x, float y, float w, float h, float radius, const Homec::UI::GameUIColor& color, float opacity)
    {
        ID2D1RenderTarget* rt = renderer ? renderer->GetD2DRenderTarget() : nullptr;
        if (!rt) return;

        ID2D1SolidColorBrush* brush = nullptr;
        rt->CreateSolidColorBrush(D2D1::ColorF(color.r, color.g, color.b, color.a * opacity), &brush);
        if (!brush) return;
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), radius, radius), brush, 2.0f);
        brush->Release();
    }

    static int ReadSkillPageCount(const GameUIElement& element)
    {
        const std::string key = "skill-pages";
        size_t pos = element.styleCss.find(key);
        if (pos == std::string::npos) return EngineRuntimeConfig::SkillPageCount;
        pos = element.styleCss.find(':', pos + key.size());
        if (pos == std::string::npos) return EngineRuntimeConfig::SkillPageCount;
        int pages = std::atoi(element.styleCss.c_str() + pos + 1);
        return std::clamp(pages, 1, EngineRuntimeConfig::SkillPageCount);
    }

    static float ReadStyleFloat(const GameUIElement& element, const std::string& key, float fallback)
    {
        size_t pos = element.styleCss.find(key);
        if (pos == std::string::npos) return fallback;
        pos = element.styleCss.find(':', pos + key.size());
        if (pos == std::string::npos) return fallback;
        const char* start = element.styleCss.c_str() + pos + 1;
        char* end = nullptr;
        const float value = std::strtof(start, &end);
        return end != start ? value : fallback;
    }

    static float ReadCssFloat(const std::string& css, const std::string& key, float fallback)
    {
        size_t pos = css.find(key);
        if (pos == std::string::npos) return fallback;
        pos = css.find(':', pos + key.size());
        if (pos == std::string::npos) return fallback;
        const char* start = css.c_str() + pos + 1;
        char* end = nullptr;
        const float value = std::strtof(start, &end);
        return end != start ? value : fallback;
    }

    static std::string ReadCssValue(const std::string& css, const std::string& key)
    {
        size_t pos = css.rfind(key);
        if (pos == std::string::npos) return {};
        pos = css.find(':', pos + key.size());
        if (pos == std::string::npos) return {};
        size_t end = css.find(';', pos + 1);
        if (end == std::string::npos) end = css.find('\n', pos + 1);
        std::string value = css.substr(pos + 1, end == std::string::npos ? std::string::npos : end - pos - 1);
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.erase(value.begin());
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.pop_back();
        return value;
    }

    static bool CssValueIsPercent(const std::string& value)
    {
        return value.find('%') != std::string::npos;
    }

    static bool CssHasProperty(const std::string& css, const std::string& key)
    {
        return css.find(key) != std::string::npos;
    }

    static bool CssValueContainsToken(const std::string& css, const std::string& key, const std::string& token)
    {
        return LowerAscii(ReadCssValue(css, key)).find(LowerAscii(token)) != std::string::npos;
    }

    static bool CssAllowsWrappedText(const std::string& css)
    {
        const std::string whiteSpace = LowerAscii(ReadCssValue(css, "white-space"));
        const bool whiteSpaceWraps =
            whiteSpace.empty() ||
            whiteSpace == "normal" ||
            whiteSpace == "pre-wrap" ||
            whiteSpace == "pre-line";

        if (!whiteSpaceWraps)
            return false;

        return CssValueContainsToken(css, "overflow-wrap", "break-word") ||
               CssValueContainsToken(css, "overflow-wrap", "anywhere") ||
               CssValueContainsToken(css, "word-wrap", "break-word") ||
               CssValueContainsToken(css, "word-wrap", "anywhere");
    }

    static bool CssHasAutoVerticalScroll(const std::string& css)
    {
        return CssValueContainsToken(css, "overflow-y", "auto") ||
               CssValueContainsToken(css, "overflow-y", "scroll") ||
               CssValueContainsToken(css, "overflow", "auto") ||
               CssValueContainsToken(css, "overflow", "scroll");
    }

    static std::vector<std::wstring> WrapTextForWidth(const std::wstring& text, int maxChars)
    {
        const int safeMaxChars = (std::max)(1, maxChars);
        std::vector<std::wstring> lines;
        std::wstring paragraph;

        auto flushParagraph = [&](const std::wstring& value)
        {
            std::wstring current;
            size_t i = 0;
            while (i < value.size())
            {
                while (i < value.size() && std::iswspace(value[i]))
                    ++i;
                if (i >= value.size())
                    break;

                const size_t wordStart = i;
                while (i < value.size() && !std::iswspace(value[i]))
                    ++i;

                std::wstring word = value.substr(wordStart, i - wordStart);
                while (static_cast<int>(word.size()) > safeMaxChars)
                {
                    if (!current.empty())
                    {
                        lines.push_back(current);
                        current.clear();
                    }

                    lines.push_back(word.substr(0, static_cast<size_t>(safeMaxChars)));
                    word.erase(0, static_cast<size_t>(safeMaxChars));
                }

                if (current.empty())
                {
                    current = word;
                }
                else if (static_cast<int>(current.size() + 1 + word.size()) <= safeMaxChars)
                {
                    current += L" ";
                    current += word;
                }
                else
                {
                    lines.push_back(current);
                    current = word;
                }
            }

            if (!current.empty())
                lines.push_back(current);
            else if (value.empty())
                lines.push_back(L"");
        };

        for (wchar_t ch : text)
        {
            if (ch == L'\r')
                continue;

            if (ch == L'\n')
            {
                flushParagraph(paragraph);
                paragraph.clear();
                continue;
            }

            paragraph.push_back(ch);
        }

        flushParagraph(paragraph);
        if (lines.empty())
            lines.push_back(L"");
        return lines;
    }

    static int ReadStyleInt(const GameUIElement& element, const std::string& key, int fallback)
    {
        return static_cast<int>(ReadStyleFloat(element, key, static_cast<float>(fallback)));
    }

    static bool IsChatInputElement(const GameUIElement& element)
    {
        return element.id == "InputBox_Chat" || element.name == "InputBox_Chat";
    }

    static bool IsChatBoxElement(const GameUIElement& element)
    {
        return element.id == "Chat_box" || element.name == "Chat_box";
    }

    static bool IsPrivateMessageInputElement(const GameUIElement& element)
    {
        return element.id == "Private_Message_InputBox" || element.name == "Private Message Input";
    }

    static bool IsMessageListPanelElement(const GameUIElement& element)
    {
        return element.id == "MessageList_Panel" || element.name == "MessageList";
    }

    static bool IsPrivateMessagePanelElement(const GameUIElement& element)
    {
        return element.id == "PrivateMessage_Panel" || element.name == "Private Message";
    }

    static bool IsMouseOverElementBounds(const GameUIElement& element, float scaleX, float scaleY)
    {
        if (element.width <= 0.0f || element.height <= 0.0f)
            return false;

        const float x = element.x * scaleX;
        const float y = element.y * scaleY;
        const float w = element.width * scaleX;
        const float h = element.height * scaleY;
        const float mx = static_cast<float>(Input::MouseScreenX);
        const float my = static_cast<float>(Input::MouseScreenY);
        return mx >= x && mx <= x + w && my >= y && my <= y + h;
    }

    static bool IsExplicitClickTargetElement(const GameUIElement& element)
    {
        if (element.type == "SkillBar")
            return true;

        if (element.type.find("Button") != std::string::npos)
            return true;

        if (!element.onClickAction.empty() && element.onClickAction != "None")
            return true;

        if (IsChatInputElement(element) || IsPrivateMessageInputElement(element))
            return true;

        return element.id == "Message_List" ||
               element.name == "Message List" ||
               element.id == "Messages_Button" ||
               element.id == "Close_Button" ||
               element.id == "CloseMessage_Button" ||
               element.id == "Back_Button" ||
               element.id == "Button_92690093";
    }

    static bool HasVisibleWideText(const std::wstring& value)
    {
        for (wchar_t ch : value)
        {
            if (!std::iswspace(static_cast<wint_t>(ch)))
                return true;
        }

        return false;
    }


    GameUILayoutRuntime::~GameUILayoutRuntime()
    {
        Shutdown();
    }

    void GameUILayoutRuntime::Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui, int viewportW, int viewportH)
    {
        m_Renderer = renderer;
        m_UI = ui;
        SetViewport(viewportW, viewportH);

        if (m_Renderer)
        {
            std::filesystem::path layoutPath = std::filesystem::path(m_Renderer->GetAssetsPath()) / L"UI" / L"game_ui_layout.json";
            LoadLayout(layoutPath.string());
        }
    }

    void GameUILayoutRuntime::Shutdown()
    {
        for (auto& [_, bitmap] : m_BitmapCache)
        {
            if (bitmap) bitmap->Release();
        }
        m_BitmapCache.clear();
        m_TexturePathCache.clear();
        m_ScreenVisibility.clear();
        m_ScreenActivationOrder.clear();
        m_ElementVisibilityCache.clear();
        m_KeyWasDown.clear();
        m_SkillActivePage.clear();
        m_ActiveSkillTreePage = 0;
        m_IsDraggingSkill = false;
        m_DraggingSkillId = 0;
        m_DraggingSkillIconPath.clear();
        m_CombatLog = nullptr;
        m_CombatLogScrollOffset = 0;
        m_LastCombatLogEntryCount = 0;
        m_ChatUiVisibleUntilTick = 0;
        m_Renderer = nullptr;
        m_UI = nullptr;
    }

    bool GameUILayoutRuntime::LoadLayout(const std::string& jsonPath)
    {
        m_LayoutPath = jsonPath;
        m_Layout = Homec::UI::GameUILayoutLoader::Load(jsonPath);
        m_ScreenVisibility.clear();
        m_ScreenActivationOrder.clear();
        m_NextScreenActivationOrder = 1;
        m_ElementVisibilityCache.clear();
        m_ActiveSkillTreePage = 0;

        bool hasVisibleScreen = false;
        for (const auto& screen : m_Layout.screens)
        {
            m_ScreenVisibility[screen.id] = screen.startsVisible;
            if (screen.startsVisible)
                m_ScreenActivationOrder[screen.id] = m_NextScreenActivationOrder++;
            hasVisibleScreen = hasVisibleScreen || screen.startsVisible;
        }

        if (!hasVisibleScreen && !m_Layout.defaultScreen.empty())
        {
            m_ScreenVisibility[m_Layout.defaultScreen] = true;
            m_ScreenActivationOrder[m_Layout.defaultScreen] = m_NextScreenActivationOrder++;
        }

        return !m_Layout.screens.empty() || !m_Layout.elements.empty();
    }

    void GameUILayoutRuntime::ReloadLayout()
    {
        for (auto& [_, bitmap] : m_BitmapCache)
        {
            if (bitmap) bitmap->Release();
        }
        m_BitmapCache.clear();
        m_TexturePathCache.clear();

        if (!m_LayoutPath.empty())
            LoadLayout(m_LayoutPath);
    }

    void GameUILayoutRuntime::SetViewport(int viewportW, int viewportH)
    {
        m_ViewportW = viewportW > 0 ? viewportW : EngineRuntimeConfig::DefaultViewportWidth;
        m_ViewportH = viewportH > 0 ? viewportH : EngineRuntimeConfig::DefaultViewportHeight;
    }

    void GameUILayoutRuntime::SetCombatLog(const CombatLog* combatLog)
    {
        m_CombatLog = combatLog;
        m_CombatLogScrollOffset = 0;
        m_LastCombatLogEntryCount = combatLog ? combatLog->GetEntries().size() : 0;
    }

    void GameUILayoutRuntime::HandleInput()
    {
        UpdatePrivateMessageInput();
        UpdateChatInput();

        const bool textInputActive = IsChatInputActive();

        if (m_HotkeysEnabled)
        {
            for (const auto& hotkey : m_Layout.hotkeys)
            {
                int vk = InputBindingResolver::ToVirtualKey(hotkey.key);
                if (vk == 0) continue;

                bool down = Input::IsKeyDown(vk);
                bool wasDown = m_KeyWasDown[vk];
                if (down && !wasDown && !textInputActive && Input::IsHotkeyEnabled(vk))
                {
                    if (hotkey.action == "ShowScreen")
                        ShowScreen(hotkey.targetScreen);
                    else if (hotkey.action == "HideScreen")
                        HideScreen(hotkey.targetScreen);
                    else if (hotkey.action == "CloseScreen")
                        HideScreen(hotkey.targetScreen);
                    else if (hotkey.action == "SwitchScreen")
                        ShowScreen(hotkey.targetScreen);
                    else if (hotkey.action == "ToggleScreen")
                        ToggleScreen(hotkey.targetScreen);
                    else if (hotkey.action == "ShowElement")
                        SetElementVisible(hotkey.targetElement.empty() ? hotkey.targetScreen : hotkey.targetElement, true);
                    else if (hotkey.action == "HideElement")
                        SetElementVisible(hotkey.targetElement.empty() ? hotkey.targetScreen : hotkey.targetElement, false);
                    else if (hotkey.action == "ToggleElement")
                        ToggleElement(hotkey.targetElement.empty() ? hotkey.targetScreen : hotkey.targetElement);
                    else if (hotkey.action == "UseSkill")
                    {
                        // Skill execution is owned by gameplay systems; layout only stores the binding.
                    }
                    else
                        ToggleScreen(hotkey.targetScreen);
                }
                m_KeyWasDown[vk] = down;
            }
        }

        if (m_HotkeysEnabled)
        {
            for (int page = 0; page < EngineRuntimeConfig::SkillPageCount; ++page)
            {
                const int vk = VK_F1 + page;
                const bool down = Input::IsKeyDown(vk);
                const bool wasDown = m_KeyWasDown[vk + 1000];
                if (down && !wasDown && !textInputActive && Input::IsHotkeyEnabled(vk))
                    SetSkillPageForAllBars(page);
                m_KeyWasDown[vk + 1000] = down;
            }
        }

        if (m_HotkeysEnabled && !textInputActive)
        {
            for (int slot = 0; slot < 10; ++slot)
            {
                const int vk = (slot == 9) ? '0' : ('1' + slot);
                const bool down = Input::IsKeyDown(vk);
                const bool wasDown = m_KeyWasDown[vk + 2000];
                if (down && !wasDown && Input::IsHotkeyEnabled(vk))
                    TryUseHotbarSlot(GetCurrentHotbarPage(), slot);
                m_KeyWasDown[vk + 2000] = down;
            }
        }

        if (Input::MouseLButtonJustPressed)
        {
            if (!TryBeginSkillDrag() && !TryBeginElementDrag())
                HandleMouseClick();
        }

        UpdateSkillDrag();
        UpdateElementDrag();
    }

    void GameUILayoutRuntime::Draw()
    {
        if (!m_Renderer || !m_UI) return;

        if (!m_Layout.elements.empty())
        {
            GameUIScreen legacy;
            legacy.id = "legacy";
            legacy.elements = m_Layout.elements;
            DrawScreen(legacy);
        }

        for (const auto& screen : m_Layout.screens)
        {
            if (IsScreenVisible(screen.id))
                DrawScreen(screen);
        }

        DrawSurvivalVitalsOverlay();
        DrawSkillDragGhost();
        DrawPlayerContextMenu();
    }

    void GameUILayoutRuntime::DrawScreenById(const std::string& screenId)
    {
        if (!m_Renderer || !m_UI || screenId.empty() || !IsScreenVisible(screenId))
            return;

        for (const auto& screen : m_Layout.screens)
        {
            if (screen.id == screenId)
            {
                DrawScreen(screen);
                return;
            }
        }
    }

    void GameUILayoutRuntime::SetMinimapPlayerWorld(const DirectX::XMFLOAT3& position, float yawRadians)
    {
        m_MinimapPlayerWorld = position;
        m_MinimapPlayerYaw = yawRadians;
        m_HasMinimapPlayerWorld = true;
    }

    void GameUILayoutRuntime::SetPlayerVitals(int currentHp, int totalHp, int currentMp, int totalMp)
    {
        if (m_HasPlayerVitals &&
            m_CurrentHp == currentHp &&
            m_TotalHp == totalHp &&
            m_CurrentMp == currentMp &&
            m_TotalMp == totalMp)
        {
            return;
        }

        m_CurrentHp = currentHp;
        m_TotalHp = totalHp;
        m_CurrentMp = currentMp;
        m_TotalMp = totalMp;
        m_HasPlayerVitals = true;
    }

    void GameUILayoutRuntime::SetTargetInfo(const std::wstring& name, int currentHp, int maxHp)
    {
        const bool sameTarget = m_HasTargetInfo &&
            m_TargetName == name &&
            m_TargetMaxHp == maxHp;

        if (m_HasTargetInfo &&
            m_TargetName == name &&
            m_TargetCurrentHp == currentHp &&
            m_TargetMaxHp == maxHp)
        {
            if (!IsScreenVisible("Target_Bar"))
                ShowScreen("Target_Bar");
            return;
        }

        m_TargetName = name;
        m_TargetCurrentHp = currentHp;
        m_TargetMaxHp = maxHp;
        if (!sameTarget)
        {
            m_TargetDisplayedHp = static_cast<float>(currentHp);
            m_TargetHpSmoothTick = GetTickCount64();
        }
        m_HasTargetInfo = true;
        if (!IsScreenVisible("Target_Bar"))
            ShowScreen("Target_Bar");
    }

    void GameUILayoutRuntime::ClearTargetInfo()
    {
        if (!m_HasTargetInfo && !IsScreenVisible("Target_Bar"))
            return;
        m_TargetName.clear();
        m_TargetCurrentHp = 0;
        m_TargetMaxHp = 0;
        m_TargetDisplayedHp = 0.0f;
        m_TargetHpSmoothTick = 0;
        m_HasTargetInfo = false;
        if (IsScreenVisible("Target_Bar"))
            HideScreen("Target_Bar");
    }

    void GameUILayoutRuntime::SetLocalPlayerNickname(const std::wstring& nickname)
    {
        const std::wstring displayName = nickname.empty() ? L"Survivor" : nickname;
        if (m_LocalPlayerNickname == displayName)
            return;

        m_LocalPlayerNickname = displayName;
    }

    void GameUILayoutRuntime::SetServerChannelLabel(const std::wstring& serverName, const std::wstring& channelName)
    {
        if (m_ServerChannelSourceName == serverName && m_ServerChannelSourceChannel == channelName)
            return;

        m_ServerChannelSourceName = serverName;
        m_ServerChannelSourceChannel = channelName;

        if (serverName.empty() && channelName.empty())
        {
            m_ServerChannelLabel = L"Local Co-op";
            return;
        }

        if (channelName.empty())
            m_ServerChannelLabel = serverName;
        else if (serverName.empty())
            m_ServerChannelLabel = channelName;
        else
            m_ServerChannelLabel = serverName + L" / " + channelName;
    }

    void GameUILayoutRuntime::SetChatSubmitCallback(std::function<void(const std::wstring&)> callback)
    {
        m_OnChatSubmit = std::move(callback);
    }

    void GameUILayoutRuntime::SetPrivateMessageSubmitCallback(std::function<void(uint32_t, const std::wstring&)> callback)
    {
        m_OnPrivateMessageSubmit = std::move(callback);
    }

    void GameUILayoutRuntime::SetSkillPointAllocateCallback(std::function<void(uint32_t)> callback)
    {
        m_OnSkillPointAllocate = std::move(callback);
    }

    void GameUILayoutRuntime::SetSkillSlotAssignCallback(std::function<void(uint32_t, int32_t, int32_t)> callback)
    {
        m_OnSkillSlotAssign = std::move(callback);
    }

    void GameUILayoutRuntime::SetSkillUseCallback(std::function<void(uint32_t)> callback)
    {
        m_OnSkillUse = std::move(callback);
    }

    void GameUILayoutRuntime::AddChatMessage(const std::wstring& sender, const std::wstring& message)
    {
        if (message.empty())
            return;

        const std::wstring displayName = sender.empty() ? L"Admin" : sender;
        m_ChatMessages.push_back(L"[" + displayName + L"] : " + message);
        if (m_ChatMessages.size() > 200)
            m_ChatMessages.erase(m_ChatMessages.begin(), m_ChatMessages.begin() + (m_ChatMessages.size() - 200));
        m_ChatScrollOffset = 0;
    }

    void GameUILayoutRuntime::AddPrivateMessage(uint32_t senderId,
                                                const std::wstring& senderName,
                                                uint32_t receiverId,
                                                const std::wstring& receiverName,
                                                const std::wstring& message,
                                                bool outgoing)
    {
        if (message.empty())
            return;

        PrivateMessageEntry entry;
        entry.sequence = ++m_PrivateMessageSequence;
        entry.senderId = senderId;
        entry.senderName = senderName.empty() ? FormatPlayerName(senderId) : senderName;
        entry.receiverId = receiverId;
        entry.receiverName = receiverName;
        entry.message = message.substr(0, 200);
        entry.outgoing = outgoing;
        m_PrivateMessages.push_back(std::move(entry));
        if (m_PrivateMessages.size() > 500)
            m_PrivateMessages.erase(m_PrivateMessages.begin(), m_PrivateMessages.begin() + (m_PrivateMessages.size() - 500));
        m_MessageListScrollOffset = 0;
        m_PrivateMessageScrollOffset = 0;

        if (!outgoing)
        {
            const bool viewingThreadForSender =
                IsScreenVisible("PrivateMessage") &&
                senderId != 0 &&
                senderId == m_ActivePrivateReceiverId;
            const bool viewingMessageList = IsScreenVisible("MessageList");
            if (!viewingThreadForSender && !viewingMessageList)
                m_HasUnreadPrivateMessages = true;
        }
    }

    void GameUILayoutRuntime::OpenPlayerContextMenu(uint32_t playerId, const std::wstring& playerName, float screenX, float screenY)
    {
        if (playerId == 0 || playerName.empty())
        {
            ClosePlayerContextMenu();
            return;
        }

        m_PlayerContextMenuOpen = true;
        m_ContextMenuPlayerId = playerId;
        m_ContextMenuPlayerName = playerName;
        m_ContextMenuX = screenX;
        m_ContextMenuY = screenY;
    }

    void GameUILayoutRuntime::ClosePlayerContextMenu()
    {
        m_PlayerContextMenuOpen = false;
        m_ContextMenuPlayerId = 0;
        m_ContextMenuPlayerName.clear();
    }

    void GameUILayoutRuntime::OpenPrivateMessageThread(uint32_t receiverId,
                                                       const std::wstring& receiverName,
                                                       bool clearInput,
                                                       bool keepMessageListVisible)
    {
        if (receiverId == 0 || receiverName.empty())
            return;

        if (keepMessageListVisible)
        {
            m_ScreenVisibility["MessageList"] = true;
            m_ScreenActivationOrder["MessageList"] = m_NextScreenActivationOrder++;
            m_ScreenVisibility["PrivateMessage"] = true;
            m_ScreenActivationOrder["PrivateMessage"] = m_NextScreenActivationOrder++;
        }
        else
        {
            HideScreen("MessageList");
            ShowScreen("PrivateMessage");
        }

        m_ActivePrivateReceiverId = receiverId;
        m_ActivePrivateReceiverName = receiverName;
        if (clearInput)
            m_PrivateMessageDraft.clear();
        m_PrivateMessageInputActive = true;
        m_PrivateMessageScrollOffset = 0;
        m_HasUnreadPrivateMessages = false;
        ClosePlayerContextMenu();
    }

    void GameUILayoutRuntime::ClosePrivateMessageThread(bool openMessageList)
    {
        HideScreen("PrivateMessage");
        m_PrivateMessageInputActive = false;
        m_PrivateMessageDraft.clear();
        if (openMessageList)
            ShowScreen("MessageList");
    }

    bool GameUILayoutRuntime::SubmitPrivateMessage()
    {
        if (m_ActivePrivateReceiverId == 0)
            return false;

        if (!HasVisibleWideText(m_PrivateMessageDraft))
            return false;

        if (m_PrivateMessageDraft.size() > 200)
            m_PrivateMessageDraft.resize(200);

        AddPrivateMessage(0,
                          m_LocalPlayerNickname.empty() ? L"Admin" : m_LocalPlayerNickname,
                          m_ActivePrivateReceiverId,
                          m_ActivePrivateReceiverName,
                          m_PrivateMessageDraft,
                          true);

        if (m_OnPrivateMessageSubmit)
            m_OnPrivateMessageSubmit(m_ActivePrivateReceiverId, m_PrivateMessageDraft);

        m_PrivateMessageDraft.clear();
        m_PrivateMessageInputActive = true;
        return true;
    }

    void GameUILayoutRuntime::SetMinimapMap(const std::string& mapName, const std::string& mapDirPath)
    {
        if (mapName.empty() || mapDirPath.empty())
            return;

        if (m_MinimapMapName == mapName)
            return;

        m_MinimapMapName = mapName;
        m_MinimapTexture.clear();
        m_ExtendedMapTexture.clear();
        m_HasMinimapWorldBounds = false;
        m_MinimapBakeMirrorX = false;
        m_MinimapTextureWidth = 0;
        m_MinimapTextureHeight = 0;

        const std::filesystem::path mapDir(mapDirPath);
        const std::filesystem::path minimapDir = mapDir / "minimap";
        const std::filesystem::path bakedTexture = minimapDir / "minimap_baked.png";
        const std::filesystem::path metaFile = minimapDir / "minimap_meta.json";

        if (std::filesystem::exists(bakedTexture))
            m_MinimapTexture = "Maps/" + mapName + "/minimap/minimap_baked.png";
        const std::filesystem::path extendedTexture = minimapDir / "extended_map.png";
        if (std::filesystem::exists(extendedTexture))
            m_ExtendedMapTexture = "Maps/" + mapName + "/minimap/extended_map.png";

        std::ifstream ifs(metaFile);
        if (!ifs.is_open())
        {
            const std::filesystem::path mapFile = mapDir / "map.json";
            std::ifstream mapStream(mapFile);
            if (!mapStream.is_open())
                return;

            try
            {
                json data;
                mapStream >> data;

                if (m_MinimapTexture.empty() && data.contains("terrain") && data["terrain"].is_object())
                {
                    const auto& terrain = data["terrain"];
                    std::string mapTexture = terrain.value("colormap", "");
                    if (mapTexture.empty())
                        mapTexture = terrain.value("texture", "");
                    if (!mapTexture.empty())
                        m_MinimapTexture = "Maps/" + mapName + "/" + mapTexture;
                }

                if (data.contains("groundCollider") && data["groundCollider"].is_object())
                {
                    const auto& ground = data["groundCollider"];
                    if (ground.contains("position") && ground.contains("halfExtents") &&
                        ground["position"].is_array() && ground["halfExtents"].is_array() &&
                        ground["position"].size() >= 3 && ground["halfExtents"].size() >= 3)
                    {
                        const float centerX = ground["position"][0].get<float>();
                        const float centerZ = ground["position"][2].get<float>();
                        const float halfX = (std::max)(1.0f, ground["halfExtents"][0].get<float>());
                        const float halfZ = (std::max)(1.0f, ground["halfExtents"][2].get<float>());
                        m_MinimapWorldLeft = centerX - halfX;
                        m_MinimapWorldTop = centerZ - halfZ;
                        m_MinimapWorldWidth = halfX * 2.0f;
                        m_MinimapWorldHeight = halfZ * 2.0f;
                        m_HasMinimapWorldBounds = true;
                    }
                }
            }
            catch (...) {}
            return;
        }

        try
        {
            json meta;
            ifs >> meta;

            const float worldMinX = meta.value("worldMinX", EngineRuntimeConfig::DefaultMinimapWorldLeft);
            const float worldMaxX = meta.value("worldMaxX", worldMinX + EngineRuntimeConfig::DefaultMinimapWorldWidth);
            const float worldMinZ = meta.value("worldMinZ", EngineRuntimeConfig::DefaultMinimapWorldTop);
            const float worldMaxZ = meta.value("worldMaxZ", worldMinZ + EngineRuntimeConfig::DefaultMinimapWorldHeight);

            if (worldMaxX <= worldMinX || worldMaxZ <= worldMinZ)
                return;

            m_MinimapWorldLeft = worldMinX;
            m_MinimapWorldTop = worldMinZ;
            m_MinimapWorldWidth = worldMaxX - worldMinX;
            m_MinimapWorldHeight = worldMaxZ - worldMinZ;
            m_MinimapBakeMirrorX = meta.value("bakeMirrorXApplied", false);
            m_MinimapTextureWidth = meta.value("textureWidth", 0);
            m_MinimapTextureHeight = meta.value("textureHeight", 0);
            m_HasMinimapWorldBounds = true;
        }
        catch (...)
        {
            m_MinimapTexture.clear();
            m_ExtendedMapTexture.clear();
            m_HasMinimapWorldBounds = false;
            m_MinimapBakeMirrorX = false;
            m_MinimapTextureWidth = 0;
            m_MinimapTextureHeight = 0;
        }
    }

    void GameUILayoutRuntime::ReloadMinimapMap(const std::string& mapName, const std::string& mapDirPath)
    {
        if (!m_MinimapTexture.empty())
        {
            const std::wstring path = ResolveTexturePath(m_MinimapTexture);
            auto it = m_BitmapCache.find(path);
            if (it != m_BitmapCache.end())
            {
                if (it->second)
                    it->second->Release();
                m_BitmapCache.erase(it);
            }
            m_TexturePathCache.erase(m_MinimapTexture);
        }
        if (!m_ExtendedMapTexture.empty())
        {
            const std::wstring path = ResolveTexturePath(m_ExtendedMapTexture);
            auto it = m_BitmapCache.find(path);
            if (it != m_BitmapCache.end())
            {
                if (it->second)
                    it->second->Release();
                m_BitmapCache.erase(it);
            }
            m_TexturePathCache.erase(m_ExtendedMapTexture);
        }

        m_MinimapMapName.clear();
        SetMinimapMap(mapName, mapDirPath);
    }

    void GameUILayoutRuntime::SetMinimapDynamicMarkers(const std::vector<MinimapMarker>& markers)
    {
        m_MinimapDynamicMarkers = markers;
    }

    bool GameUILayoutRuntime::IsScreenVisible(const std::string& screenId) const
    {
        auto it = m_ScreenVisibility.find(screenId);
        return it != m_ScreenVisibility.end() && it->second;
    }

    bool GameUILayoutRuntime::IsMouseOverVisibleElement() const
    {
        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : EngineRuntimeConfig::DefaultCanvasWidth;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : EngineRuntimeConfig::DefaultCanvasHeight;
        const float scaleX = static_cast<float>(m_ViewportW) / canvasW;
        const float scaleY = static_cast<float>(m_ViewportH) / canvasH;
        const float mx = static_cast<float>(Input::MouseScreenX);
        const float my = static_cast<float>(Input::MouseScreenY);

        auto containsMouse = [&](const GameUIElement& element) {
            if (!element.visible || element.width <= 0.0f || element.height <= 0.0f)
                return false;
            const float x = element.x * scaleX;
            const float y = element.y * scaleY;
            const float w = element.width * scaleX;
            const float h = element.height * scaleY;
            return mx >= x && mx <= x + w && my >= y && my <= y + h;
        };

        for (const auto& element : m_Layout.elements)
            if (containsMouse(element)) return true;

        for (const auto& screen : m_Layout.screens)
        {
            if (!IsScreenVisible(screen.id)) continue;
            for (const auto& element : screen.elements)
                if (containsMouse(element)) return true;
        }

        if (m_PlayerContextMenuOpen)
        {
            const float menuX = std::clamp(m_ContextMenuX, 0.0f, static_cast<float>(m_ViewportW) - 180.0f);
            const float menuY = std::clamp(m_ContextMenuY, 0.0f, static_cast<float>(m_ViewportH) - 56.0f);
            if (mx >= menuX && mx <= menuX + 180.0f && my >= menuY && my <= menuY + 56.0f)
                return true;
        }

        return false;
    }

    void GameUILayoutRuntime::ShowScreen(const std::string& screenId)
    {
        if (screenId.empty())
            return;

        m_ScreenVisibility[screenId] = true;
        m_ScreenActivationOrder[screenId] = m_NextScreenActivationOrder++;
        if (screenId == "MessageList")
        {
            m_MessageListScrollOffset = 0;
            m_HasUnreadPrivateMessages = false;
            m_ScreenVisibility["PrivateMessage"] = false;
            m_ScreenActivationOrder.erase("PrivateMessage");
            m_PrivateMessageInputActive = false;
        }
        else if (screenId == "PrivateMessage")
        {
            m_PrivateMessageScrollOffset = 0;
            m_HasUnreadPrivateMessages = false;
            m_ScreenVisibility["MessageList"] = false;
            m_ScreenActivationOrder.erase("MessageList");
        }
    }

    void GameUILayoutRuntime::HideScreen(const std::string& screenId)
    {
        if (screenId.empty())
            return;

        m_ScreenVisibility[screenId] = false;
        m_ScreenActivationOrder.erase(screenId);
        if (screenId == "PrivateMessage")
        {
            m_PrivateMessageInputActive = false;
            m_PrivateMessageDraft.clear();
        }
    }

    void GameUILayoutRuntime::ToggleScreen(const std::string& screenId)
    {
        if (screenId.empty()) return;
        if (IsScreenVisible(screenId))
            HideScreen(screenId);
        else
            ShowScreen(screenId);
    }

    void GameUILayoutRuntime::SetElementVisible(const std::string& elementId, bool visible)
    {
        if (elementId.empty())
            return;

        auto cached = m_ElementVisibilityCache.find(elementId);
        if (cached != m_ElementVisibilityCache.end() && cached->second == visible)
            return;

        GameUIElement* element = FindMutableElementAnyScreen(elementId);
        if (element)
        {
            element->visible = visible;
            m_ElementVisibilityCache[elementId] = visible;
        }
    }

    void GameUILayoutRuntime::ToggleElement(const std::string& elementId)
    {
        GameUIElement* element = FindMutableElementAnyScreen(elementId);
        if (element)
        {
            element->visible = !element->visible;
            m_ElementVisibilityCache[elementId] = element->visible;
        }
    }

    bool GameUILayoutRuntime::IsMouseOverElement(const GameUIElement& element, float scaleX, float scaleY) const
    {
        if (!element.visible)
            return false;

        return IsMouseOverElementBounds(element, scaleX, scaleY);
    }

    void GameUILayoutRuntime::UpdateChatInput()
    {
        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : EngineRuntimeConfig::DefaultCanvasWidth;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : EngineRuntimeConfig::DefaultCanvasHeight;
        const float scaleX = static_cast<float>(m_ViewportW) / canvasW;
        const float scaleY = static_cast<float>(m_ViewportH) / canvasH;

        GameUIElement* input = FindMutableElementAnyScreen("InputBox_Chat");
        GameUIElement* chatBox = FindMutableElementAnyScreen("Chat_box");
        auto setChatVisibility = [&](bool visible)
        {
            if (chatBox) chatBox->visible = visible;
            if (input) input->visible = visible;
        };

        if (m_PrivateMessageInputActive || IsScreenVisible("PrivateMessage"))
        {
            setChatVisibility(false);
            m_ChatInputActive = false;
            return;
        }

        const uint64_t now = GetTickCount64();
        const bool hoveredChatBox = chatBox && IsMouseOverElementBounds(*chatBox, scaleX, scaleY);
        const bool hoveredInput = input && IsMouseOverElementBounds(*input, scaleX, scaleY);
        const bool hoveredChatUi = hoveredChatBox || hoveredInput;
        const bool keepVisible = m_ChatInputActive || now < m_ChatUiVisibleUntilTick;
        setChatVisibility(hoveredChatUi || keepVisible);

        if (Input::MouseLButtonJustPressed)
        {
            m_ChatInputActive = hoveredInput;
            if (!m_ChatInputActive && !hoveredChatUi)
                m_ChatUiVisibleUntilTick = 0;
        }

        if (!m_ChatInputActive && Input::EnterJustPressed && !Input::ConsoleOpen && input && input->visible)
        {
            m_ChatInputActive = true;
            m_SkipChatSubmitThisFrame = true;
        }

        if (chatBox && IsMouseOverElement(*chatBox, scaleX, scaleY) && Input::ScrollDelta != 0)
        {
            const float fontSize = ReadCssFloat(chatBox->textStyleCss, "font-size", chatBox->fontSize > 0.0f ? chatBox->fontSize : 14.0f);
            const int visibleLines = (std::max)(1, static_cast<int>(chatBox->height / (fontSize + 4.0f)));
            const int maxOffset = (std::max)(0, static_cast<int>(m_ChatMessages.size()) - visibleLines);
            m_ChatScrollOffset += Input::ScrollDelta > 0 ? 1 : -1;
            m_ChatScrollOffset = std::clamp(m_ChatScrollOffset, 0, maxOffset);
        }

        if (!m_ChatInputActive)
            return;

        if (m_SkipChatSubmitThisFrame)
        {
            m_SkipChatSubmitThisFrame = false;
            return;
        }

        const int maxLength = input ? std::clamp(ReadStyleInt(*input, "max-length", 160), 1, 512) : 160;
        bool chatEdited = false;
        for (int i = 0; i < Input::CharBufferCount; ++i)
        {
            wchar_t ch = Input::CharBuffer[i];
            if (ch >= 32 && static_cast<int>(m_ChatDraft.size()) < maxLength)
            {
                m_ChatDraft.push_back(ch);
                chatEdited = true;
            }
        }

        if (Input::BackspaceJustPressed && !m_ChatDraft.empty())
        {
            m_ChatDraft.pop_back();
            chatEdited = true;
        }

        if (chatEdited)
            m_ChatUiVisibleUntilTick = now + 60000ULL;

        if (Input::EscJustPressed)
        {
            m_ChatInputActive = false;
            m_ChatUiVisibleUntilTick = 0;
            setChatVisibility(hoveredChatUi);
            return;
        }

        if (Input::EnterJustPressed)
        {
            if (!m_ChatDraft.empty())
            {
                if (m_OnChatSubmit)
                    m_OnChatSubmit(m_ChatDraft);
                else
                    AddChatMessage(m_LocalPlayerNickname, m_ChatDraft);
                m_ChatDraft.clear();
                m_ChatUiVisibleUntilTick = now + 60000ULL;
            }

            m_ChatInputActive = false;
        }

        setChatVisibility(hoveredChatUi || m_ChatInputActive || GetTickCount64() < m_ChatUiVisibleUntilTick);
    }

    void GameUILayoutRuntime::UpdatePrivateMessageInput()
    {
        GameUIElement* input = FindMutableElementAnyScreen("Private_Message_InputBox");
        const bool privateMessageVisible = IsScreenVisible("PrivateMessage");
        if (!privateMessageVisible || !input || !input->visible)
        {
            m_PrivateMessageInputActive = false;
            return;
        }

        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : EngineRuntimeConfig::DefaultCanvasWidth;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : EngineRuntimeConfig::DefaultCanvasHeight;
        const float scaleX = static_cast<float>(m_ViewportW) / canvasW;
        const float scaleY = static_cast<float>(m_ViewportH) / canvasH;

        if (Input::MouseLButtonJustPressed)
        {
            if (IsMouseOverElement(*input, scaleX, scaleY))
            {
                m_PrivateMessageInputActive = true;
                m_ChatInputActive = false;
            }
            else
            {
                m_PrivateMessageInputActive = false;
            }
        }

        if (!m_PrivateMessageInputActive)
            return;

        const int maxLength = std::clamp(ReadStyleInt(*input, "max-length", 200), 1, 200);
        for (int i = 0; i < Input::CharBufferCount; ++i)
        {
            const wchar_t ch = Input::CharBuffer[i];
            if (ch >= 32 && static_cast<int>(m_PrivateMessageDraft.size()) < maxLength)
                m_PrivateMessageDraft.push_back(ch);
        }

        if (Input::BackspaceJustPressed && !m_PrivateMessageDraft.empty())
            m_PrivateMessageDraft.pop_back();

        if (Input::EscJustPressed)
        {
            m_PrivateMessageInputActive = false;
            return;
        }

        if (Input::EnterJustPressed)
            SubmitPrivateMessage();
    }

    void GameUILayoutRuntime::DrawSurvivalVitalsOverlay()
    {
        if (!m_GameData || !m_GameData->IsLoaded() || !m_Renderer || !m_UI)
            return;
        if (IsScreenVisible("options") ||
            IsScreenVisible("Extended_Map") ||
            IsScreenVisible("MessageList") ||
            IsScreenVisible("PrivateMessage"))
        {
            return;
        }

        const auto& vitals = m_GameData->GetData().SurvivalVitals;
        const float scale = std::clamp(
            (std::min)(static_cast<float>(m_ViewportW) / 1920.0f,
                       static_cast<float>(m_ViewportH) / 1080.0f),
            0.78f,
            1.08f);
        const float panelX = 20.0f * scale;
        const float panelY = 154.0f * scale;
        const float panelW = 316.0f * scale;
        const float panelH = 78.0f * scale;

        m_Renderer->DrawFilledRectUI(panelX, panelY, panelW, panelH,
                                     0.025f, 0.035f, 0.030f, 0.76f);
        m_Renderer->DrawRectUI(panelX, panelY, panelW, panelH,
                               0.15f, 0.20f, 0.16f, 0.72f);
        m_Renderer->DrawFilledRectUI(panelX, panelY, 4.0f * scale, panelH,
                                     0.46f, 0.72f, 0.38f, 0.90f);

        auto drawVital = [&](const wchar_t* label,
                             int32_t value,
                             float y,
                             float r,
                             float g,
                             float b)
        {
            const float rowX = panelX + 14.0f * scale;
            const float rowY = panelY + y * scale;
            const float barX = rowX + 72.0f * scale;
            const float barY = rowY + 5.0f * scale;
            const float barW = 142.0f * scale;
            const float barH = 8.0f * scale;
            const float pct = Clamp01(static_cast<float>(value) / 100.0f);

            m_UI->DrawTextElement(label, rowX, rowY, 11.0f * scale,
                                  0.74f, 0.80f, 0.68f, 0.94f);
            m_Renderer->DrawFilledRectUI(barX, barY, barW, barH,
                                         0.07f, 0.09f, 0.075f, 0.88f);
            m_Renderer->DrawFilledRectUI(barX, barY, barW * pct, barH,
                                         r, g, b, 0.92f);
            m_Renderer->DrawRectUI(barX, barY, barW, barH,
                                   0.20f, 0.25f, 0.20f, 0.70f);

            m_UI->DrawTextElement(std::to_wstring(value),
                                  barX + barW + 8.0f * scale,
                                  rowY,
                                  11.0f * scale,
                                  0.86f, 0.84f, 0.70f, 0.94f);
        };

        drawVital(L"Hunger", vitals.Hunger, 10.0f, 0.76f, 0.56f, 0.24f);
        drawVital(L"Thirst", vitals.Thirst, 31.0f, 0.30f, 0.60f, 0.86f);
        drawVital(L"Stamina", vitals.Stamina, 52.0f, 0.36f, 0.76f, 0.40f);

        const bool cold = vitals.Temperature < 5;
        const bool hot = vitals.Temperature > 35;
        const float tempR = hot ? 0.92f : (cold ? 0.34f : 0.58f);
        const float tempG = hot ? 0.46f : (cold ? 0.58f : 0.76f);
        const float tempB = hot ? 0.22f : (cold ? 0.92f : 0.62f);
        const float chipX = panelX + panelW - 74.0f * scale;
        const float chipY = panelY + 9.0f * scale;
        const float chipW = 58.0f * scale;
        const float chipH = 24.0f * scale;
        m_Renderer->DrawFilledRectUI(chipX, chipY, chipW, chipH,
                                     0.055f, 0.070f, 0.060f, 0.90f);
        m_Renderer->DrawFilledRectUI(chipX, chipY, 3.0f * scale, chipH,
                                     tempR, tempG, tempB, 0.94f);
        m_Renderer->DrawRectUI(chipX, chipY, chipW, chipH,
                               0.22f, 0.26f, 0.21f, 0.70f);

        std::wstringstream temp;
        temp << vitals.Temperature << L"C";
        m_UI->DrawTextElement(temp.str(), chipX + 10.0f * scale, chipY + 5.0f * scale,
                              11.0f * scale, 0.86f, 0.84f, 0.70f, 0.94f);
    }

    void GameUILayoutRuntime::DrawScreen(const GameUIScreen& screen)
    {
        std::vector<const GameUIElement*> order;
        order.reserve(screen.elements.size());
        for (const auto& element : screen.elements)
        {
            if (element.visible) order.push_back(&element);
        }

        std::sort(order.begin(), order.end(), [](const GameUIElement* a, const GameUIElement* b) {
            if (a->zIndex == b->zIndex) return a->id < b->id;
            return a->zIndex < b->zIndex;
        });

        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : EngineRuntimeConfig::DefaultCanvasWidth;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : EngineRuntimeConfig::DefaultCanvasHeight;
        const float scaleX = static_cast<float>(m_ViewportW) / canvasW;
        const float scaleY = static_cast<float>(m_ViewportH) / canvasH;

        for (const auto* element : order)
        {
            DrawElement(*element, scaleX, scaleY);
        }
    }

    void GameUILayoutRuntime::DrawElement(const GameUIElement& e, float scaleX, float scaleY)
    {
        if (e.type == "Minimap")
        {
            DrawMinimap(e, scaleX, scaleY);
            return;
        }
        if (e.type == "ExtendedMap" || e.id == "Extended_Map_Overlay")
        {
            DrawExtendedMap(e, scaleX, scaleY);
            return;
        }

        const int skillSlotIndex = GetSkillSlotIndex(e.id);
        const int hotbarSlotIndex = GetHotbarSlotIndex(e);
        const int skillTreeTabIndex = GetSkillTreeTabIndex(e.id);
        const SkillData* displaySkill = hotbarSlotIndex >= 0
            ? GetSkillForHotbarElement(e)
            : (skillSlotIndex >= 0 ? GetSkillForDisplayElement(e) : nullptr);
        const bool isLockedSkillDisplay = displaySkill && !IsSkillUnlocked(*displaySkill);
        if (IsSkillPointAddButton(e.id))
        {
            const int pointIndex = GetSkillPointIndexForElement(e.id);
            const int32_t availablePoints = (m_GameData && m_GameData->IsLoaded())
                ? m_GameData->GetData().Stats.SkillPoints
                : 0;
            const int32_t playerLevel = (m_GameData && m_GameData->IsLoaded())
                ? m_GameData->GetData().Level
                : 1;
            if (pointIndex < 0 || availablePoints <= 0 ||
                GetSkillTreeAllocatedPoints(pointIndex) >= playerLevel)
            {
                return;
            }
        }

        float x = e.x * scaleX;
        float y = e.y * scaleY;
        float w = e.width * scaleX;
        float h = e.height * scaleY;
        float opacity = std::clamp(e.opacity, 0.0f, 1.0f);

        const bool actualHovered = IsMouseOverElement(e, scaleX, scaleY);
        const bool notificationPulseHover =
            e.id == "Messages_Button" &&
            m_HasUnreadPrivateMessages &&
            ((GetTickCount64() / 420ULL) % 2ULL == 0ULL);
        const bool hovered = actualHovered || notificationPulseHover;
        const bool pressed = actualHovered && Input::IsKeyDown(VK_LBUTTON);
        const InteractionStyleState interaction = ResolveInteractionStyle(e, hovered, pressed);
        if (interaction.hasScale && std::abs(interaction.scale - 1.0f) > 0.001f)
        {
            const float centerX = x + w * 0.5f;
            const float centerY = y + h * 0.5f;
            w *= interaction.scale;
            h *= interaction.scale;
            x = centerX - w * 0.5f;
            y = centerY - h * 0.5f;
        }

        if (interaction.hasOpacity)
            opacity = Clamp01(opacity * interaction.opacity);

        const float radiusPx = (interaction.hasBorderRadius ? interaction.borderRadius : e.borderRadius) * (std::min)(scaleX, scaleY);
        const float imageOpacity = std::clamp((interaction.hasImageOpacity ? interaction.imageOpacity : e.imageOpacity) * opacity, 0.0f, 1.0f);
        const float contentImageOpacity = isLockedSkillDisplay ? imageOpacity * 0.28f : imageOpacity;

        std::string texture = e.texture;
        if (displaySkill && !displaySkill->IconPath.empty())
            texture = displaySkill->IconPath;

        ID2D1Bitmap* bitmap = e.type != "SkillBar" ? GetBitmap(texture) : nullptr;
        if (bitmap)
        {
            m_Renderer->DrawBitmapUI(bitmap, x, y, w, h, contentImageOpacity);
        }
        else if (e.type != "SkillBar")
        {
            auto c = e.backgroundColor;
            if (c.a * opacity > 0.001f)
            {
                if (radiusPx > 0.0f)
                    DrawRoundedFill(m_Renderer, x, y, w, h, radiusPx, c, opacity);
                else
                    m_Renderer->DrawFilledRectUI(x, y, w, h, c.r, c.g, c.b, c.a * opacity);
            }
        }

        if (isLockedSkillDisplay)
        {
            m_Renderer->DrawFilledRectUI(x, y, w, h, 0.0f, 0.0f, 0.0f, 0.54f * opacity);
        }

        const std::string type = e.type;
        if ((type == "SkillPageButton" || type == "SkillPageChanger") && ReadStyleInt(e, "skill-page", -1) == GetSkillActivePage(e) + 1)
        {
            m_Renderer->DrawFilledRectUI(x, y, w, h, 0.16f, 0.42f, 0.16f, 0.28f * opacity);
        }
        if (skillTreeTabIndex >= 0 && skillTreeTabIndex == m_ActiveSkillTreePage)
        {
            m_Renderer->DrawFilledRectUI(x, y, w, h, 0.86f, 0.56f, 0.18f, 0.18f * opacity);
        }

        if (type == "HealthBar" || type == "ManaBar" || type == "ProgressBar")
        {
            const auto& fg = e.foregroundColor;
            const float inset = 3.0f * (std::min)(scaleX, scaleY);
            float pct = 0.75f;
            if (e.id == "Target_Health_Bar")
            {
                if (m_HasTargetInfo && m_TargetMaxHp > 0)
                {
                    const uint64_t now = GetTickCount64();
                    const float dt = m_TargetHpSmoothTick == 0
                        ? 0.0f
                        : std::clamp(static_cast<float>(now - m_TargetHpSmoothTick) / 1000.0f, 0.0f, 0.12f);
                    m_TargetHpSmoothTick = now;

                    const float targetHp = static_cast<float>(m_TargetCurrentHp);
                    if (std::abs(m_TargetDisplayedHp - targetHp) < 0.35f)
                        m_TargetDisplayedHp = targetHp;
                    else
                    {
                        const float blend = 1.0f - std::exp(-9.0f * dt);
                        m_TargetDisplayedHp += (targetHp - m_TargetDisplayedHp) * blend;
                    }

                    pct = std::clamp(m_TargetDisplayedHp / static_cast<float>(m_TargetMaxHp), 0.0f, 1.0f);
                }
                else
                {
                    pct = 0.0f;
                }
            }
            else if (m_HasPlayerVitals && type == "HealthBar")
                pct = m_TotalHp > 0 ? std::clamp(static_cast<float>(m_CurrentHp) / static_cast<float>(m_TotalHp), 0.0f, 1.0f) : 0.0f;
            else if (m_HasPlayerVitals && type == "ManaBar")
                pct = m_TotalMp > 0 ? std::clamp(static_cast<float>(m_CurrentMp) / static_cast<float>(m_TotalMp), 0.0f, 1.0f) : 0.0f;
            const float fill = (std::max)(0.0f, w - inset * 2.0f) * pct;
            m_Renderer->DrawFilledRectUI(x + inset, y + inset, fill, (std::max)(1.0f, h - inset * 2.0f), fg.r, fg.g, fg.b, fg.a * opacity);
        }

        if (interaction.hasOverlayBackground && interaction.overlayBackground.a * opacity > 0.001f)
        {
            const auto& overlay = interaction.overlayBackground;
            if (radiusPx > 0.0f)
                DrawRoundedFill(m_Renderer, x, y, w, h, radiusPx, overlay, opacity);
            else
                m_Renderer->DrawFilledRectUI(x, y, w, h, overlay.r, overlay.g, overlay.b, overlay.a * opacity);
        }

        const auto& border = e.borderColor;
        if (border.a * opacity > 0.001f)
        {
            if (radiusPx > 0.0f)
                DrawRoundedBorder(m_Renderer, x, y, w, h, radiusPx, border, opacity);
            else
                m_Renderer->DrawRectUI(x, y, w, h, border.r, border.g, border.b, border.a * opacity);
        }

        if (interaction.hasOverlayBorder && interaction.overlayBorder.a * opacity > 0.001f)
        {
            const auto& overlayBorder = interaction.overlayBorder;
            if (radiusPx > 0.0f)
                DrawRoundedBorder(m_Renderer, x, y, w, h, radiusPx, overlayBorder, opacity);
            else
                m_Renderer->DrawRectUI(x, y, w, h, overlayBorder.r, overlayBorder.g, overlayBorder.b, overlayBorder.a * opacity);
        }

        if (IsChatBoxElement(e))
        {
            DrawChatBox(e, scaleX, scaleY);
            return;
        }

        if (IsMessageListPanelElement(e))
        {
            DrawMessageListOverlay(e, scaleX, scaleY);
        }

        if (IsPrivateMessagePanelElement(e))
        {
            DrawPrivateMessageOverlay(e, scaleX, scaleY);
        }

        if (e.id == "Combat_Log" || e.name == "Combat Log")
        {
            DrawCombatLogOverlay(e, scaleX, scaleY);
            return;
        }

        std::string text = e.text;
        std::wstring wideText;
        bool useWideText = false;
        if (e.id == "Skill_Page_Number_Label" || e.name == "Skill_Page_Number")
        {
            text = std::to_string(GetSkillActivePage(e) + 1);
        }
        else if (e.id == "Label_Available_Skill_Point")
        {
            text = (m_GameData && m_GameData->IsLoaded())
                ? std::to_string(m_GameData->GetData().Stats.SkillPoints)
                : "0";
        }
        else if (IsSkillPointLabel(e.id))
        {
            const int pointIndex = GetSkillPointIndexForElement(e.id);
            if (pointIndex >= 0 && e.id.find("_Point") != std::string::npos)
            {
                text = std::to_string(GetSkillTreeAllocatedPoints(pointIndex));
            }
        }
        else if (skillSlotIndex >= 0)
        {
            if (displaySkill && !bitmap)
                text = displaySkill->Name;
            else
                text.clear();
        }
        else if (e.id == "Label_User_Nickname" || e.name == "Label_User_Nickname")
        {
            wideText = m_LocalPlayerNickname.empty() ? L"Survivor" : m_LocalPlayerNickname;
            text.clear();
            text.reserve(wideText.size());
            for (wchar_t ch : wideText)
                text.push_back(ch <= 0x7F ? static_cast<char>(ch) : static_cast<char>('?'));
            useWideText = true;
        }
        else if (e.id == "Label_Server_Name" || e.name == "Label_Server_Name")
        {
            wideText = m_ServerChannelLabel.empty() ? L"Local Co-op" : m_ServerChannelLabel;
            text.clear();
            text.reserve(wideText.size());
            for (wchar_t ch : wideText)
                text.push_back(ch <= 0x7F ? static_cast<char>(ch) : static_cast<char>('?'));
            useWideText = true;
        }
        else if (e.id == "Label_Coordinates" || e.name == "Label_Coordinates")
        {
            if (m_HasMinimapPlayerWorld)
            {
                std::ostringstream ss;
                ss << std::fixed << std::setprecision(0)
                    << "X: " << m_MinimapPlayerWorld.x
                    << "  Y: " << m_MinimapPlayerWorld.z;
                text = ss.str();
            }
        }
        else if (e.id == "Coordinate_X" || e.name == "Coordinate_X")
        {
            if (m_HasMinimapPlayerWorld)
            {
                std::ostringstream ss;
                ss << std::fixed << std::setprecision(0) << m_MinimapPlayerWorld.x;
                text = ss.str();
            }
        }
        else if (e.id == "Coordinate_Y" || e.name == "Coordinate_Y")
        {
            if (m_HasMinimapPlayerWorld)
            {
                std::ostringstream ss;
                ss << std::fixed << std::setprecision(0) << m_MinimapPlayerWorld.z;
                text = ss.str();
            }
        }
        else if (e.id == "Label_MapName" || e.name == "Label_MapName")
        {
            if (!m_MinimapMapName.empty())
                text = m_MinimapMapName;
        }
        else if (e.id == "MessageSender_Label" || e.name == "Message Sender")
        {
            if (!m_ActivePrivateReceiverName.empty())
                wideText = m_ActivePrivateReceiverName;
            else if (m_ActivePrivateReceiverId != 0)
                wideText = FormatPlayerName(m_ActivePrivateReceiverId);

            text.clear();
            text.reserve(wideText.size());
            for (wchar_t ch : wideText)
                text.push_back(ch <= 0x7F ? static_cast<char>(ch) : static_cast<char>('?'));
            useWideText = !wideText.empty();
        }
        else if (e.id == "target_name" || e.name == "target_name")
        {
            wideText = m_HasTargetInfo ? m_TargetName : std::wstring();
            text.clear();
            text.reserve(wideText.size());
            for (wchar_t ch : wideText)
                text.push_back(ch <= 0x7F ? static_cast<char>(ch) : static_cast<char>('?'));
            useWideText = true;
        }
        else if (e.id == "Target_Health_Bar")
        {
            if (m_HasTargetInfo && m_TargetMaxHp > 0)
            {
                std::ostringstream ss;
                ss << "HP " << m_TargetCurrentHp << " / " << m_TargetMaxHp;
                text = ss.str();
            }
            else
            {
                text.clear();
            }
        }
        else if (m_HasPlayerVitals && type == "HealthBar")
        {
            std::ostringstream ss;
            ss << "HP " << m_CurrentHp << " / " << m_TotalHp;
            text = ss.str();
        }
        else if (m_HasPlayerVitals && type == "ManaBar")
        {
            std::ostringstream ss;
            ss << "MP " << m_CurrentMp << " / " << m_TotalMp;
            text = ss.str();
        }
        else if (IsChatInputElement(e))
        {
            if (m_ChatInputActive)
                wideText = m_ChatDraft;
            else
                wideText = m_ChatDraft.empty() ? Localize("chat.type_message", L"Type message...") : m_ChatDraft;
            text.clear();
            text.reserve(wideText.size());
            for (wchar_t ch : wideText)
                text.push_back(ch <= 0x7F ? static_cast<char>(ch) : static_cast<char>('?'));
            useWideText = true;
        }
        else if (IsPrivateMessageInputElement(e))
        {
            if (m_PrivateMessageInputActive)
                wideText = m_PrivateMessageDraft;
            else
                wideText = m_PrivateMessageDraft.empty() ? Localize("chat.type_message", L"Type message...") : m_PrivateMessageDraft;
            text.clear();
            text.reserve(wideText.size());
            for (wchar_t ch : wideText)
                text.push_back(ch <= 0x7F ? static_cast<char>(ch) : static_cast<char>('?'));
            useWideText = true;
        }
        else if (text.empty() && e.type == "InputBox")
        {
            wideText = Localize("chat.type_message", L"Type message...");
            text.clear();
            text.reserve(wideText.size());
            for (wchar_t ch : wideText)
                text.push_back(ch <= 0x7F ? static_cast<char>(ch) : static_cast<char>('?'));
            useWideText = true;
        }
        else if (text.empty() && e.type == "SkillSlot" && !displaySkill)
        {
            const int slot = ReadStyleInt(e, "skill-slot", 1);
            text = slot == 10 ? "0" : std::to_string(std::clamp(slot, 1, 10));
        }
        else if (text.empty() && (e.type == "SkillPageButton" || e.type == "SkillPageChanger"))
        {
            const int page = ReadStyleInt(e, "skill-page", 1);
            text = std::to_string(std::clamp(page, 1, EngineRuntimeConfig::SkillPageCount));
        }
        else if (e.type == "FpsBar")
        {
            text = e.text + std::to_string(m_CurrentFps);
        }

        const bool shouldDrawInputField =
            e.type == "InputBox" &&
            ((IsChatInputElement(e) && m_ChatInputActive) ||
             (IsPrivateMessageInputElement(e) && m_PrivateMessageInputActive));
        if ((!text.empty() || shouldDrawInputField) && e.type != "SkillBar")
        {
            const auto& tc = e.textColor;
            const float scale = (std::min)(scaleX, scaleY);
            const float padding = ReadCssFloat(e.textStyleCss, "padding", e.padding);
            const float fontSize = ReadCssFloat(e.textStyleCss, "font-size", e.fontSize);
            const float fontPx = fontSize * scale;

            const std::string leftValue = ReadCssValue(e.textStyleCss, CssHasProperty(e.textStyleCss, "text-left") ? "text-left" : "left");
            const std::string topValue = ReadCssValue(e.textStyleCss, CssHasProperty(e.textStyleCss, "text-top") ? "text-top" : "top");
            const float left = leftValue.empty()
                ? padding * scale
                : (CssValueIsPercent(leftValue) ? w * (std::strtof(leftValue.c_str(), nullptr) / 100.0f) : std::strtof(leftValue.c_str(), nullptr) * scale);
            const float top = topValue.empty()
                ? padding * 0.75f * scale
                : (CssValueIsPercent(topValue) ? h * (std::strtof(topValue.c_str(), nullptr) / 100.0f) : std::strtof(topValue.c_str(), nullptr) * scale);

            float textX = x + left;
            float textY = y + top;
            const std::string transform = LowerAscii(ReadCssValue(e.textStyleCss, "transform"));
            if (transform.find("translate") != std::string::npos && transform.find("-50%") != std::string::npos)
            {
                const float estimatedTextW = static_cast<float>(text.size()) * fontPx * 0.52f;
                textX -= estimatedTextW * 0.5f;
                textY -= fontPx * 0.55f;
            }

            if (CssHasProperty(e.textStyleCss, "text-shadow"))
            {
                const std::wstring renderText = useWideText ? wideText : ToWide(text);
                m_UI->DrawTextElement(renderText, textX + 1.0f * scale, textY + 1.0f * scale, fontPx, 0.0f, 0.0f, 0.0f, 0.85f * opacity);
                m_UI->DrawTextElement(renderText, textX, textY + 2.0f * scale, fontPx, 0.0f, 0.0f, 0.0f, 0.65f * opacity);
            }
            m_UI->DrawTextElement(useWideText ? wideText : ToWide(text), textX, textY, fontPx, tc.r, tc.g, tc.b, tc.a * opacity);

            if (e.type == "InputBox")
            {
                const float estimatedTextW = static_cast<float>(text.size()) * fontPx * 0.52f;
                const float caretX = (std::min)(x + w - 6.0f * scale, textX + estimatedTextW + 3.0f * scale);
                const bool isChatInput = IsChatInputElement(e);
                const bool isPrivateInput = IsPrivateMessageInputElement(e);
                const bool inputActive =
                    (isChatInput && m_ChatInputActive) ||
                    (isPrivateInput && m_PrivateMessageInputActive);
                const bool blinkOn = !isChatInput && !isPrivateInput
                    ? true
                    : (!inputActive || ((GetTickCount64() / 500ULL) % 2ULL == 0ULL));
                const float caretAlpha = (isChatInput || isPrivateInput) && !inputActive ? 0.0f : 0.82f;
                if (blinkOn && caretAlpha > 0.0f)
                    m_Renderer->DrawLineUI(caretX, y + 5.0f * scale, caretX, y + h - 5.0f * scale, 0.90f, 0.82f, 0.52f, caretAlpha * opacity, 1.0f);
            }
        }

        if (e.type == "SkillBar")
            DrawSkillTray(e, scaleX, scaleY);
    }

    void GameUILayoutRuntime::DrawChatBox(const GameUIElement& e, float scaleX, float scaleY)
    {
        if (!m_UI) return;

        const float x = e.x * scaleX;
        const float y = e.y * scaleY;
        const float w = e.width * scaleX;
        const float h = e.height * scaleY;
        const float scale = (std::min)(scaleX, scaleY);
        const float opacity = std::clamp(e.opacity, 0.0f, 1.0f);
        const float padding = ReadCssFloat(e.textStyleCss, "padding", e.padding > 0.0f ? e.padding : 6.0f) * scale;
        const float fontSize = ReadCssFloat(e.textStyleCss, "font-size", e.fontSize > 0.0f ? e.fontSize : 14.0f);
        const float fontPx = fontSize * scale;
        const float lineHeight = (fontSize + 4.0f) * scale;
        const int visibleLines = (std::max)(1, static_cast<int>((h - padding * 2.0f) / (std::max)(1.0f, lineHeight)));
        const int total = static_cast<int>(m_ChatMessages.size());
        const int maxOffset = (std::max)(0, total - visibleLines);
        m_ChatScrollOffset = std::clamp(m_ChatScrollOffset, 0, maxOffset);
        const int start = (std::max)(0, total - visibleLines - m_ChatScrollOffset);
        const int end = (std::min)(total, start + visibleLines);

        float textY = y + padding;
        for (int i = start; i < end; ++i)
        {
            m_UI->DrawTextElement(m_ChatMessages[i], x + padding, textY, fontPx, e.textColor.r, e.textColor.g, e.textColor.b, e.textColor.a * opacity);
            textY += lineHeight;
        }

        if (total > visibleLines)
        {
            const float trackW = 4.0f * scale;
            const float trackX = x + w - padding - trackW;
            const float trackY = y + padding;
            const float trackH = (std::max)(8.0f, h - padding * 2.0f);
            const float thumbH = (std::max)(12.0f * scale, trackH * (static_cast<float>(visibleLines) / static_cast<float>(total)));
            const float scrollPct = maxOffset > 0 ? 1.0f - (static_cast<float>(m_ChatScrollOffset) / static_cast<float>(maxOffset)) : 1.0f;
            const float thumbY = trackY + (trackH - thumbH) * scrollPct;
            m_Renderer->DrawFilledRectUI(trackX, trackY, trackW, trackH, 0.0f, 0.0f, 0.0f, 0.25f * opacity);
            m_Renderer->DrawFilledRectUI(trackX, thumbY, trackW, thumbH, 0.82f, 0.68f, 0.34f, 0.65f * opacity);
        }
    }

    void GameUILayoutRuntime::DrawMessageListOverlay(const GameUIElement& e, float scaleX, float scaleY)
    {
        if (!m_UI || !IsScreenVisible("MessageList"))
            return;

        const float scale = (std::min)(scaleX, scaleY);
        const GameUIElement* listElement = FindMutableElementAnyScreen("Message_List");
        const bool useListElement = listElement && listElement->visible;
        const float x = useListElement ? (listElement->x * scaleX) : (e.x * scaleX);
        const float y = useListElement ? (listElement->y * scaleY) : (e.y * scaleY + 66.0f * scale);
        const float w = useListElement ? (listElement->width * scaleX) : (e.width * scaleX - 40.0f * scale);
        const float h = useListElement ? (listElement->height * scaleY) : (e.height * scaleY - 88.0f * scale);
        const float opacity = std::clamp((useListElement ? listElement->opacity : e.opacity), 0.0f, 1.0f);
        const std::string& listCss = useListElement ? listElement->textStyleCss : e.textStyleCss;
        const auto& textColor = useListElement ? listElement->textColor : e.textColor;
        const float fontSize = useListElement
            ? ReadCssFloat(listElement->textStyleCss, "font-size", listElement->fontSize > 0.0f ? listElement->fontSize : 14.0f)
            : 14.0f;
        const float fontPx = fontSize * scale;
        const float padding = useListElement
            ? (std::max)(4.0f * scale, ReadCssFloat(listElement->textStyleCss, "padding", listElement->padding > 0.0f ? listElement->padding : 6.0f) * scale)
            : 8.0f * scale;
        const float lineHeight = (std::max)(fontPx + 4.0f * scale, 16.0f * scale);
        const float rowH = (std::max)(22.0f * scale, lineHeight + 6.0f * scale);
        const bool allowWrap = CssAllowsWrappedText(listCss);
        const bool allowScrollY = CssHasAutoVerticalScroll(listCss);

        std::vector<const PrivateMessageEntry*> threads;
        std::vector<uint32_t> seenPlayerIds;
        seenPlayerIds.reserve(m_PrivateMessages.size());
        for (auto it = m_PrivateMessages.rbegin(); it != m_PrivateMessages.rend(); ++it)
        {
            const uint32_t peerId = it->outgoing ? it->receiverId : it->senderId;
            if (peerId == 0)
                continue;

            if (std::find(seenPlayerIds.begin(), seenPlayerIds.end(), peerId) != seenPlayerIds.end())
                continue;

            seenPlayerIds.push_back(peerId);
            threads.push_back(&(*it));
        }

        const float approxMaxChars = (std::max)(8.0f, w - padding * 2.0f - 6.0f * scale) / (std::max)(1.0f, fontPx * 0.52f);
        const int maxChars = (std::max)(4, static_cast<int>(approxMaxChars));
        struct MessageListItemView
        {
            const PrivateMessageEntry* thread = nullptr;
            uint32_t peerId = 0;
            std::vector<std::wstring> lines;
            float height = 0.0f;
        };

        std::vector<MessageListItemView> items;
        items.reserve(threads.size());
        for (const auto* thread : threads)
        {
            const uint32_t peerId = thread->outgoing ? thread->receiverId : thread->senderId;
            std::wstring peerName = thread->outgoing
                ? (thread->receiverName.empty() ? FormatPlayerName(peerId) : thread->receiverName)
                : (thread->senderName.empty() ? FormatPlayerName(peerId) : thread->senderName);

            std::vector<std::wstring> wrappedLines;
            if (allowWrap)
            {
                wrappedLines = WrapTextForWidth(peerName, maxChars);
            }
            else
            {
                if (static_cast<int>(peerName.size()) > maxChars)
                    peerName = peerName.substr(0, maxChars - 3) + L"...";
                wrappedLines.push_back(peerName);
            }

            MessageListItemView item;
            item.thread = thread;
            item.peerId = peerId;
            item.lines = std::move(wrappedLines);
            item.height = (std::max)(rowH, static_cast<float>(item.lines.size()) * lineHeight + 6.0f * scale);
            items.push_back(std::move(item));
        }

        const bool hoveredList = useListElement ? IsMouseOverElement(*listElement, scaleX, scaleY) : IsMouseOverElement(e, scaleX, scaleY);
        if (allowScrollY && hoveredList && Input::ScrollDelta != 0 && !items.empty())
        {
            m_MessageListScrollOffset += Input::ScrollDelta > 0 ? 1 : -1;
            m_MessageListScrollOffset = std::clamp(m_MessageListScrollOffset, 0, (std::max)(0, static_cast<int>(items.size()) - 1));
        }
        else if (items.empty())
        {
            m_MessageListScrollOffset = 0;
        }

        const int startIndex = std::clamp(m_MessageListScrollOffset, 0, static_cast<int>(items.size()));
        float rowY = y + padding;
        int visibleItemCount = 0;
        for (int i = startIndex; i < static_cast<int>(items.size()); ++i)
        {
            const auto& item = items[i];
            if (rowY >= y + h - padding)
                break;
            if (rowY + item.height > y + h - padding && visibleItemCount > 0)
                break;

            const bool active = item.peerId == m_ActivePrivateReceiverId && IsScreenVisible("PrivateMessage");
            if (active)
                m_Renderer->DrawFilledRectUI(x, rowY, w, item.height - 2.0f * scale, 0.24f, 0.32f, 0.18f, 0.50f * opacity);

            float textY = rowY + 4.0f * scale;
            for (const auto& line : item.lines)
            {
                m_UI->DrawTextElement(line, x + padding, textY, fontPx, textColor.r, textColor.g, textColor.b, textColor.a * opacity);
                textY += lineHeight;
            }

            rowY += item.height;
            ++visibleItemCount;
        }

        if (threads.empty())
        {
            m_UI->DrawTextElement(Localize("chat.no_cached_messages", L"No cached messages yet."), x + padding, y + padding, fontPx, 0.82f, 0.86f, 0.84f, 0.92f * opacity);
        }

        if (allowScrollY && !items.empty() && visibleItemCount > 0 && static_cast<int>(items.size()) > visibleItemCount)
        {
            const float trackW = 4.0f * scale;
            const float trackX = x + w - padding - trackW;
            const float trackY = y + padding;
            const float trackH = (std::max)(8.0f, h - padding * 2.0f);
            const int maxOffset = (std::max)(0, static_cast<int>(items.size()) - visibleItemCount);
            m_MessageListScrollOffset = std::clamp(m_MessageListScrollOffset, 0, maxOffset);
            const float thumbH = (std::max)(12.0f * scale, trackH * (static_cast<float>(visibleItemCount) / static_cast<float>(items.size())));
            const float scrollPct = maxOffset > 0 ? (static_cast<float>(m_MessageListScrollOffset) / static_cast<float>(maxOffset)) : 0.0f;
            const float thumbY = trackY + (trackH - thumbH) * scrollPct;
            m_Renderer->DrawFilledRectUI(trackX, trackY, trackW, trackH, 0.0f, 0.0f, 0.0f, 0.25f * opacity);
            m_Renderer->DrawFilledRectUI(trackX, thumbY, trackW, thumbH, 0.82f, 0.68f, 0.34f, 0.65f * opacity);
        }
    }

    void GameUILayoutRuntime::DrawPrivateMessageOverlay(const GameUIElement& e, float scaleX, float scaleY)
    {
        if (!m_UI || !IsScreenVisible("PrivateMessage"))
            return;

        const float scale = (std::min)(scaleX, scaleY);
        const float opacity = std::clamp(e.opacity, 0.0f, 1.0f);

        const GameUIElement* input = FindMutableElementAnyScreen("Private_Message_InputBox");
        const GameUIElement* messagesElement = FindMutableElementAnyScreen("Messages_Label");
        const bool useMessagesElement = messagesElement && messagesElement->visible;
        const float historyLeft = useMessagesElement ? (messagesElement->x * scaleX) : (e.x * scaleX + 22.0f * scale);
        const float historyTop = useMessagesElement ? (messagesElement->y * scaleY) : (e.y * scaleY + 54.0f * scale);
        const float historyRight = useMessagesElement ? ((messagesElement->x + messagesElement->width) * scaleX) : (e.x * scaleX + e.width * scaleX - 22.0f * scale);
        const float historyBottom = useMessagesElement
            ? ((messagesElement->y + messagesElement->height) * scaleY)
            : (input ? (input->y * scaleY - 12.0f * scale) : (e.y * scaleY + e.height * scaleY - 56.0f * scale));
        const std::string& messagesCss = useMessagesElement ? messagesElement->textStyleCss : e.textStyleCss;
        const auto& textColor = useMessagesElement ? messagesElement->textColor : e.textColor;
        const float fontSize = useMessagesElement
            ? ReadCssFloat(messagesElement->textStyleCss, "font-size", messagesElement->fontSize > 0.0f ? messagesElement->fontSize : 12.0f)
            : 12.0f;
        const float fontPx = fontSize * scale;
        const float padding = useMessagesElement
            ? (std::max)(4.0f * scale, ReadCssFloat(messagesElement->textStyleCss, "padding", messagesElement->padding > 0.0f ? messagesElement->padding : 6.0f) * scale)
            : 0.0f;
        const float lineHeight = (std::max)(fontPx + 5.0f * scale, 16.0f * scale);
        const bool allowWrap = CssAllowsWrappedText(messagesCss);
        const bool allowScrollY = CssHasAutoVerticalScroll(messagesCss);
        const int maxLines = (std::max)(1, static_cast<int>(((std::max)(0.0f, historyBottom - historyTop - padding * 2.0f)) / lineHeight));
        const float approxMaxChars = (std::max)(8.0f, historyRight - historyLeft - padding * 2.0f - 6.0f * scale) / (std::max)(1.0f, fontPx * 0.52f);
        const int maxChars = (std::max)(6, static_cast<int>(approxMaxChars));

        std::vector<const PrivateMessageEntry*> conversation;
        conversation.reserve(m_PrivateMessages.size());
        for (const auto& entry : m_PrivateMessages)
        {
            const uint32_t peerId = entry.outgoing ? entry.receiverId : entry.senderId;
            if (peerId == m_ActivePrivateReceiverId)
                conversation.push_back(&entry);
        }

        struct ConversationLineView
        {
            std::wstring text;
            float r = 1.0f;
            float g = 1.0f;
            float b = 1.0f;
        };

        std::vector<ConversationLineView> displayLines;
        for (const auto* entry : conversation)
        {
            std::wstring line = entry->outgoing ? (L"You: " + entry->message) : entry->message;
            std::vector<std::wstring> wrappedLines;
            if (allowWrap)
            {
                wrappedLines = WrapTextForWidth(line, maxChars);
            }
            else
            {
                if (static_cast<int>(line.size()) > maxChars)
                    line = line.substr(0, maxChars - 3) + L"...";
                wrappedLines.push_back(line);
            }

            const float r = entry->outgoing ? 0.90f : 0.80f;
            const float g = entry->outgoing ? 0.88f : 0.93f;
            const float b = entry->outgoing ? 0.73f : 0.82f;
            for (const auto& wrapped : wrappedLines)
                displayLines.push_back({ wrapped, r, g, b });
        }

        const bool hoveredMessages = useMessagesElement ? IsMouseOverElement(*messagesElement, scaleX, scaleY) : false;
        if (allowScrollY && hoveredMessages && Input::ScrollDelta != 0 && !displayLines.empty())
        {
            const int maxOffset = (std::max)(0, static_cast<int>(displayLines.size()) - maxLines);
            m_PrivateMessageScrollOffset += Input::ScrollDelta > 0 ? 1 : -1;
            m_PrivateMessageScrollOffset = std::clamp(m_PrivateMessageScrollOffset, 0, maxOffset);
        }
        else if (displayLines.empty())
        {
            m_PrivateMessageScrollOffset = 0;
        }

        const int totalLines = static_cast<int>(displayLines.size());
        const int maxOffset = (std::max)(0, totalLines - maxLines);
        m_PrivateMessageScrollOffset = std::clamp(m_PrivateMessageScrollOffset, 0, maxOffset);
        const int start = (std::max)(0, totalLines - maxLines - m_PrivateMessageScrollOffset);
        float lineY = historyTop + padding;
        for (int i = start; i < totalLines && i < start + maxLines; ++i)
        {
            const auto& line = displayLines[i];
            m_UI->DrawTextElement(line.text, historyLeft + padding, lineY, fontPx, line.r, line.g, line.b, textColor.a * 0.96f * opacity);
            lineY += lineHeight;
        }

        if (conversation.empty())
        {
            m_UI->DrawTextElement(Localize("chat.no_cached_messages_for_player", L"No cached messages for this player."), historyLeft + padding, historyTop + padding, fontPx, 0.80f, 0.86f, 0.84f, 0.90f * opacity);
        }

        if (allowScrollY && totalLines > maxLines)
        {
            const float trackW = 4.0f * scale;
            const float trackX = historyRight - padding - trackW;
            const float trackY = historyTop + padding;
            const float trackH = (std::max)(8.0f, historyBottom - historyTop - padding * 2.0f);
            const float thumbH = (std::max)(12.0f * scale, trackH * (static_cast<float>(maxLines) / static_cast<float>(totalLines)));
            const float scrollPct = maxOffset > 0 ? 1.0f - (static_cast<float>(m_PrivateMessageScrollOffset) / static_cast<float>(maxOffset)) : 1.0f;
            const float thumbY = trackY + (trackH - thumbH) * scrollPct;
            m_Renderer->DrawFilledRectUI(trackX, trackY, trackW, trackH, 0.0f, 0.0f, 0.0f, 0.25f * opacity);
            m_Renderer->DrawFilledRectUI(trackX, thumbY, trackW, thumbH, 0.82f, 0.68f, 0.34f, 0.65f * opacity);
        }

        if (!useMessagesElement)
            m_Renderer->DrawLineUI(historyLeft, historyBottom, historyRight, historyBottom, 0.26f, 0.30f, 0.24f, 0.55f * opacity, 1.0f);
    }

    void GameUILayoutRuntime::DrawCombatLogOverlay(const GameUIElement& e, float scaleX, float scaleY)
    {
        if (!m_UI || !m_CombatLog)
            return;

        const auto& entries = m_CombatLog->GetEntries();
        const float scale = (std::min)(scaleX, scaleY);
        const float x = e.x * scaleX;
        const float y = e.y * scaleY;
        const float w = e.width * scaleX;
        const float h = e.height * scaleY;
        const float opacity = std::clamp(e.opacity, 0.0f, 1.0f);
        const bool allowWrap = e.textStyleCss.empty() ? true : CssAllowsWrappedText(e.textStyleCss);
        const bool allowScrollY = e.textStyleCss.empty() ? true : CssHasAutoVerticalScroll(e.textStyleCss);
        const float padding = (std::max)(4.0f * scale, ReadCssFloat(e.textStyleCss, "padding", e.padding > 0.0f ? e.padding : 6.0f) * scale);
        const float fontSize = ReadCssFloat(e.textStyleCss, "font-size", e.fontSize > 0.0f ? e.fontSize : 12.0f);
        const float fontPx = fontSize * scale;
        const float lineHeight = (std::max)(fontPx + 5.0f * scale, 16.0f * scale);
        const float titleGap = e.text.empty() ? 0.0f : (lineHeight + 4.0f * scale);
        const float contentTop = y + padding + titleGap;
        const float contentBottom = y + h - padding;
        const int maxLines = (std::max)(1, static_cast<int>(((std::max)(0.0f, contentBottom - contentTop)) / lineHeight));
        const float approxMaxChars = (std::max)(8.0f, w - padding * 2.0f - 6.0f * scale) / (std::max)(1.0f, fontPx * 0.52f);
        const int maxChars = (std::max)(6, static_cast<int>(approxMaxChars));

        struct CombatLogLineView
        {
            std::wstring text;
            float r = 1.0f;
            float g = 1.0f;
            float b = 1.0f;
        };

        std::vector<CombatLogLineView> displayLines;
        displayLines.reserve(entries.size());
        for (const auto& entry : entries)
        {
            std::vector<std::wstring> wrappedLines;
            if (allowWrap)
            {
                wrappedLines = WrapTextForWidth(entry.Text, maxChars);
            }
            else
            {
                std::wstring truncated = entry.Text;
                if (static_cast<int>(truncated.size()) > maxChars)
                    truncated = truncated.substr(0, maxChars - 3) + L"...";
                wrappedLines.push_back(std::move(truncated));
            }

            for (const auto& line : wrappedLines)
                displayLines.push_back({ line, entry.R, entry.G, entry.B });
        }

        if (entries.size() != m_LastCombatLogEntryCount)
        {
            m_LastCombatLogEntryCount = entries.size();
            m_CombatLogScrollOffset = 0;
        }
        else if (displayLines.empty())
        {
            m_CombatLogScrollOffset = 0;
        }

        const bool hovered = IsMouseOverElement(e, scaleX, scaleY);
        if (allowScrollY && hovered && Input::ScrollDelta != 0 && !displayLines.empty())
        {
            const int maxOffset = (std::max)(0, static_cast<int>(displayLines.size()) - maxLines);
            m_CombatLogScrollOffset += Input::ScrollDelta > 0 ? 1 : -1;
            m_CombatLogScrollOffset = std::clamp(m_CombatLogScrollOffset, 0, maxOffset);
        }

        if (!e.text.empty())
        {
            m_UI->DrawTextElement(ToWide(e.text), x + padding, y + padding, fontPx, e.textColor.r, e.textColor.g, e.textColor.b, e.textColor.a * opacity);
        }

        const int totalLines = static_cast<int>(displayLines.size());
        const int maxOffset = (std::max)(0, totalLines - maxLines);
        m_CombatLogScrollOffset = std::clamp(m_CombatLogScrollOffset, 0, maxOffset);
        const int start = (std::max)(0, totalLines - maxLines - m_CombatLogScrollOffset);
        float lineY = contentTop;
        for (int i = start; i < totalLines && i < start + maxLines; ++i)
        {
            const auto& line = displayLines[i];
            m_UI->DrawTextElement(line.text, x + padding, lineY, fontPx, line.r, line.g, line.b, e.textColor.a * 0.96f * opacity);
            lineY += lineHeight;
        }

        if (displayLines.empty())
        {
            m_UI->DrawTextElement(Localize("combat.no_entries", L"No combat entries yet."), x + padding, contentTop, fontPx, 0.84f, 0.86f, 0.82f, 0.92f * opacity);
        }

        if (allowScrollY && totalLines > maxLines)
        {
            const float trackW = 4.0f * scale;
            const float trackX = x + w - padding - trackW;
            const float trackY = contentTop;
            const float trackH = (std::max)(8.0f, contentBottom - contentTop);
            const float thumbH = (std::max)(12.0f * scale, trackH * (static_cast<float>(maxLines) / static_cast<float>(totalLines)));
            const float scrollPct = maxOffset > 0 ? 1.0f - (static_cast<float>(m_CombatLogScrollOffset) / static_cast<float>(maxOffset)) : 1.0f;
            const float thumbY = trackY + (trackH - thumbH) * scrollPct;
            m_Renderer->DrawFilledRectUI(trackX, trackY, trackW, trackH, 0.0f, 0.0f, 0.0f, 0.25f * opacity);
            m_Renderer->DrawFilledRectUI(trackX, thumbY, trackW, thumbH, 0.82f, 0.68f, 0.34f, 0.65f * opacity);
        }
    }

    void GameUILayoutRuntime::DrawPlayerContextMenu()
    {
        if (!m_Renderer || !m_UI || !m_PlayerContextMenuOpen)
            return;

        const float menuW = 180.0f;
        const float menuH = 40.0f;
        const float x = std::clamp(m_ContextMenuX, 0.0f, static_cast<float>(m_ViewportW) - menuW);
        const float y = std::clamp(m_ContextMenuY, 0.0f, static_cast<float>(m_ViewportH) - menuH);

        m_Renderer->DrawFilledRectUI(x, y, menuW, menuH, 0.05f, 0.08f, 0.10f, 0.94f);
        m_Renderer->DrawRectUI(x, y, menuW, menuH, 0.74f, 0.63f, 0.32f, 0.85f);
        m_UI->DrawTextElement(Localize("chat.send_message", L"Send Message"), x + 14.0f, y + 11.0f, 14.0f, 0.97f, 0.91f, 0.78f, 1.0f);
    }

    void GameUILayoutRuntime::DrawSkillTray(const GameUIElement& e, float scaleX, float scaleY)
    {
        if (!m_Renderer || !m_UI) return;

        const float x = e.x * scaleX;
        const float y = e.y * scaleY;
        const float w = e.width * scaleX;
        const float h = e.height * scaleY;
        const int pageCount = ReadSkillPageCount(e);
        int& activePageRef = m_SkillActivePage[e.id];
        activePageRef = std::clamp(activePageRef, 0, pageCount - 1);

        ID2D1Bitmap* bitmap = GetBitmap(e.texture);
        if (bitmap)
            m_Renderer->DrawBitmapUI(bitmap, x, y, w, h, std::clamp(e.imageOpacity * e.opacity, 0.0f, 1.0f));
        else
            m_Renderer->DrawFilledRectUI(x, y, w, h, e.backgroundColor.r, e.backgroundColor.g, e.backgroundColor.b, e.backgroundColor.a * e.opacity);

        const float assetW = 2048.0f;
        const float assetH = 512.0f;
        if (!e.text.empty())
        {
            const float tx = x + (ReadStyleFloat(e, "dynamic-text-left", 816.0f) / assetW) * w;
            const float ty = y + (ReadStyleFloat(e, "dynamic-text-top", 181.0f) / assetH) * h;
            const float tw = (ReadStyleFloat(e, "dynamic-text-width", 470.0f) / assetW) * w;
            const float th = (ReadStyleFloat(e, "dynamic-text-height", 82.0f) / assetH) * h;
            const float configuredFont = ReadCssFloat(e.textStyleCss, "font-size", e.fontSize > 0.0f ? e.fontSize : 28.0f);
            const float textFont = (std::max)(12.0f, configuredFont * (std::min)(scaleX, scaleY) * 0.72f);
            const float textX = tx + tw * 0.5f - static_cast<float>(e.text.size()) * textFont * 0.24f;
            const float textY = ty + th * 0.5f - textFont * 0.55f;
            m_UI->DrawTextElement(ToWide(e.text), textX, textY, textFont, e.textColor.r, e.textColor.g, e.textColor.b, e.textColor.a * e.opacity);
        }
    }

    void GameUILayoutRuntime::DrawExtendedMap(const GameUIElement& e, float scaleX, float scaleY)
    {
        if (!m_Renderer || !m_UI) return;

        const float x = e.x * scaleX;
        const float y = e.y * scaleY;
        const float w = e.width * scaleX;
        const float h = e.height * scaleY;
        const float opacity = std::clamp(e.opacity, 0.0f, 1.0f);
        if (w <= 2.0f || h <= 2.0f || opacity <= 0.001f) return;

        const float scale = (std::min)(scaleX, scaleY);
        const float inset = (std::max)(0.0f, ReadStyleFloat(e, "map-inset", e.padding > 0.0f ? e.padding : 10.0f)) * scale;
        const float innerX = x + inset;
        const float innerY = y + inset;
        const float innerW = (std::max)(1.0f, w - inset * 2.0f);
        const float innerH = (std::max)(1.0f, h - inset * 2.0f);

        m_Renderer->DrawFilledRectUI(x + 3.0f * scale, y + 4.0f * scale, w, h, 0.0f, 0.0f, 0.0f, 0.38f * opacity);
        m_Renderer->DrawFilledRectUI(x, y, w, h, e.backgroundColor.r, e.backgroundColor.g, e.backgroundColor.b, e.backgroundColor.a * opacity);

        const std::string mapTexture = !m_ExtendedMapTexture.empty()
            ? m_ExtendedMapTexture
            : (!m_MinimapTexture.empty() ? m_MinimapTexture : e.texture);
        ID2D1Bitmap* bitmap = GetBitmap(mapTexture);
        if (!bitmap)
        {
            for (const auto candidate : EngineRuntimeConfig::MinimapFallbackTextures)
            {
                bitmap = GetBitmap(std::string(candidate));
                if (bitmap) break;
            }
        }

        float mapX = innerX;
        float mapY = innerY;
        float mapW = innerW;
        float mapH = innerH;
        if (bitmap && LowerAscii(e.imageMode) == "contain")
        {
            const D2D1_SIZE_F texSize = bitmap->GetSize();
            const float texW = (std::max)(1.0f, texSize.width);
            const float texH = (std::max)(1.0f, texSize.height);
            const float texAspect = texW / texH;
            const float boxAspect = innerW / (std::max)(1.0f, innerH);
            if (boxAspect > texAspect)
            {
                mapW = innerH * texAspect;
                mapX = innerX + (innerW - mapW) * 0.5f;
            }
            else
            {
                mapH = innerW / texAspect;
                mapY = innerY + (innerH - mapH) * 0.5f;
            }
        }

        if (bitmap)
        {
            m_Renderer->DrawBitmapUI(bitmap, mapX, mapY, mapW, mapH, std::clamp(e.imageOpacity * opacity, 0.0f, 1.0f));
        }
        else
        {
            m_Renderer->DrawFilledRectUI(mapX, mapY, mapW, mapH, 0.05f, 0.10f, 0.09f, 0.92f * opacity);
            m_UI->DrawTextElement(L"Map not ready", mapX + 18.0f * scale, mapY + 18.0f * scale, 15.0f * scale, 0.86f, 0.78f, 0.56f, 0.90f * opacity);
        }

        m_Renderer->DrawRectUI(mapX, mapY, mapW, mapH, 0.14f, 0.80f, 0.54f, 0.24f * opacity);
        m_Renderer->DrawRectUI(x, y, w, h, e.borderColor.r, e.borderColor.g, e.borderColor.b, e.borderColor.a * opacity);

        const float worldLeft = m_HasMinimapWorldBounds ? m_MinimapWorldLeft : ReadStyleFloat(e, "map-world-left", EngineRuntimeConfig::DefaultMinimapWorldLeft);
        const float worldMinZ = m_HasMinimapWorldBounds ? m_MinimapWorldTop : ReadStyleFloat(e, "map-world-top", EngineRuntimeConfig::DefaultMinimapWorldTop);
        const float worldWidth = m_HasMinimapWorldBounds ? m_MinimapWorldWidth : (std::max)(1.0f, ReadStyleFloat(e, "map-world-width", EngineRuntimeConfig::DefaultMinimapWorldWidth));
        const float worldHeight = m_HasMinimapWorldBounds ? m_MinimapWorldHeight : (std::max)(1.0f, ReadStyleFloat(e, "map-world-height", EngineRuntimeConfig::DefaultMinimapWorldHeight));
        if (worldWidth <= 0.001f || worldHeight <= 0.001f)
            return;

        auto worldToMap = [&](const DirectX::XMFLOAT3& position, float& outX, float& outY) {
            float u = (position.x - worldLeft) / worldWidth;
            const float v = (position.z - worldMinZ) / worldHeight;
            if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f)
                return false;

            if (m_MinimapBakeMirrorX)
                u = 1.0f - u;
            outX = mapX + u * mapW;
            outY = mapY + v * mapH;
            return true;
        };

        auto drawMarker = [&](const MinimapMarker& marker) {
            float sx = 0.0f;
            float sy = 0.0f;
            if (!worldToMap(marker.position, sx, sy))
                return;

            float r = (std::max)(3.0f * scale, (std::min)(mapW, mapH) * 0.006f);
            float cr = 0.34f, cg = 0.62f, cb = 1.0f, ca = 0.90f;
            switch (marker.type)
            {
            case MinimapMarkerType::Party: cr = 0.20f; cg = 0.92f; cb = 0.86f; ca = 0.94f; break;
            case MinimapMarkerType::NPC: cr = 0.86f; cg = 0.72f; cb = 0.25f; ca = 0.90f; break;
            case MinimapMarkerType::Monster: cr = 0.95f; cg = 0.16f; cb = 0.14f; ca = 0.92f; break;
            case MinimapMarkerType::QuestMarker: cr = 1.0f; cg = 0.86f; cb = 0.12f; ca = 0.96f; r *= 1.25f; break;
            case MinimapMarkerType::Portal: cr = 0.64f; cg = 0.34f; cb = 1.0f; ca = 0.92f; break;
            case MinimapMarkerType::RemotePlayer: break;
            }
            m_Renderer->DrawFilledEllipseUI(sx, sy, r, r, cr, cg, cb, ca * opacity);
        };

        for (const auto& marker : m_MinimapDynamicMarkers)
            drawMarker(marker);

        if (!m_HasMinimapPlayerWorld)
            return;

        float playerX = 0.0f;
        float playerY = 0.0f;
        if (!worldToMap(m_MinimapPlayerWorld, playerX, playerY))
            return;

        const float marker = (std::max)(8.0f * scale, (std::min)(mapW, mapH) * 0.014f);
        const float dirX = (m_MinimapBakeMirrorX ? -1.0f : 1.0f) * std::sin(m_MinimapPlayerYaw);
        const float dirY = std::cos(m_MinimapPlayerYaw);
        const float sideX = -dirY;
        const float sideY = dirX;
        const float tipX = playerX + dirX * marker * 1.45f;
        const float tipY = playerY + dirY * marker * 1.45f;
        const float leftX = playerX - dirX * marker * 0.68f + sideX * marker * 0.76f;
        const float leftY = playerY - dirY * marker * 0.68f + sideY * marker * 0.76f;
        const float rightX = playerX - dirX * marker * 0.68f - sideX * marker * 0.76f;
        const float rightY = playerY - dirY * marker * 0.68f - sideY * marker * 0.76f;

        m_Renderer->DrawFilledEllipseUI(playerX, playerY, marker * 0.52f, marker * 0.52f, 0.02f, 0.08f, 0.10f, 0.88f * opacity);
        m_Renderer->DrawLineUI(tipX, tipY, leftX, leftY, 0.10f, 0.75f, 1.0f, 0.98f * opacity, 2.0f * scale);
        m_Renderer->DrawLineUI(leftX, leftY, rightX, rightY, 0.10f, 0.75f, 1.0f, 0.98f * opacity, 2.0f * scale);
        m_Renderer->DrawLineUI(rightX, rightY, tipX, tipY, 0.10f, 0.75f, 1.0f, 0.98f * opacity, 2.0f * scale);
    }

    void GameUILayoutRuntime::DrawMinimap(const GameUIElement& e, float scaleX, float scaleY)
    {
        if (!m_Renderer || !m_UI) return;

        const float x = e.x * scaleX;
        const float y = e.y * scaleY;
        const float w = e.width * scaleX;
        const float h = e.height * scaleY;
        const float opacity = std::clamp(e.opacity, 0.0f, 1.0f);
        if (w <= 2.0f || h <= 2.0f || opacity <= 0.001f) return;

        const float cx = x + w * 0.5f;
        const float cy = y + h * 0.5f;
        const float size = (std::min)(w, h);
        const float inset = (std::max)(4.0f, size * 0.035f);
        const float ix = x + inset;
        const float iy = y + inset;
        const float iw = (std::max)(1.0f, w - inset * 2.0f);
        const float ih = (std::max)(1.0f, h - inset * 2.0f);

        m_Renderer->DrawFilledRectUI(x + 2.0f, y + 3.0f, w, h, 0.0f, 0.0f, 0.0f, 0.32f * opacity);
        m_Renderer->DrawFilledRectUI(x, y, w, h, 0.015f, 0.026f, 0.030f, 0.92f * opacity);

        const std::string minimapTexture = !m_MinimapTexture.empty() ? m_MinimapTexture : e.texture;
        ID2D1Bitmap* bitmap = GetBitmap(minimapTexture);
        if (!bitmap)
        {
            for (const auto candidate : EngineRuntimeConfig::MinimapFallbackTextures)
            {
                bitmap = GetBitmap(std::string(candidate));
                if (bitmap) break;
            }
        }

        const float worldLeft = m_HasMinimapWorldBounds ? m_MinimapWorldLeft : ReadStyleFloat(e, "map-world-left", EngineRuntimeConfig::DefaultMinimapWorldLeft);
        const float worldMinZ = m_HasMinimapWorldBounds ? m_MinimapWorldTop : ReadStyleFloat(e, "map-world-top", EngineRuntimeConfig::DefaultMinimapWorldTop);
        const float worldWidth = m_HasMinimapWorldBounds ? m_MinimapWorldWidth : (std::max)(1.0f, ReadStyleFloat(e, "map-world-width", EngineRuntimeConfig::DefaultMinimapWorldWidth));
        const float worldHeight = m_HasMinimapWorldBounds ? m_MinimapWorldHeight : (std::max)(1.0f, ReadStyleFloat(e, "map-world-height", EngineRuntimeConfig::DefaultMinimapWorldHeight));
        const bool centeredOnPlayer = m_HasMinimapPlayerWorld && worldWidth > 0.001f && worldHeight > 0.001f;
        const float viewSpan = (std::max)(8.0f, ReadStyleFloat(e, "minimap-world-size", EngineRuntimeConfig::DefaultMinimapWorldSpan));
        const float viewWorldWidth = centeredOnPlayer ? (std::min)(worldWidth, viewSpan) : worldWidth;
        const float viewWorldHeight = centeredOnPlayer ? (std::min)(worldHeight, viewSpan * (ih / (std::max)(1.0f, iw))) : worldHeight;
        const float viewWorldLeft = centeredOnPlayer ? (m_MinimapPlayerWorld.x - viewWorldWidth * 0.5f) : worldLeft;
        const float viewWorldMinZ = centeredOnPlayer ? (m_MinimapPlayerWorld.z - viewWorldHeight * 0.5f) : worldMinZ;
        const float viewWorldMaxZ = viewWorldMinZ + viewWorldHeight;
        const float mapCenterX = ix + iw * 0.5f;
        const float mapCenterY = iy + ih * 0.5f;

        if (bitmap)
        {
            const float imageOpacity = std::clamp(e.imageOpacity * opacity, 0.0f, 1.0f);
            if (centeredOnPlayer)
            {
                const D2D1_SIZE_F texSize = bitmap->GetSize();
                const float texW = (std::max)(1.0f, texSize.width);
                const float texH = (std::max)(1.0f, texSize.height);
                const float rawDesiredSrcL = ((viewWorldLeft - worldLeft) / worldWidth) * texW;
                const float rawDesiredSrcR = ((viewWorldLeft + viewWorldWidth - worldLeft) / worldWidth) * texW;
                const float desiredSrcL = m_MinimapBakeMirrorX ? texW - rawDesiredSrcR : rawDesiredSrcL;
                const float desiredSrcR = m_MinimapBakeMirrorX ? texW - rawDesiredSrcL : rawDesiredSrcR;
                const float desiredSrcT = ((viewWorldMinZ - worldMinZ) / worldHeight) * texH;
                const float desiredSrcB = ((viewWorldMaxZ - worldMinZ) / worldHeight) * texH;
                const float desiredSrcW = (std::max)(0.001f, desiredSrcR - desiredSrcL);
                const float desiredSrcH = (std::max)(0.001f, desiredSrcB - desiredSrcT);
                const float srcL = std::clamp(desiredSrcL, 0.0f, texW);
                const float srcR = std::clamp(desiredSrcR, 0.0f, texW);
                const float srcT = std::clamp(desiredSrcT, 0.0f, texH);
                const float srcB = std::clamp(desiredSrcB, 0.0f, texH);

                if (srcR > srcL + 0.5f && srcB > srcT + 0.5f)
                {
                    const float dstL = ix + ((srcL - desiredSrcL) / desiredSrcW) * iw;
                    const float dstR = ix + ((srcR - desiredSrcL) / desiredSrcW) * iw;
                    const float dstT = iy + ((srcT - desiredSrcT) / desiredSrcH) * ih;
                    const float dstB = iy + ((srcB - desiredSrcT) / desiredSrcH) * ih;

                    if (ID2D1RenderTarget* rt = m_Renderer->GetD2DRenderTarget())
                    {
                        rt->DrawBitmap(
                            bitmap,
                            D2D1::RectF(dstL, dstT, dstR, dstB),
                            imageOpacity,
                            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
                            D2D1::RectF(srcL, srcT, srcR, srcB));
                    }
                }
            }
            else
            {
                m_Renderer->DrawBitmapUI(bitmap, ix, iy, iw, ih, imageOpacity);
            }
        }
        else
        {
            m_Renderer->DrawFilledRectUI(ix, iy, iw, ih, 0.06f, 0.12f, 0.10f, 0.88f * opacity);
            for (int i = 1; i < 5; ++i)
            {
                const float gx = ix + iw * (float)i / 5.0f;
                const float gy = iy + ih * (float)i / 5.0f;
                m_Renderer->DrawLineUI(gx, iy, gx, iy + ih, 0.16f, 0.42f, 0.32f, 0.25f * opacity, 1.0f);
                m_Renderer->DrawLineUI(ix, gy, ix + iw, gy, 0.16f, 0.42f, 0.32f, 0.25f * opacity, 1.0f);
            }
        }

        for (int i = 1; i < 5; ++i)
        {
            const float gx = ix + iw * (float)i / 5.0f;
            const float gy = iy + ih * (float)i / 5.0f;
            m_Renderer->DrawLineUI(gx, iy, gx, iy + ih, 0.08f, 0.22f, 0.18f, 0.22f * opacity, 1.0f);
            m_Renderer->DrawLineUI(ix, gy, ix + iw, gy, 0.08f, 0.22f, 0.18f, 0.22f * opacity, 1.0f);
        }

        m_Renderer->DrawRectUI(x, y, w, h, 0.76f, 0.60f, 0.24f, 0.95f * opacity);
        m_Renderer->DrawRectUI(ix, iy, iw, ih, 0.14f, 0.80f, 0.54f, 0.32f * opacity);
        m_Renderer->DrawLineUI(cx, iy + 6.0f, cx, iy + 18.0f, 0.85f, 0.96f, 0.72f, 0.85f * opacity, 2.0f);
        m_UI->DrawTextElement(L"N", cx - 5.0f, iy + 18.0f, 12.0f * (std::min)(scaleX, scaleY), 0.86f, 0.96f, 0.72f, 0.88f * opacity);

        auto worldToScreen = [&](const DirectX::XMFLOAT3& position, float& outX, float& outY) {
            if (viewWorldWidth <= 0.001f || viewWorldHeight <= 0.001f)
                return false;

            const float u = (position.x - viewWorldLeft) / viewWorldWidth;
            const float v = (position.z - viewWorldMinZ) / viewWorldHeight;
            if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f)
                return false;

            outX = ix + (m_MinimapBakeMirrorX ? (1.0f - u) : u) * iw;
            outY = iy + v * ih;
            return true;
        };

        auto drawMarker = [&](const MinimapMarker& marker) {
            float sx = 0.0f;
            float sy = 0.0f;
            if (!worldToScreen(marker.position, sx, sy))
                return;

            float r = (std::max)(2.0f, size * 0.012f);
            float cr = 0.85f, cg = 0.82f, cb = 0.56f, ca = 0.85f;
            bool square = false;

            switch (marker.type)
            {
            case MinimapMarkerType::Party:
                cr = 0.20f; cg = 0.92f; cb = 0.86f; ca = 0.94f; r = (std::max)(2.8f, size * 0.013f); break;
            case MinimapMarkerType::NPC:
                cr = 0.86f; cg = 0.72f; cb = 0.25f; ca = 0.90f; r = (std::max)(2.4f, size * 0.011f); break;
            case MinimapMarkerType::Monster:
                cr = 0.95f; cg = 0.16f; cb = 0.14f; ca = 0.92f; r = (std::max)(3.0f, size * 0.014f); break;
            case MinimapMarkerType::QuestMarker:
                cr = 1.0f; cg = 0.86f; cb = 0.12f; ca = 0.96f; r = (std::max)(3.0f, size * 0.014f); square = true; break;
            case MinimapMarkerType::Portal:
                cr = 0.64f; cg = 0.34f; cb = 1.0f; ca = 0.92f; r = (std::max)(3.0f, size * 0.014f); break;
            case MinimapMarkerType::RemotePlayer:
                cr = 0.34f; cg = 0.62f; cb = 1.0f; ca = 0.90f; r = (std::max)(2.4f, size * 0.012f); break;
            }

            if (square)
                m_Renderer->DrawFilledRectUI(sx - r, sy - r, r * 2.0f, r * 2.0f, cr, cg, cb, ca * opacity);
            else
                m_Renderer->DrawFilledEllipseUI(sx, sy, r, r, cr, cg, cb, ca * opacity);
        };

        for (const auto& marker : m_MinimapDynamicMarkers)
            drawMarker(marker);

        if (m_HasMinimapPlayerWorld)
        {
            float playerX = mapCenterX;
            float playerY = mapCenterY;
            if (centeredOnPlayer || worldToScreen(m_MinimapPlayerWorld, playerX, playerY))
            {
                const float marker = (std::max)(5.0f, size * 0.036f);
                const float dirX = (m_MinimapBakeMirrorX ? -1.0f : 1.0f) * std::sin(m_MinimapPlayerYaw);
                const float dirY = std::cos(m_MinimapPlayerYaw);
                const float sideX = -dirY;
                const float sideY = dirX;
                const float tipX = playerX + dirX * marker * 1.55f;
                const float tipY = playerY + dirY * marker * 1.55f;
                const float leftX = playerX - dirX * marker * 0.75f + sideX * marker * 0.78f;
                const float leftY = playerY - dirY * marker * 0.75f + sideY * marker * 0.78f;
                const float rightX = playerX - dirX * marker * 0.75f - sideX * marker * 0.78f;
                const float rightY = playerY - dirY * marker * 0.75f - sideY * marker * 0.78f;

                m_Renderer->DrawFilledEllipseUI(playerX, playerY, marker * 0.58f, marker * 0.58f, 0.05f, 0.12f, 0.14f, 0.86f * opacity);
                m_Renderer->DrawLineUI(tipX, tipY, leftX, leftY, 0.15f, 0.75f, 1.0f, 0.98f * opacity, 2.0f);
                m_Renderer->DrawLineUI(leftX, leftY, rightX, rightY, 0.15f, 0.75f, 1.0f, 0.98f * opacity, 2.0f);
                m_Renderer->DrawLineUI(rightX, rightY, tipX, tipY, 0.15f, 0.75f, 1.0f, 0.98f * opacity, 2.0f);
            }
        }
    }

    void GameUILayoutRuntime::HandleMouseClick()
    {
        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : EngineRuntimeConfig::DefaultCanvasWidth;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : EngineRuntimeConfig::DefaultCanvasHeight;
        const float scaleX = static_cast<float>(m_ViewportW) / canvasW;
        const float scaleY = static_cast<float>(m_ViewportH) / canvasH;

        if (HandlePlayerContextMenuClick())
            return;

        struct ClickTarget
        {
            const GameUIElement* element = nullptr;
            std::string screenId;
        };

        const GameUIScreen* activeModal = nullptr;
        uint64_t activeModalOrder = 0;
        for (const auto& screen : m_Layout.screens)
        {
            if (!screen.modal || !IsScreenVisible(screen.id))
                continue;

            bool mouseInsideScreenElement = false;
            for (const auto& element : screen.elements)
            {
                if (IsMouseOverElement(element, scaleX, scaleY))
                {
                    mouseInsideScreenElement = true;
                    break;
                }
            }

            if (!mouseInsideScreenElement)
                continue;

            const auto orderIt = m_ScreenActivationOrder.find(screen.id);
            const uint64_t order = orderIt != m_ScreenActivationOrder.end() ? orderIt->second : 0;
            if (!activeModal || order >= activeModalOrder)
            {
                activeModal = &screen;
                activeModalOrder = order;
            }
        }

        if (activeModal)
        {
            std::vector<ClickTarget> modalOrder;
            for (const auto& element : activeModal->elements)
                if (element.visible) modalOrder.push_back({ &element, activeModal->id });

            std::sort(modalOrder.begin(), modalOrder.end(), [](const ClickTarget& a, const ClickTarget& b) {
                if (a.element->zIndex == b.element->zIndex) return a.element->id > b.element->id;
                return a.element->zIndex > b.element->zIndex;
            });

            bool mouseInsideModalElement = false;
            for (const auto& target : modalOrder)
            {
                const GameUIElement* element = target.element;
                if (!IsMouseOverElement(*element, scaleX, scaleY))
                    continue;

                mouseInsideModalElement = true;
                if (element->type == "SkillBar" && HandleSkillBarClick(*element, scaleX, scaleY))
                    return;
                if (HandleElementClick(*element, target.screenId))
                    return;
            }

            if (mouseInsideModalElement)
                return;
        }

        std::vector<ClickTarget> order;
        for (const auto& element : m_Layout.elements)
            if (element.visible) order.push_back({ &element, {} });

        for (const auto& screen : m_Layout.screens)
        {
            if (!IsScreenVisible(screen.id)) continue;
            for (const auto& element : screen.elements)
                if (element.visible) order.push_back({ &element, screen.id });
        }

        std::sort(order.begin(), order.end(), [](const ClickTarget& a, const ClickTarget& b) {
            if (a.element->zIndex == b.element->zIndex) return a.element->id > b.element->id;
            return a.element->zIndex > b.element->zIndex;
        });

        for (const auto& target : order)
        {
            const GameUIElement* element = target.element;
            if (element->type == "SkillBar" && HandleSkillBarClick(*element, scaleX, scaleY))
                return;
            if (HandleElementClick(*element, target.screenId))
                return;
        }
    }

    bool GameUILayoutRuntime::HandlePlayerContextMenuClick()
    {
        if (!m_PlayerContextMenuOpen)
            return false;

        const float menuW = 180.0f;
        const float menuH = 40.0f;
        const float menuX = std::clamp(m_ContextMenuX, 0.0f, static_cast<float>(m_ViewportW) - menuW);
        const float menuY = std::clamp(m_ContextMenuY, 0.0f, static_cast<float>(m_ViewportH) - menuH);
        const float mx = static_cast<float>(Input::MouseScreenX);
        const float my = static_cast<float>(Input::MouseScreenY);
        const bool inside = mx >= menuX && mx <= menuX + menuW && my >= menuY && my <= menuY + menuH;

        if (inside)
            OpenPrivateMessageThread(m_ContextMenuPlayerId, m_ContextMenuPlayerName, true);
        else
            ClosePlayerContextMenu();

        return inside;
    }

    bool GameUILayoutRuntime::HandleMessageListPanelClick(const GameUIElement& element, float scaleX, float scaleY)
    {
        const bool isListSurface =
            IsMessageListPanelElement(element) ||
            element.id == "Message_List" ||
            element.name == "Message List";
        if (!IsScreenVisible("MessageList") || !isListSurface)
            return false;

        std::vector<const PrivateMessageEntry*> threads;
        std::vector<uint32_t> seenPlayerIds;
        seenPlayerIds.reserve(m_PrivateMessages.size());
        for (auto it = m_PrivateMessages.rbegin(); it != m_PrivateMessages.rend(); ++it)
        {
            const uint32_t peerId = it->outgoing ? it->receiverId : it->senderId;
            if (peerId == 0)
                continue;

            if (std::find(seenPlayerIds.begin(), seenPlayerIds.end(), peerId) != seenPlayerIds.end())
                continue;

            seenPlayerIds.push_back(peerId);
            threads.push_back(&(*it));
        }

        const float scale = (std::min)(scaleX, scaleY);
        const GameUIElement* listElement = FindMutableElementAnyScreen("Message_List");
        const bool useListElement = listElement && listElement->visible;
        const float listX = useListElement ? (listElement->x * scaleX) : (element.x * scaleX + 20.0f * scale);
        const float listY = useListElement ? (listElement->y * scaleY) : (element.y * scaleY + 66.0f * scale);
        const float listW = useListElement ? (listElement->width * scaleX) : (element.width * scaleX - 40.0f * scale);
        const float listH = useListElement ? (listElement->height * scaleY) : (element.height * scaleY - 88.0f * scale);
        const std::string& listCss = useListElement ? listElement->textStyleCss : element.textStyleCss;
        const float fontSize = useListElement
            ? ReadCssFloat(listElement->textStyleCss, "font-size", listElement->fontSize > 0.0f ? listElement->fontSize : 14.0f)
            : 14.0f;
        const float fontPx = fontSize * scale;
        const float padding = useListElement
            ? (std::max)(4.0f * scale, ReadCssFloat(listElement->textStyleCss, "padding", listElement->padding > 0.0f ? listElement->padding : 6.0f) * scale)
            : 8.0f * scale;
        const float lineHeight = (std::max)(fontPx + 4.0f * scale, 16.0f * scale);
        const float rowH = (std::max)(22.0f * scale, lineHeight + 6.0f * scale);
        const bool allowWrap = CssAllowsWrappedText(listCss);
        const float approxMaxChars = (std::max)(8.0f, listW - padding * 2.0f - 6.0f * scale) / (std::max)(1.0f, fontPx * 0.52f);
        const int maxChars = (std::max)(4, static_cast<int>(approxMaxChars));
        const float mx = static_cast<float>(Input::MouseScreenX);
        const float my = static_cast<float>(Input::MouseScreenY);

        struct MessageListItemView
        {
            const PrivateMessageEntry* thread = nullptr;
            uint32_t peerId = 0;
            std::wstring peerName;
            std::vector<std::wstring> lines;
            float height = 0.0f;
        };

        std::vector<MessageListItemView> items;
        items.reserve(threads.size());
        for (const auto* thread : threads)
        {
            const uint32_t peerId = thread->outgoing ? thread->receiverId : thread->senderId;
            std::wstring peerName = thread->outgoing
                ? (thread->receiverName.empty() ? FormatPlayerName(peerId) : thread->receiverName)
                : (thread->senderName.empty() ? FormatPlayerName(peerId) : thread->senderName);

            std::vector<std::wstring> wrappedLines;
            if (allowWrap)
            {
                wrappedLines = WrapTextForWidth(peerName, maxChars);
            }
            else
            {
                if (static_cast<int>(peerName.size()) > maxChars)
                    peerName = peerName.substr(0, maxChars - 3) + L"...";
                wrappedLines.push_back(peerName);
            }

            MessageListItemView item;
            item.thread = thread;
            item.peerId = peerId;
            item.peerName = peerName;
            item.lines = std::move(wrappedLines);
            item.height = (std::max)(rowH, static_cast<float>(item.lines.size()) * lineHeight + 6.0f * scale);
            items.push_back(std::move(item));
        }

        const int startIndex = std::clamp(m_MessageListScrollOffset, 0, static_cast<int>(items.size()));
        float rowY = listY + padding;
        for (int i = startIndex; i < static_cast<int>(items.size()); ++i)
        {
            const auto& item = items[i];
            if (rowY >= listY + listH - padding)
                break;
            if (rowY + item.height > listY + listH - padding && i > startIndex)
                break;

            if (mx >= listX && mx <= listX + listW && my >= rowY && my <= rowY + item.height - 2.0f * scale)
            {
                OpenPrivateMessageThread(item.peerId, item.peerName, true, true);
                return true;
            }

            rowY += item.height;
        }

        return false;
    }

    bool GameUILayoutRuntime::TryBeginSkillDrag()
    {
        if (!m_GameData || !m_GameData->IsLoaded())
            return false;

        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : EngineRuntimeConfig::DefaultCanvasWidth;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : EngineRuntimeConfig::DefaultCanvasHeight;
        const float scaleX = static_cast<float>(m_ViewportW) / canvasW;
        const float scaleY = static_cast<float>(m_ViewportH) / canvasH;

        struct SkillDragTarget
        {
            const GameUIElement* element = nullptr;
            std::string screenId;
        };

        std::vector<SkillDragTarget> order;
        auto addCandidate = [&](const GameUIElement& element, const std::string& screenId)
        {
            if (!element.visible || element.width <= 0.0f || element.height <= 0.0f)
                return;
            if (GetSkillSlotIndex(element.id) >= 0 || GetHotbarSlotIndex(element) >= 0)
                order.push_back({ &element, screenId });
        };

        for (const auto& element : m_Layout.elements)
            addCandidate(element, {});
        for (const auto& screen : m_Layout.screens)
        {
            if (!IsScreenVisible(screen.id)) continue;
            for (const auto& element : screen.elements)
                addCandidate(element, screen.id);
        }

        std::sort(order.begin(), order.end(), [](const SkillDragTarget& a, const SkillDragTarget& b) {
            if (a.element->zIndex == b.element->zIndex) return a.element->id > b.element->id;
            return a.element->zIndex > b.element->zIndex;
        });

        for (const auto& target : order)
        {
            if (!IsMouseOverElement(*target.element, scaleX, scaleY))
                continue;

            const SkillData* skill = GetHotbarSlotIndex(*target.element) >= 0
                ? GetSkillForHotbarElement(*target.element)
                : GetSkillForDisplayElement(*target.element);
            if (!skill || skill->SkillId <= 0)
                continue;
            if (!IsSkillUnlocked(*skill))
                continue;

            m_IsDraggingSkill = true;
            m_DraggingSkillId = static_cast<uint32_t>(skill->SkillId);
            m_DraggingSkillIconPath = skill->IconPath;
            return true;
        }

        return false;
    }

    void GameUILayoutRuntime::UpdateSkillDrag()
    {
        if (!m_IsDraggingSkill)
            return;

        if (Input::IsKeyDown(VK_LBUTTON))
            return;

        int32_t page = -1;
        int32_t slot = -1;
        if (m_DraggingSkillId != 0 && FindHotbarSlotAtMouse(page, slot) && m_OnSkillSlotAssign)
            m_OnSkillSlotAssign(m_DraggingSkillId, page, slot);

        m_IsDraggingSkill = false;
        m_DraggingSkillId = 0;
        m_DraggingSkillIconPath.clear();
    }

    void GameUILayoutRuntime::DrawSkillDragGhost()
    {
        if (!m_IsDraggingSkill || m_DraggingSkillIconPath.empty() || !m_Renderer)
            return;

        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : EngineRuntimeConfig::DefaultCanvasWidth;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : EngineRuntimeConfig::DefaultCanvasHeight;
        const float scale = (std::min)(static_cast<float>(m_ViewportW) / canvasW, static_cast<float>(m_ViewportH) / canvasH);
        const float size = (std::max)(34.0f, 46.0f * scale);
        const float x = static_cast<float>(Input::MouseScreenX) - size * 0.5f;
        const float y = static_cast<float>(Input::MouseScreenY) - size * 0.5f;

        if (ID2D1Bitmap* bitmap = GetBitmap(m_DraggingSkillIconPath))
            m_Renderer->DrawBitmapUI(bitmap, x, y, size, size, 0.86f);
        else
            m_Renderer->DrawFilledRectUI(x, y, size, size, 0.08f, 0.06f, 0.03f, 0.78f);

        m_Renderer->DrawRectUI(x, y, size, size, 0.95f, 0.72f, 0.32f, 0.88f);
    }

    bool GameUILayoutRuntime::TryBeginElementDrag()
    {
        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : EngineRuntimeConfig::DefaultCanvasWidth;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : EngineRuntimeConfig::DefaultCanvasHeight;
        const float scaleX = static_cast<float>(m_ViewportW) / canvasW;
        const float scaleY = static_cast<float>(m_ViewportH) / canvasH;
        const float mx = static_cast<float>(Input::MouseScreenX);
        const float my = static_cast<float>(Input::MouseScreenY);

        struct DragTarget
        {
            GameUIElement* element = nullptr;
            std::string screenId;
        };

        std::vector<DragTarget> order;
        for (auto& element : m_Layout.elements)
            if (element.visible && element.draggableInGame) order.push_back({ &element, {} });

        for (auto& screen : m_Layout.screens)
        {
            if (!IsScreenVisible(screen.id)) continue;
            for (auto& element : screen.elements)
                if (element.visible && element.draggableInGame) order.push_back({ &element, screen.id });
        }

        std::sort(order.begin(), order.end(), [](const DragTarget& a, const DragTarget& b) {
            if (a.element->zIndex == b.element->zIndex) return a.element->id > b.element->id;
            return a.element->zIndex > b.element->zIndex;
        });

        auto containsPoint = [&](const GameUIElement& element) {
            const float x = element.x * scaleX;
            const float y = element.y * scaleY;
            const float w = element.width * scaleX;
            const float h = element.height * scaleY;
            return mx >= x && mx <= x + w && my >= y && my <= y + h;
        };

        auto findContainer = [&](const std::string& screenId) -> const std::vector<GameUIElement>* {
            if (screenId.empty())
                return &m_Layout.elements;

            for (const auto& screen : m_Layout.screens)
            {
                if (screen.id == screenId)
                    return &screen.elements;
            }

            return nullptr;
        };

        auto isDescendantOf = [](const GameUIElement& element,
                                 const std::vector<GameUIElement>& container,
                                 const std::string& ancestorId) {
            if (ancestorId.empty())
                return false;

            std::string parentId = element.parentId;
            int guard = 0;
            while (!parentId.empty() && guard++ < static_cast<int>(container.size()))
            {
                if (parentId == ancestorId)
                    return true;

                auto parentIt = std::find_if(container.begin(), container.end(), [&](const GameUIElement& candidate) {
                    return candidate.id == parentId;
                });
                if (parentIt == container.end() || parentIt->parentId == parentId)
                    break;

                parentId = parentIt->parentId;
            }

            return false;
        };

        for (const auto& target : order)
        {
            if (!containsPoint(*target.element))
                continue;

            const auto* container = findContainer(target.screenId);
            bool blockedByInteractiveOverlay = false;
            if (container)
            {
                for (const auto& candidate : *container)
                {
                    if (&candidate == target.element ||
                        !candidate.visible ||
                        candidate.width <= 0.0f ||
                        candidate.height <= 0.0f ||
                        !IsExplicitClickTargetElement(candidate) ||
                        !containsPoint(candidate))
                    {
                        continue;
                    }

                    if (candidate.zIndex > target.element->zIndex ||
                        isDescendantOf(candidate, *container, target.element->id))
                    {
                        blockedByInteractiveOverlay = true;
                        break;
                    }
                }
            }

            if (blockedByInteractiveOverlay)
                continue;

            m_IsDraggingLayoutElement = true;
            m_DraggingScreenId = target.screenId;
            m_DraggingElementId = target.element->id;
            return true;
        }

        return false;
    }

    void GameUILayoutRuntime::UpdateElementDrag()
    {
        if (!m_IsDraggingLayoutElement)
            return;

        if (!Input::IsKeyDown(VK_LBUTTON))
        {
            m_IsDraggingLayoutElement = false;
            m_DraggingScreenId.clear();
            m_DraggingElementId.clear();
            return;
        }

        GameUIElement* element = FindMutableElement(m_DraggingScreenId, m_DraggingElementId);
        if (!element || !element->draggableInGame)
        {
            m_IsDraggingLayoutElement = false;
            return;
        }

        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : EngineRuntimeConfig::DefaultCanvasWidth;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : EngineRuntimeConfig::DefaultCanvasHeight;
        const float scaleX = static_cast<float>(m_ViewportW) / canvasW;
        const float scaleY = static_cast<float>(m_ViewportH) / canvasH;
        if (scaleX <= 0.0f || scaleY <= 0.0f)
            return;

        const float dx = static_cast<float>(Input::MouseDeltaX) / scaleX;
        const float dy = static_cast<float>(Input::MouseDeltaY) / scaleY;
        if (std::abs(dx) < 0.001f && std::abs(dy) < 0.001f)
            return;

        element->x += dx;
        element->y += dy;
        TranslateRuntimeElementChildren(m_DraggingScreenId, element->id, dx, dy);
    }

    GameUIElement* GameUILayoutRuntime::FindMutableElement(const std::string& screenId, const std::string& elementId)
    {
        if (elementId.empty())
            return nullptr;

        if (screenId.empty())
        {
            for (auto& element : m_Layout.elements)
                if (element.id == elementId) return &element;
            return nullptr;
        }

        for (auto& screen : m_Layout.screens)
        {
            if (screen.id != screenId) continue;
            for (auto& element : screen.elements)
                if (element.id == elementId) return &element;
        }
        return nullptr;
    }

    GameUIElement* GameUILayoutRuntime::FindMutableElementAnyScreen(const std::string& elementId)
    {
        if (elementId.empty())
            return nullptr;

        for (auto& element : m_Layout.elements)
            if (element.id == elementId) return &element;

        for (auto& screen : m_Layout.screens)
        {
            for (auto& element : screen.elements)
                if (element.id == elementId) return &element;
        }

        return nullptr;
    }

    void GameUILayoutRuntime::TranslateRuntimeElementChildren(const std::string& screenId, const std::string& parentId, float dx, float dy)
    {
        if (screenId.empty() || parentId.empty())
            return;

        for (auto& screen : m_Layout.screens)
        {
            if (screen.id != screenId) continue;
            for (auto& child : screen.elements)
            {
                if (child.parentId != parentId || child.id == parentId)
                    continue;
                child.x += dx;
                child.y += dy;
            }
            return;
        }
    }

    bool GameUILayoutRuntime::HandleSkillBarClick(const GameUIElement& e, float scaleX, float scaleY)
    {
        const int pageCount = ReadSkillPageCount(e);
        const float x = e.x * scaleX;
        const float y = e.y * scaleY;
        const float w = e.width * scaleX;
        const float h = e.height * scaleY;
        const float mx = static_cast<float>(Input::MouseScreenX);
        const float my = static_cast<float>(Input::MouseScreenY);
        if (mx < x || mx > x + w || my < y || my > y + h)
            return false;

        const float assetW = 2048.0f;
        const float assetH = 512.0f;
        const float ix = x + (ReadStyleFloat(e, "page-indicator-left", 126.0f) / assetW) * w;
        const float iy = y + (ReadStyleFloat(e, "page-indicator-top", 172.0f) / assetH) * h;
        const float iw = (ReadStyleFloat(e, "page-indicator-width", 350.0f) / assetW) * w;
        const float ih = (ReadStyleFloat(e, "page-indicator-height", 82.0f) / assetH) * h;
        if (mx >= ix && mx <= ix + iw && my >= iy && my <= iy + ih)
            m_SkillActivePage[e.id] = (m_SkillActivePage[e.id] + 1) % pageCount;

        return true;
    }

    bool GameUILayoutRuntime::HandleElementClick(const GameUIElement& element, const std::string& currentScreenId)
    {
        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : EngineRuntimeConfig::DefaultCanvasWidth;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : EngineRuntimeConfig::DefaultCanvasHeight;
        const float scaleX = static_cast<float>(m_ViewportW) / canvasW;
        const float scaleY = static_cast<float>(m_ViewportH) / canvasH;
        const float x = element.x * scaleX;
        const float y = element.y * scaleY;
        const float w = element.width * scaleX;
        const float h = element.height * scaleY;
        const float mx = static_cast<float>(Input::MouseScreenX);
        const float my = static_cast<float>(Input::MouseScreenY);

        if (mx < x || mx > x + w || my < y || my > y + h)
            return false;

        if (element.id == "Messages_Button")
        {
            m_HasUnreadPrivateMessages = false;
            ClosePlayerContextMenu();
            if (IsScreenVisible("MessageList"))
                HideScreen("MessageList");
            else
                ShowScreen("MessageList");
            return true;
        }

        if (element.id == "Button_92690093")
        {
            SubmitPrivateMessage();
            return true;
        }

        if (IsSkillPointAddButton(element.id))
        {
            const int pointIndex = GetSkillPointIndexForElement(element.id);
            const int32_t availablePoints = (m_GameData && m_GameData->IsLoaded())
                ? m_GameData->GetData().Stats.SkillPoints
                : 0;
            const int32_t playerLevel = (m_GameData && m_GameData->IsLoaded())
                ? m_GameData->GetData().Level
                : 1;
            if (pointIndex >= 0 && availablePoints > 0 &&
                GetSkillTreeAllocatedPoints(pointIndex) < playerLevel &&
                m_OnSkillPointAllocate)
            {
                m_OnSkillPointAllocate(MakeSkillTreePointRequestId(pointIndex));
            }
            return true;
        }

        if (element.id == "Close_Button")
        {
            HideScreen(currentScreenId.empty() ? "MessageList" : currentScreenId);
            return true;
        }

        if (element.id == "CloseMessage_Button" || element.id == "Back_Button")
        {
            ClosePrivateMessageThread(true);
            return true;
        }

        if (HandleMessageListPanelClick(element, scaleX, scaleY))
            return true;

        const int skillTreeTab = GetSkillTreeTabIndex(element.id);
        if (skillTreeTab >= 0)
        {
            m_ActiveSkillTreePage = skillTreeTab;
            return true;
        }

        if (element.onClickAction.empty() || element.onClickAction == "None")
            return false;

        if (element.onClickAction == "ShowScreen")
            ShowScreen(element.targetScreen);
        else if (element.onClickAction == "HideScreen")
            HideScreen(element.targetScreen.empty() ? currentScreenId : element.targetScreen);
        else if (element.onClickAction == "ToggleScreen")
            ToggleScreen(element.targetScreen.empty() ? currentScreenId : element.targetScreen);
        else if (element.onClickAction == "SwitchScreen")
        {
            if (!currentScreenId.empty())
                HideScreen(currentScreenId);
            ShowScreen(element.targetScreen);
        }
        else if (element.onClickAction == "CloseScreen")
        {
            if (!element.targetScreen.empty())
                HideScreen(element.targetScreen);
            else if (!currentScreenId.empty())
                HideScreen(currentScreenId);
        }
        else if (element.onClickAction == "SetSkillPage")
        {
            const std::string id = LowerAscii(element.id);
            const std::string type = LowerAscii(element.type);
            if (id.find("positive") != std::string::npos || type.find("positive") != std::string::npos)
                ChangeSkillPageFromControl(element, 1);
            else if (id.find("negative") != std::string::npos || type.find("negative") != std::string::npos)
                ChangeSkillPageFromControl(element, -1);
            else
                SetSkillPageForAllBars(ReadStyleInt(element, "skill-page", 1) - 1);
        }
        else if (element.onClickAction == "AllocateSkillPoint")
        {
            const int pointIndex = GetSkillPointIndexForElement(element.id);
            const int32_t availablePoints = (m_GameData && m_GameData->IsLoaded())
                ? m_GameData->GetData().Stats.SkillPoints
                : 0;
            const int32_t playerLevel = (m_GameData && m_GameData->IsLoaded())
                ? m_GameData->GetData().Level
                : 1;
            if (pointIndex >= 0 && availablePoints > 0 &&
                GetSkillTreeAllocatedPoints(pointIndex) < playerLevel &&
                m_OnSkillPointAllocate)
            {
                m_OnSkillPointAllocate(MakeSkillTreePointRequestId(pointIndex));
            }
        }
        else if (element.onClickAction == "UseSkill")
        {
            const int32_t slot = GetHotbarSlotIndex(element);
            if (slot < 0)
                return false;
            TryUseHotbarSlot(GetSkillActivePage(element), slot);
        }
        else
            return false;

        return true;
    }

    void GameUILayoutRuntime::ChangeSkillPageFromControl(const GameUIElement& control, int delta)
    {
        const std::string target = !control.parentId.empty() ? control.parentId : control.targetScreen;
        auto apply = [&](const GameUIElement& element) {
            if (element.type != "SkillBar") return;
            if (!target.empty() && element.id != target) return;

            const int pageCount = ReadSkillPageCount(element);
            int& page = m_SkillActivePage[element.id];
            page = (page + delta) % pageCount;
            if (page < 0) page += pageCount;
        };

        for (const auto& element : m_Layout.elements)
            apply(element);
        for (const auto& screen : m_Layout.screens)
        {
            if (!IsScreenVisible(screen.id)) continue;
            for (const auto& element : screen.elements)
                apply(element);
        }
    }
    void GameUILayoutRuntime::SetSkillPageForAllBars(int pageIndex)
    {
        bool applied = false;
        auto apply = [&](const GameUIElement& element) {
            if (element.type != "SkillBar") return;
            const int pageCount = ReadSkillPageCount(element);
            if (pageIndex >= 0 && pageIndex < pageCount)
            {
                m_SkillActivePage[element.id] = pageIndex;
                applied = true;
            }
        };

        for (const auto& element : m_Layout.elements)
            apply(element);
        for (const auto& screen : m_Layout.screens)
        {
            if (!IsScreenVisible(screen.id)) continue;
            for (const auto& element : screen.elements)
                apply(element);
        }

        if (!applied && pageIndex >= 0 && pageIndex < EngineRuntimeConfig::SkillPageCount)
            m_SkillActivePage["skill_bar"] = pageIndex;
    }

    int GameUILayoutRuntime::GetSkillActivePage(const GameUIElement& element) const
    {
        const std::string parentId = element.parentId.empty() ? element.targetScreen : element.parentId;
        auto it = m_SkillActivePage.find(parentId);
        if (!parentId.empty() && it != m_SkillActivePage.end())
            return it->second;

        if (!m_SkillActivePage.empty())
            return m_SkillActivePage.begin()->second;

        return 0;
    }

    int GameUILayoutRuntime::GetCurrentHotbarPage() const
    {
        auto hotbarIt = m_SkillActivePage.find("skill_bar");
        if (hotbarIt != m_SkillActivePage.end())
            return hotbarIt->second;

        auto tryElement = [&](const GameUIElement& element, int& outPage) {
            if (element.visible && element.type == "SkillBar")
            {
                outPage = GetSkillActivePage(element);
                return true;
            }
            return false;
        };

        int page = 0;
        for (const auto& element : m_Layout.elements)
        {
            if (tryElement(element, page))
                return page;
        }

        for (const auto& screen : m_Layout.screens)
        {
            if (!IsScreenVisible(screen.id)) continue;
            for (const auto& element : screen.elements)
            {
                if (tryElement(element, page))
                    return page;
            }
        }

        if (!m_SkillActivePage.empty())
            return m_SkillActivePage.begin()->second;

        return 0;
    }

    int GameUILayoutRuntime::GetSkillTreeTabIndex(const std::string& elementId) const
    {
        if (elementId == "Btn_Sword_Tab")
            return 0;
        if (elementId == "Btn_Spear_Tab")
            return 1;
        if (elementId == "Btn_Axe_Tab")
            return 2;
        if (elementId == "Btn_Attack_Tab")
            return 3;
        if (elementId == "Btn_Defence_Tab")
            return 4;
        return -1;
    }

    int32_t GameUILayoutRuntime::GetSkillTreeAllocatedPoints(int32_t skillTreeType) const
    {
        if (!m_GameData || !m_GameData->IsLoaded())
            return 0;

        int32_t points = 0;
        for (const auto& skill : m_GameData->GetData().Skills)
        {
            if (skill.SkillTreeType == skillTreeType)
                points = (std::max)(points, skill.AllocatedPoints);
        }
        return points;
    }

    bool GameUILayoutRuntime::IsSkillUnlocked(const SkillData& skill) const
    {
        if (!m_GameData || !m_GameData->IsLoaded())
            return false;

        const uint16_t playerLevel = m_GameData->GetData().Level;
        const int32_t requiredLevel = (std::max)(1, skill.RequiredLevel);
        const int32_t requiredPoints = (std::max)(0, skill.SkillPointsRequired);
        return playerLevel >= static_cast<uint16_t>(requiredLevel) &&
            GetSkillTreeAllocatedPoints(skill.SkillTreeType) >= requiredPoints;
    }

    int GameUILayoutRuntime::GetSkillPointIndexForElement(const std::string& elementId) const
    {
        if (elementId == "Add_Sword_Point_Btn" || elementId == "Label_Sword_Point" || elementId == "Label_Sword")
            return 0;
        if (elementId == "Add_Spear_Point_Btn" || elementId == "Label_Spear_Point" || elementId == "Label_Spear")
            return 1;
        if (elementId == "Add_Axe_Point_Btn" || elementId == "Label_Axe_Point" || elementId == "Label_Axe")
            return 2;
        if (elementId == "Add_Attack_Point_Btn" || elementId == "Label_Attack_Point" || elementId == "Label_Attack")
            return 3;
        if (elementId == "Add_Defence_Point_Btn" || elementId == "Label_Defence_Point" || elementId == "Label_Defence")
            return 4;
        return -1;
    }

    int GameUILayoutRuntime::GetSkillSlotIndex(const std::string& elementId) const
    {
        constexpr const char* prefix = "Skill_Slot_";
        constexpr size_t prefixLen = 11;
        if (elementId.rfind(prefix, 0) != 0 || elementId.size() <= prefixLen)
            return -1;

        char* end = nullptr;
        const long value = std::strtol(elementId.c_str() + prefixLen, &end, 10);
        if (!end || *end != '\0' || value < 0 || value > 99)
            return -1;
        return static_cast<int>(value);
    }

    bool GameUILayoutRuntime::IsSkillPointAddButton(const std::string& elementId) const
    {
        return GetSkillPointIndexForElement(elementId) >= 0 &&
            elementId.rfind("Add_", 0) == 0;
    }

    bool GameUILayoutRuntime::IsSkillPointLabel(const std::string& elementId) const
    {
        return GetSkillPointIndexForElement(elementId) >= 0 &&
            elementId.rfind("Label_", 0) == 0;
    }

    const SkillData* GameUILayoutRuntime::GetSkillForPointElement(const GameUIElement& element) const
    {
        if (!m_GameData || !m_GameData->IsLoaded())
            return nullptr;

        const auto& skills = m_GameData->GetData().Skills;
        if (!element.targetScreen.empty())
        {
            const std::string target = LowerAscii(element.targetScreen);
            char* end = nullptr;
            const unsigned long idValue = std::strtoul(target.c_str(), &end, 10);
            const bool targetIsId = end && *end == '\0';
            for (const auto& skill : skills)
            {
                if (LowerAscii(skill.Code) == target)
                    return &skill;
                if (targetIsId && skill.SkillId == static_cast<int64_t>(idValue))
                    return &skill;
            }
        }

        const int index = GetSkillPointIndexForElement(element.id);
        if (index < 0)
            return nullptr;

        for (const auto& skill : skills)
        {
            if (skill.SkillTreeType == index)
                return &skill;
        }

        if (index >= static_cast<int>(skills.size()))
            return nullptr;

        return &skills[index];
    }

    const SkillData* GameUILayoutRuntime::GetSkillForDisplayElement(const GameUIElement& element) const
    {
        if (!m_GameData || !m_GameData->IsLoaded())
            return nullptr;

        const auto& skills = m_GameData->GetData().Skills;
        const int slot = GetSkillSlotIndex(element.id);
        if (slot >= 0)
        {
            int treeSlot = 0;
            for (const auto& skill : skills)
            {
                if (IsSkillTreePointRequestId(skill.SkillId))
                    continue;
                if (skill.SkillTreeType != m_ActiveSkillTreePage)
                    continue;
                if (treeSlot == slot)
                    return &skill;
                ++treeSlot;
            }
            return nullptr;
        }

        return GetSkillForPointElement(element);
    }

    const SkillData* GameUILayoutRuntime::GetSkillForHotbarElement(const GameUIElement& element) const
    {
        if (!m_GameData || !m_GameData->IsLoaded())
            return nullptr;

        const int slot = GetHotbarSlotIndex(element);
        if (slot < 0)
            return nullptr;

        return GetSkillForHotbarSlot(GetSkillActivePage(element), slot);
    }

    const SkillData* GameUILayoutRuntime::GetSkillForHotbarSlot(int32_t pageIndex, int32_t slotIndex) const
    {
        if (!m_GameData || !m_GameData->IsLoaded() || pageIndex < 0 || slotIndex < 0)
            return nullptr;

        for (const auto& skill : m_GameData->GetData().Skills)
        {
            if (skill.HotbarPage == pageIndex && skill.HotbarSlot == slotIndex)
                return &skill;
        }

        return nullptr;
    }

    const SkillData* GameUILayoutRuntime::FindSkillById(int64_t skillId) const
    {
        if (!m_GameData || !m_GameData->IsLoaded())
            return nullptr;

        for (const auto& skill : m_GameData->GetData().Skills)
        {
            if (skill.SkillId == skillId)
                return &skill;
        }

        return nullptr;
    }

    int GameUILayoutRuntime::GetHotbarSlotIndex(const GameUIElement& element) const
    {
        if (element.type != "SkillSlot" && element.id.rfind("skill_slot_", 0) != 0)
            return -1;

        int slot = ReadStyleInt(element, "skill-slot", -1);
        if (slot < 0 && element.id.rfind("skill_slot_", 0) == 0)
        {
            char* end = nullptr;
            const long value = std::strtol(element.id.c_str() + 11, &end, 10);
            if (end && *end == '\0')
                slot = static_cast<int>(value);
        }

        if (slot <= 0)
            return -1;

        return std::clamp(slot, 1, 10) - 1;
    }

    bool GameUILayoutRuntime::FindHotbarSlotAtMouse(int32_t& outPage, int32_t& outSlot) const
    {
        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : EngineRuntimeConfig::DefaultCanvasWidth;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : EngineRuntimeConfig::DefaultCanvasHeight;
        const float scaleX = static_cast<float>(m_ViewportW) / canvasW;
        const float scaleY = static_cast<float>(m_ViewportH) / canvasH;

        struct SlotTarget
        {
            const GameUIElement* element = nullptr;
        };
        std::vector<SlotTarget> order;
        auto addSlot = [&](const GameUIElement& element)
        {
            if (element.visible && GetHotbarSlotIndex(element) >= 0)
                order.push_back({ &element });
        };

        for (const auto& element : m_Layout.elements)
            addSlot(element);
        for (const auto& screen : m_Layout.screens)
        {
            if (!IsScreenVisible(screen.id)) continue;
            for (const auto& element : screen.elements)
                addSlot(element);
        }

        std::sort(order.begin(), order.end(), [](const SlotTarget& a, const SlotTarget& b) {
            if (a.element->zIndex == b.element->zIndex) return a.element->id > b.element->id;
            return a.element->zIndex > b.element->zIndex;
        });

        for (const auto& target : order)
        {
            if (!IsMouseOverElement(*target.element, scaleX, scaleY))
                continue;

            outPage = GetSkillActivePage(*target.element);
            outSlot = GetHotbarSlotIndex(*target.element);
            return outSlot >= 0;
        }

        return false;
    }

    bool GameUILayoutRuntime::TryUseHotbarSlot(int32_t pageIndex, int32_t slotIndex)
    {
        const SkillData* skill = GetSkillForHotbarSlot(pageIndex, slotIndex);
        if (!skill || skill->SkillId <= 0 || !m_OnSkillUse)
            return false;
        if (!IsSkillUnlocked(*skill))
            return false;

        m_OnSkillUse(static_cast<uint32_t>(skill->SkillId));
        return true;
    }

    ID2D1Bitmap* GameUILayoutRuntime::GetBitmap(const std::string& texture)
    {
        if (!m_Renderer || texture.empty()) return nullptr;

        auto pathIt = m_TexturePathCache.find(texture);
        if (pathIt == m_TexturePathCache.end())
            pathIt = m_TexturePathCache.emplace(texture, ResolveTexturePath(texture)).first;

        const std::wstring& path = pathIt->second;
        auto it = m_BitmapCache.find(path);
        if (it != m_BitmapCache.end())
            return it->second;

        ID2D1Bitmap* bitmap = m_Renderer->LoadBitmapUI(path);
        m_BitmapCache[path] = bitmap;
        return bitmap;
    }

    std::wstring GameUILayoutRuntime::ResolveTexturePath(const std::string& texture) const
    {
        std::filesystem::path p(texture);
        if (p.is_absolute())
            return p.wstring();

        std::filesystem::path assets = m_Renderer ? std::filesystem::path(m_Renderer->GetAssetsPath()) : std::filesystem::path();
        std::filesystem::path candidate = assets / p;
        if (std::filesystem::exists(candidate))
            return candidate.wstring();

        return (assets / L"UI" / p).wstring();
    }

    std::wstring GameUILayoutRuntime::Localize(const char* key, const wchar_t* fallback) const
    {
        if (m_Localization)
            return m_Localization->GetText(key, fallback);

        return fallback ? std::wstring(fallback) : std::wstring();
    }

    std::wstring GameUILayoutRuntime::FormatPlayerName(uint32_t playerId) const
    {
        std::wstring pattern = Localize("common.player_name", L"Player {0}");
        const size_t token = pattern.find(L"{0}");
        if (token != std::wstring::npos)
        {
            pattern.replace(token, 3, std::to_wstring(playerId));
            return pattern;
        }

        pattern += L" ";
        pattern += std::to_wstring(playerId);
        return pattern;
    }

    std::wstring GameUILayoutRuntime::ToWide(const std::string& value) const
    {
        return std::wstring(value.begin(), value.end());
    }
}
