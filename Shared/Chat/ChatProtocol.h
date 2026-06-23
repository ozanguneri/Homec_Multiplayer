#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Homec::Chat
{
	constexpr uint16_t CHAT_PACKET_MAGIC = 0x4843;
	constexpr uint8_t CHAT_PROTOCOL_VERSION = 1;
	constexpr size_t CHAT_HEADER_SIZE = 6;
	constexpr uint16_t CHAT_MAX_PAYLOAD_LENGTH = 512;
	constexpr uint16_t CHAT_MAX_MESSAGE_LENGTH = 240;
	constexpr size_t CHAT_MAX_BUFFER_SIZE = 4096;

	enum class PacketType : uint8_t
	{
		ChatMessage = 0x10
	};

	enum class ChatChannel : uint8_t
	{
		Local = 0,
		Party = 1,
		Guild = 2,
		Whisper = 3,
		Global = 4,
		System = 5
	};

	struct PacketHeader
	{
		uint16_t Magic = CHAT_PACKET_MAGIC;
		uint8_t Version = CHAT_PROTOCOL_VERSION;
		PacketType Type = PacketType::ChatMessage;
		uint16_t PayloadLength = 0;
	};

	struct ChatMessage
	{
		ChatChannel Channel = ChatChannel::Local;
		uint32_t SenderId = 0;
		uint32_t TargetId = 0;
		std::string Message;
	};

	void WriteUInt16LE(std::vector<uint8_t>& buffer, uint16_t value);
	void WriteUInt32LE(std::vector<uint8_t>& buffer, uint32_t value);
	bool ReadUInt16LE(const uint8_t* data, size_t size, size_t offset, uint16_t& value);
	bool ReadUInt32LE(const uint8_t* data, size_t size, size_t offset, uint32_t& value);

	std::vector<uint8_t> SerializeChatMessage(const ChatMessage& message, bool includeSenderId);
	bool TryDeserializeChatMessage(const std::vector<uint8_t>& packet, bool includeSenderId, ChatMessage& outMessage, std::string* error = nullptr);
	bool ValidateChatMessage(const ChatMessage& message, bool allowSystemChannel, std::string* error = nullptr);
	const char* ToString(ChatChannel channel);
}
