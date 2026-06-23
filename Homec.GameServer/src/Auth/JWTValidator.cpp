#include "Homec/GameServer/Auth/JWTValidator.h"
#include "Homec/GameServer/Log/Logger.h"

#include <algorithm>
#include <chrono>
#include <sstream>

// HMAC-SHA256: use platform-native crypto libraries
#ifdef _WIN32
  #include <Windows.h>
  #include <bcrypt.h>
  #pragma comment(lib, "bcrypt.lib")
#else
  #include <openssl/hmac.h>
  #include <openssl/sha.h>
#endif

namespace Homec::GameServer::Auth
{
    static const std::string BASE64URL_CHARS =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

    std::string JWTValidator::Base64UrlDecode(const std::string& input)
    {
        // Pad with '=' to make standard base64
        std::string padded = input;
        // Replace URL-safe chars
        std::replace(padded.begin(), padded.end(), '-', '+');
        std::replace(padded.begin(), padded.end(), '_', '/');
        while (padded.size() % 4 != 0)
            padded += '=';

        std::string output;
        output.reserve(padded.size() * 3 / 4);

        int val = 0, valb = -8;
        for (char c : padded)
        {
            if (c == '=') break;
            const char* pos = std::find(
                "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/",
                "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/" + 64,
                c);
            if (pos == "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/" + 64)
                continue;
            val = (val << 6) + static_cast<int>(pos -
                "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/");
            valb += 6;
            if (valb >= 0)
            {
                output.push_back(static_cast<char>((val >> valb) & 0xFF));
                valb -= 8;
            }
        }
        return output;
    }

    // ── Platform-specific HMAC-SHA256 ────────────────────────────────────────
#ifdef _WIN32

    std::vector<uint8_t> JWTValidator::HmacSHA256(const std::string& key, const std::string& data)
    {
        std::vector<uint8_t> result;

        BCRYPT_ALG_HANDLE hAlg = nullptr;
        BCRYPT_HASH_HANDLE hHash = nullptr;
        NTSTATUS status;

        status = BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM,
                                              nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG);
        if (!BCRYPT_SUCCESS(status)) return result;

        DWORD hashObjSize = 0, cbData = 0;
        BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH,
                          reinterpret_cast<PUCHAR>(&hashObjSize), sizeof(DWORD), &cbData, 0);

        std::vector<uint8_t> hashObj(hashObjSize);

        DWORD hashSize = 0;
        BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH,
                          reinterpret_cast<PUCHAR>(&hashSize), sizeof(DWORD), &cbData, 0);

        result.resize(hashSize);

        status = BCryptCreateHash(hAlg, &hHash, hashObj.data(), hashObjSize,
                                   reinterpret_cast<PUCHAR>(const_cast<char*>(key.data())),
                                   static_cast<ULONG>(key.size()), 0);
        if (!BCRYPT_SUCCESS(status))
        {
            BCryptCloseAlgorithmProvider(hAlg, 0);
            return {};
        }

        status = BCryptHashData(hHash,
                                 reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())),
                                 static_cast<ULONG>(data.size()), 0);
        if (!BCRYPT_SUCCESS(status))
        {
            BCryptDestroyHash(hHash);
            BCryptCloseAlgorithmProvider(hAlg, 0);
            return {};
        }

        status = BCryptFinishHash(hHash, result.data(), hashSize, 0);

        BCryptDestroyHash(hHash);
        BCryptCloseAlgorithmProvider(hAlg, 0);

        if (!BCRYPT_SUCCESS(status))
            return {};

        return result;
    }

#else  // Linux — OpenSSL

    std::vector<uint8_t> JWTValidator::HmacSHA256(const std::string& key, const std::string& data)
    {
        unsigned int len = SHA256_DIGEST_LENGTH;
        std::vector<uint8_t> result(len);

        const unsigned char* hmacResult = HMAC(
            EVP_sha256(),
            reinterpret_cast<const unsigned char*>(key.data()),
            static_cast<int>(key.size()),
            reinterpret_cast<const unsigned char*>(data.data()),
            static_cast<int>(data.size()),
            result.data(),
            &len);

        if (!hmacResult)
            return {};

        result.resize(len);
        return result;
    }

