#include "Homec/Renderer/Model.h"
#include "Homec/Renderer/Mesh.h"
#include "Homec/Renderer/AssetCrypto.h"
#include "Homec/Renderer/PakFile.h"
#include "Homec/Renderer/ObjModelLoader.h"
#include "WICTextureLoader.h"
#include <wincodec.h>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>


#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_set>

using namespace DirectX;
using namespace Homec::Renderer;
using Microsoft::WRL::ComPtr;

namespace
{
    constexpr unsigned int kAssimpModelImportFlags =
        aiProcess_Triangulate |
        aiProcess_FlipUVs |
        aiProcess_GenNormals |
        aiProcess_LimitBoneWeights;

    constexpr unsigned int kAssimpAnimImportFlags =
        aiProcess_Triangulate |
        aiProcess_FlipUVs;

    std::string NormalizeNodeSearchText(const std::string& text)
    {
        std::string normalized;
        normalized.reserve(text.size());
        for (unsigned char ch : text)
        {
            if (std::isalnum(ch))
                normalized.push_back(static_cast<char>(std::tolower(ch)));
        }
        return normalized;
    }

    struct MeshNodeBinding
    {
        XMMATRIX LocalTransform = XMMatrixIdentity();
        XMMATRIX WorldTransform = XMMatrixIdentity();
        int NodeIndex = -1;
        std::string NodeName;
    };

    static XMFLOAT4X4 Identity4x4()
    {
        XMFLOAT4X4 out;
        XMStoreFloat4x4(&out, XMMatrixIdentity());
        return out;
    }

    static std::string ToLowerCopy(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return s;
    }

    static bool IsHorseDebugPath(const std::string& filepath)
    {
        const std::string lower = ToLowerCopy(filepath);
        return lower.find("models/horse/")  != std::string::npos ||
               lower.find("models\\horse\\") != std::string::npos;
    }

    static bool IsAnimalModelPath(const std::string& filepath)
    {
        const std::string lower = ToLowerCopy(filepath);
        return lower.find("models/cats/") != std::string::npos ||
               lower.find("models\\cats\\") != std::string::npos ||
               lower.find("models/cat/") != std::string::npos ||
               lower.find("models\\cat\\") != std::string::npos ||
               lower.find("models/animals/") != std::string::npos ||
               lower.find("models\\animals\\") != std::string::npos;
    }

    static std::string MatrixToString(const XMFLOAT4X4& m)
    {
        char buf[512];
        std::snprintf(
            buf, sizeof(buf),
            "[[%.4f %.4f %.4f %.4f] [%.4f %.4f %.4f %.4f] [%.4f %.4f %.4f %.4f] [%.4f %.4f %.4f %.4f]]",
            m._11, m._12, m._13, m._14,
            m._21, m._22, m._23, m._24,
            m._31, m._32, m._33, m._34,
            m._41, m._42, m._43, m._44);
        return buf;
    }

    static std::string VecToString(const XMFLOAT3& v)
    {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "(%.4f, %.4f, %.4f)", v.x, v.y, v.z);
        return buf;
    }

    static XMFLOAT3 BoundsCenter(const Model::SubMeshBounds& b)
    {
        return {
            (b.Min.x + b.Max.x) * 0.5f,
            (b.Min.y + b.Max.y) * 0.5f,
            (b.Min.z + b.Max.z) * 0.5f
        };
    }
}

// ---- Companion MTL helper: model dosyasinin yaninda .mtl varsa oku ----
struct MtlTexEntry { std::string texFile; };

static std::unordered_map<std::string, MtlTexEntry> ParseCompanionMtl(const std::string& modelPath)
{
    std::unordered_map<std::string, MtlTexEntry> result;
    auto stem = std::filesystem::path(modelPath).stem().string();
    auto dir  = std::filesystem::path(modelPath).parent_path();
    auto mtlPath = dir / (stem + ".mtl");

    if (!std::filesystem::exists(mtlPath)) return result;

    std::ifstream file(mtlPath);
    if (!file.is_open()) return result;

    std::string currentMat;
    std::string line;
    while (std::getline(file, line))
    {
        // trim
        size_t s = line.find_first_not_of(" \t\r\n");
        if (s == std::string::npos) continue;
        line = line.substr(s);
        if (line.empty() || line[0] == '#') continue;

        std::istringstream iss(line);
        std::string prefix;
        iss >> prefix;

        if (prefix == "newmtl")
        {
            std::getline(iss >> std::ws, currentMat);
            // trim trailing
            size_t e = currentMat.find_last_not_of(" \t\r\n");
            if (e != std::string::npos) currentMat = currentMat.substr(0, e + 1);
            result[currentMat] = {};
        }
        else if (prefix == "map_Kd" && !currentMat.empty())
        {
            std::string tex;
            std::getline(iss >> std::ws, tex);
            size_t e = tex.find_last_not_of(" \t\r\n");
            if (e != std::string::npos) tex = tex.substr(0, e + 1);
            result[currentMat].texFile = tex;
        }
    }

    OutputDebugStringA(("[Model] Companion MTL yuklendi: " + mtlPath.string() +
        " (" + std::to_string(result.size()) + " material)\n").c_str());
    return result;
}

// ---------------------------------------------------------------------------
// GPU Texture Cache — ayni dosyayi tekrar GPU VRAM'e yuklemekten kacinir
// ---------------------------------------------------------------------------
static std::unordered_map<std::wstring, ComPtr<ID3D11ShaderResourceView>> s_TextureCache;

// ---------------------------------------------------------------------------
// Minimal TGA decoder
// ---------------------------------------------------------------------------
// WIC (DirectXTK'nin kullandigi codec) TGA formatini DESTEKLEMEZ. Blender'in
// ve cesitli FBX exporterlarin tercih ettigi atlas formati cogu zaman
// .tga oldugu icin (orn. Grass_and_Plant_Texture.tga) kendi decoder'imizi
// yazmamiz gerekiyor. Type 2 (uncompressed truecolor) ve type 10 (RLE
// truecolor) icin 24/32 bpp destekleniyor — pratikte tum oyun assetleri
// bu kategoriye giriyor.
//
// Output: BGRA8, satir-sirasi top-left (image descriptor bit 5'e gore
// gerekirse cevrilir).
static bool DecodeTGAToBGRA8(const uint8_t* data, size_t size,
                             std::vector<uint8_t>& outBGRA,
                             uint32_t& outW, uint32_t& outH,
                             bool& outHasAlpha)
{
    outBGRA.clear();
    outW = outH = 0;
    outHasAlpha = false;
    if (!data || size < 18) return false;

    const uint8_t idLen        = data[0];
    const uint8_t colorMapType = data[1];
    const uint8_t imageType    = data[2];
    const uint16_t width       = (uint16_t)(data[12] | (data[13] << 8));
    const uint16_t height      = (uint16_t)(data[14] | (data[15] << 8));
    const uint8_t bpp          = data[16];
    const uint8_t descriptor   = data[17];
    const bool topLeftOrigin   = (descriptor & 0x20) != 0;

    if (colorMapType != 0) return false; // paletted not supported
    if (width == 0 || height == 0) return false;
    if (bpp != 24 && bpp != 32) return false;
    if (imageType != 2 && imageType != 10) return false;

    const size_t bytesPerPixel = bpp / 8;
    size_t cursor = 18u + idLen;
    // skip color map section (we already rejected colorMapType != 0, but be safe)
    if (colorMapType != 0)
    {
        const uint16_t cmLen     = (uint16_t)(data[5] | (data[6] << 8));
        const uint8_t  cmEntryBpp = data[7];
        cursor += (size_t)cmLen * (cmEntryBpp / 8);
    }
    if (cursor > size) return false;

    const size_t pixelCount = (size_t)width * (size_t)height;
    outBGRA.resize(pixelCount * 4);

    auto writePixel = [&](size_t pixelIdx, const uint8_t* bgr)
    {
        // BGR(A) zaten dogru sirada — direkt kopyala
        size_t dst = pixelIdx * 4;
        outBGRA[dst + 0] = bgr[0];
        outBGRA[dst + 1] = bgr[1];
        outBGRA[dst + 2] = bgr[2];
        if (bytesPerPixel == 4)
        {
            uint8_t a = bgr[3];
            outBGRA[dst + 3] = a;
            if (a < 250) outHasAlpha = true;
        }
        else
        {
            outBGRA[dst + 3] = 255;
        }
    };

    if (imageType == 2)
    {
        // Uncompressed
        const size_t needed = pixelCount * bytesPerPixel;
        if (cursor + needed > size) return false;
        for (size_t i = 0; i < pixelCount; ++i)
            writePixel(i, data + cursor + i * bytesPerPixel);
    }
    else // imageType == 10 (RLE)
    {
        size_t written = 0;
        while (written < pixelCount)
        {
            if (cursor >= size) return false;
            uint8_t header = data[cursor++];
            uint32_t count = (header & 0x7F) + 1u;
            if (written + count > pixelCount) return false;

            if (header & 0x80)
            {
                // RLE packet — bir pixel oku, count kez yaz
                if (cursor + bytesPerPixel > size) return false;
                const uint8_t* px = data + cursor;
                cursor += bytesPerPixel;
                for (uint32_t k = 0; k < count; ++k)
                    writePixel(written + k, px);
            }
            else
            {
                // Raw packet — count pixel oku
                if (cursor + (size_t)count * bytesPerPixel > size) return false;
                for (uint32_t k = 0; k < count; ++k)
                    writePixel(written + k, data + cursor + k * bytesPerPixel);
                cursor += (size_t)count * bytesPerPixel;
            }
            written += count;
        }
    }

    // TGA varsayilan satir sirasi bottom-left → top-left'e cevir.
    if (!topLeftOrigin)
    {
        const size_t rowBytes = (size_t)width * 4;
        std::vector<uint8_t> tmp(rowBytes);
        for (uint32_t y = 0; y < height / 2; ++y)
        {
            uint8_t* a = outBGRA.data() + (size_t)y * rowBytes;
            uint8_t* b = outBGRA.data() + (size_t)(height - 1 - y) * rowBytes;
            std::memcpy(tmp.data(), a, rowBytes);
            std::memcpy(a, b, rowBytes);
            std::memcpy(b, tmp.data(), rowBytes);
        }
    }

    outW = width;
    outH = height;
    return true;
}

// BGRA8 piksellerinden tam mip-chain'li SRV uretir.
static ComPtr<ID3D11ShaderResourceView> CreateSRVFromBGRA8(
    const uint8_t* pixels, uint32_t w, uint32_t h, ID3D11Device* device)
{
    if (!pixels || w == 0 || h == 0) return nullptr;

    UINT maxDim = (w > h) ? w : h;
    UINT mipLevels = 1;
    while ((maxDim >> mipLevels) > 0) ++mipLevels;

    D3D11_TEXTURE2D_DESC td{};
    td.Width            = w;
    td.Height           = h;
    td.MipLevels        = mipLevels;
    td.ArraySize        = 1;
    td.Format           = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage            = D3D11_USAGE_DEFAULT;
    td.BindFlags        = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    td.MiscFlags        = D3D11_RESOURCE_MISC_GENERATE_MIPS;

    ComPtr<ID3D11Texture2D> tex2d;
    if (FAILED(device->CreateTexture2D(&td, nullptr, tex2d.GetAddressOf())))
        return nullptr;

    ComPtr<ID3D11DeviceContext> ctx;
    device->GetImmediateContext(ctx.GetAddressOf());
    ctx->UpdateSubresource(tex2d.Get(), 0, nullptr, pixels, w * 4u, 0);

    ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device->CreateShaderResourceView(tex2d.Get(), nullptr, srv.GetAddressOf())))
        return nullptr;

    ctx->GenerateMips(srv.Get());
    return srv;
}

// Tek bir dosyayi (path) bellekte oku.
static bool ReadFileBytes(const std::filesystem::path& path, std::vector<uint8_t>& out)
{
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f.is_open()) return false;
    auto size = f.tellg();
    if (size <= 0) return false;
    out.resize((size_t)size);
    f.seekg(0, std::ios::beg);
    f.read(reinterpret_cast<char*>(out.data()), size);
    return f.good() || f.eof();
}

static bool IsTGAExtension(const std::filesystem::path& p)
{
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    return ext == ".tga";
}

