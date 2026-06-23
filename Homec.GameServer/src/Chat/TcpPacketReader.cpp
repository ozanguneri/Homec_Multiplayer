#include "Homec/GameServer/Chat/TcpPacketReader.h"

#include "Chat/ChatProtocol.h"
#include "Homec/GameServer/Log/Logger.h"

#include <algorithm>

namespace Homec::GameServer::Chat
{
	void TcpPacketReader::AppendData(const uint8_t* data, size_t length)
	{
		if (data == nullptr || length == 0 || m_ShouldCloseConnection)
			return;

		if (m_Buffer.size() + length > Homec::Chat::CHAT_MAX_BUFFER_SIZE)
		{
			LOG_WARN("Chat", "receive buffer exceeded 4096 bytes");
			MarkConnectionForClose("receive buffer exceeded 4096 bytes");
			return;
		}

		m_Buffer.insert(m_Buffer.end(), data, data + length);
	}

	bool TcpPacketReader::TryReadPacket(std::vector<uint8_t>& packet)
	{
		packet.clear();

		while (!m_ShouldCloseConnection)
		{
			if (m_Buffer.size() < Homec::Chat::CHAT_HEADER_SIZE)
				return false;

			uint16_t magic = 0;
			if (!Homec::Chat::ReadUInt16LE(m_Buffer.data(), m_Buffer.size(), 0, magic))
				return false;

			if (magic != Homec::Chat::CHAT_PACKET_MAGIC)
			{
				LOG_WARN("Chat", "invalid magic");
				Resynchronize();
				continue;
			}

			const uint8_t version = m_Buffer[2];
			const auto packetType = static_cast<Homec::Chat::PacketType>(m_Buffer[3]);
			uint16_t payloadLength = 0;
			if (!Homec::Chat::ReadUInt16LE(m_Buffer.data(), m_Buffer.size(), 4, payloadLength))
				return false;

			if (version != Homec::Chat::CHAT_PROTOCOL_VERSION)
			{
				LOG_WARN("Chat", "unsupported chat packet version");
				Resynchronize();
				continue;
			}

			if (packetType != Homec::Chat::PacketType::ChatMessage)
			{
				LOG_WARN("Chat", "unsupported chat packet type");
				Resynchronize();
				continue;
			}

			if (payloadLength > Homec::Chat::CHAT_MAX_PAYLOAD_LENGTH)
			{
				LOG_WARN("Chat", "payload too large");
				Resynchronize();
				continue;
			}

			const size_t totalPacketLength = Homec::Chat::CHAT_HEADER_SIZE + payloadLength;
			if (m_Buffer.size() < totalPacketLength)
				return false;

			packet.assign(m_Buffer.begin(), m_Buffer.begin() + totalPacketLength);
			m_Buffer.erase(m_Buffer.begin(), m_Buffer.begin() + totalPacketLength);
			return true;
		}

		return false;
	}

	void TcpPacketReader::Reset()
	{
		m_Buffer.clear();
		m_ShouldCloseConnection = false;
		m_LastError.clear();
	}

	void TcpPacketReader::MarkConnectionForClose(const std::string& error)
	{
		m_ShouldCloseConnection = true;
		m_LastError = error;
	}

	void TcpPacketReader::Resynchronize()
	{
		if (m_Buffer.empty())
			return;

		const uint8_t lowByte = static_cast<uint8_t>(Homec::Chat::CHAT_PACKET_MAGIC & 0xFFU);
		const uint8_t highByte = static_cast<uint8_t>((Homec::Chat::CHAT_PACKET_MAGIC >> 8U) & 0xFFU);

		auto nextMagic = std::search(
			m_Buffer.begin() + 1,
			m_Buffer.end(),
			&lowByte,
			&lowByte + 1,
			[highByte](uint8_t left, uint8_t right)
			{
				return left == right;
			});

		while (nextMagic != m_Buffer.end())
		{
			const auto distance = static_cast<size_t>(std::distance(m_Buffer.begin(), nextMagic));
			if (distance + 1 < m_Buffer.size() && m_Buffer[distance + 1] == highByte)
			{
				m_Buffer.erase(m_Buffer.begin(), nextMagic);
				return;
			}

			nextMagic = std::search(nextMagic + 1, m_Buffer.end(), &lowByte, &lowByte + 1,
				[highByte](uint8_t left, uint8_t right)
				{
					return left == right;
				});
		}

		const bool keepTrailingMagicPrefix = m_Buffer.back() == lowByte;
		m_Buffer.clear();
		if (keepTrailingMagicPrefix)
			m_Buffer.push_back(lowByte);
	}
}
