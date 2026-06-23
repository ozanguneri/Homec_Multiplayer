#pragma once
#include <vector>
#include <string>
#include <fstream>
#include <cstdint>
#include <unordered_map>
#include <filesystem>
#include <algorithm>
#include "AssetCrypto.h"

namespace Homec::Renderer
{
    // PAK Format:
    //   [4] Magic "HPAK"
    //   [4] FileCount
    //   [FileTable] nameLen(2) + name(N) + offset(8) + size(8) + origSize(8)
    //   [Data]      sifreli dosya verileri

    struct PakEntry
    {
        std::string Name;
        uint64_t    Offset   = 0;
        uint64_t    Size     = 0; // encrypted
        uint64_t    OrigSize = 0; // decrypted
    };

    class PakFile
    {
    public:
        static constexpr uint32_t PAK_MAGIC = 0x4B415048; // "HPAK"

        // ===== YAZMA: klasordeki tum dosyalari paketle =====
        static bool Create(const std::string& inputFolder, const std::string& outputPak)
        {
            namespace fs = std::filesystem;
            if (!fs::exists(inputFolder)) return false;

            struct RawFile { std::string name; std::vector<uint8_t> data; };
            std::vector<RawFile> files;

            for (auto& entry : fs::recursive_directory_iterator(inputFolder))
            {
                if (!entry.is_regular_file()) continue;
                auto rel = fs::relative(entry.path(), inputFolder).string();
                std::replace(rel.begin(), rel.end(), '\\', '/');

                std::ifstream in(entry.path(), std::ios::binary);
                std::vector<uint8_t> raw((std::istreambuf_iterator<char>(in)),
                                          std::istreambuf_iterator<char>());
                files.push_back({ rel, std::move(raw) });
            }

            // Sifrele
            struct EncFile { std::string name; std::vector<uint8_t> enc; uint64_t origSize; };
            std::vector<EncFile> encFiles;
            for (auto& f : files)
            {
                uint64_t orig = f.data.size();
                auto encrypted = AssetCrypto::EncryptBuffer(f.data);
                encFiles.push_back({ f.name, std::move(encrypted), orig });
            }

            // Tablo boyutunu hesapla
            uint64_t tableSize = 0;
            for (auto& f : encFiles)
                tableSize += 2 + f.name.size() + 8 + 8 + 8;

            uint64_t dataStart = 8 + tableSize; // magic(4) + count(4) + table
            uint64_t currentOff = dataStart;

            // Yaz
            std::ofstream out(outputPak, std::ios::binary);
            if (!out) return false;

            out.write(reinterpret_cast<const char*>(&PAK_MAGIC), 4);
            uint32_t count = (uint32_t)encFiles.size();
            out.write(reinterpret_cast<const char*>(&count), 4);

            for (auto& f : encFiles)
            {
                uint16_t nl = (uint16_t)f.name.size();
                out.write(reinterpret_cast<const char*>(&nl), 2);
                out.write(f.name.data(), nl);
                out.write(reinterpret_cast<const char*>(&currentOff), 8);
                uint64_t es = f.enc.size();
                out.write(reinterpret_cast<const char*>(&es), 8);
                out.write(reinterpret_cast<const char*>(&f.origSize), 8);
                currentOff += es;
            }

            for (auto& f : encFiles)
                out.write(reinterpret_cast<const char*>(f.enc.data()), f.enc.size());

            return true;
        }

        // ===== OKUMA: PAK'i ac ve dizin olustur =====
        static bool Open(const std::string& pakPath,
                         std::unordered_map<std::string, PakEntry>& entries)
        {
            std::ifstream in(pakPath, std::ios::binary);
            if (!in) return false;

            uint32_t magic = 0;
            in.read(reinterpret_cast<char*>(&magic), 4);
            if (magic != PAK_MAGIC) return false;

            uint32_t count = 0;
            in.read(reinterpret_cast<char*>(&count), 4);

            for (uint32_t i = 0; i < count; i++)
            {
                uint16_t nl = 0;
                in.read(reinterpret_cast<char*>(&nl), 2);
                std::string name(nl, '\0');
                in.read(name.data(), nl);

                PakEntry e;
                e.Name = name;
                in.read(reinterpret_cast<char*>(&e.Offset), 8);
                in.read(reinterpret_cast<char*>(&e.Size), 8);
                in.read(reinterpret_cast<char*>(&e.OrigSize), 8);
                entries[name] = e;
            }
            return true;
        }

        // ===== CIKARMA: tek dosya oku + sifre coz =====
        static std::vector<uint8_t> Extract(const std::string& pakPath,
                                            const std::string& fileName)
        {
            std::unordered_map<std::string, PakEntry> entries;
            if (!Open(pakPath, entries)) return {};

            auto it = entries.find(fileName);
            if (it == entries.end()) return {};

            std::ifstream in(pakPath, std::ios::binary);
            in.seekg(it->second.Offset);
            std::vector<uint8_t> enc(it->second.Size);
            in.read(reinterpret_cast<char*>(enc.data()), enc.size());

            return AssetCrypto::DecryptBuffer(enc);
        }

        // ===== LiSTE =====
        static std::vector<std::string> ListFiles(const std::string& pakPath)
        {
            std::unordered_map<std::string, PakEntry> entries;
            Open(pakPath, entries);
            std::vector<std::string> names;
            for (auto& [k, _] : entries) names.push_back(k);
            return names;
        }

        static bool Contains(const std::string& pakPath, const std::string& fileName)
        {
            std::unordered_map<std::string, PakEntry> entries;
            if (!Open(pakPath, entries)) return false;
            return entries.count(fileName) > 0;
        }
    };
}
