#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Homec::GameServer::Chat
{
	class TcpPacketReader
	{
	public:
		void AppendData(const uint8_t* data, size_t length);
		bool TryReadPacket(std::vector<uint8_t>& packet);

		bool ShouldCloseConnection() const { return m_ShouldCloseConnection; }
		const std::string& GetLastError() const { return m_LastError; }
		size_t GetBufferedBytes() const { return m_Buffer.size(); }
		void Reset();

	private:
		void MarkConnectionForClose(const std::string& error);
		void Resynchronize();

		std::vector<uint8_t> m_Buffer;
		bool m_ShouldCloseConnection = false;
		std::string m_LastError;
	};
}
