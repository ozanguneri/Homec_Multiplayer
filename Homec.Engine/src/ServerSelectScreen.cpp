#include "Homec/Engine/ServerSelectScreen.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/HttpClient.h"
#include "Homec/Engine/Input.h"
#include "Homec/Renderer/DX11Renderer.h"

#include <nlohmann/json.hpp>
#include <cmath>

using namespace Homec::Engine;
using json = nlohmann::json;

namespace
{
    bool IsJoinable(int status, int currentPlayers, int maxPlayers)
    {
        return status != 0 && (maxPlayers <= 0 || currentPlayers < maxPlayers);
    }
}

// ==================== Initialize ====================

bool ServerSelectScreen::Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
    int viewportW, int viewportH,
    const std::string& jwtToken,
    const std::string& apiBaseUrl)
{
    m_Renderer   = renderer;
    m_UI         = ui;
    m_ViewportW  = viewportW;
    m_ViewportH  = viewportH;
    m_JwtToken   = jwtToken;
    m_ApiBaseUrl = apiBaseUrl;
    m_Timer      = 0.0f;
    m_Phase      = SelectPhase::FetchingServers;
    m_StatusMsg  = L"Sunucular yukleniyor...";

    FetchServers();
    return true;
}

// ==================== Fetch ====================

void ServerSelectScreen::FetchServers()
{
    m_Servers.clear();

    HttpClient http;
    http.SetBaseUrl(m_ApiBaseUrl);

    auto response = http.Get("/api/servers", m_JwtToken);
    if (!response.Success || response.StatusCode != 200)
    {
        m_StatusMsg = L"Sunucu listesi alinamadi!";
        m_Phase = SelectPhase::Error;
        OutputDebugStringA(("[ServerSelectScreen] FetchServers hata: " + response.Body + "\n").c_str());
        return;
    }

    try
    {
        auto j = json::parse(response.Body);
        if (!j.value("success", false))
        {
            m_StatusMsg = L"Sunucu listesi alinamadi!";
            m_Phase = SelectPhase::Error;
            return;
        }

        for (auto& s : j["servers"])
        {
            ServerEntry e;
            e.id             = s.value("id",             0);
            e.status         = s.value("status",         0);
            e.maxPlayers     = s.value("maxPlayers",     0);
            e.currentPlayers = s.value("currentPlayers", 0);

            std::string name = s.value("name", "");
            e.name = std::wstring(name.begin(), name.end());

            m_Servers.push_back(e);
        }
    }
    catch (...)
    {
        m_StatusMsg = L"Sunucu listesi parse hatasi!";
        m_Phase = SelectPhase::Error;
        return;
    }

    m_Phase = SelectPhase::ShowServers;
    m_StatusMsg.clear();
    OutputDebugStringA(("[ServerSelectScreen] " + std::to_string(m_Servers.size()) + " sunucu yuklendi.\n").c_str());
}

void ServerSelectScreen::FetchChannels(int serverId)
{
    m_Channels.clear();
    m_SelectedServerId = serverId;
    m_Phase = SelectPhase::FetchingChannels;

    HttpClient http;
    http.SetBaseUrl(m_ApiBaseUrl);

    auto response = http.Get("/api/servers/" + std::to_string(serverId) + "/channels", m_JwtToken);
    if (!response.Success || response.StatusCode != 200)
    {
        m_StatusMsg = L"Kanal listesi alinamadi!";
        m_Phase = SelectPhase::Error;
        return;
    }

    try
    {
        auto j = json::parse(response.Body);
        if (!j.value("success", false))
        {
            m_StatusMsg = L"Kanal listesi alinamadi!";
            m_Phase = SelectPhase::Error;
            return;
        }

        for (auto& c : j["channels"])
        {
            ChannelEntry e;
            e.id             = c.value("id",             0);
            e.serverId       = c.value("serverId",       0);
            e.channelNo      = c.value("channelNo",      0);
            e.maxPlayers     = c.value("maxPlayers",     0);
            e.currentPlayers = c.value("currentPlayers", 0);
            e.status         = c.value("status",         1);
            e.ipAddress      = c.value("ipAddress",      "127.0.0.1");
            e.port           = c.value("port",           7777);

            std::string name = c.value("name", "");
            e.name = std::wstring(name.begin(), name.end());

            m_Channels.push_back(e);
        }
    }
    catch (...)
    {
        m_StatusMsg = L"Kanal listesi parse hatasi!";
        m_Phase = SelectPhase::Error;
        return;
    }

    m_Phase = SelectPhase::ShowChannels;
    m_StatusMsg.clear();
    OutputDebugStringA(("[ServerSelectScreen] " + std::to_string(m_Channels.size()) + " kanal yuklendi.\n").c_str());
}

