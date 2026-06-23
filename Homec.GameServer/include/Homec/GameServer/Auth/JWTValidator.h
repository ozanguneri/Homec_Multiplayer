#pragma once
#include <string>
#include <cstdint>
#include <vector>

namespace Homec::GameServer::Auth
{
    struct JWTClaims
    {
        uint32_t    PlayerId = 0;
        std::string Username;
        int64_t     ExpiresAt = 0;  // Unix timestamp
        std::string Issuer;
        bool        Valid = false;
    };

    // JWT validator for HMAC-SHA256 signed tokens.
    // The secret key is shared with the API server.
    class JWTValidator
    {
    public:
        JWTValidator() = default;

        void SetSecretKey(const std::string& key) { m_SecretKey = key; }

        // Validate a JWT token string. Returns claims if valid.
        JWTClaims Validate(const std::string& token);

    private:
        std::string Base64UrlDecode(const std::string& input);
        bool VerifySignature(const std::string& headerPayload, const std::string& signature);
        JWTClaims ParsePayload(const std::string& jsonPayload);
        std::vector<uint8_t> HmacSHA256(const std::string& key, const std::string& data);

        std::string m_SecretKey;
    };
}
