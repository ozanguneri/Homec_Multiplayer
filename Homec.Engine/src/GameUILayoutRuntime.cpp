#include "Homec/Engine/GameUILayoutRuntime.h"

#include "Homec/Engine/Input.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Renderer/DX11Renderer.h"
#include <Homec/UI/GameUILayoutLoader.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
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
        if (pos == std::string::npos) return 8;
        pos = element.styleCss.find(':', pos + key.size());
        if (pos == std::string::npos) return 8;
        int pages = std::atoi(element.styleCss.c_str() + pos + 1);
        return std::clamp(pages, 1, 8);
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

    static int ReadStyleInt(const GameUIElement& element, const std::string& key, int fallback)
    {
        return static_cast<int>(ReadStyleFloat(element, key, static_cast<float>(fallback)));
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
        m_ScreenVisibility.clear();
        m_KeyWasDown.clear();
        m_SkillActivePage.clear();
        m_Renderer = nullptr;
        m_UI = nullptr;
    }

    bool GameUILayoutRuntime::LoadLayout(const std::string& jsonPath)
    {
        m_LayoutPath = jsonPath;
        m_Layout = Homec::UI::GameUILayoutLoader::Load(jsonPath);
        m_ScreenVisibility.clear();

        bool hasVisibleScreen = false;
        for (const auto& screen : m_Layout.screens)
        {
            m_ScreenVisibility[screen.id] = screen.startsVisible;
            hasVisibleScreen = hasVisibleScreen || screen.startsVisible;
        }

        if (!hasVisibleScreen && !m_Layout.defaultScreen.empty())
            m_ScreenVisibility[m_Layout.defaultScreen] = true;

        return !m_Layout.screens.empty() || !m_Layout.elements.empty();
    }

    void GameUILayoutRuntime::ReloadLayout()
    {
        for (auto& [_, bitmap] : m_BitmapCache)
        {
            if (bitmap) bitmap->Release();
        }
        m_BitmapCache.clear();

        if (!m_LayoutPath.empty())
            LoadLayout(m_LayoutPath);
    }

    void GameUILayoutRuntime::SetViewport(int viewportW, int viewportH)
    {
        m_ViewportW = viewportW > 0 ? viewportW : 1600;
        m_ViewportH = viewportH > 0 ? viewportH : 900;
    }

    void GameUILayoutRuntime::HandleInput()
    {
        for (const auto& hotkey : m_Layout.hotkeys)
        {
            int vk = KeyToVirtualKey(hotkey.key);
            if (vk == 0) continue;

            bool down = Input::IsKeyDown(vk);
            bool wasDown = m_KeyWasDown[vk];
            if (down && !wasDown)
            {
                if (hotkey.action == "ShowScreen")
                    ShowScreen(hotkey.targetScreen);
                else if (hotkey.action == "HideScreen")
                    HideScreen(hotkey.targetScreen);
                else if (hotkey.action == "UseSkill")
                {
                    // Skill execution is owned by gameplay systems; layout only stores the binding.
                }
                else
                    ToggleScreen(hotkey.targetScreen);
            }
            m_KeyWasDown[vk] = down;
        }

        for (int page = 0; page < 8; ++page)
        {
            const int vk = VK_F1 + page;
            const bool down = Input::IsKeyDown(vk);
            const bool wasDown = m_KeyWasDown[vk + 1000];
            if (down && !wasDown)
                SetSkillPageForAllBars(page);
            m_KeyWasDown[vk + 1000] = down;
        }

        if (Input::MouseLButtonJustPressed)
            HandleMouseClick();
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
    }

    void GameUILayoutRuntime::SetMinimapPlayerWorld(const DirectX::XMFLOAT3& position, float yawRadians)
    {
        m_MinimapPlayerWorld = position;
        m_MinimapPlayerYaw = yawRadians;
        m_HasMinimapPlayerWorld = true;
    }

    void GameUILayoutRuntime::SetMinimapMap(const std::string& mapName, const std::string& mapDirPath)
    {
        if (mapName.empty() || mapDirPath.empty())
            return;

        if (m_MinimapMapName == mapName)
            return;

        m_MinimapMapName = mapName;
        m_MinimapTexture.clear();
        m_HasMinimapWorldBounds = false;

        const std::filesystem::path mapDir(mapDirPath);
        const std::filesystem::path mapFile = mapDir / "map.json";
        std::ifstream ifs(mapFile);
        if (!ifs.is_open())
            return;

        try
        {
            json data;
            ifs >> data;

            if (data.contains("terrain") && data["terrain"].is_object())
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
        catch (...)
        {
            m_MinimapTexture.clear();
            m_HasMinimapWorldBounds = false;
        }
    }

    bool GameUILayoutRuntime::IsScreenVisible(const std::string& screenId) const
    {
        auto it = m_ScreenVisibility.find(screenId);
        return it != m_ScreenVisibility.end() && it->second;
    }

    void GameUILayoutRuntime::ShowScreen(const std::string& screenId)
    {
        if (!screenId.empty()) m_ScreenVisibility[screenId] = true;
    }

    void GameUILayoutRuntime::HideScreen(const std::string& screenId)
    {
        if (!screenId.empty()) m_ScreenVisibility[screenId] = false;
    }

    void GameUILayoutRuntime::ToggleScreen(const std::string& screenId)
    {
        if (screenId.empty()) return;
        m_ScreenVisibility[screenId] = !IsScreenVisible(screenId);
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

        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : 1920.0f;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : 1080.0f;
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

        const float x = e.x * scaleX;
        const float y = e.y * scaleY;
        const float w = e.width * scaleX;
        const float h = e.height * scaleY;
        const float opacity = std::clamp(e.opacity, 0.0f, 1.0f);

        ID2D1Bitmap* bitmap = e.type != "SkillBar" ? GetBitmap(e.texture) : nullptr;
        if (bitmap)
        {
            m_Renderer->DrawBitmapUI(bitmap, x, y, w, h, std::clamp(e.imageOpacity * opacity, 0.0f, 1.0f));
        }
        else if (e.type != "SkillBar")
        {
            auto c = e.backgroundColor;
            if (c.a * opacity > 0.001f)
            {
                const float radius = e.borderRadius * (std::min)(scaleX, scaleY);
                if (radius > 0.0f)
                    DrawRoundedFill(m_Renderer, x, y, w, h, radius, c, opacity);
                else
                    m_Renderer->DrawFilledRectUI(x, y, w, h, c.r, c.g, c.b, c.a * opacity);
            }
        }

        const std::string type = e.type;
        if ((type == "SkillPageButton" || type == "SkillPageChanger") && ReadStyleInt(e, "skill-page", -1) == GetSkillActivePage(e) + 1)
        {
            m_Renderer->DrawFilledRectUI(x, y, w, h, 0.16f, 0.42f, 0.16f, 0.28f * opacity);
        }

        if (type == "HealthBar" || type == "ManaBar" || type == "ProgressBar")
        {
            const auto& fg = e.foregroundColor;
            const float inset = 3.0f * (std::min)(scaleX, scaleY);
            const float fill = (std::max)(0.0f, w - inset * 2.0f) * 0.75f;
            m_Renderer->DrawFilledRectUI(x + inset, y + inset, fill, (std::max)(1.0f, h - inset * 2.0f), fg.r, fg.g, fg.b, fg.a * opacity);
        }

        const auto& border = e.borderColor;
        if (border.a * opacity > 0.001f)
        {
            const float radius = e.borderRadius * (std::min)(scaleX, scaleY);
            if (radius > 0.0f)
                DrawRoundedBorder(m_Renderer, x, y, w, h, radius, border, opacity);
            else
                m_Renderer->DrawRectUI(x, y, w, h, border.r, border.g, border.b, border.a * opacity);
        }

        std::string text = e.text;
        if (e.id == "Skill_Page_Number_Label" || e.name == "Skill_Page_Number")
        {
            text = std::to_string(GetSkillActivePage(e) + 1);
        }
        else if (e.id == "Label_Coordinates" || e.name == "Label_Coordinates")
        {
            if (m_HasMinimapPlayerWorld)
            {
                std::ostringstream ss;
                ss << std::fixed << std::setprecision(1)
                    << "X: " << m_MinimapPlayerWorld.x
                    << "  Y: " << m_MinimapPlayerWorld.z;
                text = ss.str();
            }
        }
        else if (text.empty() && e.type == "SkillSlot")
        {
            const int slot = ReadStyleInt(e, "skill-slot", 1);
            text = slot == 10 ? "0" : std::to_string(std::clamp(slot, 1, 10));
        }
        else if (text.empty() && (e.type == "SkillPageButton" || e.type == "SkillPageChanger"))
        {
            const int page = ReadStyleInt(e, "skill-page", 1);
            text = std::to_string(std::clamp(page, 1, 8));
        }

        if (!text.empty() && e.type != "SkillBar")
        {
            const auto& tc = e.textColor;
            const float pad = e.padding * (std::min)(scaleX, scaleY);
            m_UI->DrawTextElement(ToWide(text), x + pad, y + pad * 0.75f, e.fontSize * (std::min)(scaleX, scaleY), tc.r, tc.g, tc.b, tc.a * opacity);
        }

        if (e.type == "SkillBar")
            DrawSkillTray(e, scaleX, scaleY);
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
            const float textFont = (std::max)(12.0f, (e.fontSize > 0.0f ? e.fontSize : 28.0f) * (std::min)(scaleX, scaleY) * 0.72f);
            const float textX = tx + tw * 0.5f - static_cast<float>(e.text.size()) * textFont * 0.24f;
            const float textY = ty + th * 0.5f - textFont * 0.55f;
            m_UI->DrawTextElement(ToWide(e.text), textX, textY, textFont, e.textColor.r, e.textColor.g, e.textColor.b, e.textColor.a * e.opacity);
        }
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
            const char* candidates[] = {
                "Maps/HomeTown/HomeTown Colormap only 1025.png",
                "Maps/JapaneseTest/colormap.png",
                "Maps/HomeTown/colormap.png"
            };
            for (const char* candidate : candidates)
            {
                bitmap = GetBitmap(candidate);
                if (bitmap) break;
            }
        }

        ID2D1RenderTarget* rt = m_Renderer->GetD2DRenderTarget();
        float markerX = cx;
        float markerY = cy;

        if (bitmap && rt)
        {
            const D2D1_SIZE_F bitmapSize = bitmap->GetSize();
            const float worldLeft = m_HasMinimapWorldBounds ? m_MinimapWorldLeft : ReadStyleFloat(e, "map-world-left", -300.0f);
            const float worldTop = m_HasMinimapWorldBounds ? m_MinimapWorldTop : ReadStyleFloat(e, "map-world-top", -300.0f);
            const float worldWidth = m_HasMinimapWorldBounds ? m_MinimapWorldWidth : (std::max)(1.0f, ReadStyleFloat(e, "map-world-width", 600.0f));
            const float worldHeight = m_HasMinimapWorldBounds ? m_MinimapWorldHeight : (std::max)(1.0f, ReadStyleFloat(e, "map-world-height", 600.0f));
            const float worldSpan = (std::max)(20.0f, ReadStyleFloat(e, "minimap-world-size", 160.0f));
            const float px = m_HasMinimapPlayerWorld ? m_MinimapPlayerWorld.x : worldLeft + worldWidth * 0.5f;
            const float pz = m_HasMinimapPlayerWorld ? m_MinimapPlayerWorld.z : worldTop + worldHeight * 0.5f;
            const float u = std::clamp((px - worldLeft) / worldWidth, 0.0f, 1.0f);
            const float v = std::clamp((pz - worldTop) / worldHeight, 0.0f, 1.0f);
            const float srcW = std::clamp(bitmapSize.width * worldSpan / worldWidth, 8.0f, bitmapSize.width);
            const float srcH = std::clamp(bitmapSize.height * worldSpan / worldHeight, 8.0f, bitmapSize.height);
            float srcL = u * bitmapSize.width - srcW * 0.5f;
            float srcT = v * bitmapSize.height - srcH * 0.5f;
            srcL = std::clamp(srcL, 0.0f, (std::max)(0.0f, bitmapSize.width - srcW));
            srcT = std::clamp(srcT, 0.0f, (std::max)(0.0f, bitmapSize.height - srcH));

            const float playerTexX = ((px - worldLeft) / worldWidth) * bitmapSize.width;
            const float playerTexY = ((pz - worldTop) / worldHeight) * bitmapSize.height;
            markerX = ix + ((playerTexX - srcL) / srcW) * iw;
            markerY = iy + ((playerTexY - srcT) / srcH) * ih;
            markerX = std::clamp(markerX, ix, ix + iw);
            markerY = std::clamp(markerY, iy, iy + ih);

            const D2D1_RECT_F dstRect = D2D1::RectF(ix, iy, ix + iw, iy + ih);
            const D2D1_RECT_F srcRect = D2D1::RectF(srcL, srcT, srcL + srcW, srcT + srcH);
            rt->DrawBitmap(
                bitmap,
                &dstRect,
                std::clamp(e.imageOpacity * opacity, 0.0f, 1.0f),
                D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
                &srcRect);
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

        const float marker = (std::max)(4.0f, size * 0.035f);
        m_Renderer->DrawFilledEllipseUI(markerX, markerY, marker, marker, 0.15f, 0.75f, 1.0f, 0.96f * opacity);
    }

    void GameUILayoutRuntime::HandleMouseClick()
    {
        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : 1920.0f;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : 1080.0f;
        const float scaleX = static_cast<float>(m_ViewportW) / canvasW;
        const float scaleY = static_cast<float>(m_ViewportH) / canvasH;

        std::vector<const GameUIElement*> order;
        for (const auto& element : m_Layout.elements)
            if (element.visible) order.push_back(&element);

        for (const auto& screen : m_Layout.screens)
        {
            if (!IsScreenVisible(screen.id)) continue;
            for (const auto& element : screen.elements)
                if (element.visible) order.push_back(&element);
        }

        std::sort(order.begin(), order.end(), [](const GameUIElement* a, const GameUIElement* b) {
            if (a->zIndex == b->zIndex) return a->id > b->id;
            return a->zIndex > b->zIndex;
        });

        for (const auto* element : order)
        {
            if (element->type == "SkillBar" && HandleSkillBarClick(*element, scaleX, scaleY))
                return;
            if (HandleElementClick(*element))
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

    bool GameUILayoutRuntime::HandleElementClick(const GameUIElement& element)
    {
        if (element.onClickAction.empty() || element.onClickAction == "None")
            return false;

        const float canvasW = m_Layout.canvas.width > 0.0f ? m_Layout.canvas.width : 1920.0f;
        const float canvasH = m_Layout.canvas.height > 0.0f ? m_Layout.canvas.height : 1080.0f;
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

        if (element.onClickAction == "ShowScreen")
            ShowScreen(element.targetScreen);
        else if (element.onClickAction == "HideScreen")
            HideScreen(element.targetScreen);
        else if (element.onClickAction == "ToggleScreen")
            ToggleScreen(element.targetScreen);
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
        else if (element.onClickAction == "UseSkill")
        {
            // Skill execution is owned by gameplay systems; layout only stores the binding.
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
        auto apply = [&](const GameUIElement& element) {
            if (element.type != "SkillBar") return;
            const int pageCount = ReadSkillPageCount(element);
            if (pageIndex >= 0 && pageIndex < pageCount)
                m_SkillActivePage[element.id] = pageIndex;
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

    ID2D1Bitmap* GameUILayoutRuntime::GetBitmap(const std::string& texture)
    {
        if (!m_Renderer || texture.empty()) return nullptr;

        std::wstring path = ResolveTexturePath(texture);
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

    int GameUILayoutRuntime::KeyToVirtualKey(const std::string& key) const
    {
        std::string k = key;
        std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

        if (k == "ESC" || k == "ESCAPE") return VK_ESCAPE;
        if (k == "SPACE") return VK_SPACE;
        if (k == "TAB") return VK_TAB;
        if (k == "ENTER" || k == "RETURN") return VK_RETURN;
        if (k.size() == 1 && ((k[0] >= 'A' && k[0] <= 'Z') || (k[0] >= '0' && k[0] <= '9'))) return k[0];
        if (k.size() >= 2 && k[0] == 'F')
        {
            int n = std::atoi(k.c_str() + 1);
            if (n >= 1 && n <= 12) return VK_F1 + n - 1;
        }
        return 0;
    }

    std::wstring GameUILayoutRuntime::ToWide(const std::string& value) const
    {
        return std::wstring(value.begin(), value.end());
    }
}