// ==================== Update ====================

void ServerSelectScreen::Update(float deltaTime)
{
    m_Timer += deltaTime;

    if (m_Phase != SelectPhase::ShowServers && m_Phase != SelectPhase::ShowChannels)
        return;

    Input::UpdateMouseDelta(Input::OwnerWindow);
    int mx = (int)Input::MouseScreenX;
    int my = (int)Input::MouseScreenY;

    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;

    float panelW  = 700.0f;
    float panelX  = (W - panelW) * 0.5f;
    float panelY  = (H - 500.0f) * 0.5f - 30.0f;
    float rowH    = 54.0f;
    float rowX    = panelX + 20.0f;
    float rowW    = panelW - 40.0f;
    float listY   = panelY + 90.0f;

    if (m_Phase == SelectPhase::ShowServers)
    {
        if (Input::MouseLButtonJustPressed)
        {
            for (int i = 0; i < (int)m_Servers.size(); i++)
            {
                float ry = listY + i * (rowH + 8.0f);
                if (mx >= (int)rowX && mx < (int)(rowX + rowW) &&
                    my >= (int)ry   && my < (int)(ry + rowH))
                {
                    if (IsJoinable(m_Servers[i].status,
                                   m_Servers[i].currentPlayers,
                                   m_Servers[i].maxPlayers))
                    {
                        m_SelectedServerName = m_Servers[i].name;
                        FetchChannels(m_Servers[i].id);
                    }
                    break;
                }
            }
        }
    }
    else if (m_Phase == SelectPhase::ShowChannels)
    {
        if (Input::MouseLButtonJustPressed)
        {
            // Geri butonu
            float backX = panelX + 20.0f;
            float backY = panelY + 15.0f;
            if (mx >= (int)backX && mx < (int)(backX + 100.0f) &&
                my >= (int)backY  && my < (int)(backY + 30.0f))
            {
                m_Phase = SelectPhase::ShowServers;
                m_Channels.clear();
                return;
            }

            for (int i = 0; i < (int)m_Channels.size(); i++)
            {
                float ry = listY + i * (rowH + 8.0f);
                if (mx >= (int)rowX && mx < (int)(rowX + rowW) &&
                    my >= (int)ry   && my < (int)(ry + rowH))
                {
                    if (IsJoinable(m_Channels[i].status,
                                   m_Channels[i].currentPlayers,
                                   m_Channels[i].maxPlayers))
                    {
                        m_SelectedIp          = m_Channels[i].ipAddress;
                        m_SelectedPort        = (uint16_t)m_Channels[i].port;
                        m_SelectedChannelName = m_Channels[i].name;
                        m_SelectedChannelId   = m_Channels[i].id;
                        m_Phase = SelectPhase::Done;
                    }
                    break;
                }
            }
        }
    }
}

// ==================== Draw ====================

