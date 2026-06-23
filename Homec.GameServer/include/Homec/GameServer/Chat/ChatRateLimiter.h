#pragma once

#include "Chat/ChatProtocol.h"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace Homec::GameServer::Chat
{
	class ChatRateLimiter
	{
	public:
		bool CanSend(uint32_t playerId, Homec::Chat::ChatChannel channel);

	private:
		struct PlayerRateState
		{
			std::chrono::steady_clock::time_point LastLocal{};
			std::chrono::steady_clock::time_point LastWhisper{};
			std::chrono::steady_clock::time_point LastGlobal{};
		};

		std::mutex m_Mutex;
		std::unordered_map<uint32_t, PlayerRateState> m_PlayerStates;
	};
}
