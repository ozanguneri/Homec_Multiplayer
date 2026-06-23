#include "Homec/Engine/CharacterSelectScreen.h"
#include "Homec/Engine/CharSelectScene.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/HttpClient.h"
#include "Homec/Engine/Input.h"
#include "Homec/Engine/Scene.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/CameraComponent.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Model.h"

#include <nlohmann/json.hpp>
#include <cmath>
#include <filesystem>

using namespace Homec::Engine;
using namespace Homec::Renderer;
using namespace DirectX;
using json = nlohmann::json;

// ==================== Lifecycle ====================

CharacterSelectScreen::~CharacterSelectScreen()
{
    Shutdown();
}

bool CharacterSelectScreen::Initialize(DX11Renderer* renderer, UISystem* ui,
                                       int viewportW, int viewportH,
                                       int serverId, int channelId,
                                       const std::string& jwtToken,
                                       const std::string& apiBaseUrl)
{
    m_Renderer   = renderer;
    m_UI         = ui;
    m_ViewportW  = viewportW;
    m_ViewportH  = viewportH;
    m_ServerId   = serverId;
    m_ChannelId  = channelId;
    m_JwtToken   = jwtToken;
    m_ApiBaseUrl = apiBaseUrl;
    m_Action     = CharSelectAction::None;
    m_Timer      = 0.0f;
    m_FocusedSlot = -1;
    m_LoadPhase  = 1;
    m_LoadProgress = 0.0f;
    m_PanelFadeAlpha = 0.0f;

    m_Loaded = true;
    return true;
}

void CharacterSelectScreen::InitButtons()
{
    if (!m_Renderer || m_ButtonsReady) return;

    std::filesystem::path base =
        std::filesystem::path(m_Renderer->GetAssetsPath()) / L"UI" / L"Buttons";
    std::wstring normalPath  = (base / L"btn_green_normal.png").wstring();
    std::wstring hoverPath   = (base / L"btn_green_hover.png").wstring();
    std::wstring pressedPath = (base / L"btn_green_pressed.png").wstring();

    // Character slot buttons (bottom bar)
    for (int i = 0; i < MAX_CHARACTERS_PER_SERVER; i++)
    {
        m_CharButtons[i].Initialize(m_Renderer, normalPath, hoverPath, pressedPath);
        m_CharButtons[i].SetFontSize(11.0f);
        m_CharButtons[i].SetLabelColor(0.95f, 0.90f, 0.75f);
    }

    // New character button
    m_NewCharButton.Initialize(m_Renderer, normalPath, hoverPath, pressedPath);
    m_NewCharButton.SetLabel(L"+ Yeni Karakter");
    m_NewCharButton.SetFontSize(11.0f);
    m_NewCharButton.SetLabelColor(0.95f, 0.90f, 0.75f);

    // Focused mode: play / back buttons
    m_PlayButton.Initialize(m_Renderer, normalPath, hoverPath, pressedPath);
    m_PlayButton.SetLabel(L"Oyuna Gir");
    m_PlayButton.SetFontSize(13.0f);
    m_PlayButton.SetLabelColor(0.95f, 0.95f, 0.85f);

    m_BackButton.Initialize(m_Renderer, normalPath, hoverPath, pressedPath);
    m_BackButton.SetLabel(L"Geri Don");
    m_BackButton.SetFontSize(13.0f);
    m_BackButton.SetLabelColor(0.95f, 0.95f, 0.85f);

    m_ButtonsReady = true;
}

void CharacterSelectScreen::Shutdown()
{
    if (m_CharSelectScene)
    {
        m_CharSelectScene->Shutdown();
        delete m_CharSelectScene;
        m_CharSelectScene = nullptr;
    }

    m_FocusedSlot   = -1;
    m_SelectedIndex = -1;
    m_Loaded = false;
    m_LoadPhase = 0;
    m_LoadProgress = 0.0f;
    m_PanelFadeAlpha = 0.0f;
}

// ==================== Data ====================