void ServerSelectScreen::Draw()
{
    if (!m_Renderer || !m_UI) return;

    m_Renderer->BeginFrame(0.02f, 0.02f, 0.05f);
    m_UI->Begin();

    DrawBackground();

    switch (m_Phase)
    {
    case SelectPhase::ShowServers:
        DrawServerList();
        break;

    case SelectPhase::ShowChannels:
        DrawChannelList();
        break;

    case SelectPhase::FetchingServers:
    case SelectPhase::FetchingChannels:
    {
        float W = (float)m_ViewportW;
        float H = (float)m_ViewportH;
        m_UI->DrawTextElement(L"Yukleniyor...",
            W * 0.5f - 60.0f, H * 0.5f, 22.0f, 0.8f, 0.8f, 0.8f);
        break;
    }

    case SelectPhase::Error:
    {
        float W = (float)m_ViewportW;
        float H = (float)m_ViewportH;
        m_UI->DrawTextElement(m_StatusMsg,
            W * 0.5f - 200.0f, H * 0.5f, 22.0f, 1.0f, 0.3f, 0.3f);
        break;
    }

    default: break;
    }

    m_UI->End();
    m_Renderer->EndFrame();
}

void ServerSelectScreen::DrawBackground()
{
    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;

    m_Renderer->DrawFilledRectUI(0.0f, 0.0f, W, H, 0.03f, 0.03f, 0.08f, 1.0f);

    for (int i = 0; i < 8; i++)
    {
        float px = W * (0.1f + 0.1f * i) + 30.0f * sinf(m_Timer * 0.3f + i * 1.2f);
        float py = H * 0.3f + 80.0f * cosf(m_Timer * 0.2f + i * 0.9f);
        float alpha = 0.15f + 0.1f * sinf(m_Timer * 0.5f + (float)i);
        m_Renderer->DrawFilledRectUI(px, py, 3.0f, 3.0f, 0.8f, 0.7f, 0.3f, alpha);
    }
}