// Embedded data'nin TGA olup olmadigini Assimp format hint'inden veya
// kabaca header byte'larindan tahmin et. (TGA'nin guvenilir bir magic
// numarasi yoktur, bu yuzden footer'i da kontrol ediyoruz.)
static bool LooksLikeTGA(const aiTexture* embTex)
{
    if (!embTex) return false;
    // 1) Format hint
    if (embTex->achFormatHint[0] != 0)
    {
        std::string hint = embTex->achFormatHint;
        std::transform(hint.begin(), hint.end(), hint.begin(), ::tolower);
        if (hint == "tga" || hint == "targa") return true;
    }
    // 2) Footer "TRUEVISION-XFILE." (TGA 2.0)
    if (embTex->mHeight == 0 && embTex->mWidth >= 26)
    {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(embTex->pcData);
        const uint8_t* footer = p + embTex->mWidth - 18;
        if (std::memcmp(footer, "TRUEVISION-XFILE.", 17) == 0)
            return true;
    }
    // 3) Header sanity: image type 2 or 10, bpp 24/32
    if (embTex->mHeight == 0 && embTex->mWidth >= 18)
    {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(embTex->pcData);
        uint8_t imageType = p[2];
        uint8_t bpp = p[16];
        if ((imageType == 2 || imageType == 10) && (bpp == 24 || bpp == 32))
            return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// DumpAlphaStats: BGRA8 buffer'in alpha kanalini analiz eder ve OutputDebug'a
// histogram + premultiplied-alpha tahmini yazar.
//
// Kullanici cikti istedi:
//   alpha=0 kac pixel
//   alpha=255 kac pixel
//   ara (1..254) kac pixel
//   minAlpha / maxAlpha
//   premultipliedAlpha tahmini
//
// Premult tespiti: premultiplied texture'larda her zaman max(R,G,B) <= A
// gecerlidir (cunku RGB zaten alpha ile carpilmistir). Eger alpha < 255
// olan tum pixellerde bu sart saglaniyorsa "muhtemelen premultiplied" deriz.
// Bu durumda RGB'yi alpha'ya bolerek straight-alpha'ya cevirip foliage'in
// koyu/silik gorunmesini engelleriz.
// ---------------------------------------------------------------------------
static bool DumpAlphaStats(uint8_t* bgra, uint32_t w, uint32_t h, const char* tag,
                           bool autoUnpremultiply)
{
    if (!bgra || w == 0 || h == 0) return false;

    const size_t pixelCount = static_cast<size_t>(w) * h;
    size_t a0 = 0, a255 = 0, aMid = 0;
    uint8_t aMin = 255, aMax = 0;
    size_t partial = 0;             // alpha in (0..254)
    size_t premultLike = 0;         // partial pixels where max(rgb) <= alpha
    for (size_t i = 0; i < pixelCount; ++i)
    {
        uint8_t b = bgra[i * 4 + 0];
        uint8_t g = bgra[i * 4 + 1];
        uint8_t r = bgra[i * 4 + 2];
        uint8_t a = bgra[i * 4 + 3];
        if (a < aMin) aMin = a;
        if (a > aMax) aMax = a;
        if      (a == 0)   ++a0;
        else if (a == 255) ++a255;
        else               ++aMid;

        if (a > 0 && a < 255)
        {
            ++partial;
            uint8_t mx = r > g ? r : g;
            if (b > mx) mx = b;
            if (mx <= a + 1) ++premultLike;
        }
    }

    bool likelyPremult = (partial >= 16) && (premultLike == partial);

    char buf[512];
    _snprintf_s(buf, _TRUNCATE,
        "[TexLoad][AlphaStats] %s %ux%u total=%zu a=0:%zu a=255:%zu mid:%zu "
        "min=%u max=%u premultLike=%zu/%zu => %s\n",
        tag ? tag : "", w, h, pixelCount, a0, a255, aMid,
        (unsigned)aMin, (unsigned)aMax, premultLike, partial,
        likelyPremult ? "PREMULTIPLIED?" : "straight");
    OutputDebugStringA(buf);

    if (likelyPremult && autoUnpremultiply)
    {
        // RGB / A ile straight-alpha'ya cevir. Foliage shader output alpha
        // = 1.0 yaziyor, dolayisiyla burada sadece RGB'yi geri kazaniriz.
        for (size_t i = 0; i < pixelCount; ++i)
        {
            uint8_t a = bgra[i * 4 + 3];
            if (a == 0 || a == 255) continue;
            float inv = 255.0f / static_cast<float>(a);
            for (int c = 0; c < 3; ++c)
            {
                float v = static_cast<float>(bgra[i * 4 + c]) * inv;
                if (v > 255.0f) v = 255.0f;
                bgra[i * 4 + c] = static_cast<uint8_t>(v);
            }
        }
        OutputDebugStringA("[TexLoad][AlphaStats] -> un-premultiplied RGB\n");
        return true;
    }
    return false;
}

static ComPtr<ID3D11ShaderResourceView> LoadTGAFromFile(
    const std::filesystem::path& absPath, ID3D11Device* device, bool& outHasAlpha)
{
    outHasAlpha = false;
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(absPath, bytes))
    {
        OutputDebugStringA(("[TexLoad][TGA] Dosya okunamadi: " + absPath.string() + "\n").c_str());
        return nullptr;
    }
    std::vector<uint8_t> bgra;
    uint32_t w = 0, h = 0;
    if (!DecodeTGAToBGRA8(bytes.data(), bytes.size(), bgra, w, h, outHasAlpha))
    {
        OutputDebugStringA(("[TexLoad][TGA] Decode basarisiz (desteklenmeyen TGA varyanti?): "
            + absPath.string() + "\n").c_str());
        return nullptr;
    }
    if (outHasAlpha)
        DumpAlphaStats(bgra.data(), w, h, absPath.filename().string().c_str(), true);
    auto srv = CreateSRVFromBGRA8(bgra.data(), w, h, device);
    if (!srv)
    {
        OutputDebugStringA(("[TexLoad][TGA] SRV olusturulamadi: " + absPath.string() + "\n").c_str());
        return nullptr;
    }
    OutputDebugStringA(("[TexLoad][TGA] OK: " + absPath.string() +
        " (" + std::to_string(w) + "x" + std::to_string(h) +
        (outHasAlpha ? ", alpha" : ", opaque") + ")\n").c_str());
    return srv;
}

static ComPtr<ID3D11ShaderResourceView> LoadTGAFromMemory(
    const uint8_t* data, size_t size, ID3D11Device* device, bool& outHasAlpha)
{
    outHasAlpha = false;
    std::vector<uint8_t> bgra;
    uint32_t w = 0, h = 0;
    if (!DecodeTGAToBGRA8(data, size, bgra, w, h, outHasAlpha))
    {
        OutputDebugStringA("[TexLoad][TGA] Embedded TGA decode basarisiz\n");
        return nullptr;
    }
    if (outHasAlpha)
        DumpAlphaStats(bgra.data(), w, h, "<embedded TGA>", true);
    auto srv = CreateSRVFromBGRA8(bgra.data(), w, h, device);
    if (!srv)
    {
        OutputDebugStringA("[TexLoad][TGA] Embedded TGA SRV olusturulamadi\n");
        return nullptr;
    }
    OutputDebugStringA(("[TexLoad][TGA] Embedded OK (" +
        std::to_string(w) + "x" + std::to_string(h) +
        (outHasAlpha ? ", alpha" : ", opaque") + ")\n").c_str());
    return srv;
}

static ComPtr<ID3D11ShaderResourceView> CachedLoadWIC(
    const std::filesystem::path& absPath, ID3D11Device* device)
{
    std::wstring key = absPath.wstring();
    auto it = s_TextureCache.find(key);
    if (it != s_TextureCache.end())
        return it->second; // cache hit — GPU'ya tekrar yuklemeden dondur

    // TGA -> manuel decoder. WIC TGA'yi desteklemez, oyle birakirsak
    // CreateWICTextureFromFile sessizce fail eder ve magenta debug texture
    // dusulur.
    if (IsTGAExtension(absPath))
    {
        bool hasAlpha = false;
        auto srv = LoadTGAFromFile(absPath, device, hasAlpha);
        if (srv)
        {
            s_TextureCache[key] = srv;
            return srv;
        }
        return nullptr;
    }

    ComPtr<ID3D11ShaderResourceView> srv;
    // Fix: pass immediate context so WICTextureLoader auto-generates a mip
    // chain. Without mips, rocky/high-frequency monster textures shimmer
    // ("karıncalanma") during movement due to sub-pixel minification.
    ComPtr<ID3D11DeviceContext> ctx;
    device->GetImmediateContext(ctx.GetAddressOf());
    HRESULT hr = CreateWICTextureFromFile(
        device, ctx.Get(), key.c_str(),
        nullptr, srv.ReleaseAndGetAddressOf());
    if (SUCCEEDED(hr))
    {
        s_TextureCache[key] = srv;
        return srv;
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "0x%08lX", (unsigned long)hr);
    OutputDebugStringA(("[TexLoad][WIC] CreateWICTextureFromFile FAILED hr=" +
        std::string(buf) + " path=" + absPath.string() + "\n").c_str());
    return nullptr;
}

// model dizininden yukari dogru "assets" klasorunu bulmaya calisir.
// FBX modeli `assets/Objects/grasses/X.fbx` yolunda olunca, paylasimli
// atlas dokulari `assets/Textures/Plants/`, `assets/Textures/Ground/`
// gibi alt klasorlerde bulunabilir; bunlari da arama yoluna ekliyoruz.
static std::filesystem::path FindAssetsRoot(const std::filesystem::path& modelDir)
{
    std::filesystem::path p = modelDir;
    for (int i = 0; i < 8 && !p.empty(); ++i)
    {
        if (p.filename() == "assets" || p.filename() == "Assets")
            return p;
        // Eger "Objects" gorursek bir ust dizin assets'tir.
        auto parent = p.parent_path();
        if (parent.filename() == "assets" || parent.filename() == "Assets")
            return parent;
        if (parent == p) break;
        p = parent;
    }
    return {};
}

// Texture dosyasini model dizininde bul ve yukle (cached)
static ComPtr<ID3D11ShaderResourceView> TryLoadTextureFromDir(
    const std::string& texName,
    const std::filesystem::path& modelDir,
    ID3D11Device* device)
{
    if (texName.empty()) return nullptr;

    OutputDebugStringA(("[TexLoad] Aranacak: '" + texName + "' modelDir='" +
        modelDir.string() + "'\n").c_str());

    // 1) Dogrudan model dizininde dene
    auto fullPath = modelDir / texName;
    if (std::filesystem::exists(fullPath))
    {
        auto srv = CachedLoadWIC(std::filesystem::canonical(fullPath), device);
        if (srv) return srv;
    }

    // 2) Sadece dosya adi ile dene
    auto filenameOnly = std::filesystem::path(texName).filename();
    fullPath = modelDir / filenameOnly;
    if (std::filesystem::exists(fullPath))
    {
        auto srv = CachedLoadWIC(std::filesystem::canonical(fullPath), device);
        if (srv) return srv;
    }

    // 3) "textures" alt klasorunde dene (FBX exporter convention)
    {
        auto texSub = modelDir / "textures" / filenameOnly;
        if (std::filesystem::exists(texSub))
        {
            auto srv = CachedLoadWIC(std::filesystem::canonical(texSub), device);
            if (srv) return srv;
        }
        auto texSub2 = modelDir / "Textures" / filenameOnly;
        if (std::filesystem::exists(texSub2))
        {
            auto srv = CachedLoadWIC(std::filesystem::canonical(texSub2), device);
            if (srv) return srv;
        }
    }

    // 4) Case-insensitive arama (model dir + textures alt dir + assets/Textures/*)
    std::string lowerTarget = filenameOnly.string();
    std::transform(lowerTarget.begin(), lowerTarget.end(), lowerTarget.begin(), ::tolower);
    auto scanDir = [&](const std::filesystem::path& dir) -> ComPtr<ID3D11ShaderResourceView>
    {
        if (!std::filesystem::exists(dir)) return nullptr;
        try
        {
            for (auto& entry : std::filesystem::directory_iterator(dir))
            {
                if (!entry.is_regular_file()) continue;
                std::string entryName = entry.path().filename().string();
                std::string lowerEntry = entryName;
                std::transform(lowerEntry.begin(), lowerEntry.end(), lowerEntry.begin(), ::tolower);
                if (lowerEntry == lowerTarget)
                {
                    auto srv = CachedLoadWIC(std::filesystem::canonical(entry.path()), device);
                    if (srv) return srv;
                }
            }
        }
        catch (...) {}
        return nullptr;
    };
    if (auto s = scanDir(modelDir))            return s;
    if (auto s = scanDir(modelDir / "textures")) return s;
    if (auto s = scanDir(modelDir / "Textures")) return s;

    // 5) assets/Textures/{Plants,Ground,...} altinda paylasimli atlas dokulari
    auto assetsRoot = FindAssetsRoot(modelDir);
    if (!assetsRoot.empty())
    {
        const std::filesystem::path texRoots[] = {
            assetsRoot / "Textures" / "Plants",
            assetsRoot / "Textures" / "Ground",
            assetsRoot / "Textures" / "Grass",
            assetsRoot / "Textures" / "Foliage",
            assetsRoot / "Textures",
        };
        for (auto& root : texRoots)
        {
            auto direct = root / filenameOnly;
            if (std::filesystem::exists(direct))
            {
                auto srv = CachedLoadWIC(std::filesystem::canonical(direct), device);
                if (srv)
                {
                    OutputDebugStringA(("[TexLoad] Paylasimli assets/Textures altinda bulundu: " +
                        direct.string() + "\n").c_str());
                    return srv;
                }
            }
            if (auto s = scanDir(root)) return s;
        }
    }

    // 6) Uzanti degistirerek dene: .tif / .tiff -> .png -> .jpg -> .dds
    {
        static const char* kFallbackExts[] = { ".png", ".jpg", ".jpeg", ".dds", ".tga", nullptr };
        std::string origExt = filenameOnly.extension().string();
        std::transform(origExt.begin(), origExt.end(), origExt.begin(), ::tolower);
        bool isTifLike = (origExt == ".tif" || origExt == ".tiff");
        if (isTifLike || !assetsRoot.empty())
        {
            std::filesystem::path stem = filenameOnly.stem();
            for (int ei = 0; kFallbackExts[ei]; ++ei)
            {
                std::string newExt = kFallbackExts[ei];
                if (newExt == origExt) continue;
                std::filesystem::path altName = stem;
                altName += newExt;
                // Ara: modelDir, modelDir/Textures, assets/Textures/*
                std::vector<std::filesystem::path> searchRoots = { modelDir, modelDir / "Textures", modelDir / "textures" };
                if (!assetsRoot.empty())
                {
                    searchRoots.push_back(assetsRoot / "Textures");
                    searchRoots.push_back(assetsRoot / "Textures" / "Plants");
                    searchRoots.push_back(assetsRoot / "Textures" / "Ground");
                }
                for (auto& sr : searchRoots)
                {
                    auto candidate = sr / altName;
                    if (std::filesystem::exists(candidate))
                    {
                        auto srv = CachedLoadWIC(std::filesystem::canonical(candidate), device);
                        if (srv)
                        {
                            OutputDebugStringA(("[TexLoad] Uzanti fallback OK: " + candidate.string() + "\n").c_str());
                            return srv;
                        }
                    }
                }
            }
        }
    }

    OutputDebugStringA(("[TexLoad][ERR] Texture bulunamadi: '" + texName +
        "' (modelDir + textures/Textures + assets/Textures/{Plants,Ground,...} tarandi)\n").c_str());
    return nullptr;
}

// Resolve absolute path of a texture (mirrors TryLoadTextureFromDir lookup
// order) so we can both log it and use it as a key for ImageHasAlpha().
static std::filesystem::path ResolveTexturePath(
    const std::string& texName,
    const std::filesystem::path& modelDir)
{
    if (texName.empty()) return {};
    auto fn = std::filesystem::path(texName).filename();
    std::filesystem::path candidates[] = {
        modelDir / texName,
        modelDir / fn,
        modelDir / "textures" / fn,
        modelDir / "Textures" / fn,
    };
    for (auto& p : candidates)
        if (std::filesystem::exists(p))
            return std::filesystem::canonical(p);

    // Case-insensitive scan as a final fallback
    std::string target = fn.string();
    std::transform(target.begin(), target.end(), target.begin(), ::tolower);
    auto scan = [&](const std::filesystem::path& dir) -> std::filesystem::path
    {
        if (!std::filesystem::exists(dir)) return {};
        try {
            for (auto& e : std::filesystem::directory_iterator(dir))
            {
                if (!e.is_regular_file()) continue;
                std::string n = e.path().filename().string();
                std::transform(n.begin(), n.end(), n.begin(), ::tolower);
                if (n == target) return std::filesystem::canonical(e.path());
            }
        } catch (...) {}
        return {};
    };
    if (auto p = scan(modelDir); !p.empty()) return p;
    if (auto p = scan(modelDir / "textures"); !p.empty()) return p;
    if (auto p = scan(modelDir / "Textures"); !p.empty()) return p;

    // Paylasimli assets/Textures/{Plants,Ground,...} altinda da bak.
    auto assetsRoot = FindAssetsRoot(modelDir);
    if (!assetsRoot.empty())
    {
        const std::filesystem::path texRoots[] = {
            assetsRoot / "Textures" / "Plants",
            assetsRoot / "Textures" / "Ground",
            assetsRoot / "Textures" / "Grass",
            assetsRoot / "Textures" / "Foliage",
            assetsRoot / "Textures",
        };
        for (auto& root : texRoots)
        {
            auto direct = root / fn;
            if (std::filesystem::exists(direct))
                return std::filesystem::canonical(direct);
            if (auto p = scan(root); !p.empty()) return p;
        }
    }

    // Uzanti fallback: .tif/.tiff -> .png -> .jpg -> .dds
    {
        static const char* kFallbackExts[] = { ".png", ".jpg", ".jpeg", ".dds", nullptr };
        std::string origExt = fn.extension().string();
        std::transform(origExt.begin(), origExt.end(), origExt.begin(), ::tolower);
        if (origExt == ".tif" || origExt == ".tiff")
        {
            std::filesystem::path stem = fn.stem();
            for (int ei = 0; kFallbackExts[ei]; ++ei)
            {
                std::filesystem::path altName = stem; altName += kFallbackExts[ei];
                std::vector<std::filesystem::path> roots = { modelDir, modelDir / "Textures", modelDir / "textures" };
                if (!assetsRoot.empty()) roots.push_back(assetsRoot / "Textures");
                for (auto& r : roots)
                {
                    auto c = r / altName;
                    if (std::filesystem::exists(c)) return std::filesystem::canonical(c);
                }
            }
        }
    }
    return {};
}

static std::filesystem::path ResolveTextureOverridePath(
    const std::string& texturePath,
    const std::filesystem::path& modelDir)
{
    if (texturePath.empty())
        return {};

    std::error_code ec;
    const std::filesystem::path requested(texturePath);
    if (requested.is_absolute() && std::filesystem::exists(requested, ec))
        return std::filesystem::canonical(requested, ec);

    auto assetsRoot = FindAssetsRoot(modelDir);
    if (!assetsRoot.empty())
    {
        const auto assetsRelative = assetsRoot / requested;
        if (std::filesystem::exists(assetsRelative, ec))
            return std::filesystem::canonical(assetsRelative, ec);
    }

    const auto modelRelative = modelDir / requested;
    if (std::filesystem::exists(modelRelative, ec))
        return std::filesystem::canonical(modelRelative, ec);

    return ResolveTexturePath(texturePath, modelDir);
}

static bool IsSupportedModelTextureFile(const std::filesystem::path& path)
{
    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" ||
           ext == ".dds" || ext == ".tga" || ext == ".bmp" ||
           ext == ".tif" || ext == ".tiff";
}

static bool IsLikelyDiffuseTextureName(const std::string& lowerName)
{
    if (lowerName.find("normal") != std::string::npos ||
        lowerName.find("_n.") != std::string::npos ||
        lowerName.find("rough") != std::string::npos ||
        lowerName.find("metal") != std::string::npos ||
        lowerName.find("spec") != std::string::npos ||
        lowerName.find("height") != std::string::npos ||
        lowerName.find("bump") != std::string::npos ||
        lowerName.find("ao") != std::string::npos ||
        lowerName.find("opacity") != std::string::npos)
    {
        return false;
    }

    return lowerName.find("diffuse") != std::string::npos ||
           lowerName.find("albedo") != std::string::npos ||
           lowerName.find("basecolor") != std::string::npos ||
           lowerName.find("base_color") != std::string::npos ||
           lowerName.find("color") != std::string::npos ||
           lowerName.find("_d.") != std::string::npos;
}

static std::filesystem::path FindImplicitDiffuseTexture(const std::filesystem::path& modelDir)
{
    std::vector<std::filesystem::path> all;
    std::vector<std::filesystem::path> preferred;

    const std::filesystem::path roots[] = {
        modelDir / "textures",
        modelDir / "Textures",
        modelDir
    };

    for (const auto& root : roots)
    {
        if (!std::filesystem::exists(root))
            continue;

        try
        {
            for (const auto& entry : std::filesystem::directory_iterator(root))
            {
                if (!entry.is_regular_file() || !IsSupportedModelTextureFile(entry.path()))
                    continue;

                all.push_back(entry.path());
                std::string lowerName = entry.path().filename().string();
                std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::tolower);
                if (IsLikelyDiffuseTextureName(lowerName))
                    preferred.push_back(entry.path());
            }
        }
        catch (...) {}
    }

    if (preferred.size() == 1)
        return std::filesystem::canonical(preferred.front());
    if (all.size() == 1)
        return std::filesystem::canonical(all.front());
    return {};
}

// Inspect a PNG/TGA/etc. file and return true if its alpha channel actually
// varies (any sample with alpha < ~250). JPGs that are decoded as 32-bit
// BGRA still get alpha=255 everywhere, so we report "no alpha".
static std::unordered_map<std::wstring, bool> s_AlphaCache;
static bool ImageHasAlpha(const std::filesystem::path& absPath)
{
    if (absPath.empty()) return false;
    std::wstring key = absPath.wstring();
    auto it = s_AlphaCache.find(key);
    if (it != s_AlphaCache.end()) return it->second;

    // TGA -> WIC decode edemiyor, kendi decoder'imizla alpha'yi tespit et.
    if (IsTGAExtension(absPath))
    {
        std::vector<uint8_t> bytes;
        if (!ReadFileBytes(absPath, bytes)) { s_AlphaCache[key] = false; return false; }
        std::vector<uint8_t> bgra;
        uint32_t w = 0, h = 0;
        bool hasAlpha = false;
        if (!DecodeTGAToBGRA8(bytes.data(), bytes.size(), bgra, w, h, hasAlpha))
        { s_AlphaCache[key] = false; return false; }
        s_AlphaCache[key] = hasAlpha;
        return hasAlpha;
    }

    Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
        CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()));
    if (FAILED(hr)) { s_AlphaCache[key] = false; return false; }

    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(key.c_str(), nullptr,
        GENERIC_READ, WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf())))
    { s_AlphaCache[key] = false; return false; }

    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.GetAddressOf())))
    { s_AlphaCache[key] = false; return false; }

    Microsoft::WRL::ComPtr<IWICFormatConverter> conv;
    if (FAILED(factory->CreateFormatConverter(conv.GetAddressOf())))
    { s_AlphaCache[key] = false; return false; }
    if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA,
        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)))
    { s_AlphaCache[key] = false; return false; }

    UINT w = 0, h = 0;
    conv->GetSize(&w, &h);
    if (w == 0 || h == 0) { s_AlphaCache[key] = false; return false; }

    const UINT stride = w * 4;
    std::vector<BYTE> buf((size_t)stride * h);
    if (FAILED(conv->CopyPixels(nullptr, stride, (UINT)buf.size(), buf.data())))
    { s_AlphaCache[key] = false; return false; }

    // Sample every 8th pixel — sufficient to detect any real cutout.
    bool hasAlpha = false;
    const UINT step = 8;
    for (UINT y = 0; y < h && !hasAlpha; y += step)
        for (UINT x = 0; x < w; x += step)
            if (buf[(size_t)y * stride + (size_t)x * 4 + 3] < 250)
            { hasAlpha = true; break; }

    s_AlphaCache[key] = hasAlpha;
    return hasAlpha;
}