void CharacterSelectScreen::FetchCharacters()
{
    m_Characters.clear();

    HttpClient http;
    http.SetBaseUrl(m_ApiBaseUrl);

    std::string url = "/api/character/list?serverId=" + std::to_string(m_ServerId);
    auto response = http.Get(url, m_JwtToken);
    if (!response.Success || response.StatusCode != 200)
    {
        OutputDebugStringA("[CharacterSelect] Karakter listesi alinamadi.\n");
        return;
    }

    try
    {
        auto j = json::parse(response.Body);
        if (j.contains("characters") && j["characters"].is_array())
        {
            for (auto& c : j["characters"])
            {
                CharacterInfo info;
                info.characterId = c.value("id", 0);
                info.level       = c.value("level", 1);
                info.mapId       = c.value("mapId", "starter_zone");
                info.charClass   = CharacterClass::Warrior;  // DB'de class yok, default

                std::string nameUtf8 = c.value("name", "");
                info.name = std::wstring(nameUtf8.begin(), nameUtf8.end());

                m_Characters.push_back(info);
            }
        }
    }
    catch (...)
    {
        OutputDebugStringA("[CharacterSelect] JSON parse hatasi.\n");
    }

    OutputDebugStringA(("[CharacterSelect] " + std::to_string(m_Characters.size()) + " karakter yuklendi.\n").c_str());
}

void CharacterSelectScreen::AddCharacter(const CharacterInfo& info)
{
    if ((int)m_Characters.size() >= MAX_CHARACTERS_PER_SERVER)
        return;

    m_Characters.push_back(info);
    m_SelectedIndex = (int)m_Characters.size() - 1;

    // CharSelectScene'deki slot karakterlerini guncelle
    if (m_CharSelectScene)
        m_CharSelectScene->SetCharacters(m_Characters);
}

// ==================== Update ====================