void ServerSelectScreen::DrawServerList()
{
    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;

    float panelW = 700.0f;
    float panelH = 500.0f;
    float panelX = (W - panelW) * 0.5f;
    float panelY = (H - panelH) * 0.5f - 30.0f;

    m_Renderer->DrawFilledRectUI(panelX, panelY, panelW, panelH, 0.04f, 0.04f, 0.08f, 0.90f);
    m_Renderer->DrawRectUI(panelX, panelY, panelW, panelH, 0.6f, 0.45f, 0.1f, 0.8f);

    m_UI->DrawTextElement(L"SUNUCU SECIMI",
        panelX + panelW * 0.5f - 105.0f, panelY + 18.0f,
        28.0f, 0.95f, 0.78f, 0.18f);

    float lineY = panelY + 58.0f;
    m_Renderer->DrawLineUI(panelX + 30.0f, lineY, panelX + panelW - 30.0f, lineY,
        0.6f, 0.45f, 0.1f, 0.6f, 1.5f);

    float headerY = panelY + 68.0f;
    m_UI->DrawTextElement(L"Sunucu Adi",  panelX + 30.0f,  headerY, 14.0f, 0.6f, 0.6f, 0.6f);
    m_UI->DrawTextElement(L"Oyuncular",   panelX + 460.0f, headerY, 14.0f, 0.6f, 0.6f, 0.6f);
    m_UI->DrawTextElement(L"Durum",       panelX + 590.0f, headerY, 14.0f, 0.6f, 0.6f, 0.6f);

    Input::UpdateMouseDelta(Input::OwnerWindow);
    int mx = (int)Input::MouseScreenX;
    int my = (int)Input::MouseScreenY;

    float rowH  = 54.0f;
    float rowX  = panelX + 20.0f;
    float rowW  = panelW - 40.0f;
    float listY = panelY + 90.0f;

    for (int i = 0; i < (int)m_Servers.size(); i++)
    {
        const auto& s  = m_Servers[i];
        float        ry = listY + i * (rowH + 8.0f);
        bool hovered = (mx >= (int)rowX && mx < (int)(rowX + rowW) &&
                        my >= (int)ry   && my < (int)(ry + rowH));
        bool full = (s.maxPlayers > 0 && s.currentPlayers >= s.maxPlayers);
        bool offline = (s.status == 0 || full);

        float bgR = offline ? 0.06f : (hovered ? 0.15f : 0.08f);
        float bgG = offline ? 0.04f : (hovered ? 0.12f : 0.06f);
        float bgB = offline ? 0.04f : (hovered ? 0.08f : 0.04f);

        m_Renderer->DrawFilledRectUI(rowX, ry, rowW, rowH, bgR, bgG, bgB, 0.85f);
        m_Renderer->DrawRectUI(rowX, ry, rowW, rowH,
            offline ? 0.3f : (hovered ? 0.7f : 0.4f),
            offline ? 0.2f : (hovered ? 0.55f : 0.3f),
            offline ? 0.2f : (hovered ? 0.1f : 0.05f), 0.7f);

        float textAlpha = offline ? 0.4f : 1.0f;
        float textY = ry + 16.0f;

        m_UI->DrawTextElement(s.name, rowX + 14.0f, textY, 20.0f, 0.92f, 0.85f, 0.6f, textAlpha);

        std::wstring players = std::to_wstring(s.currentPlayers) + L"/" + std::to_wstring(s.maxPlayers);
        m_UI->DrawTextElement(players, rowX + 445.0f, textY, 18.0f, 0.7f, 0.85f, 0.7f, textAlpha);

        std::wstring statusText;
        float sr = 0.3f, sg = 0.9f, sb = 0.3f;
        if      (s.status == 0) { statusText = L"Cevrimdisi"; sr = 0.9f; sg = 0.3f; sb = 0.3f; }
        else if (full)          { statusText = L"Dolu";       sr = 0.9f; sg = 0.55f; sb = 0.2f; }
        else if (s.status == 1) { statusText = L"Cevrimici";  sr = 0.3f; sg = 0.9f; sb = 0.3f; }
        else                    { statusText = L"Bakim";      sr = 0.9f; sg = 0.7f; sb = 0.2f; }

        m_UI->DrawTextElement(statusText, rowX + 572.0f, textY, 18.0f, sr, sg, sb, textAlpha);
    }

    if (m_Servers.empty())
    {
        m_UI->DrawTextElement(L"Aktif sunucu bulunamadi.",
            panelX + panelW * 0.5f - 120.0f, listY + 20.0f, 18.0f, 0.6f, 0.6f, 0.6f);
    }
}

