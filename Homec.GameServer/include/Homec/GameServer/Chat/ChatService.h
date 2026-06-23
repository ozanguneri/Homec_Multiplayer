#pragma once

#include "Chat/ChatProtocol.h"
#include "Homec/GameServer/Chat/ChatRateLimiter.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace Homec::GameServer::Chat
{
	struct ClientSession
	{
		uint32_t PlayerId = 0;
		uint32_t ConnectionId = 0;
		uint32_t PartyId = 0;
		uint32_t GuildId = 0;
		uint32_t MapId = 0;
		uint32_t ChannelId = 0;
		float X = 0.0f;
		float Y = 0.0f;
		float Z = 0.0f;
		std::string Username;
		std::function<void(const std::vector<uint8_t>& packet)> SendBinaryPacket;
	};

	class ChatService
	{
	public:
		void RegisterSession(ClientSession& session);
		void UnregisterSession(uint32_t playerId);

		void HandleIncomingChatMessage(ClientSession& sender, const std::vector<uint8_t>& packet);
		void SendLocal(ClientSession& sender, const Homec::Chat::ChatMessage& message);
		void SendParty(ClientSession& sender, const Homec::Chat::ChatMessage& message);
		void SendGuild(ClientSession& sender, const Homec::Chat::ChatMessage& message);
		void SendWhisper(ClientSession& sender, const Homec::Chat::ChatMessage& message);
		void SendGlobal(ClientSession& sender, const Homec::Chat::ChatMessage& message);
		void SendSystem(const std::vector<ClientSession*>& recipients, const std::string& message);
		void BroadcastToSessions(const std::vector<ClientSession*>& sessions, const Homec::Chat::ChatMessage& message);

	private:
		static bool IsWithinLocalRange(const ClientSession& left, const ClientSession& right, float maxDistanceMeters);
		std::vector<ClientSession*> SnapshotSessions() const;
		ClientSession* FindSession(uint32_t playerId) const;

		mutable std::mutex m_SessionsMutex;
		std::unordered_map<uint32_t, ClientSession*> m_Sessions;
		ChatRateLimiter m_RateLimiter;
		static constexpr float LOCAL_CHAT_DISTANCE_METERS = 30.0f;
	};
}