void CharacterSelectScreen::Update(float deltaTime)
{
    m_Timer += deltaTime;

    // Reset action every frame
    m_Action = CharSelectAction::None;

    // === Loading phases (non-blocking progressive load) ===
    if (m_LoadPhase == 1)
    {
        // Buffer frame — loading screen becomes visible
        m_LoadProgress = 0.1f;
        m_LoadPhase = 2;
        return;
    }
    if (m_LoadPhase == 2)
    {
        // Fetch characters from API
        m_LoadProgress = 0.3f;
        FetchCharacters();
        m_LoadPhase = 3;
        return;
    }
    if (m_LoadPhase == 3)
    {
        // Buffer frame — ensures loading screen renders before heavy scene init
        m_LoadProgress = 0.5f;
        m_LoadPhase = 4;
        return;
    }
    if (m_LoadPhase == 4)
    {
        // Initialize 3D scene (heavy operation)
        m_LoadProgress = 0.8f;
        m_CharSelectScene = new CharSelectScene();
        if (!m_CharSelectScene->Initialize(m_Renderer, m_ViewportW, m_ViewportH, "CharSelect"))
        {
            OutputDebugStringA("[CharacterSelect] CharSelectScene basarisiz!\n");
            delete m_CharSelectScene;
            m_CharSelectScene = nullptr;
        }
        m_LoadPhase = 5;
        return;
    }
    if (m_LoadPhase == 5)
    {
        // Set characters, init buttons, and finalize
        m_LoadProgress = 1.0f;
        InitButtons();
        if (m_CharSelectScene)
        {
            m_CharSelectScene->SetCharacters(m_Characters);
            if (m_CharSelectScene->GetCameraSpotCount() > 0)
                m_CharSelectScene->FocusOnCameraSpot(0);
        }
        if (!m_Characters.empty())
            m_SelectedIndex = 0;
        m_LoadPhase = 6;
        return;
    }

    // === Normal update (ready state) ===

    // Panel fade-in animation
    m_PanelFadeAlpha += deltaTime * 2.0f;
    if (m_PanelFadeAlpha > 1.0f) m_PanelFadeAlpha = 1.0f;

    // CharSelect scene update
    if (m_CharSelectScene)
        m_CharSelectScene->Update(deltaTime);

    // Hover detection: continuous ray cast every frame
    if (m_CharSelectScene && m_FocusedSlot < 0)
    {
        Input::UpdateMouseDelta(Input::OwnerWindow);
        m_CharSelectScene->UpdateHover(Input::MouseScreenX, Input::MouseScreenY, deltaTime);
    }
    else if (m_CharSelectScene)
    {
        // Clear hover when focused on a slot
        m_CharSelectScene->UpdateHover(-1, -1, deltaTime);
    }

    // ESC: exit focused mode, return camera to overview
    if (Input::EscJustPressed && m_FocusedSlot >= 0)
    {
        if (m_CharSelectScene) m_CharSelectScene->ResetCamera();
        m_FocusedSlot = -1;
    }

    // Input handling
    Input::UpdateMouseDelta(Input::OwnerWindow);
    float mx = (float)Input::MouseScreenX;
    float my = (float)Input::MouseScreenY;
    bool lDown = Input::IsKeyDown(VK_LBUTTON);

    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;

    if (m_FocusedSlot >= 0)
    {
        // ===== Focused mode: play & back buttons =====
        float btnW = 160.0f;
        float btnH = 88.0f;
        float btnY = H - 70.0f;
        float gap  = 20.0f;
        float totalW = btnW * 2 + gap;
        float startX = (W - totalW) * 0.5f;

        m_PlayButton.SetPosition(startX, btnY);
        m_PlayButton.SetSize(btnW, btnH);
        m_PlayButton.SetVisible(m_SelectedIndex >= 0);
        m_PlayButton.Update(mx, my, lDown);

        m_BackButton.SetPosition(startX + btnW + gap, btnY);
        m_BackButton.SetSize(btnW, btnH);
        m_BackButton.SetVisible(true);
        m_BackButton.Update(mx, my, lDown);

        if (m_PlayButton.WasClicked() && m_SelectedIndex >= 0)
        {
            m_Action = CharSelectAction::StartGame;
            return;
        }
        if (m_BackButton.WasClicked())
        {
            if (m_CharSelectScene) m_CharSelectScene->ResetCamera();
            m_FocusedSlot = -1;
            return;
        }
    }
    else
    {
        // ===== Non-focused mode =====

        // 3D hit test (click on characters in 3D world)
        if (Input::MouseLButtonJustPressed && m_CharSelectScene)
        {
            int hitSlot = m_CharSelectScene->HitTestSlot((int)mx, (int)my);
            if (hitSlot >= 0 && hitSlot < (int)m_Characters.size())
            {
                m_SelectedIndex = hitSlot;
                m_CharSelectScene->FocusOnSlot(hitSlot);
                m_FocusedSlot = hitSlot;
                return;
            }
        }

        // Bottom bar: character buttons + new character button
        float btnW = 180.0f;
        float btnH = 124.0f;
        float gap  = 14.0f;
        int charCount = (int)m_Characters.size();
        bool canCreate = (charCount < MAX_CHARACTERS_PER_SERVER);
        int totalBtns = charCount + (canCreate ? 1 : 0);
        float totalW = totalBtns * btnW + (totalBtns > 1 ? (totalBtns - 1) * gap : 0.0f);
        float startX = (W - totalW) * 0.5f;
        float btnY = H - 115.0f;

        for (int i = 0; i < MAX_CHARACTERS_PER_SERVER; i++)
        {
            if (i < charCount)
            {
                m_CharButtons[i].SetPosition(startX + i * (btnW + gap), btnY);
                m_CharButtons[i].SetSize(btnW, btnH);
                m_CharButtons[i].SetLabel(m_Characters[i].name);
                m_CharButtons[i].SetVisible(true);
                m_CharButtons[i].Update(mx, my, lDown);

                if (m_CharButtons[i].WasClicked())
                {
                    m_SelectedIndex = i;
                    if (m_CharSelectScene)
                    {
                        m_CharSelectScene->FocusOnSlot(i);
                        m_FocusedSlot = i;
                    }
                }
            }
            else
            {
                m_CharButtons[i].SetVisible(false);
            }
        }

        if (canCreate)
        {
            m_NewCharButton.SetPosition(startX + charCount * (btnW + gap), btnY);
            m_NewCharButton.SetSize(btnW, btnH);
            m_NewCharButton.SetVisible(true);
            m_NewCharButton.Update(mx, my, lDown);

            if (m_NewCharButton.WasClicked())
            {
                m_Action = CharSelectAction::CreateNew;
                return;
            }
        }
        else
        {
            m_NewCharButton.SetVisible(false);
        }
    }
}

void CharacterSelectScreen::OnChar(wchar_t) {}
void CharacterSelectScreen::OnBackspace() {}

// ==================== Draw ====================

