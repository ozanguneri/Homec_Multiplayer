#pragma once
#include <string>
#include <vector>
#include <functional>
#include <queue>
#include <mutex>
#include <thread>
#include <atomic>
#include <cstdint>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Engine
{
    // Packet header matches game server protocol:
    // [uint16 length][uint16 opcode][payload...]
    static constexpr uint16_t PACKET_HEADER_SIZE = 4;

    struct HOMEC_ENGINE_API ServerPacket
    {
        uint16_t Opcode = 0;
        std::vector<uint8_t> Payload;
    };

    using OnPacketCallback    = std::function<void(const ServerPacket&)>;
    using OnConnectCallback   = std::function<void(bool success)>;
    using OnDisconnectCallback = std::function<void()>;

    // TCP client for connecting to the Homec Game Server.
    // Uses a background thread for async recv; send is non-blocking.
    class HOMEC_ENGINE_API NetworkClient
    {
    public:
        NetworkClient();
        ~NetworkClient();

        NetworkClient(const NetworkClient&) = delete;
        NetworkClient& operator=(const NetworkClient&) = delete;

        bool Connect(const std::string& host, uint16_t port);
        void Disconnect();
        bool IsConnected() const { return m_Connected.load(); }

        // Send a raw packet (opcode + payload already built).
        void Send(uint16_t opcode, const void* payload, uint16_t payloadSize);

        // Convenience: send auth token after connecting
        void SendAuthToken(const std::string& jwtToken);

        // Convenience: send movement
        void SendMove(float x, float y, float z, float dirX, float dirZ, float speed);

        // Convenience: send ping
        void SendPing();

        // Convenience: send attack command
        void SendAttack(uint32_t targetEntityId, uint32_t skillId);

        // Convenience: send chat message. channel 0 = say / nearby.
        void SendChatMessage(uint8_t channel, const std::string& message);
        void SendPrivateMessage(uint32_t targetPlayerId, const std::string& message);

        // Convenience: send stat allocation
        void SendAllocateStat(uint8_t statType, uint8_t points);
        void SendAllocateSkillPoint(uint32_t skillId);
        void SendAssignSkillSlot(uint32_t skillId, uint8_t pageIndex, uint8_t slotIndex);

        void SendOpenLootBox(uint32_t lootBoxEntityId);
        void SendClaimLootBoxSlot(uint32_t lootBoxEntityId, uint8_t slotIndex);
        void SendClaimAllLootBox(uint32_t lootBoxEntityId);

        void SendInteract(uint32_t targetObjectId, uint8_t interactionType);
        void SendHarvest(uint32_t targetObjectId, uint32_t toolItemId);
        void SendCraft(uint32_t recipeId, uint16_t quantity);
        void SendBuildPlace(uint32_t buildableTemplateId, float x, float y, float z, float rotY);
        void SendBuildRemove(uint32_t worldObjectId);
        void SendContainerDeposit(uint32_t worldObjectId, uint32_t itemTemplateId, uint16_t quantity);
        void SendContainerWithdraw(uint32_t worldObjectId, uint32_t itemTemplateId, uint16_t quantity);

        // Call from game loop to process received packets on the main thread.
        void PollPackets();

        void SetOnPacket(OnPacketCallback cb)          { m_OnPacket = std::move(cb); }
        void SetOnConnect(OnConnectCallback cb)        { m_OnConnect = std::move(cb); }
        void SetOnDisconnect(OnDisconnectCallback cb)  { m_OnDisconnect = std::move(cb); }

    private:
        void RecvThread();

        uintptr_t m_Socket = ~static_cast<uintptr_t>(0); // INVALID_SOCKET
        std::atomic<bool> m_Connected{false};
        std::thread m_RecvThread;

        // Received packets queued for main-thread processing
        std::mutex m_PacketQueueMutex;
        std::queue<ServerPacket> m_PacketQueue;

        // Partial recv accumulation buffer
        std::vector<uint8_t> m_RecvAccum;

        OnPacketCallback     m_OnPacket;
        OnConnectCallback    m_OnConnect;
        OnDisconnectCallback m_OnDisconnect;

        bool m_WsaInitialized = false;
    };
}
