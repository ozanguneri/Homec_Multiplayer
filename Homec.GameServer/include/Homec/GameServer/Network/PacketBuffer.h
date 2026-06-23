#pragma once
#include "Homec/GameServer/Protocol/Opcodes.h"
#include <vector>
#include <cstring>
#include <string>
#include <stdexcept>

namespace Homec::GameServer::Network
{
    using namespace Protocol;

    // Binary packet builder / reader for the custom protocol.
    // Format: [uint16 length][uint16 opcode][payload...]
    class PacketBuffer
    {
    public:
        PacketBuffer() { m_Data.reserve(256); }

        explicit PacketBuffer(Opcode opcode)
        {
            m_Data.reserve(256);
            // Reserve space for header
            m_Data.resize(PACKET_HEADER_SIZE, 0);
            WriteHeaderOpcode(opcode);
        }

        // Construct from raw received bytes (for reading)
        PacketBuffer(const uint8_t* data, size_t size)
            : m_Data(data, data + size), m_ReadPos(PACKET_HEADER_SIZE)
        {
        }

        // --- Writing ---
        void WriteUInt8(uint8_t val)   { Append(&val, sizeof(val)); }
        void WriteUInt16(uint16_t val) { Append(&val, sizeof(val)); }
        void WriteUInt32(uint32_t val) { Append(&val, sizeof(val)); }
        void WriteInt32(int32_t val)   { Append(&val, sizeof(val)); }
        void WriteFloat(float val)     { Append(&val, sizeof(val)); }

        void WriteString(const std::string& str)
        {
            uint16_t len = static_cast<uint16_t>(str.size());
            WriteUInt16(len);
            if (len > 0)
                Append(str.data(), len);
        }

        template<typename T>
        void WriteStruct(const T& s)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            Append(&s, sizeof(T));
        }

        // Finalize: write total length into header
        void Finalize()
        {
            uint16_t totalLen = static_cast<uint16_t>(m_Data.size());
            std::memcpy(m_Data.data(), &totalLen, sizeof(uint16_t));
        }

        // --- Reading ---
        uint8_t  ReadUInt8()  { return Read<uint8_t>(); }
        uint16_t ReadUInt16() { return Read<uint16_t>(); }
        uint32_t ReadUInt32() { return Read<uint32_t>(); }
        int32_t  ReadInt32()  { return Read<int32_t>(); }
        float    ReadFloat()  { return Read<float>(); }

        std::string ReadString()
        {
            uint16_t len = ReadUInt16();
            if (m_ReadPos + len > m_Data.size())
                throw std::runtime_error("PacketBuffer: string read overflow");
            std::string result(reinterpret_cast<const char*>(m_Data.data() + m_ReadPos), len);
            m_ReadPos += len;
            return result;
        }

        template<typename T>
        T ReadStruct()
        {
            static_assert(std::is_trivially_copyable_v<T>);
            if (m_ReadPos + sizeof(T) > m_Data.size())
                throw std::runtime_error("PacketBuffer: struct read overflow");
            T result;
            std::memcpy(&result, m_Data.data() + m_ReadPos, sizeof(T));
            m_ReadPos += sizeof(T);
            return result;
        }

        // --- Header access ---
        Opcode GetOpcode() const
        {
            if (m_Data.size() < PACKET_HEADER_SIZE) return static_cast<Opcode>(0);
            uint16_t op;
            std::memcpy(&op, m_Data.data() + 2, sizeof(uint16_t));
            return static_cast<Opcode>(op);
        }

        uint16_t GetPacketLength() const
        {
            if (m_Data.size() < 2) return 0;
            uint16_t len;
            std::memcpy(&len, m_Data.data(), sizeof(uint16_t));
            return len;
        }

        const uint8_t* Data() const { return m_Data.data(); }
        size_t Size() const { return m_Data.size(); }
        size_t RemainingBytes() const { return m_Data.size() - m_ReadPos; }

    private:
        void WriteHeaderOpcode(Opcode op)
        {
            uint16_t opVal = static_cast<uint16_t>(op);
            std::memcpy(m_Data.data() + 2, &opVal, sizeof(uint16_t));
        }

        void Append(const void* data, size_t size)
        {
            auto oldSize = m_Data.size();
            m_Data.resize(oldSize + size);
            std::memcpy(m_Data.data() + oldSize, data, size);
        }

        template<typename T>
        T Read()
        {
            if (m_ReadPos + sizeof(T) > m_Data.size())
                throw std::runtime_error("PacketBuffer: read overflow");
            T val;
            std::memcpy(&val, m_Data.data() + m_ReadPos, sizeof(T));
            m_ReadPos += sizeof(T);
            return val;
        }

        std::vector<uint8_t> m_Data;
        size_t m_ReadPos = 0;
    };
}