void CharacterSelectScreen::Draw()
{
    if (!m_Renderer || !m_UI) return;

    m_Renderer->BeginFrame(0.02f, 0.02f, 0.05f);

    // Loading overlay (phases 1-5)
    if (m_LoadPhase < 6)
    {
        m_UI->Begin();
        DrawLoadingOverlay();
        m_UI->End();
        m_Renderer->EndFrame();
        return;
    }

    // CharSelect terrain + character slots
    if (m_CharSelectScene)
    {
        m_Renderer->PrepareScene();
        m_CharSelectScene->Draw();
    }

    // UI overlay
    m_UI->Begin();

    // Styled title
    DrawTitle();

#ifdef _DEBUG
    if (m_CharSelectScene)
    {
        std::wstring dbgText = L"[DEBUG] Map: " + std::wstring(m_MapName.begin(), m_MapName.end());
        m_UI->DrawTextElement(dbgText, 10.0f, (float)m_ViewportH - 24.0f,
                              12.0f, 0.5f, 0.5f, 0.5f);
    }
#endif

    if (m_FocusedSlot >= 0)
    {
        DrawFocusedUI();
    }
    else
    {
        DrawBottomBar();
    }

    // Admin panel overlay
    if (m_CharSelectScene && m_CharSelectScene->IsAdminMode())
        m_CharSelectScene->DrawAdminUI(m_Renderer, m_UI);

    m_UI->End();
    m_Renderer->EndFrame();
}

void CharacterSelectScreen::DrawBottomBar()
{
    if (!m_ButtonsReady) return;

    // Draw character slot buttons and new character button (positioned by Update)
    for (int i = 0; i < MAX_CHARACTERS_PER_SERVER; i++)
        m_CharButtons[i].Draw(m_Renderer, m_UI);

    m_NewCharButton.Draw(m_Renderer, m_UI);
}

void CharacterSelectScreen::DrawCharacterInfo()
{
    if (m_SelectedIndex < 0 || m_SelectedIndex >= (int)m_Characters.size())
        return;

    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;

    const auto& c = m_Characters[m_SelectedIndex];

    // Bottom center character info panel
    float infoW = 230.0f;
    float infoH = 90.0f;
    float infoX = (W - infoW) * 0.5f;
    float infoY = H - 130.0f;

    m_Renderer->DrawFilledRectUI(infoX, infoY, infoW, infoH, 0.0f, 0.0f, 0.0f, 0.6f);
    m_Renderer->DrawRectUI(infoX, infoY, infoW, infoH, 0.5f, 0.4f, 0.1f, 0.5f);

    m_UI->DrawTextElement(c.name, infoX + 8.0f, infoY + 7.0f,
                          13.0f, 0.95f, 0.85f, 0.5f);

    std::wstring classText = std::wstring(L"Sinif: ") + CharacterClassName(c.charClass);
    m_UI->DrawTextElement(classText, infoX + 8.0f, infoY + 26.0f,
                          9.0f, 0.7f, 0.7f, 0.7f);

    std::wstring levelText = L"Seviye: " + std::to_wstring(c.level);
    m_UI->DrawTextElement(levelText, infoX + 8.0f, infoY + 42.0f,
                          9.0f, 0.7f, 0.7f, 0.7f);
}

void CharacterSelectScreen::DrawFocusedUI()
{
    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;

    // Character info panel
    DrawCharacterInfo();

    // Draw textured play/back buttons (positioned by Update)
    if (m_ButtonsReady)
    {
        m_PlayButton.Draw(m_Renderer, m_UI);
        m_BackButton.Draw(m_Renderer, m_UI);
    }

    // ESC hint
    m_UI->DrawTextElement(L"[ESC] Geri", W * 0.5f - 22.0f, H - 16.0f,
                          9.0f, 0.5f, 0.5f, 0.5f);
}

// ==================== Loading Overlay ====================