// Probe a compressed (PNG/TGA/etc.) image stored in memory — used for FBX
// files that embed their textures inline. Decodes via WIC and reuses the
// same "any pixel with a < 250" rule as ImageHasAlpha.
static bool EmbeddedCompressedHasAlpha(const void* data, size_t size)
{
    if (!data || size == 0) return false;

    Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
        CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()))))
        return false;

    Microsoft::WRL::ComPtr<IWICStream> stream;
    if (FAILED(factory->CreateStream(stream.GetAddressOf()))) return false;
    if (FAILED(stream->InitializeFromMemory(
        const_cast<BYTE*>(reinterpret_cast<const BYTE*>(data)),
        static_cast<DWORD>(size))))
        return false;

    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr,
        WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf())))
        return false;

    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.GetAddressOf()))) return false;

    Microsoft::WRL::ComPtr<IWICFormatConverter> conv;
    if (FAILED(factory->CreateFormatConverter(conv.GetAddressOf()))) return false;
    if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA,
        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)))
        return false;

    UINT w = 0, h = 0;
    conv->GetSize(&w, &h);
    if (w == 0 || h == 0) return false;

    const UINT stride = w * 4;
    std::vector<BYTE> buf((size_t)stride * h);
    if (FAILED(conv->CopyPixels(nullptr, stride, (UINT)buf.size(), buf.data())))
        return false;

    const UINT step = 8;
    for (UINT y = 0; y < h; y += step)
        for (UINT x = 0; x < w; x += step)
            if (buf[(size_t)y * stride + (size_t)x * 4 + 3] < 250)
                return true;
    return false;
}

// Scan a raw BGRA embedded texture (Assimp aiTexture with mHeight > 0).
static bool EmbeddedRawBGRAHasAlpha(const void* data, UINT w, UINT h)
{
    if (!data || w == 0 || h == 0) return false;
    const BYTE* p = reinterpret_cast<const BYTE*>(data);
    const UINT stride = w * 4;
    const UINT step = 8;
    for (UINT y = 0; y < h; y += step)
        for (UINT x = 0; x < w; x += step)
            if (p[(size_t)y * stride + (size_t)x * 4 + 3] < 250)
                return true;
    return false;
}

// Lazily build a 2x2 magenta debug texture used when a model declares a
// diffuse texture but the file cannot be located on disk. Makes missing
// assets immediately visible in-game instead of silently rendering white.
static ComPtr<ID3D11ShaderResourceView> GetMagentaDebugSRV(ID3D11Device* device)
{
    static ComPtr<ID3D11ShaderResourceView> s_srv;
    if (s_srv) return s_srv;

    const uint32_t magenta = 0xFFFF00FF; // R=255 G=0 B=255 A=255 (RGBA8)
    uint32_t pixels[4] = { magenta, magenta, magenta, magenta };

    D3D11_TEXTURE2D_DESC td{};
    td.Width = 2; td.Height = 2; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA sd{};
    sd.pSysMem = pixels;
    sd.SysMemPitch = sizeof(uint32_t) * 2;

    ComPtr<ID3D11Texture2D> tex;
    if (SUCCEEDED(device->CreateTexture2D(&td, &sd, tex.GetAddressOf())))
        device->CreateShaderResourceView(tex.Get(), nullptr, s_srv.GetAddressOf());
    return s_srv;
}

// Pick a default AlphaMode based on a (lower-cased) material name. Foliage,
// tree, leaf, blossom, sakura, grass, fern etc. default to AlphaClip so that
// PNG-cutout planes render correctly without requiring per-asset config.
static AlphaMode GuessAlphaModeFromName(const std::string& matNameLower,
                                        const std::string& meshNameLower)
{
    auto contains = [](const std::string& s, const char* sub) {
        return s.find(sub) != std::string::npos;
    };
    for (const std::string& s : { matNameLower, meshNameLower })
    {
        if (contains(s, "foliage") || contains(s, "leaf")    || contains(s, "leaves") ||
            contains(s, "blossom") || contains(s, "sakura")  || contains(s, "tree")   ||
            contains(s, "branch")  || contains(s, "bush")    || contains(s, "grass")  ||
            contains(s, "fern")    || contains(s, "petal")   || contains(s, "flower") ||
            contains(s, "plant")   || contains(s, "ivy")     || contains(s, "weed"))
            return AlphaMode::AlphaClip;
    }
    return AlphaMode::Opaque;
}

// ---- Assimp -> DirectXMath helpers ----
static XMMATRIX AiToXM(const aiMatrix4x4& m)
{
    // Assimp: column-vector, row-major -> transpose for DirectX row-vector
    return XMMATRIX(
        m.a1, m.b1, m.c1, m.d1,
        m.a2, m.b2, m.c2, m.d2,
        m.a3, m.b3, m.c3, m.d3,
        m.a4, m.b4, m.c4, m.d4);
}

static void StoreMat(XMFLOAT4X4& dst, XMMATRIX src) { XMStoreFloat4x4(&dst, src); }
static XMMATRIX LoadMat(const XMFLOAT4X4& src) { return XMLoadFloat4x4(&src); }

XMMATRIX Model::GetRootTransform() const
{
    return XMMatrixInverse(nullptr, XMLoadFloat4x4(&m_GlobalInvTransform));
}

// ---- Bounding box expansion from vertex data ----
void Model::ExpandBounds(const std::vector<Vertex>& verts)
{
    SubMeshBounds smb;
    smb.Min = {  FLT_MAX,  FLT_MAX,  FLT_MAX };
    smb.Max = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

    for (const auto& v : verts)
    {
        // Global bounds
        if (v.Position.x < m_BoundsMin.x) m_BoundsMin.x = v.Position.x;
        if (v.Position.y < m_BoundsMin.y) m_BoundsMin.y = v.Position.y;
        if (v.Position.z < m_BoundsMin.z) m_BoundsMin.z = v.Position.z;
        if (v.Position.x > m_BoundsMax.x) m_BoundsMax.x = v.Position.x;
        if (v.Position.y > m_BoundsMax.y) m_BoundsMax.y = v.Position.y;
        if (v.Position.z > m_BoundsMax.z) m_BoundsMax.z = v.Position.z;

        m_BoundsSampleY.push_back(v.Position.y);

        // Per-submesh bounds
        if (v.Position.x < smb.Min.x) smb.Min.x = v.Position.x;
        if (v.Position.y < smb.Min.y) smb.Min.y = v.Position.y;
        if (v.Position.z < smb.Min.z) smb.Min.z = v.Position.z;
        if (v.Position.x > smb.Max.x) smb.Max.x = v.Position.x;
        if (v.Position.y > smb.Max.y) smb.Max.y = v.Position.y;
        if (v.Position.z > smb.Max.z) smb.Max.z = v.Position.z;
    }

    if (!verts.empty())
        m_SubMeshBounds.push_back(smb);
}

float Model::GetGroundContactY() const
{
    if (m_GroundContactYValid)
        return m_GroundContactY;

    if (m_BoundsSampleY.empty())
    {
        m_GroundContactY = std::isfinite(m_BoundsMin.y) ? m_BoundsMin.y : 0.0f;
        m_GroundContactYValid = true;
        return m_GroundContactY;
    }

    std::vector<float> ys = m_BoundsSampleY;
    std::sort(ys.begin(), ys.end());

    // Some horse accessories (reins/tail straps) can hang lower than the hoof
    // mesh and make raw boundsMin.y a bad "feet" estimate. A low percentile
    // keeps the contact point near the hooves while ignoring tiny outliers.
    const size_t index = ys.size() > 1
        ? static_cast<size_t>(std::floor(static_cast<float>(ys.size() - 1) * 0.02f))
        : 0;
    m_GroundContactY = ys[index];
    m_GroundContactYValid = true;
    return m_GroundContactY;
}

// ---- LoadFromObjFile (native OBJ+MTL parser) ----
bool Model::LoadFromObjFile(const std::string& filepath, ID3D11Device* device)
{
    m_MirrorLocalXOnDraw = false;

    ObjModelLoader loader;
    if (!loader.Load(filepath, device, m_SubMeshes))
    {
        OutputDebugStringA(("[Model] ObjModelLoader basarisiz: " + filepath + "\n").c_str());
        return false;
    }

    // OBJ dosyalarinda skeleton/animation yok
    StoreMat(m_GlobalInvTransform, XMMatrixIdentity());

    m_HasEmbeddedTex = false;
    for (const auto& sub : m_SubMeshes)
    {
        if (sub.DiffuseTexture)
        {
            m_HasEmbeddedTex = true;
            break;
        }
    }

    // Compute bounding box from OBJ raw positions
    for (const auto& p : loader.GetPositions())
    {
        if (p.x < m_BoundsMin.x) m_BoundsMin.x = p.x;
        if (p.y < m_BoundsMin.y) m_BoundsMin.y = p.y;
        if (p.z < m_BoundsMin.z) m_BoundsMin.z = p.z;
        if (p.x > m_BoundsMax.x) m_BoundsMax.x = p.x;
        if (p.y > m_BoundsMax.y) m_BoundsMax.y = p.y;
        if (p.z > m_BoundsMax.z) m_BoundsMax.z = p.z;
    }

    OutputDebugStringA(("[Model] OBJ yuklendi: " + filepath + " (" +
        std::to_string(m_SubMeshes.size()) + " mesh, tex=" +
        (m_HasEmbeddedTex ? "yes" : "no") + ")\n").c_str());
    return true;
}

bool Model::OverrideDiffuseTexture(const std::string& texturePath, const std::string& modelDir, ID3D11Device* device)
{
    if (texturePath.empty() || !device)
        return false;

    const std::filesystem::path modelDirPath(modelDir);
    const std::filesystem::path resolved = ResolveTextureOverridePath(texturePath, modelDirPath);
    if (resolved.empty())
    {
        OutputDebugStringA(("[Model][TextureOverride] Texture bulunamadi: " + texturePath +
            " modelDir=" + modelDirPath.string() + "\n").c_str());
        return false;
    }

    auto srv = CachedLoadWIC(resolved, device);
    if (!srv)
    {
        OutputDebugStringA(("[Model][TextureOverride] Texture yuklenemedi: " +
            resolved.string() + "\n").c_str());
        return false;
    }

    const bool hasAlpha = ImageHasAlpha(resolved);
    for (auto& sub : m_SubMeshes)
    {
        sub.DiffuseTexture = srv;
        sub.DiffusePath = resolved.string();
        sub.TextureMissing = false;
        sub.TextureHasAlpha = hasAlpha;
        sub.HasDiffuseTexture = true;
        if (hasAlpha)
        {
            sub.Mode = AlphaMode::AlphaClip;
            sub.DoubleSided = true;
        }
        else if (sub.Mode != AlphaMode::AlphaBlend)
        {
            sub.Mode = AlphaMode::Opaque;
            sub.AlphaCutoff = 0.0f;
        }
    }

    m_HasEmbeddedTex = true;
    OutputDebugStringA(("[Model][TextureOverride] Diffuse override uygulandi: " +
        resolved.string() + " submeshes=" + std::to_string(m_SubMeshes.size()) + "\n").c_str());
    return true;
}

// ---- Collect mesh indices belonging to "col_" / "UCX_" collider nodes ----
namespace
{
    static bool StartsWith(const std::string& value, const char* prefix)
    {
        const size_t prefixLen = std::char_traits<char>::length(prefix);
        return value.size() >= prefixLen && value.compare(0, prefixLen, prefix) == 0;
    }

    static bool IsNumericSuffix(const std::string& value)
    {
        if (value.empty())
            return false;
        return std::all_of(value.begin(), value.end(), [](unsigned char c) {
            return std::isdigit(c) != 0;
        });
    }

    static std::string ParseUcxTargetRenderMeshName(const std::string& colliderName)
    {
        if (!StartsWith(colliderName, "UCX_"))
            return {};

        std::string target = colliderName.substr(4);
        size_t lastUnderscore = target.find_last_of('_');
        if (lastUnderscore != std::string::npos)
        {
            const std::string suffix = target.substr(lastUnderscore + 1);
            if (IsNumericSuffix(suffix))
                target.resize(lastUnderscore);
        }
        return target;
    }

    static void AppendColliderMeshGeometry(const aiMesh* mesh,
                                           const XMMATRIX& worldTransform,
                                           Homec::Renderer::Model::ColliderNodeInfo& info)
    {
        if (!mesh || mesh->mNumVertices == 0)
            return;

        const uint32_t baseVertex = static_cast<uint32_t>(info.Vertices.size());
        info.Vertices.reserve(info.Vertices.size() + mesh->mNumVertices);

        for (unsigned int v = 0; v < mesh->mNumVertices; v++)
        {
            XMVECTOR pos = XMVectorSet(mesh->mVertices[v].x,
                                       mesh->mVertices[v].y,
                                       mesh->mVertices[v].z, 1.0f);
            pos = XMVector3TransformCoord(pos, worldTransform);

            XMFLOAT3 transformed;
            XMStoreFloat3(&transformed, pos);
            info.Vertices.push_back(transformed);
        }

        for (unsigned int faceIndex = 0; faceIndex < mesh->mNumFaces; faceIndex++)
        {
            const aiFace& face = mesh->mFaces[faceIndex];
            if (face.mNumIndices < 3)
                continue;

            for (unsigned int triIndex = 1; triIndex + 1 < face.mNumIndices; triIndex++)
            {
                info.Indices.push_back(baseVertex + face.mIndices[0]);
                info.Indices.push_back(baseVertex + face.mIndices[triIndex]);
                info.Indices.push_back(baseVertex + face.mIndices[triIndex + 1]);
            }
        }
    }

    static void CollectColliderNodeGeometry(const aiNode* node,
                                            const aiScene* scene,
                                            XMMATRIX worldTransform,
                                            Homec::Renderer::Model::ColliderNodeInfo& info,
                                            std::unordered_map<unsigned int, bool>& outColliderMeshes)
    {
        for (unsigned int i = 0; i < node->mNumMeshes; i++)
        {
            const unsigned int meshIdx = node->mMeshes[i];
            outColliderMeshes[meshIdx] = true;
            AppendColliderMeshGeometry(scene->mMeshes[meshIdx], worldTransform, info);
        }

        for (unsigned int i = 0; i < node->mNumChildren; i++)
        {
            const aiNode* child = node->mChildren[i];
            const XMMATRIX childWorld = AiToXM(child->mTransformation) * worldTransform;
            CollectColliderNodeGeometry(child, scene, childWorld, info, outColliderMeshes);
        }
    }

    static void ComputeColliderBounds(Homec::Renderer::Model::ColliderNodeInfo& info)
    {
        if (info.Vertices.empty())
            return;

        XMFLOAT3 minP = {  FLT_MAX,  FLT_MAX,  FLT_MAX };
        XMFLOAT3 maxP = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

        for (const auto& v : info.Vertices)
        {
            minP.x = (std::min)(minP.x, v.x);
            minP.y = (std::min)(minP.y, v.y);
            minP.z = (std::min)(minP.z, v.z);
            maxP.x = (std::max)(maxP.x, v.x);
            maxP.y = (std::max)(maxP.y, v.y);
            maxP.z = (std::max)(maxP.z, v.z);
        }

        info.BoundsMin = minP;
        info.BoundsMax = maxP;
        info.Offset = {
            (minP.x + maxP.x) * 0.5f,
            (minP.y + maxP.y) * 0.5f,
            (minP.z + maxP.z) * 0.5f
        };
        info.HalfExtents = {
            (maxP.x - minP.x) * 0.5f,
            (maxP.y - minP.y) * 0.5f,
            (maxP.z - minP.z) * 0.5f
        };
    }

    static bool IsConvexMesh(const std::vector<XMFLOAT3>& vertices,
                             const std::vector<uint32_t>& indices)
    {
        if (vertices.size() < 4 || indices.size() < 3)
            return false;

        XMFLOAT3 center = { 0, 0, 0 };
        for (const auto& v : vertices)
        {
            center.x += v.x;
            center.y += v.y;
            center.z += v.z;
        }

        const float invCount = 1.0f / static_cast<float>(vertices.size());
        center.x *= invCount;
        center.y *= invCount;
        center.z *= invCount;

        constexpr float planeEpsilon = 1e-3f;

        for (size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            const XMFLOAT3& a = vertices[indices[i]];
            const XMFLOAT3& b = vertices[indices[i + 1]];
            const XMFLOAT3& c = vertices[indices[i + 2]];

            XMVECTOR va = XMLoadFloat3(&a);
            XMVECTOR vb = XMLoadFloat3(&b);
            XMVECTOR vc = XMLoadFloat3(&c);

            XMVECTOR normalVec = XMVector3Cross(vb - va, vc - va);
            float normalLenSq = XMVectorGetX(XMVector3LengthSq(normalVec));
            if (normalLenSq < 1e-10f)
                continue;

            normalVec = XMVector3Normalize(normalVec);
            XMFLOAT3 normal;
            XMStoreFloat3(&normal, normalVec);

            float planeD = normal.x * a.x + normal.y * a.y + normal.z * a.z;
            float centerDist = normal.x * center.x + normal.y * center.y + normal.z * center.z - planeD;
            if (centerDist > 0.0f)
            {
                normal.x = -normal.x;
                normal.y = -normal.y;
                normal.z = -normal.z;
                planeD = -planeD;
            }

            bool hasFront = false;
            bool hasBack = false;

            for (const auto& v : vertices)
            {
                const float dist = normal.x * v.x + normal.y * v.y + normal.z * v.z - planeD;
                if (dist > planeEpsilon) hasFront = true;
                if (dist < -planeEpsilon) hasBack = true;
                if (hasFront && hasBack)
                    return false;
            }
        }

        return true;
    }

    static void InspectColliderTransform(const XMMATRIX& worldTransform,
                                         bool& outHasNegativeScale,
                                         bool& outHasNonUnitScale)
    {
        outHasNegativeScale = false;
        outHasNonUnitScale = false;

        XMVECTOR scale;
        XMVECTOR rotation;
        XMVECTOR translation;
        if (!XMMatrixDecompose(&scale, &rotation, &translation, worldTransform))
            return;

        XMFLOAT3 s;
        XMStoreFloat3(&s, scale);

        constexpr float scaleEpsilon = 1e-3f;
        outHasNegativeScale = (s.x < 0.0f) || (s.y < 0.0f) || (s.z < 0.0f) ||
                              (XMVectorGetX(XMMatrixDeterminant(worldTransform)) < 0.0f);
        outHasNonUnitScale = std::abs(std::abs(s.x) - 1.0f) > scaleEpsilon ||
                             std::abs(std::abs(s.y) - 1.0f) > scaleEpsilon ||
                             std::abs(std::abs(s.z) - 1.0f) > scaleEpsilon;
    }
}

