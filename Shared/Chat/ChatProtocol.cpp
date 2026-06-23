#include "Chat/ChatProtocol.h"

#include <cctype>

namespace Homec::Chat
{
	namespace
	{
		bool IsContinuationByte(uint8_t value)
		{
			return (value & 0xC0U) == 0x80U;
		}

		bool IsKnownChannel(ChatChannel channel)
		{
			switch (channel)
			{
			case ChatChannel::Local:
			case ChatChannel::Party:
			case ChatChannel::Guild:
			case ChatChannel::Whisper:
			case ChatChannel::Global:
			case ChatChannel::System:
				return true;
			default:
				return false;
			}
		}

		bool IsValidUtf8(const std::string& text)
		{
			const auto* bytes = reinterpret_cast<const uint8_t*>(text.data());
			const size_t size = text.size();

			for (size_t i = 0; i < size;)
			{
				const uint8_t c0 = bytes[i];
				if (c0 <= 0x7F)
				{
					++i;
					continue;
				}

				if (c0 >= 0xC2 && c0 <= 0xDF)
				{
					if (i + 1 >= size || !IsContinuationByte(bytes[i + 1]))
						return false;
					i += 2;
					continue;
				}

				if (c0 == 0xE0)
				{
					if (i + 2 >= size || bytes[i + 1] < 0xA0 || bytes[i + 1] > 0xBF || !IsContinuationByte(bytes[i + 2]))
						return false;
					i += 3;
					continue;
				}

				if ((c0 >= 0xE1 && c0 <= 0xEC) || (c0 >= 0xEE && c0 <= 0xEF))
				{
					if (i + 2 >= size || !IsContinuationByte(bytes[i + 1]) || !IsContinuationByte(bytes[i + 2]))
						return false;
					i += 3;
					continue;
				}

				if (c0 == 0xED)
				{
					if (i + 2 >= size || bytes[i + 1] < 0x80 || bytes[i + 1] > 0x9F || !IsContinuationByte(bytes[i + 2]))
						return false;
					i += 3;
					continue;
				}

				if (c0 == 0xF0)
				{
					if (i + 3 >= size || bytes[i + 1] < 0x90 || bytes[i + 1] > 0xBF || !IsContinuationByte(bytes[i + 2]) || !IsContinuationByte(bytes[i + 3]))
						return false;
					i += 4;
					continue;
				}

				if (c0 >= 0xF1 && c0 <= 0xF3)
				{
					if (i + 3 >= size || !IsContinuationByte(bytes[i + 1]) || !IsContinuationByte(bytes[i + 2]) || !IsContinuationByte(bytes[i + 3]))
						return false;
					i += 4;
					continue;
				}

				if (c0 == 0xF4)
				{
					if (i + 3 >= size || bytes[i + 1] < 0x80 || bytes[i + 1] > 0x8F || !IsContinuationByte(bytes[i + 2]) || !IsContinuationByte(bytes[i + 3]))
						return false;
					i += 4;
					continue;
				}

				return false;
			}

			return true;
		}
	}

	void WriteUInt16LE(std::vector<uint8_t>& buffer, uint16_t value)
	{
		buffer.push_back(static_cast<uint8_t>(value & 0xFFU));
		buffer.push_back(static_cast<uint8_t>((value >> 8U) & 0xFFU));
	}

	void WriteUInt32LE(std::vector<uint8_t>& buffer, uint32_t value)
	{
		buffer.push_back(static_cast<uint8_t>(value & 0xFFU));
		buffer.push_back(static_cast<uint8_t>((value >> 8U) & 0xFFU));
		buffer.push_back(static_cast<uint8_t>((value >> 16U) & 0xFFU));
		buffer.push_back(static_cast<uint8_t>((value >> 24U) & 0xFFU));
	}

	bool ReadUInt16LE(const uint8_t* data, size_t size, size_t offset, uint16_t& value)
	{
		if (data == nullptr || offset + sizeof(uint16_t) > size)
			return false;

		value = static_cast<uint16_t>(data[offset]) |
				static_cast<uint16_t>(data[offset + 1]) << 8U;
		return true;
	}

	bool ReadUInt32LE(const uint8_t* data, size_t size, size_t offset, uint32_t& value)
	{
		if (data == nullptr || offset + sizeof(uint32_t) > size)
			return false;

		value = static_cast<uint32_t>(data[offset]) |
				static_cast<uint32_t>(data[offset + 1]) << 8U |
				static_cast<uint32_t>(data[offset + 2]) << 16U |
				static_cast<uint32_t>(data[offset + 3]) << 24U;
		return true;
	}

