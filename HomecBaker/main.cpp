// HomecBaker - Asset pipeline tool
// --encrypt <src> [<dst>]  |  --pak <folder> <out.pak>  |  --list <file.pak>
#include <iostream>
#include <string>
#include <filesystem>
#include "Homec/Renderer/AssetCrypto.h"
#include "Homec/Renderer/PakFile.h"
using namespace Homec::Renderer;
namespace fs = std::filesystem;
int main(int argc, char* argv[]) {
    if (argc < 3) { std::cout << "HomecBaker --encrypt/--pak/--list" << std::endl; return 1; }
    std::string cmd = argv[1];
    if (cmd == "--encrypt") {
        std::string src = argv[2];
        std::string dst = argc >= 4 ? argv[3] : fs::path(src).replace_extension(".hmesh").string();
        std::cout << (AssetCrypto::EncryptFile(src, dst) ? "OK" : "FAIL") << std::endl;
    } else if (cmd == "--pak" && argc >= 4) {
        std::cout << (PakFile::Create(argv[2], argv[3]) ? "OK" : "FAIL") << std::endl;
    } else if (cmd == "--list") {
        for (auto& f : PakFile::ListFiles(argv[2])) std::cout << "  " << f << std::endl;
    }
    return 0;
}