void Model::CollectColliderMeshIndices(const aiNode* node, const aiScene* scene,
                                       XMMATRIX parentTransform,
                                       std::unordered_map<unsigned int, bool>& outColliderMeshes)
{
    const XMMATRIX nodeTransform = AiToXM(node->mTransformation);
    const XMMATRIX worldTransform = nodeTransform * parentTransform;

    const std::string name = node->mName.C_Str();
    const std::string lowerName = ToLowerCopy(name);

    // Case-insensitive prefix detection: col_, COL_, ucx_, UCX_.
    // Additionally, any node whose name contains "walkable" is treated as
    // a collider node even without the standard prefix (so authoring tools
    // can label terrain-like ramps simply as "Walkable_Ramp" etc.).
    const bool startsWithCol = lowerName.rfind("col_", 0) == 0;
    const bool startsWithUcx = lowerName.rfind("ucx_", 0) == 0;
    const bool nameHasWalkable = lowerName.find("walkable") != std::string::npos;
    const bool isColliderNode = startsWithCol || startsWithUcx || nameHasWalkable;

    if (isColliderNode)
    {
        ColliderNodeInfo info;
        info.Name = name;
        // Use mesh-based (UCX/convex) geometry for any explicit UCX prefix,
        // and also for walkable colliders without a UCX prefix so that ramps
        // expose their actual sloped surface to ground raycasts (instead of
        // a coarse axis-aligned bounding box that would float the player on
        // top of the slope).
        info.IsUCX = startsWithUcx || (nameHasWalkable && !startsWithCol);
        info.TargetRenderMeshName = info.IsUCX ? ParseUcxTargetRenderMeshName(name) : std::string{};

        InspectColliderTransform(worldTransform, info.HasNegativeScale, info.HasNonUnitScale);
        CollectColliderNodeGeometry(node, scene, worldTransform, info, outColliderMeshes);
        ComputeColliderBounds(info);
        info.IsConvex = info.IsUCX ? IsConvexMesh(info.Vertices, info.Indices) : false;

        if (nameHasWalkable)
        {
            info.IsWalkable     = true;
            info.BlocksMovement = true;
            info.IsTrigger      = false;
        }
        else if (lowerName.find("trigger") != std::string::npos)
        {
            info.IsWalkable     = false;
            info.BlocksMovement = false;
            info.IsTrigger      = true;
        }
        else
        {
            info.IsWalkable     = false;
            info.BlocksMovement = true;
            info.IsTrigger      = false;
        }

        if (!info.Vertices.empty() && !info.Indices.empty())
        {
            m_ColliderNodes.push_back(info);

            OutputDebugStringA(("[Model] Collider node: \"" + name +
                "\" verts=" + std::to_string(info.Vertices.size()) +
                " tris=" + std::to_string(info.Indices.size() / 3) +
                " target=\"" + info.TargetRenderMeshName + "\"" +
                (info.IsUCX ? " [ucx]" : " [col]") +
                (info.IsConvex ? " [convex]" : (info.IsUCX ? " [non-convex]" : "")) +
                (info.IsWalkable ? " [walkable]" : "") +
                (info.IsTrigger  ? " [trigger]"  : "") +
                (info.BlocksMovement ? " [blocking]" : "") + "\n").c_str());

            if (info.IsUCX && !info.IsConvex)
            {
                OutputDebugStringA(("[Model][Warning] UCX collider must be convex. Split it into multiple UCX parts. Node=\"" +
                    name + "\"\n").c_str());
            }
            if (info.HasNegativeScale)
            {
                OutputDebugStringA(("[Model][Warning] UCX collider has negative scale in imported transform. Apply transforms in Blender. Node=\"" +
                    name + "\"\n").c_str());
            }
            else if (info.IsUCX && info.HasNonUnitScale)
            {
                OutputDebugStringA(("[Model][Warning] UCX collider has non-unit scale in imported transform. Apply transforms in Blender. Node=\"" +
                    name + "\"\n").c_str());
            }
        }
        return;
    }

    for (unsigned int i = 0; i < node->mNumChildren; i++)
        CollectColliderMeshIndices(node->mChildren[i], scene, worldTransform, outColliderMeshes);
}

// ---- Collect per-mesh node bindings from node tree (replaces aiProcess_PreTransformVertices) ----
static void CollectMeshNodeBindings(const aiNode* node,
                                    XMMATRIX parentWorld,
                                    const std::unordered_map<std::string, int>& nodeMap,
                                    std::unordered_map<unsigned int, MeshNodeBinding>& out)
{
    const XMMATRIX local = AiToXM(node->mTransformation);
    const XMMATRIX world = local * parentWorld;

    int nodeIndex = -1;
    const std::string nodeName = node->mName.C_Str();
    auto nit = nodeMap.find(nodeName);
    if (nit != nodeMap.end())
        nodeIndex = nit->second;

    for (unsigned int i = 0; i < node->mNumMeshes; i++)
    {
        MeshNodeBinding binding;
        binding.LocalTransform = local;
        binding.WorldTransform = world;
        binding.NodeIndex = nodeIndex;
        binding.NodeName = nodeName;
        out[node->mMeshes[i]] = binding;
    }

    for (unsigned int i = 0; i < node->mNumChildren; i++)
        CollectMeshNodeBindings(node->mChildren[i], world, nodeMap, out);
}

