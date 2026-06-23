#include "Homec/GameServer/Chat/ChatService.h"

#include "Homec/GameServer/Log/Logger.h"

#include <cmath>
#include <unordered_set>

namespace Homec::GameServer::Chat
{
	void ChatService::RegisterSession(ClientSession& session)
	{
		std::lock_guard lock(m_SessionsMutex);
		m_Sessions[session.PlayerId] = &session;
	}

	void ChatService::UnregisterSession(uint32_t playerId)
	{
		std::lock_guard lock(m_SessionsMutex);
		m_Sessions.erase(playerId);
	}

	void ChatService::HandleIncomingChatMessage(ClientSession& sender, const std::vector<uint8_t>& packet)
	{
		Homec::Chat::ChatMessage message;
		std::string error;
		if (!Homec::Chat::TryDeserializeChatMessage(packet, false, message, &error))
		{
			LOG_WARN("Chat", error);
			return;
		}

		message.SenderId = sender.PlayerId;
		if (message.Channel == Homec::Chat::ChatChannel::System)
		{
			LOG_WARN("Chat", "client attempted to use system channel");
			return;
		}

		if (!m_RateLimiter.CanSend(sender.PlayerId, message.Channel))
		{
			LOG_WARN("Chat", "rate limit exceeded");
			return;
		}

		switch (message.Channel)
		{
		case Homec::Chat::ChatChannel::Local:
			SendLocal(sender, message);
			return;

		case Homec::Chat::ChatChannel::Party:
			SendParty(sender, message);
			return;

		case Homec::Chat::ChatChannel::Guild:
			SendGuild(sender, message);
			return;

		case Homec::Chat::ChatChannel::Whisper:
			SendWhisper(sender, message);
			return;

		case Homec::Chat::ChatChannel::Global:
			SendGlobal(sender, message);
			return;

		case Homec::Chat::ChatChannel::System:
		default:
			LOG_WARN("Chat", "unknown channel");
			return;
		}
	}

	void ChatService::SendLocal(ClientSession& sender, const Homec::Chat::ChatMessage& message)
	{
		auto sessions = SnapshotSessions();
		std::vector<ClientSession*> recipients;
		recipients.reserve(sessions.size());

		for (ClientSession* session : sessions)
		{
			if (session == nullptr)
				continue;
			if (session->MapId != sender.MapId || session->ChannelId != sender.ChannelId)
				continue;
			if (!IsWithinLocalRange(*session, sender, LOCAL_CHAT_DISTANCE_METERS))
				continue;

			recipients.push_back(session);
		}

		BroadcastToSessions(recipients, message);
	}

	void ChatService::SendParty(ClientSession& sender, const Homec::Chat::ChatMessage& message)
	{
		if (sender.PartyId == 0)
			return;

		auto sessions = SnapshotSessions();
		std::vector<ClientSession*> recipients;
		recipients.reserve(sessions.size());

		for (ClientSession* session : sessions)
		{
			if (session != nullptr && session->PartyId == sender.PartyId)
				recipients.push_back(session);
		}

		BroadcastToSessions(recipients, message);
	}

	void ChatService::SendGuild(ClientSession& sender, const Homec::Chat::ChatMessage& message)
	{
		if (sender.GuildId == 0)
			return;

		auto sessions = SnapshotSessions();
		std::vector<ClientSession*> recipients;
		recipients.reserve(sessions.size());

		for (ClientSession* session : sessions)
		{
			if (session != nullptr && session->GuildId == sender.GuildId)
				recipients.push_back(session);
		}

		BroadcastToSessions(recipients, message);
	}

	void ChatService::SendWhisper(ClientSession& sender, const Homec::Chat::ChatMessage& message)
	{
		ClientSession* target = FindSession(message.TargetId);
		if (target == nullptr)
		{
			LOG_WARN("Chat", "whisper target not found");
			return;
		}

		std::vector<ClientSession*> recipients;
		recipients.push_back(&sender);
		if (target->PlayerId != sender.PlayerId)
			recipients.push_back(target);

		BroadcastToSessions(recipients, message);
	}

	void ChatService::SendGlobal(ClientSession& sender, const Homec::Chat::ChatMessage& message)
	{
		(void)sender;
		BroadcastToSessions(SnapshotSessions(), message);
	}

	void ChatService::SendSystem(const std::vector<ClientSession*>& recipients, const std::string& message)
	{
		Homec::Chat::ChatMessage systemMessage;
		systemMessage.Channel = Homec::Chat::ChatChannel::System;
		systemMessage.SenderId = 0;
		systemMessage.TargetId = 0;
		systemMessage.Message = message;

		std::string error;
		if (!Homec::Chat::ValidateChatMessage(systemMessage, true, &error))
		{
			LOG_WARN("Chat", error);
			return;
		}

		BroadcastToSessions(recipients, systemMessage);
	}

	void ChatService::BroadcastToSessions(const std::vector<ClientSession*>& sessions, const Homec::Chat::ChatMessage& message)
	{
		const std::vector<uint8_t> packet = Homec::Chat::SerializeChatMessage(message, true);
		if (packet.empty())
		{
			LOG_WARN("Chat", "failed to serialize outgoing chat packet");
			return;
		}

		std::unordered_set<uint32_t> deliveredPlayers;
		deliveredPlayers.reserve(sessions.size());

		for (ClientSession* session : sessions)
		{
			if (session == nullptr || !session->SendBinaryPacket)
				continue;
			if (!deliveredPlayers.insert(session->PlayerId).second)
				continue;

			session->SendBinaryPacket(packet);
		}
	}

	bool ChatService::IsWithinLocalRange(const ClientSession& left, const ClientSession& right, float maxDistanceMeters)
	{
		const float dx = left.X - right.X;
		const float dy = left.Y - right.Y;
		const float dz = left.Z - right.Z;
		const float distanceSquared = dx * dx + dy * dy + dz * dz;
		return distanceSquared <= maxDistanceMeters * maxDistanceMeters;
	}

	std::vector<ClientSession*> ChatService::SnapshotSessions() const
	{
		std::lock_guard lock(m_SessionsMutex);
		std::vector<ClientSession*> sessions;
		sessions.reserve(m_Sessions.size());

		for (const auto& entry : m_Sessions)
			sessions.push_back(entry.second);

		return sessions;
	}

	ClientSession* ChatService::FindSession(uint32_t playerId) const
	{
		std::lock_guard lock(m_SessionsMutex);
		const auto it = m_Sessions.find(playerId);
		return it != m_Sessions.end() ? it->second : nullptr;
	}
}