void ServerSelectScreen::DrawChannelList()
{
    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;

    float panelW = 700.0f;
    float panelH = 500.0f;
    float panelX = (W - panelW) * 0.5f;
    float panelY = (H - panelH) * 0.5f - 30.0f;

    m_Renderer->DrawFilledRectUI(panelX, panelY, panelW, panelH, 0.04f, 0.04f, 0.08f, 0.90f);
    m_Renderer->DrawRectUI(panelX, panelY, panelW, panelH, 0.6f, 0.45f, 0.1f, 0.8f);

    Input::UpdateMouseDelta(Input::OwnerWindow);
    int mx = (int)Input::MouseScreenX;
    int my = (int)Input::MouseScreenY;

    // Geri butonu
    float backX = panelX + 20.0f;
    float backY = panelY + 15.0f;
    bool backHovered = (mx >= (int)backX && mx < (int)(backX + 100.0f) &&
                        my >= (int)backY  && my < (int)(backY + 30.0f));

    m_Renderer->DrawFilledRectUI(backX, backY, 100.0f, 30.0f,
        backHovered ? 0.2f : 0.08f,
        backHovered ? 0.15f : 0.06f,
        backHovered ? 0.08f : 0.04f, 0.9f);
    m_Renderer->DrawRectUI(backX, backY, 100.0f, 30.0f, 0.5f, 0.38f, 0.1f, 0.8f);
    m_UI->DrawTextElement(L"< Geri", backX + 16.0f, backY + 7.0f, 16.0f, 0.9f, 0.75f, 0.4f);

    m_UI->DrawTextElement(L"KANAL SECIMI",
        panelX + panelW * 0.5f - 90.0f, panelY + 18.0f,
        28.0f, 0.95f, 0.78f, 0.18f);

    float lineY = panelY + 58.0f;
    m_Renderer->DrawLineUI(panelX + 30.0f, lineY, panelX + panelW - 30.0f, lineY,
        0.6f, 0.45f, 0.1f, 0.6f, 1.5f);

    float headerY = panelY + 68.0f;
    m_UI->DrawTextElement(L"Kanal",     panelX + 30.0f,  headerY, 14.0f, 0.6f, 0.6f, 0.6f);
    m_UI->DrawTextElement(L"Oyuncular", panelX + 460.0f, headerY, 14.0f, 0.6f, 0.6f, 0.6f);
    m_UI->DrawTextElement(L"Durum",     panelX + 590.0f, headerY, 14.0f, 0.6f, 0.6f, 0.6f);

    float rowH  = 54.0f;
    float rowX  = panelX + 20.0f;
    float rowW  = panelW - 40.0f;
    float listY = panelY + 90.0f;

    for (int i = 0; i < (int)m_Channels.size(); i++)
    {
        const auto& c  = m_Channels[i];
        float        ry = listY + i * (rowH + 8.0f);
        bool hovered = (mx >= (int)rowX && mx < (int)(rowX + rowW) &&
                        my >= (int)ry   && my < (int)(ry + rowH));
        bool full = (c.maxPlayers > 0 && c.currentPlayers >= c.maxPlayers);
        bool offline = (c.status == 0 || full);

        float bgR = offline ? 0.06f : (hovered ? 0.15f : 0.08f);
        float bgG = offline ? 0.04f : (hovered ? 0.12f : 0.06f);
        float bgB = offline ? 0.04f : (hovered ? 0.08f : 0.04f);

        m_Renderer->DrawFilledRectUI(rowX, ry, rowW, rowH, bgR, bgG, bgB, 0.85f);
        m_Renderer->DrawRectUI(rowX, ry, rowW, rowH,
            offline ? 0.3f : (hovered ? 0.7f : 0.4f),
            offline ? 0.2f : (hovered ? 0.55f : 0.3f),
            offline ? 0.2f : (hovered ? 0.1f : 0.05f), 0.7f);

        float textAlpha = offline ? 0.4f : 1.0f;
        float textY = ry + 16.0f;

        std::wstring chName = L"Kanal " + std::to_wstring(c.channelNo) + L"  " + c.name;
        m_UI->DrawTextElement(chName, rowX + 14.0f, textY, 18.0f, 0.92f, 0.85f, 0.6f, textAlpha);

        std::wstring players = std::to_wstring(c.currentPlayers) + L"/" + std::to_wstring(c.maxPlayers);
        m_UI->DrawTextElement(players, rowX + 445.0f, textY, 18.0f, 0.7f, 0.85f, 0.7f, textAlpha);

        std::wstring statusText = L"Cevrimici";
        float sr = 0.3f;
        float sg = 0.9f;
        float sb = 0.3f;
        if (c.status == 0)
        {
            statusText = L"Cevrimdisi";
            sr = 0.9f;
            sg = 0.3f;
        }
        else if (full)
        {
            statusText = L"Dolu";
            sr = 0.9f;
            sg = 0.55f;
            sb = 0.2f;
        }
        m_UI->DrawTextElement(statusText, rowX + 572.0f, textY, 18.0f, sr, sg, sb, textAlpha);
    }

    if (m_Channels.empty())
    {
        m_UI->DrawTextElement(L"Bu sunucuda kanal bulunamadi.",
            panelX + panelW * 0.5f - 140.0f, listY + 20.0f, 18.0f, 0.6f, 0.6f, 0.6f);
    }
}