#endif // _WIN32

    bool JWTValidator::VerifySignature(const std::string& headerPayload,
                                        const std::string& signature)
    {
        auto expected = HmacSHA256(m_SecretKey, headerPayload);
        if (expected.empty()) return false;

        std::string decodedSig = Base64UrlDecode(signature);
        if (decodedSig.size() != expected.size()) return false;

        // Constant-time comparison
        volatile uint8_t diff = 0;
        for (size_t i = 0; i < expected.size(); i++)
            diff |= static_cast<uint8_t>(decodedSig[i]) ^ expected[i];

        return diff == 0;
    }

    // Minimal JSON parser for JWT payload (avoids external dependency)
    JWTClaims JWTValidator::ParsePayload(const std::string& json)
    {
        JWTClaims claims;

        auto extractString = [&](const std::string& key) -> std::string
        {
            std::string search = "\"" + key + "\"";
            auto pos = json.find(search);
            if (pos == std::string::npos) return "";
            pos = json.find(':', pos);
            if (pos == std::string::npos) return "";
            pos = json.find('"', pos + 1);
            if (pos == std::string::npos) return "";
            auto end = json.find('"', pos + 1);
            if (end == std::string::npos) return "";
            return json.substr(pos + 1, end - pos - 1);
        };

        auto extractInt = [&](const std::string& key) -> int64_t
        {
            std::string search = "\"" + key + "\"";
            auto pos = json.find(search);
            if (pos == std::string::npos) return 0;
            pos = json.find(':', pos);
            if (pos == std::string::npos) return 0;
            pos++;
            while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) pos++;
            std::string numStr;
            while (pos < json.size() && (json[pos] >= '0' && json[pos] <= '9'))
                numStr += json[pos++];
            return numStr.empty() ? 0 : std::stoll(numStr);
        };

        claims.Username = extractString("username");
        if (claims.Username.empty())
            claims.Username = extractString("sub");

        claims.Issuer = extractString("iss");

        std::string pidStr = extractString("player_id");
        if (!pidStr.empty())
            claims.PlayerId = static_cast<uint32_t>(std::stoul(pidStr));
        else
            claims.PlayerId = static_cast<uint32_t>(extractInt("player_id"));

        // Fallback: player_id is always in JWT now (= characterId or accountId),
        // but if somehow missing, derive from account_id as safety net.
        if (claims.PlayerId == 0)
        {
            std::string aidStr = extractString("account_id");
            if (!aidStr.empty())
                claims.PlayerId = static_cast<uint32_t>(std::stoul(aidStr));
            else
                claims.PlayerId = static_cast<uint32_t>(extractInt("account_id"));
        }

        claims.ExpiresAt = extractInt("exp");
        claims.Valid = true;

        return claims;
    }

    JWTClaims JWTValidator::Validate(const std::string& token)
    {
        JWTClaims invalid;
        invalid.Valid = false;

        if (m_SecretKey.empty())
        {
            LOG_ERROR("JWT", "Secret key not set");
            return invalid;
        }

        // Split token: header.payload.signature
        auto dot1 = token.find('.');
        if (dot1 == std::string::npos) return invalid;
        auto dot2 = token.find('.', dot1 + 1);
        if (dot2 == std::string::npos) return invalid;
        if (token.find('.', dot2 + 1) != std::string::npos) return invalid;

        std::string headerB64 = token.substr(0, dot1);
        std::string payloadB64 = token.substr(dot1 + 1, dot2 - dot1 - 1);
        std::string signatureB64 = token.substr(dot2 + 1);

        // Verify signature
        std::string headerPayload = headerB64 + "." + payloadB64;
        if (!VerifySignature(headerPayload, signatureB64))
        {
            LOG_WARN("JWT", "Invalid signature");
            return invalid;
        }

        // Decode payload
        std::string payloadJson = Base64UrlDecode(payloadB64);
        JWTClaims claims = ParsePayload(payloadJson);

        // Check expiration
        auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();

        if (claims.ExpiresAt > 0 && now > claims.ExpiresAt)
        {
            LOG_WARN("JWT", "Token expired for user: " + claims.Username);
            claims.Valid = false;
            return claims;
        }

        if (claims.PlayerId == 0)
        {
            LOG_WARN("JWT", "Token missing player_id");
            claims.Valid = false;
            return claims;
        }

        LOG_INFO("JWT", "Token validated for player " +
            std::to_string(claims.PlayerId) + " (" + claims.Username + ")");

        return claims;
    }
}
