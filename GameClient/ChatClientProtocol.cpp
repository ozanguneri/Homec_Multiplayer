#include "ChatClientProtocol.h"

namespace Homec::GameClient
{
	std::vector<uint8_t> BuildChatPacket(Homec::Chat::ChatChannel channel, uint32_t targetId, const std::string& message)
	{
		Homec::Chat::ChatMessage chatMessage;
		chatMessage.Channel = channel;
		chatMessage.TargetId = targetId;
		chatMessage.Message = message;
		return Homec::Chat::SerializeChatMessage(chatMessage, false);
	}

	bool ParseIncomingChatPacket(const std::vector<uint8_t>& packet, Homec::Chat::ChatMessage& outMessage, std::string* error)
	{
		return Homec::Chat::TryDeserializeChatMessage(packet, true, outMessage, error);
	}
}
