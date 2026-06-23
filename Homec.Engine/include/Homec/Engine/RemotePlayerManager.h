#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include <mutex>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Engine
{
    struct HOMEC_ENGINE_API RemotePlayerData
    {
        uint32_t EntityId   = 0;
        std::string Name;
        float PosX = 0.0f, PosY = 0.0f, PosZ = 0.0f;
        float DirX = 0.0f, DirZ = 1.0f;
        float Speed = 0.0f;
        uint16_t Level = 1;
        uint32_t CurrentHP = 100;
        uint32_t MaxHP     = 100;

        // Smooth interpolation
        float TargetX = 0.0f, TargetY = 0.0f, TargetZ = 0.0f;
        bool  HasTarget = false;
        float TimeSinceLastUpdate = 0.0f;
    };

    // Sunucudan gelen paketlerle güncellenen remote oyuncu listesi.
    // HomecEngine tarafýndan güncellenir, Scene tarafýndan okunur.
    class HOMEC_ENGINE_API RemotePlayerManager
    {
    public:
        void Spawn(const RemotePlayerData& data);
        void Despawn(uint32_t entityId);
        void UpdateMove(uint32_t entityId,
                        float x, float y, float z,
                        float dirX, float dirZ, float speed);

        // Game loop'ta her frame çaðrýlýr — pozisyonlarý interpolate eder
        void Update(float deltaTime);

        // Scene render için snapshot al (mutex ile kopyalanýr)
        std::unordered_map<uint32_t, RemotePlayerData> GetSnapshot() const;
        void FillSnapshot(std::vector<RemotePlayerData>& outData) const;
        bool TryGetPlayer(uint32_t entityId, RemotePlayerData& outData) const;

        size_t Count() const;

    private:
        mutable std::mutex m_Mutex;
        std::unordered_map<uint32_t, RemotePlayerData> m_Players;

        static constexpr float INTERP_SPEED = 15.0f;
    };
}
