#pragma once

#include <string>
#include <vector>
#include <DirectXMath.h>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer { class DX11Renderer; class Model; }

namespace Homec::Engine
{
    class Scene;
    class Entity;
    class TransformComponent;

    struct MonsterSpawnData
    {
        std::string ModelDir;    // e.g. "test"
        std::string ModelFile;   // e.g. "hunter.fbx"
        std::string TexturePath; // optional texture override path from DB/editor
        DirectX::XMFLOAT3 ModelRotationOffset = { 0,0,0 }; // degrees, visual-only import correction
        std::string IdleAnim;    // e.g. "Idle.fbx"
        std::string RunAnim;     // e.g. "run.fbx" (bos ise idle tekrar kullanilir)
        std::string Attack1Anim; // e.g. "attack_1.fbx"
        std::string Attack2Anim; // e.g. "attack_2.fbx"
        std::string DeathAnim;   // e.g. "death.fbx"
        DirectX::XMFLOAT3 Position = { 0,0,0 };
        float RotationY   = 0.0f;
        float Scale       = 0.02f;
        int   MaxHP       = 100;
        int   AttackDamage = 10;
        int   Defense      = 0;
        int   ExpReward   = 1000;
        float RespawnTime = 5.0f;
        bool  ServerAuthoritative = false;
    };

    struct MonsterInstance
    {
        MonsterSpawnData Data;
        Entity*                 Ent   = nullptr;
        TransformComponent*     Transform = nullptr;
        Homec::Renderer::Model* Model = nullptr;
        int   HP             = 0;
        bool  Alive          = false;
        bool  WaitingRespawn = false;
        float RespawnTimer   = 0.0f;
        // Death animation playback before despawn
        bool  WaitingDeath   = false;
        float DeathTimer     = 0.0f;
        float DeathDelay     = 4.0f;
        // Anim clip names (lowercased stems) loaded into Model beyond idle/run.
        std::vector<std::string> ExtraClips;
    };

    class HOMEC_ENGINE_API MonsterSystem
    {
    public:
        MonsterSystem();
        ~MonsterSystem();

        void SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene);

        // JSON'dan tum monsterleri yukle
        bool LoadFromJSON(const std::string& jsonPath);

        // Tek bir monster ekle (editor'den)
        int  AddMonster(const MonsterSpawnData& data);

        // Index ile monsteri kaldir
        void RemoveMonster(int index);

        void Update(float deltaTime);

        // Belirli bir monstera hasar ver
        int  TakeDamage(int index, int amount);
        int  ApplyServerDamage(int index, int finalDamage, int remainingHP);

        // Toplam monster sayisi
        int  GetCount() const { return (int)m_Monsters.size(); }

        // Index bazli erisimlier
        bool IsAlive(int i) const;
        int  GetHP(int i) const;
        int  GetMaxHP(int i) const;
        DirectX::XMFLOAT3 GetPosition(int i) const;
        // World-space height of the monster (for nameplate/HP bar/click box).
        // Falls back to a sensible default if no model bounds are available.
        float GetHeight(int i) const;
        Entity* GetEntity(int i) const;
        int  GetExpReward(int i) const;
        const MonsterSpawnData& GetSpawnData(int i) const;

        void SetAllMaxHP(int maxHP);

        // Oyuncuya en yakin canli monsteri bul (-1 = yok)
        int  FindNearest(const DirectX::XMFLOAT3& playerPos, float maxRange) const;

        // Tum spawn datalarini dondur (save icin)
        const std::vector<MonsterInstance>& GetInstances() const { return m_Monsters; }

    private:
        void SpawnMonster(int index);
        void DespawnMonster(int index);
        bool LoadModel(MonsterInstance& mi);

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        Scene*                         m_Scene    = nullptr;

        std::vector<MonsterInstance> m_Monsters;
    };
}
