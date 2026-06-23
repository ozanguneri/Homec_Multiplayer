#include "Homec/GameServer/Chat/ChatRateLimiter.h"

namespace Homec::GameServer::Chat
{
	bool ChatRateLimiter::CanSend(uint32_t playerId, Homec::Chat::ChatChannel channel)
	{
		if (playerId == 0)
			return false;

		const auto now = std::chrono::steady_clock::now();
		std::lock_guard lock(m_Mutex);
		auto& state = m_PlayerStates[playerId];

		switch (channel)
		{
		case Homec::Chat::ChatChannel::Local:
			if (state.LastLocal != std::chrono::steady_clock::time_point{} && now - state.LastLocal < std::chrono::seconds(1))
				return false;
			state.LastLocal = now;
			return true;

		case Homec::Chat::ChatChannel::Whisper:
			if (state.LastWhisper != std::chrono::steady_clock::time_point{} && now - state.LastWhisper < std::chrono::seconds(1))
				return false;
			state.LastWhisper = now;
			return true;

		case Homec::Chat::ChatChannel::Global:
			if (state.LastGlobal != std::chrono::steady_clock::time_point{} && now - state.LastGlobal < std::chrono::seconds(3))
				return false;
			state.LastGlobal = now;
			return true;

		case Homec::Chat::ChatChannel::Party:
		case Homec::Chat::ChatChannel::Guild:
		case Homec::Chat::ChatChannel::System:
		default:
			return true;
		}
	}
}
