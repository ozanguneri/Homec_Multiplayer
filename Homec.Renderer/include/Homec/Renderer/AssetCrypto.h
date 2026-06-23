#pragma once
#include <vector>
#include <string>
#include <fstream>
#include <cstdint>
#include "AssetKey.h"

namespace Homec::Renderer
{
    class AssetCrypto
    {
    public:
        static constexpr uint32_t MAGIC = 0x48534D48; // "HMSH" (little-endian: 0x48,0x4D,0x53,0x48)

        // --- Dosya islemleri ---
        static bool EncryptFile(const std::string& srcPath, const std::string& dstPath)
        {
            auto data = ReadAll(srcPath);
            if (data.empty()) return false;
            auto enc = EncryptBuffer(data);
            std::ofstream out(dstPath, std::ios::binary);
            if (!out) return false;
            out.write(reinterpret_cast<const char*>(&MAGIC), 4);
            out.write(reinterpret_cast<const char*>(enc.data()), (std::streamsize)enc.size());
            return true;
        }

        static std::vector<uint8_t> DecryptFile(const std::string& path)
        {
            std::ifstream in(path, std::ios::binary);
            if (!in) return {};
            uint32_t magic = 0;
            in.read(reinterpret_cast<char*>(&magic), 4);
            if (magic != MAGIC) return {};
            std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)),
                                      std::istreambuf_iterator<char>());
            return DecryptBuffer(data);
        }

        static bool IsEncrypted(const std::string& path)
        {
            std::ifstream in(path, std::ios::binary);
            if (!in) return false;
            uint32_t magic = 0;
            in.read(reinterpret_cast<char*>(&magic), 4);
            return magic == MAGIC;
        }

        // --- Buffer islemleri (PAK, BinaryModel vs. tarafindan kullanilir) ---
        static std::vector<uint8_t> EncryptBuffer(const std::vector<uint8_t>& data)
        {
            return Transform(data);
        }

        static std::vector<uint8_t> DecryptBuffer(const std::vector<uint8_t>& data)
        {
            return Transform(data); // XOR simetrik
        }

    private:
        static std::vector<uint8_t> ReadAll(const std::string& path)
        {
            std::ifstream in(path, std::ios::binary);
            if (!in) return {};
            return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)),
                                         std::istreambuf_iterator<char>());
        }

        static std::vector<uint8_t> Transform(const std::vector<uint8_t>& data)
        {
            std::vector<uint8_t> out(data.size());
            const uint8_t* k = GetAssetKey();
            for (size_t i = 0; i < data.size(); i++)
                out[i] = data[i] ^ k[i % 256] ^ (uint8_t)(i & 0xFF);
            return out;
        }
    };
}