void CharacterSelectScreen::DrawLoadingOverlay()
{
    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;

    // Fullscreen dark background
    m_Renderer->DrawFilledRectUI(0.0f, 0.0f, W, H, 0.02f, 0.03f, 0.07f, 1.0f);

    // Subtle vignette
    float vigW = W * 0.28f;
    m_Renderer->DrawFilledRectUI(0.0f, 0.0f, vigW, H, 0.0f, 0.0f, 0.0f, 0.25f);
    m_Renderer->DrawFilledRectUI(W - vigW, 0.0f, vigW, H, 0.0f, 0.0f, 0.0f, 0.25f);

    float cx = W * 0.5f;
    float cy = H * 0.42f;

    // Title shadow
    m_UI->DrawTextElement(L"Character Selection",
        cx - 95.0f + 1.5f, cy - 42.0f + 1.5f, 24.0f, 0.0f, 0.0f, 0.0f, 0.5f);

    // Title
    m_UI->DrawTextElement(L"Character Selection",
        cx - 95.0f, cy - 42.0f, 24.0f, 0.95f, 0.78f, 0.18f, 1.0f);

    // Decorative line
    float lineY = cy - 14.0f;
    m_Renderer->DrawLineUI(cx - 63.0f, lineY, cx + 63.0f, lineY,
                           0.6f, 0.45f, 0.08f, 0.6f, 1.5f);

    // Spinner (rotating dots)
    float spinR = 13.0f;
    float spinCY = cy + 14.0f;
    for (int i = 0; i < 8; i++)
    {
        float angle = m_Timer * 3.5f + i * (6.28318f / 8.0f);
        float dx = cx + cosf(angle) * spinR;
        float dy = spinCY + sinf(angle) * spinR;
        float alpha = 0.2f + 0.8f * ((float)(7 - i) / 7.0f);
        float sz = 2.5f + 2.0f * ((float)(7 - i) / 7.0f);
        m_Renderer->DrawFilledRectUI(dx - sz * 0.5f, dy - sz * 0.5f, sz, sz,
                                     0.95f, 0.78f, 0.18f, alpha);
    }

    // Status text with animated dots
    int dotCount = (int)(m_Timer * 2.5f) % 4;
    std::wstring dots(dotCount, L'.');
    std::wstring statusText;
    if (m_LoadPhase <= 2)      statusText = L"Loading Characters" + dots;
    else if (m_LoadPhase <= 4) statusText = L"Preparing World" + dots;
    else                       statusText = L"Almost Ready" + dots;

    m_UI->DrawTextElement(statusText, cx - 52.0f, spinCY + 28.0f,
                          11.0f, 0.65f, 0.68f, 0.78f, 0.9f);

    // Slim progress bar
    float barW = W * 0.18f;
    float barH = 3.0f;
    float barX = (W - barW) * 0.5f;
    float barY = spinCY + 50.0f;

    m_Renderer->DrawFilledRectUI(barX, barY, barW, barH, 0.06f, 0.06f, 0.1f, 0.7f);
    float fillW = barW * m_LoadProgress;
    if (fillW > 1.0f)
        m_Renderer->DrawFilledRectUI(barX, barY, fillW, barH, 0.82f, 0.62f, 0.1f, 0.9f);
    m_Renderer->DrawRectUI(barX, barY, barW, barH, 0.45f, 0.35f, 0.08f, 0.5f);

    // Footer
    m_UI->DrawTextElement(L"Homec Engine",
        cx - 32.0f, H - 22.0f, 8.0f, 0.35f, 0.35f, 0.4f, 0.6f);
}

// ==================== Title ====================

void CharacterSelectScreen::DrawTitle()
{
    float W = (float)m_ViewportW;
    float alpha = m_PanelFadeAlpha;

    // Shadow
    m_UI->DrawTextElement(L"Character Selection",
        W * 0.5f - 68.0f + 1.0f, 13.0f, 16.0f,
        0.0f, 0.0f, 0.0f, 0.35f * alpha);

    // Main title — soft gold
    m_UI->DrawTextElement(L"Character Selection",
        W * 0.5f - 68.0f, 12.0f, 16.0f,
        0.90f, 0.75f, 0.25f, alpha);

    // Subtitle
    m_UI->DrawTextElement(L"Select your hero",
        W * 0.5f - 34.0f, 32.0f, 8.0f,
        0.6f, 0.6f, 0.7f, 0.6f * alpha);

    // Decorative underline
    float lineY = 44.0f;
    float lineCenter = W * 0.5f;
    float lineHalf = 52.0f;
    m_Renderer->DrawLineUI(lineCenter - lineHalf, lineY, lineCenter + lineHalf, lineY,
                           0.6f, 0.45f, 0.08f, 0.35f * alpha, 1.0f);

    // Diamond accent at center
    float dSz = 2.5f;
    m_Renderer->DrawLineUI(lineCenter,        lineY - dSz, lineCenter + dSz, lineY,
                           0.85f, 0.65f, 0.12f, 0.6f * alpha, 1.0f);
    m_Renderer->DrawLineUI(lineCenter + dSz, lineY,        lineCenter,        lineY + dSz,
                           0.85f, 0.65f, 0.12f, 0.6f * alpha, 1.0f);
    m_Renderer->DrawLineUI(lineCenter,        lineY + dSz, lineCenter - dSz, lineY,
                           0.85f, 0.65f, 0.12f, 0.6f * alpha, 1.0f);
    m_Renderer->DrawLineUI(lineCenter - dSz, lineY,        lineCenter,        lineY - dSz,
                           0.85f, 0.65f, 0.12f, 0.6f * alpha, 1.0f);
}