// ---- LoadFromFile ----
bool Model::LoadFromFile(const std::string& filepath, ID3D11Device* device, bool staticModel)
{
    m_SubMeshes.clear();
    m_Bones.clear();
    m_BoneMap.clear();
    m_Nodes.clear();
    m_NodeMap.clear();
    m_AnimClips.clear();
    m_ActiveClipName.clear();
    m_Skins.clear();
    m_SubMeshBounds.clear();
    m_BoundsSampleY.clear();
    m_GroundContactYValid = false;
    m_GroundContactY = 0.0f;
    m_ColliderNodes.clear();
    m_SubMeshBindings.clear();
    m_RigidNodeBoneMap.clear();
    m_NodeBindModelTransforms.clear();
    m_NodePoseModelTransforms.clear();
    m_NodePoseValid = false;
    m_HasEmbeddedTex = false;
    m_HasSkinning = false;
    m_MirrorLocalXOnDraw = false;
    m_AnimTime = 0.0f;
    m_AnimPaused = false;
    m_DebugHorseModel = IsHorseDebugPath(filepath);
    m_HasLoggedHorsePose = false;
    m_BoundsMin = {  FLT_MAX,  FLT_MAX,  FLT_MAX };
    m_BoundsMax = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

    // .obj dosyalari icin native OBJ+MTL loader kullan
    {
        std::string ext;
        auto dot = filepath.rfind('.');
        if (dot != std::string::npos)
        {
            ext = filepath.substr(dot + 1);
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        }
        if (ext == "obj")
            return LoadFromObjFile(filepath, device);
        if (ext == "fbx")
            m_MirrorLocalXOnDraw = true;
    }

    Assimp::Importer importer;
    const aiScene* scene = nullptr;

    unsigned int baseFlags = kAssimpModelImportFlags;

    // Sifreli dosya kontrolu: ilk 4 byte HMSH magic mi?
    if (AssetCrypto::IsEncrypted(filepath))
    {
        auto decrypted = AssetCrypto::DecryptFile(filepath);
        if (decrypted.empty())
        {
            OutputDebugStringA("[Model] Sifre cozme basarisiz\n");
            return false;
        }

        // Uzantidan format hint al
        std::string hint = "fbx";
        auto dot = filepath.rfind('.');
        if (dot != std::string::npos) hint = filepath.substr(dot + 1);

        scene = importer.ReadFileFromMemory(
            decrypted.data(), decrypted.size(),
            baseFlags,
            hint.c_str());
    }
    else
    {
        scene = importer.ReadFile(filepath, baseFlags);
    }

    if (!scene || !scene->mRootNode || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE))
    {
        OutputDebugStringA("[Model] Assimp hata: ");
        OutputDebugStringA(importer.GetErrorString());
        OutputDebugStringA("\n");
        return false;
    }

    StoreMat(m_GlobalInvTransform, XMMatrixInverse(nullptr, AiToXM(scene->mRootNode->mTransformation)));
    BuildSkeleton(scene->mRootNode, -1);
    RefreshBindPoseNodeTransforms();

    // Collect "col_" / "UCX_" collider nodes before processing meshes
    std::unordered_map<unsigned int, bool> colliderMeshIndices;
    CollectColliderMeshIndices(scene->mRootNode, scene, XMMatrixIdentity(), colliderMeshIndices);

    // Build per-mesh world transforms for static models (replaces PreTransformVertices)
    // NOTE: Skinli olmayan mesh'ler (orn. atin uzerindeki eyer, kosum takimi)
    // icin de node hiyerarsi transformu uygulanmali; aksi halde mesh'ler
    // skeleton'in pivotunda (cogunlukla origin/zemin altinda) kalir ve "atin
    // icine gomulmus eyer" gibi gorunur. Bu yuzden meshWorldTransforms'u
    // staticModel bayragindan bagimsiz olarak topluyoruz; her mesh icin
    // mNumBones==0 ise transformu uygulayacagiz.
    std::unordered_map<unsigned int, MeshNodeBinding> meshNodeBindings;
    CollectMeshNodeBindings(scene->mRootNode, XMMatrixIdentity(), m_NodeMap, meshNodeBindings);

    // Companion .mtl dosyasini yukle
    auto companionMtl = ParseCompanionMtl(filepath);
    auto modelDir = std::filesystem::path(filepath).parent_path();

    // Vegetation klasor algilamasi: assets/Objects/{grasses,bushes,trees,plants,foliage}
    // altindan yuklenen modellerde malzeme adi "grass/leaf/tree" gibi anahtar kelimeleri
    // icermese de (orn. "Material.001") foliage gibi davranilmali; yoksa alpha-cutout
    // kartlari kagit/dikdortgen seklinde (single-sided + opaque) goruluyor.
    bool isVegetationFolder = false;
    bool isGrassesFolder = false;
    const bool isAnimalModelFolder = IsAnimalModelPath(filepath);
    const auto animalImplicitDiffuse = isAnimalModelFolder
        ? FindImplicitDiffuseTexture(std::filesystem::path(filepath).parent_path())
        : std::filesystem::path{};
    {
        auto p = std::filesystem::path(filepath);
        std::string lowerFilepath = ToLowerCopy(filepath);
        if (lowerFilepath.find("objects\\grasses") != std::string::npos ||
            lowerFilepath.find("objects/grasses") != std::string::npos)
        {
            isGrassesFolder = true;
        }

        for (auto it = p.begin(); it != p.end(); ++it)
        {
            std::string seg = it->string();
            std::transform(seg.begin(), seg.end(), seg.begin(), ::tolower);
            if (seg == "grasses" || seg == "bushes" || seg == "trees" ||
                seg == "plants"  || seg == "foliage")
            {
                isVegetationFolder = true;
                break;
            }
        }
        if (isVegetationFolder)
            OutputDebugStringA(("[Model] Vegetation klasor algilandi -> tum submesh'ler "
                "AlphaClip + DoubleSided varsayilani aliyor: " + filepath + "\n").c_str());
        if (isGrassesFolder)
            OutputDebugStringA(("[Model] Grasses ozel durumu aktif, texture override edilecek: " + filepath + "\n").c_str());
        if (isAnimalModelFolder)
            OutputDebugStringA(("[Model] Animal/cat model klasoru algilandi -> diffuse fallback + matte material aktif: " + filepath + "\n").c_str());
        if (isAnimalModelFolder && !animalImplicitDiffuse.empty())
            OutputDebugStringA(("[Model] Animal diffuse override bulundu: " + animalImplicitDiffuse.string() + "\n").c_str());
    }

    bool hasAnim = scene->mNumAnimations > 0;
    m_Skins.resize(scene->mNumMeshes);
    std::unordered_set<std::string> renderMeshNamesLower;
    renderMeshNamesLower.reserve(scene->mNumMeshes * 2 + 1);
    renderMeshNamesLower.insert(ToLowerCopy(std::filesystem::path(filepath).stem().string()));

    // Pre-scan: model icerisinde kemikli mesh var mi? (GPU skinning karari)
    bool anyBones = false;
    for (unsigned int i = 0; i < scene->mNumMeshes; i++)
        if (!colliderMeshIndices.count(i) && scene->mMeshes[i]->mNumBones > 0)
        { anyBones = true; break; }

    if (m_DebugHorseModel)
    {
        OutputDebugStringA(("[HorseDebug] Import rootGlobalInv=" +
            MatrixToString(m_GlobalInvTransform) +
            " anyBones=" + std::to_string(anyBones ? 1 : 0) +
            " anims=" + std::to_string(scene->mNumAnimations) + "\n").c_str());
    }

    for (unsigned int i = 0; i < scene->mNumMeshes; i++)
    {
        aiMesh* mesh = scene->mMeshes[i];

        // Skip meshes that belong to collider nodes (col_ / UCX_ prefix)
        if (colliderMeshIndices.count(i))
            continue;

        // --- 1) Material bilgilerini al ---
        aiColor4D matDiffuse(1, 1, 1, 1);
        aiMaterial* mat = nullptr;
        if (mesh->mMaterialIndex < scene->mNumMaterials)
        {
            mat = scene->mMaterials[mesh->mMaterialIndex];
            mat->Get(AI_MATKEY_COLOR_DIFFUSE, matDiffuse);

            // Diffuse siyahsa PBR base color dene
            if (matDiffuse.r < 0.01f && matDiffuse.g < 0.01f && matDiffuse.b < 0.01f)
            {
                aiColor4D baseColor;
                if (mat->Get(AI_MATKEY_BASE_COLOR, baseColor) == AI_SUCCESS)
                    matDiffuse = baseColor;
            }
            // Hala siyahsa ambient dene
            if (matDiffuse.r < 0.01f && matDiffuse.g < 0.01f && matDiffuse.b < 0.01f)
            {
                aiColor4D ambient;
                if (mat->Get(AI_MATKEY_COLOR_AMBIENT, ambient) == AI_SUCCESS &&
                    (ambient.r > 0.01f || ambient.g > 0.01f || ambient.b > 0.01f))
                    matDiffuse = ambient;
            }
            // Metalik PBR: Blender Principled BSDF Metallic~1 oldugunda
            // diffuse siyah olur, asil renk specular kanalinda saklanir
            if (matDiffuse.r < 0.01f && matDiffuse.g < 0.01f && matDiffuse.b < 0.01f)
            {
                aiColor4D specColor;
                if (mat->Get(AI_MATKEY_COLOR_SPECULAR, specColor) == AI_SUCCESS &&
                    (specColor.r > 0.01f || specColor.g > 0.01f || specColor.b > 0.01f))
                    matDiffuse = specColor;
            }
            // Emissive kanalini dene
            if (matDiffuse.r < 0.01f && matDiffuse.g < 0.01f && matDiffuse.b < 0.01f)
            {
                aiColor4D emissive;
                if (mat->Get(AI_MATKEY_COLOR_EMISSIVE, emissive) == AI_SUCCESS &&
                    (emissive.r > 0.01f || emissive.g > 0.01f || emissive.b > 0.01f))
                    matDiffuse = emissive;
            }
            // Tum renk kaynaklari siyahsa acik gri fallback
            if (matDiffuse.r < 0.01f && matDiffuse.g < 0.01f && matDiffuse.b < 0.01f)
                matDiffuse = aiColor4D(0.8f, 0.8f, 0.8f, 1.0f);
        }

        // --- 2) Texture'u ONCE yukle (vertex color kararina etki eder) ---
        SubMesh sub;
        sub.IndexCount = 0;
        sub.SkinIndex = i;
        sub.MeshName = mesh->mName.C_Str();
        ImportedSubMeshBinding binding;
        binding.SourceBoneCount = mesh->mNumBones;

        auto bit = meshNodeBindings.find(i);
        if (bit != meshNodeBindings.end())
        {
            binding.NodeIndex = bit->second.NodeIndex;
            binding.NodeName = bit->second.NodeName;
            StoreMat(binding.LocalTransform, bit->second.LocalTransform);
            StoreMat(binding.BindWorldTransform, bit->second.WorldTransform);

            XMMATRIX bindModel = bit->second.WorldTransform;
            if (anyBones)
                bindModel = bindModel * LoadMat(m_GlobalInvTransform);
            StoreMat(binding.BindModelTransform, bindModel);
        }
        else
        {
            binding.LocalTransform = Identity4x4();
            binding.BindWorldTransform = Identity4x4();
            binding.BindModelTransform = Identity4x4();
        }

        if (!sub.MeshName.empty())
            renderMeshNamesLower.insert(ToLowerCopy(sub.MeshName));
        if (!binding.NodeName.empty())
            renderMeshNamesLower.insert(ToLowerCopy(binding.NodeName));
        sub.IsAnimalMaterial = isAnimalModelFolder;

        std::string requestedTexPath; // path string from material (for logging / fallback decisions)
        bool textureRequested = false;

        if (mat)
        {
            aiString matName;
            mat->Get(AI_MATKEY_NAME, matName);
            sub.MaterialName = matName.C_Str();

            std::string matNameLower = sub.MaterialName;
            std::transform(matNameLower.begin(), matNameLower.end(), matNameLower.begin(), ::tolower);
            sub.IsBarkMaterial = (matNameLower.find("bark") != std::string::npos ||
                                  matNameLower.find("trunk") != std::string::npos ||
                                  matNameLower.find("wood") != std::string::npos ||
                                  matNameLower.find("stem") != std::string::npos);

            // Default PBR
            if (mat->Get(AI_MATKEY_METALLIC_FACTOR, sub.Metallic) != AI_SUCCESS) sub.Metallic = 0.0f;
            if (mat->Get(AI_MATKEY_ROUGHNESS_FACTOR, sub.Roughness) != AI_SUCCESS) sub.Roughness = 0.5f;
            if (mat->Get(AI_MATKEY_SHININESS, sub.Specular) != AI_SUCCESS) sub.Specular = 0.5f;

            aiString roughTexPath;
            bool hasRoughnessTex = (mat->GetTexture(aiTextureType_DIFFUSE_ROUGHNESS, 0, &roughTexPath) == AI_SUCCESS ||
                                    mat->GetTexture(aiTextureType_UNKNOWN, 1, &roughTexPath) == AI_SUCCESS ||
                                    mat->GetTexture(aiTextureType_SHININESS, 0, &roughTexPath) == AI_SUCCESS);

            if (sub.IsBarkMaterial)
            {
                sub.Metallic = 0.0f; // Metallic = 0 for bark
                sub.Roughness = 0.9f; // Default fallback for bark
                sub.Specular = 0.15f; // Reduce specular

                // Ensure shader doesn't invert roughness incorrectly if custom logic existed
                // For bark, we ensure base roughness is high. 
            }

            if (isAnimalModelFolder)
            {
                sub.Metallic = 0.0f;
                sub.Roughness = (std::max)(sub.Roughness, 0.82f);
                sub.Specular = (std::min)(sub.Specular, 0.18f);
            }

            char barkLog[256];
            snprintf(barkLog, sizeof(barkLog), "[PBR] Material='%s', bark=%d, met=%.2f, rough=%.2f, spec=%.2f, roughTex=%d\n",
                     sub.MaterialName.c_str(), sub.IsBarkMaterial, sub.Metallic, sub.Roughness, sub.Specular, hasRoughnessTex);
            OutputDebugStringA(barkLog);

            if (hasRoughnessTex)
            {
                std::string rtp = roughTexPath.C_Str();
                auto roughResolved = ResolveTexturePath(rtp, modelDir);
                if (!roughResolved.empty())
                {
                    sub.RoughnessTexture = TryLoadTextureFromDir(rtp, modelDir, device);
                    if (sub.RoughnessTexture)
                        OutputDebugStringA(("[TexLoad] Roughness OK: " + roughResolved.string() + " (Non-Color assumed)\n").c_str());
                }
            }

            aiString texPath;
            bool found = (mat->GetTexture(aiTextureType_DIFFUSE, 0, &texPath) == AI_SUCCESS);
            if (!found) found = (mat->GetTexture(aiTextureType_BASE_COLOR, 0, &texPath) == AI_SUCCESS);
            if (!found) found = (mat->GetTexture(aiTextureType_UNKNOWN, 0, &texPath) == AI_SUCCESS);

            // Grasses klasor override: SADECE materyalin kendi diffuse texture'u
            // yoksa uygulanmali. Aksi halde kendi embedded texture'una sahip
            // modeller (orn. Reeder_02.fbx) atlas alpha'sina dustugu icin
            // alpha-clip ile yaprak siluetleri discard edilip "ince/iskelet"
            // gorunuyor. Sadece basit Grass_and_Plant_*.fbx kartlari atlas'i
            // kullanmak istiyor.
            if (isGrassesFolder && !found)
            {
                texPath = "Grass_and_Plant_Texture.tga";
                found = true;
                OutputDebugStringA(("[TexLoad] Grasses fallback atlas atandi (mat='" +
                    sub.MaterialName + "' icin kendi diffuse'u yok)\n").c_str());
            }
            else if (isGrassesFolder && found)
            {
                OutputDebugStringA(("[TexLoad] Grasses override ATLANDI (mat='" +
                    sub.MaterialName + "' kendi texture'una sahip: '" +
                    std::string(texPath.C_Str()) + "')\n").c_str());
            }

            if (found)
            {
                std::string tp = texPath.C_Str();
                requestedTexPath = tp;
                textureRequested = true;

                OutputDebugStringA(("[TexLoad] Mat='" + sub.MaterialName +
                    "' icin diffuse istek path: '" + tp + "'\n").c_str());

                const aiTexture* embTex = scene->GetEmbeddedTexture(tp.c_str());

                // Fallback 1: Bazi FBX'ler (orn. Reeder_02.fbx) materyalde
                // absolut Windows yolu yazar (C:\Users\...\foo.JPEG) ama asil
                // pixel verisi FBX icine embedded olarak gomulmustur. Assimp
                // GetEmbeddedTexture(path) tam string esitligi arar; o yuzden
                // basename ile manuel olarak embedded texture listesinde tara.
                if (!embTex && scene->mNumTextures > 0)
                {
                    auto extractBase = [](const std::string& s) -> std::string
                    {
                        auto pos = s.find_last_of("/\\");
                        std::string b = (pos == std::string::npos) ? s : s.substr(pos + 1);
                        std::transform(b.begin(), b.end(), b.begin(), ::tolower);
                        return b;
                    };
                    std::string wantBase = extractBase(tp);
                    for (unsigned int ti = 0; ti < scene->mNumTextures; ++ti)
                    {
                        const aiTexture* cand = scene->mTextures[ti];
                        if (!cand) continue;
                        std::string candName = cand->mFilename.C_Str();
                        std::string candBase = extractBase(candName);
                        if (!wantBase.empty() && candBase == wantBase)
                        {
                            embTex = cand;
                            OutputDebugStringA(("[TexLoad] Embedded texture basename ile eslesti: '" +
                                candName + "' (istenen='" + tp + "')\n").c_str());
                            break;
                        }
                    }
                    // Fallback 2: Hicbir basename eslesmedi ama scene'de tek bir
                    // embedded texture var -> onu kullan.
                    if (!embTex && scene->mNumTextures == 1)
                    {
                        embTex = scene->mTextures[0];
                        OutputDebugStringA(("[TexLoad] Tek embedded texture fallback olarak kullanildi (istenen='" +
                            tp + "')\n").c_str());
                    }
                }

                if (embTex)
                {
                    OutputDebugStringA(("[TexLoad] Embedded texture bulundu (hint='" +
                        std::string(embTex->achFormatHint) +
                        "', mWidth=" + std::to_string(embTex->mWidth) +
                        ", mHeight=" + std::to_string(embTex->mHeight) + ")\n").c_str());

                    // Embedded texture icin context kullan ki mipmap zinciri
                    // otomatik olusturulsun. Aksi halde yakin/uzak geciste
                    // monster yuzeyinde karincalanma (minification shimmer).
                    ComPtr<ID3D11DeviceContext> ctx;
                    device->GetImmediateContext(ctx.GetAddressOf());

                    if (embTex->mHeight == 0)
                    {
                        // Once TGA mi diye bak — WIC TGA'yi decode edemez.
                        bool isTga = LooksLikeTGA(embTex);
                        bool decoded = false;
                        if (isTga)
                        {
                            bool tgaAlpha = false;
                            sub.DiffuseTexture = LoadTGAFromMemory(
                                reinterpret_cast<const uint8_t*>(embTex->pcData),
                                embTex->mWidth, device, tgaAlpha);
                            if (sub.DiffuseTexture)
                            {
                                m_HasEmbeddedTex = true;
                                sub.DiffusePath = "<embedded-tga>:" + tp;
                                sub.TextureHasAlpha = tgaAlpha;
                                decoded = true;
                            }
                        }
                        if (!decoded)
                        {
                            HRESULT hr = CreateWICTextureFromMemory(
                                device,
                                ctx.Get(),
                                reinterpret_cast<const uint8_t*>(embTex->pcData),
                                embTex->mWidth,
                                nullptr,
                                sub.DiffuseTexture.ReleaseAndGetAddressOf());
                            if (SUCCEEDED(hr))
                            {
                                m_HasEmbeddedTex = true;
                                sub.DiffusePath = "<embedded>:" + tp;
                                sub.TextureHasAlpha = EmbeddedCompressedHasAlpha(
                                    embTex->pcData, embTex->mWidth);
                                OutputDebugStringA(("[TexLoad] Embedded WIC OK: " + tp +
                                    std::string(sub.TextureHasAlpha ? " [alpha]" : "") + "\n").c_str());
                            }
                            else
                            {
                                char hb[32];
                                std::snprintf(hb, sizeof(hb), "0x%08lX", (unsigned long)hr);
                                OutputDebugStringA(("[TexLoad][ERR] Embedded WIC decode FAIL hr=" +
                                    std::string(hb) + " (TGA degil mi? hint='" +
                                    std::string(embTex->achFormatHint) + "')\n").c_str());
                            }
                        }
                    }
                    else
                    {
                        // Raw BGRA embedded: full mip chain elle kurup GenerateMips ile doldur.
                        const UINT w = embTex->mWidth;
                        const UINT h = embTex->mHeight;
                        UINT maxDim = (w > h) ? w : h;
                        UINT mipLevels = 1;
                        while ((maxDim >> mipLevels) > 0) ++mipLevels;

                        D3D11_TEXTURE2D_DESC td{};
                        td.Width              = w;
                        td.Height             = h;
                        td.MipLevels          = mipLevels;
                        td.ArraySize          = 1;
                        td.Format             = DXGI_FORMAT_B8G8R8A8_UNORM;
                        td.SampleDesc.Count   = 1;
                        td.Usage              = D3D11_USAGE_DEFAULT;
                        td.BindFlags          = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
                        td.MiscFlags          = D3D11_RESOURCE_MISC_GENERATE_MIPS;

                        ComPtr<ID3D11Texture2D> tex2d;
                        if (SUCCEEDED(device->CreateTexture2D(&td, nullptr, &tex2d)))
                        {
                            // Top mip'e data yukle, sonra GenerateMips cagir.
                            ctx->UpdateSubresource(tex2d.Get(), 0, nullptr,
                                embTex->pcData, w * 4, 0);

                            if (SUCCEEDED(device->CreateShaderResourceView(tex2d.Get(), nullptr,
                                sub.DiffuseTexture.ReleaseAndGetAddressOf())))
                            {
                                ctx->GenerateMips(sub.DiffuseTexture.Get());
                                m_HasEmbeddedTex = true;
                                sub.DiffusePath = "<embedded-raw>:" + tp;
                                sub.TextureHasAlpha = EmbeddedRawBGRAHasAlpha(embTex->pcData, w, h);
                                OutputDebugStringA(("[TexLoad] Embedded raw OK (mipped): " + tp +
                                    std::string(sub.TextureHasAlpha ? " [alpha]" : "") + "\n").c_str());
                            }
                        }
                    }
                }
                else
                {
                    auto resolved = ResolveTexturePath(tp, modelDir);
                    if (!resolved.empty())
                        OutputDebugStringA(("[TexLoad] External resolve: '" + tp +
                            "' -> '" + resolved.string() + "' (exists=yes)\n").c_str());
                    else
                        OutputDebugStringA(("[TexLoad][WARN] External resolve BASARISIZ: '" + tp +
                            "' modelDir='" + modelDir.string() +
                            "' — dosya diskte yok. Atlas (.tga vs.) eksik mi?\n").c_str());

                    sub.DiffuseTexture = TryLoadTextureFromDir(tp, modelDir, device);
                    if (sub.DiffuseTexture)
                    {
                        m_HasEmbeddedTex = true;
                        if (!resolved.empty()) sub.DiffusePath = resolved.string();
                        else                   sub.DiffusePath = tp;
                        OutputDebugStringA(("[TexLoad] External OK: " + sub.DiffusePath + "\n").c_str());
                    }
                    else
                    {
                        OutputDebugStringA(("[TexLoad][ERR] External texture yuklenemedi: '" + tp +
                            "' (dosya bulunamadi veya decode edilemedi)\n").c_str());
                    }
                }
            }

            // Companion .mtl fallback
            if (!sub.DiffuseTexture && !companionMtl.empty())
            {
                aiString matName;
                mat->Get(AI_MATKEY_NAME, matName);
                std::string matNameStr = matName.C_Str();
                auto mtlIt = companionMtl.find(matNameStr);
                if (mtlIt != companionMtl.end() && !mtlIt->second.texFile.empty())
                {
                    sub.DiffuseTexture = TryLoadTextureFromDir(
                        mtlIt->second.texFile, modelDir, device);
                    if (sub.DiffuseTexture)
                    {
                        m_HasEmbeddedTex = true;
                        textureRequested = true;
                        requestedTexPath = mtlIt->second.texFile;
                        auto resolved = ResolveTexturePath(mtlIt->second.texFile, modelDir);
                        if (!resolved.empty()) sub.DiffusePath = resolved.string();
                        else                   sub.DiffusePath = mtlIt->second.texFile;
                        OutputDebugStringA(("[Model] MTL fallback texture yuklendi: " +
                            mtlIt->second.texFile + " (mat: " + matNameStr + ")\n").c_str());
                    }
                }
            }
        }

        if (isAnimalModelFolder && !animalImplicitDiffuse.empty())
        {
            auto animalTexture = CachedLoadWIC(animalImplicitDiffuse, device);
            if (animalTexture)
            {
                sub.DiffuseTexture = animalTexture;
                sub.DiffusePath = animalImplicitDiffuse.string();
                sub.TextureMissing = false;
                sub.TextureHasAlpha = false;
                textureRequested = true;
                requestedTexPath = animalImplicitDiffuse.filename().string();
                matDiffuse = aiColor4D(1.0f, 1.0f, 1.0f, matDiffuse.a);
                OutputDebugStringA(("[TexLoad] Animal diffuse texture zorlandi: " +
                    sub.DiffusePath + " (mat='" + sub.MaterialName + "')\n").c_str());
            }
        }

        if (!sub.DiffuseTexture)
        {
            const auto implicitDiffuse = FindImplicitDiffuseTexture(modelDir);
            if (!implicitDiffuse.empty())
            {
                sub.DiffuseTexture = CachedLoadWIC(implicitDiffuse, device);
                if (sub.DiffuseTexture)
                {
                    m_HasEmbeddedTex = true;
                    textureRequested = true;
                    requestedTexPath = implicitDiffuse.filename().string();
                    sub.DiffusePath = implicitDiffuse.string();
                    OutputDebugStringA(("[TexLoad] Implicit diffuse texture kullanildi: " +
                        sub.DiffusePath + " (mat='" + sub.MaterialName + "')\n").c_str());
                }
            }
        }

        // --- 2b) Alpha-mode + magenta debug fallback ---
        std::string matNameLower = sub.MaterialName;
        std::string meshNameLower = sub.MeshName;
        std::transform(matNameLower.begin(), matNameLower.end(), matNameLower.begin(), ::tolower);
        std::transform(meshNameLower.begin(), meshNameLower.end(), meshNameLower.begin(), ::tolower);

        // Foliage/leaf/tree material naming convention => default AlphaClip + double-sided.
        // Klasor adi vegetation ise (grasses/bushes/trees/plants/foliage) malzeme adi ne
        // olursa olsun foliage davranisini zorla — boylece "Material.001" gibi generic
        // adlandirmali FBX exportlari da kart yerine bitki gibi gorunur.
        sub.Mode         = GuessAlphaModeFromName(matNameLower, meshNameLower);
        if (isVegetationFolder)
            sub.Mode = AlphaMode::AlphaClip;
        // Cutoff: vegetation icin orta-dusuk cutoff = 0.15. Cok dusuk cutoff
        // (0.03) ince yaprak siluetlerini koruyor ama mip zinciri alpha
        // kanalini erittikce yapraklarin "delik delik / silik" gorunmesine
        // sebep oluyordu. 0.15 + shader -1 mip bias birlikte daha dolgun
        // bir yaprak silueti verir. Foliage olmayan AlphaClip icin 0.5.
        sub.AlphaCutoff  = isVegetationFolder ? 0.15f : 0.5f;
        sub.DoubleSided  = (sub.Mode == AlphaMode::AlphaClip);
        sub.IsVegetation = isVegetationFolder ||
                           (sub.Mode == AlphaMode::AlphaClip &&
                            (matNameLower.find("leaf") != std::string::npos ||
                             matNameLower.find("grass") != std::string::npos ||
                             matNameLower.find("foliage") != std::string::npos ||
                             matNameLower.find("plant") != std::string::npos ||
                             matNameLower.find("bush") != std::string::npos ||
                             matNameLower.find("tree") != std::string::npos));

        if (sub.IsVegetation)
        {
            sub.Metallic = 0.0f;
            sub.Roughness = (std::max)(sub.Roughness, 0.85f);
            sub.Specular = (std::min)(sub.Specular, 0.12f);
        }

        // Probe alpha channel: external textures use the file path, embedded
        // textures already set TextureHasAlpha during load. If the texture has
        // real cutout pixels, force AlphaClip even when the material name
        // doesn't hint at foliage (covers FBX exports with generic names like
        // "Material.001").
        if (sub.DiffuseTexture && !sub.TextureHasAlpha && !sub.DiffusePath.empty()
            && sub.DiffusePath.rfind("<embedded", 0) != 0)
        {
            std::filesystem::path absPath(sub.DiffusePath);
            if (std::filesystem::exists(absPath))
                sub.TextureHasAlpha = ImageHasAlpha(absPath);
        }
        if (sub.TextureHasAlpha && sub.Mode == AlphaMode::Opaque)
        {
            sub.Mode        = AlphaMode::AlphaClip;
            sub.DoubleSided = true;
        }

        // Texture istendi ama bulunamadi -> magenta debug texture
        if (textureRequested && !sub.DiffuseTexture)
        {
            sub.DiffuseTexture = GetMagentaDebugSRV(device);
            sub.TextureMissing = true;
            sub.DiffusePath    = requestedTexPath; // log original request path
            OutputDebugStringA(("[Model][MISSING TEX] mat='" + sub.MaterialName +
                "' requested='" + requestedTexPath + "' -> magenta fallback\n").c_str());
        }

        if (isAnimalModelFolder && sub.DiffuseTexture && !mesh->mTextureCoords[0])
        {
            OutputDebugStringA(("[TexLoad] Animal texture var ama UV yok; gri fallback kullaniliyor (mat='" +
                sub.MaterialName + "')\n").c_str());
            sub.DiffuseTexture.Reset();
            sub.DiffusePath.clear();
            sub.TextureMissing = false;
            sub.TextureHasAlpha = false;
            matDiffuse = aiColor4D(0.62f, 0.62f, 0.60f, 1.0f);
        }
        else if (isAnimalModelFolder && !sub.DiffuseTexture)
        {
            matDiffuse = aiColor4D(0.62f, 0.62f, 0.60f, 1.0f);
        }

        sub.HasDiffuseTexture = (sub.DiffuseTexture != nullptr);

        // Per-mesh debug summary
        const char* alphaStr = (sub.Mode == AlphaMode::AlphaClip)  ? "AlphaClip"
                             : (sub.Mode == AlphaMode::AlphaBlend) ? "AlphaBlend"
                             : "Opaque";
        OutputDebugStringA(("[Model][Mesh] name='" + sub.MeshName +
            "' mat='" + sub.MaterialName +
            "' diffuse='" + sub.DiffusePath +
            "' texAlpha=" + (sub.TextureHasAlpha ? "yes" : "no") +
            " alphaMode=" + alphaStr +
            " cull=" + (sub.DoubleSided ? "NONE" : "BACK") +
            (sub.TextureMissing ? " [MISSING]" : "") + "\n").c_str());

        bool textureLoaded = (sub.DiffuseTexture != nullptr);

        // --- 3) Vertex'leri olustur (texture durumuna gore renk sec) ---
        // Pre-compute mesh transform: kemiksiz submesh'lere uygulanacak.
        // Onemli: skinli model icin globalInvTransform ile carpiyoruz —
        // skinned mesh'ler de boneFinal icinde gInv kullanildigi icin ayni
        // model-space'e oturur, yoksa eyer/kosum takimi gibi statik parcalar
        // farkli bir uzayda kalip atin icine gomulmus gibi gorunur.
        XMMATRIX meshXform = XMMatrixIdentity();
        bool hasMeshXform = false;
        bool usesRigidNodeBinding = false;
        if (anyBones && mesh->mNumBones == 0 && binding.NodeIndex >= 0)
        {
            // Legacy/global palette entry is kept for debug/API compatibility;
            // the actual GPU weights below use a submesh-local rigid palette.
            usesRigidNodeBinding = (EnsureRigidNodeBone(binding.NodeIndex) >= 0);
            binding.UsesRigidNodeBinding = usesRigidNodeBinding;
        }

        const bool applyNodeTransform = staticModel || (mesh->mNumBones == 0 && !usesRigidNodeBinding);
        if (applyNodeTransform)
        {
            if (bit != meshNodeBindings.end())
            {
                meshXform = bit->second.WorldTransform;
                if (anyBones && mesh->mNumBones == 0)
                {
                    // Skinli sahne icindeki statik mesh: bone'larla ayni uzaya
                    // gel ki at uzerindeki eyer dogru noktada otursun.
                    meshXform = meshXform * LoadMat(m_GlobalInvTransform);
                }
                hasMeshXform = true;
            }
        }

        std::vector<Vertex> vertices;
        vertices.reserve(mesh->mNumVertices);
        for (unsigned int v = 0; v < mesh->mNumVertices; v++)
        {
            Vertex vert{};
            vert.Position = { mesh->mVertices[v].x, mesh->mVertices[v].y, mesh->mVertices[v].z };
            if (mesh->HasNormals())
                vert.Normal = { mesh->mNormals[v].x, mesh->mNormals[v].y, mesh->mNormals[v].z };

            if (hasMeshXform)
            {
                XMVECTOR p = XMLoadFloat3(&vert.Position);
                p = XMVector3TransformCoord(p, meshXform);
                XMStoreFloat3(&vert.Position, p);
                if (mesh->HasNormals())
                {
                    XMVECTOR n = XMLoadFloat3(&vert.Normal);
                    n = XMVector3Normalize(XMVector3TransformNormal(n, meshXform));
                    XMStoreFloat3(&vert.Normal, n);
                }
            }

            if (mesh->mTextureCoords[0])
                vert.TexCoord = { mesh->mTextureCoords[0][v].x, mesh->mTextureCoords[0][v].y };
            // Vertex color: per-vertex > texture yuklendiyse beyaz > material diffuse
            if (textureLoaded && isAnimalModelFolder)
                vert.Color = { 1.0f, 1.0f, 1.0f, 1.0f };
            else if (mesh->mColors[0])
                vert.Color = { mesh->mColors[0][v].r, mesh->mColors[0][v].g, mesh->mColors[0][v].b, mesh->mColors[0][v].a };
            else if (textureLoaded)
                vert.Color = { 1.0f, 1.0f, 1.0f, 1.0f };
            else
                vert.Color = { matDiffuse.r, matDiffuse.g, matDiffuse.b, matDiffuse.a };
            vertices.push_back(vert);
        }

        m_Skins[i].OrigVerts = vertices;
        std::vector<Vertex> boundsVerts = vertices;
        if (usesRigidNodeBinding)
        {
            const XMMATRIX bindModel = LoadMat(binding.BindModelTransform);
            for (auto& vtx : boundsVerts)
            {
                XMVECTOR p = XMLoadFloat3(&vtx.Position);
                p = XMVector3TransformCoord(p, bindModel);
                XMStoreFloat3(&vtx.Position, p);
                if (mesh->HasNormals())
                {
                    XMVECTOR n = XMLoadFloat3(&vtx.Normal);
                    n = XMVector3Normalize(XMVector3TransformNormal(n, bindModel));
                    XMStoreFloat3(&vtx.Normal, n);
                }
            }
        }
        ExpandBounds(boundsVerts);
        if (mesh->HasBones())
        {
            m_Skins[i].BoneWeights.resize(mesh->mNumVertices);
            LoadBones(mesh, i);
        }
        else if (usesRigidNodeBinding)
        {
            SkinBoneInfo rigidBone;
            rigidBone.Name = binding.NodeName;
            StoreMat(rigidBone.Offset, XMMatrixIdentity());
            StoreMat(rigidBone.Final, XMMatrixIdentity());
            rigidBone.NodeIndex = binding.NodeIndex;
            rigidBone.UseOffset = false;

            binding.RigidBoneIndex = static_cast<int>(m_Skins[i].Bones.size());
            m_Skins[i].Bones.push_back(rigidBone);

            auto& weights = m_Skins[i].BoneWeights;
            weights.resize(mesh->mNumVertices);
            for (auto& bw : weights)
                bw.Add(binding.RigidBoneIndex, 1.0f);
        }

        std::vector<UINT> indices;
        for (unsigned int f = 0; f < mesh->mNumFaces; f++)
            for (unsigned int j = 0; j < mesh->mFaces[f].mNumIndices; j++)
                indices.push_back(mesh->mFaces[f].mIndices[j]);

        // --- 4) GPU buffer'lari olustur ---
        sub.IndexCount = static_cast<UINT>(indices.size());
        const bool animated = mesh->HasBones() || usesRigidNodeBinding;

        if (anyBones)
        {
            // GPU skinning: SkinnedVertex buffer (DEFAULT usage, GPU'da skinning yapilir)
            sub.IsSkinned = animated;
            sub.IsDynamic = false;

            std::vector<SkinnedVertex> skinnedVerts(vertices.size());
            for (size_t sv = 0; sv < vertices.size(); sv++)
            {
                skinnedVerts[sv].Position = vertices[sv].Position;
                skinnedVerts[sv].Normal   = vertices[sv].Normal;
                skinnedVerts[sv].Color    = vertices[sv].Color;
                skinnedVerts[sv].TexCoord = vertices[sv].TexCoord;
                if (animated && sv < m_Skins[i].BoneWeights.size())
                {
                    const auto& bw = m_Skins[i].BoneWeights[sv];
                    for (int b = 0; b < 4; b++)
                    {
                        skinnedVerts[sv].BoneIDs[b]    = bw.IDs[b];
                        skinnedVerts[sv].BoneWeights[b] = bw.Weights[b];
                    }
                }
                else
                {
                    for (int b = 0; b < 4; b++)
                    {
                        skinnedVerts[sv].BoneIDs[b]    = -1;
                        skinnedVerts[sv].BoneWeights[b] = 0.0f;
                    }
                }
            }

            D3D11_BUFFER_DESC vbd{};
            vbd.ByteWidth = static_cast<UINT>(sizeof(SkinnedVertex) * skinnedVerts.size());
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vbd.Usage     = D3D11_USAGE_DEFAULT;
            D3D11_SUBRESOURCE_DATA vd{}; vd.pSysMem = skinnedVerts.data();
            device->CreateBuffer(&vbd, &vd, &sub.VertexBuffer);
        }
        else
        {
            sub.IsDynamic = false;

            D3D11_BUFFER_DESC vbd{};
            vbd.ByteWidth = static_cast<UINT>(sizeof(Vertex) * vertices.size());
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vbd.Usage     = D3D11_USAGE_DEFAULT;
            D3D11_SUBRESOURCE_DATA vd{}; vd.pSysMem = vertices.data();
            device->CreateBuffer(&vbd, &vd, &sub.VertexBuffer);
        }

        D3D11_BUFFER_DESC ibd{};
        ibd.ByteWidth = static_cast<UINT>(sizeof(UINT) * indices.size());
        ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
        ibd.Usage = D3D11_USAGE_DEFAULT;
        D3D11_SUBRESOURCE_DATA id{}; id.pSysMem = indices.data();
        device->CreateBuffer(&ibd, &id, &sub.IndexBuffer);

        m_SubMeshBindings.push_back(binding);
        m_SubMeshes.push_back(std::move(sub));
        if (m_DebugHorseModel)
            LogHorseSubMeshDebug(m_SubMeshes.size() - 1);
    }

    for (auto& colliderNode : m_ColliderNodes)
    {
        if (!colliderNode.IsUCX)
        {
            colliderNode.NameMatched = true;
            continue;
        }

        const std::string targetLower = ToLowerCopy(colliderNode.TargetRenderMeshName);
        colliderNode.NameMatched = targetLower.empty() ||
                                   renderMeshNamesLower.count(targetLower) > 0;

        if (!colliderNode.NameMatched)
        {
            OutputDebugStringA(("[Model][Warning] UCX collider target does not match any render mesh. Node=\"" +
                colliderNode.Name + "\" target=\"" + colliderNode.TargetRenderMeshName +
                "\" expected pattern UCX_[RenderMeshName]_[Index]\n").c_str());
        }
    }

    if (hasAnim) LoadAnim(scene);
    RefreshBindPoseBoneTransforms();
    m_HasSkinning = anyBones;

    OutputDebugStringA(("[Model] Yuklendi: " + filepath + " (" +
        std::to_string(m_SubMeshes.size()) + " mesh, " +
        std::to_string(m_ColliderNodes.size()) + " collider nodes, " +
        std::to_string(m_Bones.size()) + " bone, " +
        std::to_string(m_AnimClips.empty() ? 0 : m_AnimClips.begin()->second.Channels.size()) + " ch, tex=" +
        (m_HasEmbeddedTex ? "yes" : "no") + ")\n").c_str());
    return true;
}

