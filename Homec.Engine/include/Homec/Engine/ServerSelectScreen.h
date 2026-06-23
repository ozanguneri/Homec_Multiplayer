#pragma once

#include <string>
#include <vector>
#include <cstdint>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class UISystem;

    enum class SelectPhase
    {
        FetchingServers,
        ShowServers,
        FetchingChannels,
        ShowChannels,
        Done,
        Error
    };

    struct ServerEntry
    {
        int          id             = 0;
        std::wstring name;
        int          status         = 0;   // 0=offline, 1=online, 2=maintenance
        int          maxPlayers     = 0;
        int          currentPlayers = 0;
    };

    struct ChannelEntry
    {
        int          id             = 0;
        int          serverId       = 0;
        std::wstring name;
        int          channelNo      = 0;
        int          maxPlayers     = 0;
        int          currentPlayers = 0;
        int          status         = 0;   // 0=offline, 1=online
        std::string  ipAddress;
        int          port           = 0;
    };

    class HOMEC_ENGINE_API ServerSelectScreen
    {
    public:
        ServerSelectScreen()  = default;
        ~ServerSelectScreen() = default;

        bool Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
                        int viewportW, int viewportH,
                        const std::string& jwtToken,
                        const std::string& apiBaseUrl = "http://127.0.0.1:5000");

        void Update(float deltaTime);
        void Draw();

        bool               IsChannelSelected()      const { return m_Phase == SelectPhase::Done; }
        const std::string& GetSelectedIpAddress()   const { return m_SelectedIp; }
        uint16_t           GetSelectedPort()         const { return m_SelectedPort; }
        const std::wstring& GetSelectedChannelName() const { return m_SelectedChannelName; }
        const std::wstring& GetSelectedServerName()  const { return m_SelectedServerName; }
        int                GetSelectedServerId()     const { return m_SelectedServerId; }
        int                GetSelectedChannelId()    const { return m_SelectedChannelId; }

    private:
        void FetchServers();
        void FetchChannels(int serverId);

        void DrawBackground();
        void DrawServerList();
        void DrawChannelList();

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        UISystem*                      m_UI        = nullptr;
        int m_ViewportW = 0;
        int m_ViewportH = 0;

        std::string m_JwtToken;
        std::string m_ApiBaseUrl;

        SelectPhase  m_Phase     = SelectPhase::FetchingServers;
        std::wstring m_StatusMsg;
        float        m_Timer     = 0.0f;

        std::vector<ServerEntry>  m_Servers;
        std::vector<ChannelEntry> m_Channels;
        int m_SelectedServerId = 0;

        std::string  m_SelectedIp;
        uint16_t     m_SelectedPort         = 0;
        std::wstring m_SelectedChannelName;
        std::wstring m_SelectedServerName;
        int          m_SelectedChannelId    = 0;
    };
}