	std::vector<uint8_t> SerializeChatMessage(const ChatMessage& message, bool includeSenderId)
	{
		std::string error;
		if (!ValidateChatMessage(message, includeSenderId, &error))
			return {};

		const auto messageLength = static_cast<uint16_t>(message.Message.size());
		const uint16_t payloadLength = static_cast<uint16_t>(1 + (includeSenderId ? 4 : 0) + 4 + 2 + messageLength);
		if (payloadLength > CHAT_MAX_PAYLOAD_LENGTH)
			return {};

		std::vector<uint8_t> packet;
		packet.reserve(CHAT_HEADER_SIZE + payloadLength);

		WriteUInt16LE(packet, CHAT_PACKET_MAGIC);
		packet.push_back(CHAT_PROTOCOL_VERSION);
		packet.push_back(static_cast<uint8_t>(PacketType::ChatMessage));
		WriteUInt16LE(packet, payloadLength);

		packet.push_back(static_cast<uint8_t>(message.Channel));
		if (includeSenderId)
			WriteUInt32LE(packet, message.SenderId);
		WriteUInt32LE(packet, message.TargetId);
		WriteUInt16LE(packet, messageLength);
		packet.insert(packet.end(), message.Message.begin(), message.Message.end());
		return packet;
	}

	bool TryDeserializeChatMessage(const std::vector<uint8_t>& packet, bool includeSenderId, ChatMessage& outMessage, std::string* error)
	{
		const auto fail = [error](const char* reason) -> bool
		{
			if (error != nullptr)
				*error = reason;
			return false;
		};

		if (packet.size() < CHAT_HEADER_SIZE)
			return fail("packet too small");

		PacketHeader header;
		if (!ReadUInt16LE(packet.data(), packet.size(), 0, header.Magic))
			return fail("packet too small");
		header.Version = packet[2];
		header.Type = static_cast<PacketType>(packet[3]);
		if (!ReadUInt16LE(packet.data(), packet.size(), 4, header.PayloadLength))
			return fail("packet too small");

		if (header.Magic != CHAT_PACKET_MAGIC)
			return fail("invalid magic");
		if (header.Version != CHAT_PROTOCOL_VERSION)
			return fail("unsupported version");
		if (header.Type != PacketType::ChatMessage)
			return fail("invalid packet type");
		if (header.PayloadLength > CHAT_MAX_PAYLOAD_LENGTH)
			return fail("payload too large");
		if (packet.size() != CHAT_HEADER_SIZE + header.PayloadLength)
			return fail("payload length mismatch");

		size_t offset = CHAT_HEADER_SIZE;
		outMessage = {};
		outMessage.Channel = static_cast<ChatChannel>(packet[offset++]);
		if (!IsKnownChannel(outMessage.Channel))
			return fail("unknown channel");

		if (includeSenderId)
		{
			if (!ReadUInt32LE(packet.data(), packet.size(), offset, outMessage.SenderId))
				return fail("invalid sender id");
			offset += sizeof(uint32_t);
		}

		if (!ReadUInt32LE(packet.data(), packet.size(), offset, outMessage.TargetId))
			return fail("invalid target id");
		offset += sizeof(uint32_t);

		uint16_t messageLength = 0;
		if (!ReadUInt16LE(packet.data(), packet.size(), offset, messageLength))
			return fail("invalid message length");
		offset += sizeof(uint16_t);

		if (messageLength > CHAT_MAX_MESSAGE_LENGTH)
			return fail("invalid message length");
		if (offset + messageLength != packet.size())
			return fail("invalid message length");

		outMessage.Message.assign(reinterpret_cast<const char*>(packet.data() + offset), messageLength);

		std::string validationError;
		if (!ValidateChatMessage(outMessage, includeSenderId, &validationError))
			return fail(validationError.c_str());

		return true;
	}

	bool ValidateChatMessage(const ChatMessage& message, bool allowSystemChannel, std::string* error)
	{
		const auto fail = [error](const char* reason) -> bool
		{
			if (error != nullptr)
				*error = reason;
			return false;
		};

		if (!IsKnownChannel(message.Channel))
			return fail("unknown channel");
		if (!allowSystemChannel && message.Channel == ChatChannel::System)
			return fail("system channel is server only");

		if (message.Channel == ChatChannel::Whisper)
		{
			if (message.TargetId == 0)
				return fail("whisper target missing");
		}
		else if (message.TargetId != 0)
		{
			return fail("target id is only allowed for whisper");
		}

		if (message.Message.empty() || message.Message.size() > CHAT_MAX_MESSAGE_LENGTH)
			return fail("invalid message length");
		if (!IsValidUtf8(message.Message))
			return fail("invalid utf-8");

		bool hasVisibleContent = false;
		for (unsigned char value : message.Message)
		{
			if (value == 0 || value == 0x7F)
				return fail("invalid control character");

			if (value < 0x20 && value != '\r' && value != '\n' && value != '\t')
				return fail("invalid control character");

			if (value >= 0x80 || !std::isspace(value))
				hasVisibleContent = true;
		}

		if (!hasVisibleContent)
			return fail("message is empty or whitespace");

		return true;
	}

	const char* ToString(ChatChannel channel)
	{
		switch (channel)
		{
		case ChatChannel::Local:
			return "Local";
		case ChatChannel::Party:
			return "Party";
		case ChatChannel::Guild:
			return "Guild";
		case ChatChannel::Whisper:
			return "Whisper";
		case ChatChannel::Global:
			return "Global";
		case ChatChannel::System:
			return "System";
		default:
			return "Unknown";
		}
	}
}