// ---- Bone loading ----
void Model::LoadBones(const aiMesh* mesh, int idx)
{
    auto& sd = m_Skins[idx];
    sd.Bones.clear();
    std::unordered_map<std::string, int> localBoneMap;

    for (unsigned int b = 0; b < mesh->mNumBones; b++)
    {
        aiBone* bone = mesh->mBones[b];
        std::string name = bone->mName.C_Str();

        int localBi;
        auto localIt = localBoneMap.find(name);
        if (localIt == localBoneMap.end())
        {
            localBi = static_cast<int>(sd.Bones.size());

            SkinBoneInfo skinBone;
            skinBone.Name = name;
            StoreMat(skinBone.Offset, AiToXM(bone->mOffsetMatrix));
            StoreMat(skinBone.Final, XMMatrixIdentity());
            auto nit = m_NodeMap.find(name);
            if (nit != m_NodeMap.end())
                skinBone.NodeIndex = nit->second;
            skinBone.UseOffset = true;

            sd.Bones.push_back(skinBone);
            localBoneMap[name] = localBi;
        }
        else
        {
            localBi = localIt->second;
        }

        // Keep a model-level bone list for legacy callers/debug, but skinning
        // weights use the submesh-local palette above. Different horse parts can
        // share bone names while carrying different offset matrices.
        auto it = m_BoneMap.find(name);
        if (it == m_BoneMap.end())
        {
            int bi = static_cast<int>(m_Bones.size());
            BoneInfo info;
            StoreMat(info.Offset, AiToXM(bone->mOffsetMatrix));
            StoreMat(info.Final, XMMatrixIdentity());
            auto nit = m_NodeMap.find(name);
            if (nit != m_NodeMap.end())
                info.NodeIndex = nit->second;
            info.UseOffset = true;
            m_Bones.push_back(info);
            m_BoneMap[name] = bi;
        }
        else
        {
            int bi = it->second;
            if (m_Bones[bi].NodeIndex < 0)
            {
                auto nit = m_NodeMap.find(name);
                if (nit != m_NodeMap.end())
                    m_Bones[bi].NodeIndex = nit->second;
            }
        }

        for (unsigned int w = 0; w < bone->mNumWeights; w++)
            sd.BoneWeights[bone->mWeights[w].mVertexId].Add(localBi, bone->mWeights[w].mWeight);
    }
}

// ---- Skeleton hierarchy ----
void Model::BuildSkeleton(const aiNode* node, int parent)
{
    SkelNode sn;
    sn.Name = node->mName.C_Str();
    StoreMat(sn.LocalTransform, AiToXM(node->mTransformation));
    sn.Parent = parent;
    int me = static_cast<int>(m_Nodes.size());
    m_NodeMap[sn.Name] = me;
    m_Nodes.push_back(sn);
    if (parent >= 0) m_Nodes[parent].Children.push_back(me);
    for (unsigned int i = 0; i < node->mNumChildren; i++)
        BuildSkeleton(node->mChildren[i], me);
}

void Model::RefreshBindPoseNodeTransforms()
{
    m_NodeBindModelTransforms.clear();
    m_NodeBindModelTransforms.resize(m_Nodes.size(), Identity4x4());
    m_NodePoseModelTransforms = m_NodeBindModelTransforms;

    std::vector<XMMATRIX> globals(m_Nodes.size(), XMMatrixIdentity());
    const XMMATRIX gInv = LoadMat(m_GlobalInvTransform);

    for (size_t i = 0; i < m_Nodes.size(); i++)
    {
        XMMATRIX local = LoadMat(m_Nodes[i].LocalTransform);
        globals[i] = (m_Nodes[i].Parent >= 0)
            ? local * globals[m_Nodes[i].Parent]
            : local;
        StoreMat(m_NodeBindModelTransforms[i], globals[i] * gInv);
    }

    m_NodePoseModelTransforms = m_NodeBindModelTransforms;
    m_NodePoseValid = false;
}

void Model::RefreshBindPoseBoneTransforms()
{
    for (auto& bone : m_Bones)
    {
        XMMATRIX final = XMMatrixIdentity();
        if (bone.NodeIndex >= 0 && bone.NodeIndex < static_cast<int>(m_NodeBindModelTransforms.size()))
        {
            const XMMATRIX nodeModel = LoadMat(m_NodeBindModelTransforms[bone.NodeIndex]);
            final = bone.UseOffset
                ? (LoadMat(bone.Offset) * nodeModel)
                : nodeModel;
        }
        StoreMat(bone.Final, final);
    }

    for (auto& skin : m_Skins)
    {
        for (auto& bone : skin.Bones)
        {
            XMMATRIX final = XMMatrixIdentity();
            if (bone.NodeIndex >= 0 && bone.NodeIndex < static_cast<int>(m_NodeBindModelTransforms.size()))
            {
                const XMMATRIX nodeModel = LoadMat(m_NodeBindModelTransforms[bone.NodeIndex]);
                final = bone.UseOffset
                    ? (LoadMat(bone.Offset) * nodeModel)
                    : nodeModel;
            }
            StoreMat(bone.Final, final);
        }
    }
}

int Model::EnsureRigidNodeBone(int nodeIndex)
{
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_Nodes.size()))
        return -1;

    auto it = m_RigidNodeBoneMap.find(nodeIndex);
    if (it != m_RigidNodeBoneMap.end())
        return it->second;

    BoneInfo info;
    StoreMat(info.Offset, XMMatrixIdentity());
    StoreMat(info.Final, XMMatrixIdentity());
    info.NodeIndex = nodeIndex;
    info.UseOffset = false;

    const int boneIndex = static_cast<int>(m_Bones.size());
    m_Bones.push_back(info);
    m_RigidNodeBoneMap[nodeIndex] = boneIndex;
    return boneIndex;
}

// ---- Animation loading ----
void Model::LoadAnim(const aiScene* scene)
{
    const aiAnimation* a = scene->mAnimations[0];
    AnimClip clip;
    clip.Duration = static_cast<float>(a->mDuration);
    clip.TPS = a->mTicksPerSecond > 0 ? static_cast<float>(a->mTicksPerSecond) : 25.0f;
    clip.Channels.resize(a->mNumChannels);
    for (unsigned int i = 0; i < a->mNumChannels; i++)
    {
        const aiNodeAnim* ch = a->mChannels[i];
        auto& c = clip.Channels[i];
        c.NodeName = ch->mNodeName.C_Str();
        c.Pos.resize(ch->mNumPositionKeys);
        for (unsigned int k = 0; k < ch->mNumPositionKeys; k++) {
            c.Pos[k].Time = static_cast<float>(ch->mPositionKeys[k].mTime);
            auto& v = ch->mPositionKeys[k].mValue;
            c.Pos[k].Val = {v.x, v.y, v.z};
        }
        c.Rot.resize(ch->mNumRotationKeys);
        for (unsigned int k = 0; k < ch->mNumRotationKeys; k++) {
            c.Rot[k].Time = static_cast<float>(ch->mRotationKeys[k].mTime);
            auto& q = ch->mRotationKeys[k].mValue;
            c.Rot[k].Val = {q.x, q.y, q.z, q.w};
        }
        c.Scl.resize(ch->mNumScalingKeys);
        for (unsigned int k = 0; k < ch->mNumScalingKeys; k++) {
            c.Scl[k].Time = static_cast<float>(ch->mScalingKeys[k].mTime);
            auto& v = ch->mScalingKeys[k].mValue;
            c.Scl[k].Val = {v.x, v.y, v.z};
        }
    }
    m_AnimClips["default"] = std::move(clip);
    m_ActiveClipName = "default";
}

