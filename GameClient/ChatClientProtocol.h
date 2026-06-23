#pragma once

#include "Chat/ChatProtocol.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Homec::GameClient
{
	std::vector<uint8_t> BuildChatPacket(Homec::Chat::ChatChannel channel, uint32_t targetId, const std::string& message);
	bool ParseIncomingChatPacket(const std::vector<uint8_t>& packet, Homec::Chat::ChatMessage& outMessage, std::string* error = nullptr);
}