// ---- LoadAnimFromFile: dis animasyon dosyasindan klip yukle ----
bool Model::LoadAnimFromFile(const std::string& filepath, const std::string& clipName)
{
    Assimp::Importer importer;
    const aiScene* scene = nullptr;
    unsigned int flags = kAssimpAnimImportFlags;

    // Sifreli dosya kontrolu: ilk 4 byte HMSH magic mi?
    if (AssetCrypto::IsEncrypted(filepath))
    {
        auto decrypted = AssetCrypto::DecryptFile(filepath);
        if (decrypted.empty())
        {
            OutputDebugStringA(("[Model] Animasyon sifre cozme basarisiz: " + filepath + "\n").c_str());
            return false;
        }

        // Uzantidan format hint al
        std::string hint = "fbx";
        auto dot = filepath.rfind('.');
        if (dot != std::string::npos) hint = filepath.substr(dot + 1);

        scene = importer.ReadFileFromMemory(
            decrypted.data(), decrypted.size(),
            flags,
            hint.c_str());
    }
    else
    {
        scene = importer.ReadFile(filepath, flags);
    }

    if (!scene || scene->mNumAnimations == 0)
    {
        OutputDebugStringA(("[Model] Animasyon klibi yuklenemedi: " + filepath + "\n").c_str());
        return false;
    }

    const aiAnimation* a = scene->mAnimations[0];
    AnimClip clip;
    clip.Duration = static_cast<float>(a->mDuration);
    clip.TPS = a->mTicksPerSecond > 0 ? static_cast<float>(a->mTicksPerSecond) : 25.0f;
    clip.Channels.resize(a->mNumChannels);
    for (unsigned int i = 0; i < a->mNumChannels; i++)
    {
        const aiNodeAnim* ch = a->mChannels[i];
        auto& c = clip.Channels[i];
        c.NodeName = ch->mNodeName.C_Str();
        c.Pos.resize(ch->mNumPositionKeys);
        for (unsigned int k = 0; k < ch->mNumPositionKeys; k++) {
            c.Pos[k].Time = static_cast<float>(ch->mPositionKeys[k].mTime);
            auto& v = ch->mPositionKeys[k].mValue;
            c.Pos[k].Val = {v.x, v.y, v.z};
        }
        c.Rot.resize(ch->mNumRotationKeys);
        for (unsigned int k = 0; k < ch->mNumRotationKeys; k++) {
            c.Rot[k].Time = static_cast<float>(ch->mRotationKeys[k].mTime);
            auto& q = ch->mRotationKeys[k].mValue;
            c.Rot[k].Val = {q.x, q.y, q.z, q.w};
        }
        c.Scl.resize(ch->mNumScalingKeys);
        for (unsigned int k = 0; k < ch->mNumScalingKeys; k++) {
            c.Scl[k].Time = static_cast<float>(ch->mScalingKeys[k].mTime);
            auto& v = ch->mScalingKeys[k].mValue;
            c.Scl[k].Val = {v.x, v.y, v.z};
        }
    }
    m_AnimClips[clipName] = std::move(clip);
    if (m_ActiveClipName.empty())
        m_ActiveClipName = clipName;

    OutputDebugStringA(("[Model] Animasyon klibi yuklendi: " + clipName +
        " (" + std::to_string(a->mNumChannels) + " ch, dur=" +
        std::to_string(static_cast<float>(a->mDuration)) + ")\n").c_str());
    return true;
}

// ---- SetActiveClip: aktif animasyon klibini degistir ----
void Model::SetActiveClip(const std::string& clipName)
{
    if (m_AnimClips.count(clipName) == 0) return;
    if (m_ActiveClipName == clipName) return;
    m_ActiveClipName = clipName;
    m_AnimTime = 0.0f;
}

// ---- HasClip: verilen isimde klip var mi ----
bool Model::HasClip(const std::string& clipName) const
{
    return m_AnimClips.count(clipName) > 0;
}

// ---- GetActiveClipDuration: aktif klibin suresi (ticks) ----
float Model::GetActiveClipDuration() const
{
    auto it = m_AnimClips.find(m_ActiveClipName);
    if (it == m_AnimClips.end()) return 0.0f;
    return it->second.Duration;
}

// ---- GetActiveClipTPS: aktif klibin ticks-per-second degeri ----
float Model::GetActiveClipTPS() const
{
    auto it = m_AnimClips.find(m_ActiveClipName);
    if (it == m_AnimClips.end()) return 25.0f;
    return it->second.TPS;
}

// ---- Keyframe interpolation helpers ----
static XMVECTOR LerpPos(const std::vector<AnimKeyPos>& keys, float t)
{
    if (keys.size() == 1) return XMLoadFloat3(&keys[0].Val);
    for (size_t i = 0; i < keys.size() - 1; i++) {
        if (t < keys[i+1].Time) {
            float d = keys[i+1].Time - keys[i].Time;
            float f = d > 0.0001f ? (t - keys[i].Time) / d : 0.0f;
            return XMVectorLerp(XMLoadFloat3(&keys[i].Val), XMLoadFloat3(&keys[i+1].Val), f);
        }
    }
    return XMLoadFloat3(&keys.back().Val);
}
static XMVECTOR SlerpRot(const std::vector<AnimKeyRot>& keys, float t)
{
    if (keys.size() == 1) return XMLoadFloat4(&keys[0].Val);
    for (size_t i = 0; i < keys.size() - 1; i++) {
        if (t < keys[i+1].Time) {
            float d = keys[i+1].Time - keys[i].Time;
            float f = d > 0.0001f ? (t - keys[i].Time) / d : 0.0f;
            return XMQuaternionSlerp(XMLoadFloat4(&keys[i].Val), XMLoadFloat4(&keys[i+1].Val), f);
        }
    }
    return XMLoadFloat4(&keys.back().Val);
}
static XMVECTOR LerpScl(const std::vector<AnimKeyScl>& keys, float t)
{
    if (keys.size() == 1) return XMLoadFloat3(&keys[0].Val);
    for (size_t i = 0; i < keys.size() - 1; i++) {
        if (t < keys[i+1].Time) {
            float d = keys[i+1].Time - keys[i].Time;
            float f = d > 0.0001f ? (t - keys[i].Time) / d : 0.0f;
            return XMVectorLerp(XMLoadFloat3(&keys[i].Val), XMLoadFloat3(&keys[i+1].Val), f);
        }
    }
    return XMLoadFloat3(&keys.back().Val);
}

// ---- Compute bone final transforms ----
void Model::ComputeBones()
{
    auto it = m_AnimClips.find(m_ActiveClipName);
    if (it == m_AnimClips.end()) return;
    const std::vector<AnimChannel>& channels = it->second.Channels;

    std::unordered_map<std::string,int> chMap;
    for (int i = 0; i < static_cast<int>(channels.size()); i++)
        chMap[channels[i].NodeName] = i;

    std::vector<XMMATRIX> globals(m_Nodes.size());
    const XMMATRIX gInv = LoadMat(m_GlobalInvTransform);
    m_NodePoseModelTransforms.resize(m_Nodes.size(), Identity4x4());
    for (int i = 0; i < static_cast<int>(m_Nodes.size()); i++)
    {
        XMMATRIX local = LoadMat(m_Nodes[i].LocalTransform);
        auto cit = chMap.find(m_Nodes[i].Name);
        if (cit != chMap.end())
        {
            auto& ch = channels[cit->second];
            XMMATRIX S = XMMatrixScalingFromVector(LerpScl(ch.Scl, m_AnimTime));
            XMMATRIX R = XMMatrixRotationQuaternion(SlerpRot(ch.Rot, m_AnimTime));
            XMMATRIX T = XMMatrixTranslationFromVector(LerpPos(ch.Pos, m_AnimTime));
            local = S * R * T;
        }
        globals[i] = (m_Nodes[i].Parent >= 0)
            ? local * globals[m_Nodes[i].Parent]
            : local;
        StoreMat(m_NodePoseModelTransforms[i], globals[i] * gInv);
    }

    for (auto& bone : m_Bones)
    {
        XMMATRIX final = XMMatrixIdentity();
        if (bone.NodeIndex >= 0 && bone.NodeIndex < static_cast<int>(globals.size()))
        {
            const XMMATRIX nodeGlobal = globals[bone.NodeIndex];
            final = bone.UseOffset
                ? (LoadMat(bone.Offset) * nodeGlobal * gInv)
                : (nodeGlobal * gInv);
        }
        StoreMat(bone.Final, final);
    }

    for (auto& skin : m_Skins)
    {
        for (auto& bone : skin.Bones)
        {
            XMMATRIX final = XMMatrixIdentity();
            if (bone.NodeIndex >= 0 && bone.NodeIndex < static_cast<int>(globals.size()))
            {
                const XMMATRIX nodeGlobal = globals[bone.NodeIndex];
                final = bone.UseOffset
                    ? (LoadMat(bone.Offset) * nodeGlobal * gInv)
                    : (nodeGlobal * gInv);
            }
            StoreMat(bone.Final, final);
        }
    }
    m_NodePoseValid = true;
}

// ---- GetBoneMatrices: transposed bone matrices for GPU skinning ----
void Model::GetBoneMatrices(XMFLOAT4X4* outMatrices, int maxBones) const
{
    int count = (std::min)(static_cast<int>(m_Bones.size()), maxBones);
    for (int i = 0; i < count; i++)
        XMStoreFloat4x4(&outMatrices[i], XMMatrixTranspose(LoadMat(m_Bones[i].Final)));
    for (int i = count; i < maxBones; i++)
        XMStoreFloat4x4(&outMatrices[i], XMMatrixIdentity());
}

void Model::GetSubMeshBoneMatrices(size_t subMeshIndex, XMFLOAT4X4* outMatrices, int maxBones) const
{
    for (int i = 0; i < maxBones; i++)
        XMStoreFloat4x4(&outMatrices[i], XMMatrixIdentity());

    if (subMeshIndex >= m_SubMeshes.size())
        return;

    const size_t skinIndex = m_SubMeshes[subMeshIndex].SkinIndex;
    if (skinIndex < m_Skins.size() && !m_Skins[skinIndex].Bones.empty())
    {
        const auto& bones = m_Skins[skinIndex].Bones;
        const int count = (std::min)(static_cast<int>(bones.size()), maxBones);
        for (int i = 0; i < count; i++)
            XMStoreFloat4x4(&outMatrices[i], XMMatrixTranspose(LoadMat(bones[i].Final)));
        return;
    }

    // Backward-compatible path for legacy binary models whose vertex weights
    // were authored against the model-level bone palette.
    GetBoneMatrices(outMatrices, maxBones);
}

size_t Model::GetNodeCount() const
{
    return m_Nodes.size();
}

bool Model::SetSubMeshesVisibleByKeywords(const std::vector<std::string>& keywords, bool visible)
{
    if (keywords.empty())
        return false;

    std::vector<std::string> lowerKeywords;
    lowerKeywords.reserve(keywords.size());
    for (const auto& keyword : keywords)
    {
        std::string lower = ToLowerCopy(keyword);
        if (!lower.empty())
            lowerKeywords.push_back(std::move(lower));
    }

    if (lowerKeywords.empty())
        return false;

    bool matched = false;
    for (size_t subMeshIndex = 0; subMeshIndex < m_SubMeshes.size(); ++subMeshIndex)
    {
        auto& sub = m_SubMeshes[subMeshIndex];
        std::string searchText = ToLowerCopy(sub.MeshName);
        if (subMeshIndex < m_SubMeshBindings.size() && !m_SubMeshBindings[subMeshIndex].NodeName.empty())
        {
            searchText.push_back(' ');
            searchText += ToLowerCopy(m_SubMeshBindings[subMeshIndex].NodeName);
        }

        for (const auto& keyword : lowerKeywords)
        {
            if (searchText.find(keyword) != std::string::npos)
            {
                sub.Visible = visible;
                matched = true;
                break;
            }
        }
    }

    return matched;
}

void Model::SetAllSubMeshesVisible(bool visible)
{
    for (auto& sub : m_SubMeshes)
        sub.Visible = visible;
}

bool Model::IsHorseDebugModel() const
{
    return m_DebugHorseModel;
}

bool Model::GetSubMeshDebugInfo(size_t subMeshIndex, SubMeshDebugInfo& outInfo) const
{
    if (subMeshIndex >= m_SubMeshes.size() || subMeshIndex >= m_SubMeshBindings.size())
        return false;

    const auto& sub = m_SubMeshes[subMeshIndex];
    const auto& binding = m_SubMeshBindings[subMeshIndex];

    outInfo.MeshName = sub.MeshName;
    outInfo.NodeName = binding.NodeName;
    outInfo.LocalTransform = binding.LocalTransform;
    outInfo.BindModelTransform = binding.BindModelTransform;
    outInfo.BindWorldTransform = binding.BindWorldTransform;
    outInfo.BoneCount = binding.SourceBoneCount;
    outInfo.PaletteBoneCount = 0;
    outInfo.SkinningApplied = sub.IsSkinned;
    outInfo.UsesRigidNodeBinding = binding.UsesRigidNodeBinding;

    const size_t skinIndex = sub.SkinIndex;
    if (skinIndex < m_Skins.size() && !m_Skins[skinIndex].Bones.empty())
        outInfo.PaletteBoneCount = static_cast<unsigned int>(m_Skins[skinIndex].Bones.size());

    if (subMeshIndex < m_SubMeshBounds.size())
    {
        outInfo.BoundsMin = m_SubMeshBounds[subMeshIndex].Min;
        outInfo.BoundsMax = m_SubMeshBounds[subMeshIndex].Max;
        outInfo.Origin = BoundsCenter(m_SubMeshBounds[subMeshIndex]);
    }

    if (binding.NodeIndex >= 0)
    {
        XMFLOAT3 nodePos{};
        if (GetNodeModelSpacePosition(binding.NodeIndex, nodePos))
            outInfo.Origin = nodePos;
    }

    return true;
}

bool Model::GetNodeModelSpacePosition(int nodeIndex, XMFLOAT3& outPos) const
{
    const auto* transforms = &m_NodeBindModelTransforms;
    if (m_NodePoseValid && m_NodePoseModelTransforms.size() == m_Nodes.size())
        transforms = &m_NodePoseModelTransforms;

    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(transforms->size()))
        return false;

    XMVECTOR pos = XMVector3TransformCoord(XMVectorZero(), LoadMat((*transforms)[nodeIndex]));
    XMStoreFloat3(&outPos, pos);
    return true;
}

bool Model::GetNodeModelTransform(int nodeIndex, XMFLOAT4X4& outTransform) const
{
    const auto* transforms = &m_NodeBindModelTransforms;
    if (m_NodePoseValid && m_NodePoseModelTransforms.size() == m_Nodes.size())
        transforms = &m_NodePoseModelTransforms;

    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(transforms->size()))
        return false;

    outTransform = (*transforms)[nodeIndex];
    return true;
}

bool Model::GetNodeName(int nodeIndex, std::string& outName) const
{
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_Nodes.size()))
        return false;

    outName = m_Nodes[nodeIndex].Name;
    return true;
}

int Model::GetNodeParent(int nodeIndex) const
{
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_Nodes.size()))
        return -1;
    return m_Nodes[nodeIndex].Parent;
}

int Model::FindNodeIndexByExactNames(const std::vector<std::string>& names) const
{
    if (names.empty() || m_Nodes.empty())
        return -1;

    for (const auto& name : names)
    {
        const std::string normalizedTarget = NormalizeNodeSearchText(name);
        if (normalizedTarget.empty())
            continue;

        for (int nodeIndex = 0; nodeIndex < static_cast<int>(m_Nodes.size()); ++nodeIndex)
        {
            const std::string normalizedNodeName = NormalizeNodeSearchText(m_Nodes[nodeIndex].Name);
            if (!normalizedNodeName.empty() && normalizedNodeName == normalizedTarget)
                return nodeIndex;
        }
    }

    return -1;
}

int Model::FindNodeIndexByKeywords(const std::vector<std::string>& keywords) const
{
    if (keywords.empty() || m_Nodes.empty())
        return -1;

    std::vector<std::string> normalizedKeywords;
    normalizedKeywords.reserve(keywords.size());
    for (const auto& keyword : keywords)
    {
        std::string normalized = NormalizeNodeSearchText(keyword);
        if (!normalized.empty())
            normalizedKeywords.push_back(std::move(normalized));
    }

    if (normalizedKeywords.empty())
        return -1;

    int bestIndex = -1;
    int bestScore = -1;
    for (int nodeIndex = 0; nodeIndex < static_cast<int>(m_Nodes.size()); ++nodeIndex)
    {
        const std::string normalizedNodeName = NormalizeNodeSearchText(m_Nodes[nodeIndex].Name);
        if (normalizedNodeName.empty())
            continue;

        for (size_t keywordIndex = 0; keywordIndex < normalizedKeywords.size(); ++keywordIndex)
        {
            const auto& keyword = normalizedKeywords[keywordIndex];
            const size_t matchPos = normalizedNodeName.find(keyword);
            if (matchPos == std::string::npos)
                continue;

            const int priority = static_cast<int>(normalizedKeywords.size() - keywordIndex) * 1000;
            const int exactBonus = normalizedNodeName == keyword ? 400 : 0;
            const int prefixBonus = matchPos == 0 ? 200 : 0;
            const int score = priority + exactBonus + prefixBonus
                + static_cast<int>((std::max)(0, 100 - static_cast<int>(matchPos)));

            if (score > bestScore)
            {
                bestScore = score;
                bestIndex = nodeIndex;
            }
        }
    }

    return bestIndex;
}

void Model::LogHorseSubMeshDebug(size_t subMeshIndex) const
{
    if (!m_DebugHorseModel)
        return;

    SubMeshDebugInfo info;
    if (!GetSubMeshDebugInfo(subMeshIndex, info))
        return;

    OutputDebugStringA(("[HorseDebug] submesh='" + info.MeshName +
        "' node='" + info.NodeName +
        "' local=" + MatrixToString(info.LocalTransform) +
        " bindModel=" + MatrixToString(info.BindModelTransform) +
        " bindWorld=" + MatrixToString(info.BindWorldTransform) +
        " boneCount=" + std::to_string(info.BoneCount) +
        " paletteBoneCount=" + std::to_string(info.PaletteBoneCount) +
        " skinning=" + std::string(info.SkinningApplied ? "yes" : "no") +
        (info.UsesRigidNodeBinding ? " rigidNodeBinding=yes" : " rigidNodeBinding=no") +
        " origin=" + VecToString(info.Origin) +
        " boundsMin=" + VecToString(info.BoundsMin) +
        " boundsMax=" + VecToString(info.BoundsMax) + "\n").c_str());
}

// ---- UpdateAnimation: advance time + CPU skinning ----
void Model::UpdateAnimation(float deltaTime, ID3D11DeviceContext* context)
{
    if (!HasAnimation() || !context) return;

    auto it = m_AnimClips.find(m_ActiveClipName);
    if (it == m_AnimClips.end()) return;
    const AnimClip& clip = it->second;

    if (!m_AnimPaused)
    {
        m_AnimTime += deltaTime * clip.TPS * m_PlaybackSpeed;
        if (clip.Duration > 0) m_AnimTime = fmodf(m_AnimTime, clip.Duration);
    }
    ComputeBones();

    if (m_DebugHorseModel && !m_HasLoggedHorsePose)
    {
        OutputDebugStringA(("[HorseDebug] First animated pose clip='" + m_ActiveClipName +
            "' time=" + std::to_string(m_AnimTime) + "\n").c_str());
        for (size_t i = 0; i < m_SubMeshes.size(); i++)
            LogHorseSubMeshDebug(i);
        m_HasLoggedHorsePose = true;
    }

    for (size_t mi = 0; mi < m_SubMeshes.size(); mi++)
    {
        if (!m_SubMeshes[mi].IsDynamic) continue;
        const size_t skinIndex = m_SubMeshes[mi].SkinIndex;
        if (skinIndex >= m_Skins.size() || m_Skins[skinIndex].BoneWeights.empty()) continue;
        const auto& sk = m_Skins[skinIndex];

        std::vector<Vertex> out = sk.OrigVerts;
        for (size_t v = 0; v < out.size(); v++)
        {
            const auto& bw = sk.BoneWeights[v];
            XMVECTOR pos = XMVectorZero(), nrm = XMVectorZero();
            XMVECTOR op = XMLoadFloat3(&sk.OrigVerts[v].Position);
            XMVECTOR on = XMLoadFloat3(&sk.OrigVerts[v].Normal);
            float tw = 0;
            for (int b = 0; b < MAX_BONES_PER_VERTEX; b++)
            {
                if (bw.IDs[b] < 0 || bw.Weights[b] <= 0) continue;
                if (bw.IDs[b] >= static_cast<int>(m_Bones.size())) continue;
                XMMATRIX bt = LoadMat(m_Bones[bw.IDs[b]].Final);
                pos += XMVector3Transform(op, bt) * bw.Weights[b];
                nrm += XMVector3TransformNormal(on, bt) * bw.Weights[b];
                tw += bw.Weights[b];
            }
            if (tw > 0.001f)
            {
                XMStoreFloat3(&out[v].Position, pos);
                XMStoreFloat3(&out[v].Normal, XMVector3Normalize(nrm));
            }
        }

        D3D11_MAPPED_SUBRESOURCE mapped;
        if (SUCCEEDED(context->Map(m_SubMeshes[mi].VertexBuffer.Get(), 0,
            D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            memcpy(mapped.pData, out.data(), sizeof(Vertex) * out.size());
            context->Unmap(m_SubMeshes[mi].VertexBuffer.Get(), 0);
        }
    }
}

// ---- Draw ----
void Model::Draw(ID3D11DeviceContext* context,
                 ID3D11SamplerState* sampler,
                 ID3D11ShaderResourceView* fallbackSRV) const
{
    UINT stride = m_HasSkinning ? sizeof(SkinnedVertex) : sizeof(Vertex);
    UINT offset = 0;
    // IASetPrimitiveTopology is set once in PrepareScene(), no need to repeat per submesh
    for (const auto& sub : m_SubMeshes)
    {
        if (!sub.Visible)
            continue;

        // Per-submesh texture: FBX embedded varsa onu kullan, yoksa fallback
        // Sampler already bound by PrepareScene — only bind per-submesh SRV
        ID3D11ShaderResourceView* tex = sub.DiffuseTexture.Get()
            ? sub.DiffuseTexture.Get() : fallbackSRV;
        if (tex)
            context->PSSetShaderResources(0, 1, &tex);

        ID3D11ShaderResourceView* roughTex = sub.RoughnessTexture.Get();
        if (roughTex)
            context->PSSetShaderResources(1, 1, &roughTex);

        context->IASetVertexBuffers(0, 1, sub.VertexBuffer.GetAddressOf(), &stride, &offset);
        context->IASetIndexBuffer(sub.IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
        context->DrawIndexed(sub.IndexCount, 0, 0);
    }
}

// =====================================================================
//  Vertex Obfuscation — XOR float bit'leriyle
// =====================================================================
void Model::ObfuscateVertices(std::vector<Vertex>& verts)
{
    for (auto& v : verts)
    {
        uint32_t* raw = reinterpret_cast<uint32_t*>(&v);
        constexpr uint32_t seed = 0xDEADBEEF;
        for (size_t i = 0; i < sizeof(Vertex) / 4; i++)
            raw[i] ^= (seed * ((uint32_t)i + 1)) ^ ((seed >> 16) + (uint32_t)i * 7);
    }
}

void Model::DeobfuscateVertices(std::vector<Vertex>& verts)
{
    ObfuscateVertices(verts); // XOR simetrik
}

// =====================================================================
//  Binary stream helpers
// =====================================================================
namespace {
    template<typename T>
    void W(std::vector<uint8_t>& buf, const T& val) {
        auto p = reinterpret_cast<const uint8_t*>(&val);
        buf.insert(buf.end(), p, p + sizeof(T));
    }
    void WStr(std::vector<uint8_t>& buf, const std::string& s) {
        uint16_t len = (uint16_t)s.size();
        W(buf, len);
        buf.insert(buf.end(), s.begin(), s.end());
    }
    template<typename T>
    void WVec(std::vector<uint8_t>& buf, const std::vector<T>& v) {
        uint32_t count = (uint32_t)v.size();
        W(buf, count);
        auto p = reinterpret_cast<const uint8_t*>(v.data());
        buf.insert(buf.end(), p, p + sizeof(T) * v.size());
    }

    struct BufReader {
        const uint8_t* data; size_t size; size_t pos = 0;
        bool ok() const { return pos <= size; }
        template<typename T> T Read() {
            T val{}; if (pos + sizeof(T) <= size) { memcpy(&val, data + pos, sizeof(T)); pos += sizeof(T); } return val;
        }
        std::string ReadStr() {
            uint16_t len = Read<uint16_t>();
            std::string s(len, '\0');
            if (pos + len <= size) { memcpy(s.data(), data + pos, len); pos += len; }
            return s;
        }
        template<typename T> std::vector<T> ReadVec() {
            uint32_t count = Read<uint32_t>();
            std::vector<T> v(count);
            size_t bytes = sizeof(T) * count;
            if (pos + bytes <= size) { memcpy(v.data(), data + pos, bytes); pos += bytes; }
            return v;
        }
    };
}

// =====================================================================
//  ExportToBinary — .hmdl formatinda kaydet
// =====================================================================
bool Model::ExportToBinary(const std::string& filepath) const
{
    std::vector<uint8_t> buf;
    buf.reserve(1024 * 1024);

    // Header
    W(buf, HMDL_MAGIC);
    W(buf, HMDL_VERSION);
    W(buf, m_GlobalInvTransform);

    const AnimClip* exportClip = nullptr;
    {
        auto it = m_AnimClips.find(m_ActiveClipName);
        if (it != m_AnimClips.end()) exportClip = &it->second;
    }
    W(buf, exportClip ? exportClip->Duration : 0.0f);
    W(buf, exportClip ? exportClip->TPS : 25.0f);
    W(buf, (uint32_t)m_SubMeshes.size());
    W(buf, (uint32_t)m_Bones.size());
    W(buf, (uint32_t)m_Nodes.size());
    W(buf, exportClip ? (uint32_t)exportClip->Channels.size() : 0u);

    // SubMesh verileri (vertex + index + bone weights)
    for (size_t i = 0; i < m_SubMeshes.size(); i++)
    {
        const auto& skin = (i < m_Skins.size()) ? m_Skins[i] : SkinData{};
        uint32_t vc = (uint32_t)skin.OrigVerts.size();
        uint32_t ic = m_SubMeshes[i].IndexCount;
        uint8_t hasBW = skin.BoneWeights.empty() ? 0 : 1;

        W(buf, vc);
        W(buf, ic);
        W(buf, hasBW);

        // Obfuscated vertices
        auto verts = skin.OrigVerts;
        ObfuscateVertices(verts);
        auto vp = reinterpret_cast<const uint8_t*>(verts.data());
        buf.insert(buf.end(), vp, vp + sizeof(Vertex) * vc);

        // Index'ler: GPU buffer'dan alinamaz, index count'u biliyoruz
        // Export sirasinda index'leri kaydetmek icin SkinData'ya eklememiz lazim
        // Simdilik dummy index yaziyoruz (0,1,2,...) — gercek verileri asagida
        // NOT: Bu kisim baker tool'dan cagirilacak, LoadFromFile'da index'leri
        //      m_Skins'e de kaydediyoruz
        // Placeholder — gercek implementasyon asagida
        // Index verisi m_SubMeshes'te GPU'da oldugu icin CPU'dan ulasilamaz
        // Cozum: LoadFromFile'da index'leri de kaydetmek

        if (hasBW) {
            auto bp = reinterpret_cast<const uint8_t*>(skin.BoneWeights.data());
            buf.insert(buf.end(), bp, bp + sizeof(VertexBoneData) * vc);
        }
    }

    // Bones
    for (auto& b : m_Bones)
        W(buf, b.Offset);

    // BoneMap
    W(buf, (uint32_t)m_BoneMap.size());
    for (auto& [name, idx] : m_BoneMap) { WStr(buf, name); W(buf, (int32_t)idx); }

    // Nodes
    for (auto& n : m_Nodes) {
        WStr(buf, n.Name);
        W(buf, n.LocalTransform);
        W(buf, (int32_t)n.Parent);
        uint32_t cc = (uint32_t)n.Children.size();
        W(buf, cc);
        for (int c : n.Children) W(buf, (int32_t)c);
    }

    // NodeMap
    W(buf, (uint32_t)m_NodeMap.size());
    for (auto& [name, idx] : m_NodeMap) { WStr(buf, name); W(buf, (int32_t)idx); }

    // Channels
    if (exportClip)
    {
        for (auto& ch : exportClip->Channels) {
            WStr(buf, ch.NodeName);
            WVec(buf, ch.Pos);
            WVec(buf, ch.Rot);
            WVec(buf, ch.Scl);
        }
    }

    // Sifrele ve kaydet
    auto encrypted = AssetCrypto::EncryptBuffer(buf);
    std::ofstream out(filepath, std::ios::binary);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(&HMDL_MAGIC), 4);
    out.write(reinterpret_cast<const char*>(encrypted.data()), (std::streamsize)encrypted.size());
    return true;
}

// =====================================================================
//  LoadFromBinary — .hmdl dosyasindan yukle
// =====================================================================
bool Model::LoadFromBinary(const std::string& filepath, ID3D11Device* device)
{
    std::ifstream in(filepath, std::ios::binary);
    if (!in) return false;

    uint32_t magic = 0;
    in.read(reinterpret_cast<char*>(&magic), 4);
    if (magic != HMDL_MAGIC) return false;

    std::vector<uint8_t> encData((std::istreambuf_iterator<char>(in)),
                                  std::istreambuf_iterator<char>());
    auto data = AssetCrypto::DecryptBuffer(encData);
    return LoadFromMemory(data, device);
}

// =====================================================================
//  LoadFromPak — PAK arsivinden yukle
// =====================================================================
bool Model::LoadFromPak(const std::string& pakPath,
                        const std::string& assetName,
                        ID3D11Device* device)
{
    auto raw = PakFile::Extract(pakPath, assetName);
    if (raw.empty()) return false;

    // PAK icerisindeki dosya zaten DecryptBuffer ile cozulmus
    // .hmdl formati ise basinda magic + encrypted body var
    // PAK Extract zaten sifre cozuyor, dolayisiyla raw veri dogrudan HMDL body
    // Kontrol: ilk 4 byte HMDL_MAGIC mi?
    if (raw.size() >= 4) {
        uint32_t magic = *reinterpret_cast<uint32_t*>(raw.data());
        if (magic == HMDL_MAGIC) {
            // .hmdl dosyasi PAK icerisinde — magic'ten sonrasi encrypted body
            std::vector<uint8_t> body(raw.begin() + 4, raw.end());
            auto decrypted = AssetCrypto::DecryptBuffer(body);
            return LoadFromMemory(decrypted, device);
        }
    }

    // FBX/OBJ dosyasi PAK icerisinde — Assimp ile yukle
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFileFromMemory(
        raw.data(), raw.size(),
        kAssimpModelImportFlags, "fbx");

    if (!scene || !scene->mRootNode) return false;

    m_MirrorLocalXOnDraw = true;
    StoreMat(m_GlobalInvTransform, XMMatrixInverse(nullptr, AiToXM(scene->mRootNode->mTransformation)));
    BuildSkeleton(scene->mRootNode, -1);
    if (scene->mNumAnimations > 0) LoadAnim(scene);
    // ... (basit yukle — tam implementasyon LoadFromFile ile ayni)
    return true;
}

// =====================================================================
//  LoadFromMemory — cozulmus HMDL binary parse
// =====================================================================
bool Model::LoadFromMemory(const std::vector<uint8_t>& data, ID3D11Device* device)
{
    m_SubMeshes.clear();
    m_Bones.clear();
    m_BoneMap.clear();
    m_Nodes.clear();
    m_NodeMap.clear();
    m_AnimClips.clear();
    m_ActiveClipName.clear();
    m_Skins.clear();
    m_SubMeshBounds.clear();
    m_BoundsSampleY.clear();
    m_GroundContactYValid = false;
    m_GroundContactY = 0.0f;
    m_ColliderNodes.clear();
    m_SubMeshBindings.clear();
    m_RigidNodeBoneMap.clear();
    m_NodeBindModelTransforms.clear();
    m_NodePoseModelTransforms.clear();
    m_NodePoseValid = false;
    m_MirrorLocalXOnDraw = false;
    m_DebugHorseModel = false;
    m_HasLoggedHorsePose = false;
    m_BoundsMin = {  FLT_MAX,  FLT_MAX,  FLT_MAX };
    m_BoundsMax = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

    BufReader r{ data.data(), data.size() };

    uint32_t magic   = r.Read<uint32_t>();
    uint32_t version = r.Read<uint32_t>();
    if (magic != HMDL_MAGIC || version != HMDL_VERSION) return false;

    m_GlobalInvTransform = r.Read<XMFLOAT4X4>();
    float binDuration    = r.Read<float>();
    float binTPS         = r.Read<float>();
    uint32_t subCount    = r.Read<uint32_t>();
    uint32_t boneCount   = r.Read<uint32_t>();
    uint32_t nodeCount   = r.Read<uint32_t>();
    uint32_t chanCount   = r.Read<uint32_t>();

    // SubMeshes
    m_Skins.resize(subCount);
    for (uint32_t i = 0; i < subCount; i++)
    {
        uint32_t vc  = r.Read<uint32_t>();
        uint32_t ic  = r.Read<uint32_t>();
        uint8_t hasBW = r.Read<uint8_t>();

        std::vector<Vertex> verts(vc);
        if (vc && r.pos + sizeof(Vertex) * vc <= r.size) {
            memcpy(verts.data(), r.data + r.pos, sizeof(Vertex) * vc);
            r.pos += sizeof(Vertex) * vc;
        }
        DeobfuscateVertices(verts);
        m_Skins[i].OrigVerts = verts;
        ExpandBounds(verts);

        if (hasBW) {
            m_Skins[i].BoneWeights.resize(vc);
            if (r.pos + sizeof(VertexBoneData) * vc <= r.size) {
                memcpy(m_Skins[i].BoneWeights.data(), r.data + r.pos, sizeof(VertexBoneData) * vc);
                r.pos += sizeof(VertexBoneData) * vc;
            }
        }

        // GPU buffer olustur
        SubMesh sub;
        sub.IndexCount = ic;
        sub.SkinIndex = i;
        bool animated = hasBW && chanCount > 0;
        sub.IsDynamic = animated;

        D3D11_BUFFER_DESC vbd{};
        vbd.ByteWidth = (UINT)(sizeof(Vertex) * vc);
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbd.Usage = animated ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT;
        vbd.CPUAccessFlags = animated ? D3D11_CPU_ACCESS_WRITE : 0;
        D3D11_SUBRESOURCE_DATA vd{ verts.data() };
        device->CreateBuffer(&vbd, &vd, &sub.VertexBuffer);

        // Index buffer — sequential fallback (gercek index'ler export'a eklenmeli)
        std::vector<UINT> indices(ic);
        for (uint32_t j = 0; j < ic; j++) indices[j] = j;

        D3D11_BUFFER_DESC ibd{};
        ibd.ByteWidth = (UINT)(sizeof(UINT) * ic);
        ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
        ibd.Usage = D3D11_USAGE_DEFAULT;
        D3D11_SUBRESOURCE_DATA id_{ indices.data() };
        device->CreateBuffer(&ibd, &id_, &sub.IndexBuffer);

        m_SubMeshes.push_back(std::move(sub));
    }

    // Bones
    m_Bones.resize(boneCount);
    for (uint32_t i = 0; i < boneCount; i++) {
        m_Bones[i].Offset = r.Read<XMFLOAT4X4>();
        StoreMat(m_Bones[i].Final, XMMatrixIdentity());
        m_Bones[i].NodeIndex = -1;
        m_Bones[i].UseOffset = true;
    }

    // BoneMap
    uint32_t bmCount = r.Read<uint32_t>();
    for (uint32_t i = 0; i < bmCount; i++) {
        auto name = r.ReadStr();
        int32_t idx = r.Read<int32_t>();
        m_BoneMap[name] = idx;
    }

    // Nodes
    m_Nodes.resize(nodeCount);
    for (uint32_t i = 0; i < nodeCount; i++) {
        m_Nodes[i].Name = r.ReadStr();
        m_Nodes[i].LocalTransform = r.Read<XMFLOAT4X4>();
        m_Nodes[i].Parent = r.Read<int32_t>();
        uint32_t cc = r.Read<uint32_t>();
        m_Nodes[i].Children.resize(cc);
        for (uint32_t c = 0; c < cc; c++)
            m_Nodes[i].Children[c] = r.Read<int32_t>();
    }

    // NodeMap
    uint32_t nmCount = r.Read<uint32_t>();
    for (uint32_t i = 0; i < nmCount; i++) {
        auto name = r.ReadStr();
        int32_t idx = r.Read<int32_t>();
        m_NodeMap[name] = idx;
    }

    for (auto& [name, idx] : m_BoneMap)
    {
        if (idx >= 0 && idx < static_cast<int>(m_Bones.size()))
        {
            auto nit = m_NodeMap.find(name);
            if (nit != m_NodeMap.end())
                m_Bones[idx].NodeIndex = nit->second;
        }
    }
    RefreshBindPoseNodeTransforms();
    RefreshBindPoseBoneTransforms();

    // Channels
    if (chanCount > 0)
    {
        AnimClip defaultClip;
        defaultClip.Duration = binDuration;
        defaultClip.TPS      = binTPS;
        defaultClip.Channels.resize(chanCount);
        for (uint32_t i = 0; i < chanCount; i++) {
            defaultClip.Channels[i].NodeName = r.ReadStr();
            defaultClip.Channels[i].Pos = r.ReadVec<AnimKeyPos>();
            defaultClip.Channels[i].Rot = r.ReadVec<AnimKeyRot>();
            defaultClip.Channels[i].Scl = r.ReadVec<AnimKeyScl>();
        }
        m_AnimClips["default"] = std::move(defaultClip);
        m_ActiveClipName = "default";
    }

    OutputDebugStringA(("[Model] Binary yuklendi (" +
        std::to_string(subCount) + " mesh, " +
        std::to_string(boneCount) + " bone, " +
        std::to_string(chanCount) + " ch)\n").c_str());
    return true;
}
