#include "Homec/Engine/MonsterSystem.h"
#include "Homec/Engine/Scene.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/CharacterAnimatorComponent.h"
#include "Homec/Engine/AnimatorComponent.h"
#include "Homec/Engine/MonsterAIController.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Model.h"

#include <Windows.h>
#include <string>
#include <fstream>
#include <filesystem>
#include <cctype>
#include <nlohmann/json.hpp>
#include <cmath>

using namespace Homec::Engine;

MonsterSystem::MonsterSystem() = default;

MonsterSystem::~MonsterSystem()
{
    for (auto& mi : m_Monsters)
    {
        if (mi.Ent)
        {
            if (m_Scene)
                m_Scene->RemoveEntity(mi.Ent);
            else
            {
                mi.Ent->DestroyAllComponents();
                delete mi.Ent;
            }
            mi.Ent = nullptr;
        }
        delete mi.Model;
    }
    m_Monsters.clear();
}

void MonsterSystem::SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene)
{
    m_Renderer = renderer;
    m_Scene    = scene;
}

bool MonsterSystem::LoadModel(MonsterInstance& mi)
{
    if (!m_Renderer) return false;

    std::wstring assetsW = m_Renderer->GetAssetsPath();
    std::string assetsPath(assetsW.begin(), assetsW.end());
    std::string basePath = assetsPath + "/Monsters/" + mi.Data.ModelDir + "/" + mi.Data.ModelFile;
    std::string idlePath = assetsPath + "/Monsters/" + mi.Data.ModelDir + "/" + mi.Data.IdleAnim;

    mi.Model = new Homec::Renderer::Model();
    if (!mi.Model->LoadFromFile(basePath, m_Renderer->GetDevice()))
    {
        OutputDebugStringA(("[MonsterSystem] Model yuklenemedi: " + basePath + "\n").c_str());
        delete mi.Model;
        mi.Model = nullptr;
        return false;
    }

    mi.Model->LoadAnimFromFile(idlePath, "idle");

    // Run animasyonu varsa yukle
    if (!mi.Data.RunAnim.empty())
    {
        std::string runPath = assetsPath + "/Monsters/" + mi.Data.ModelDir + "/" + mi.Data.RunAnim;
        mi.Model->LoadAnimFromFile(runPath, "run");
    }

    // Klasordeki tum diger animasyonlari (attack_*, death, walking, vb.) yukle.
    // Klipler lowercase-stem ismiyle kaydedilir; SpawnMonster bunlari
    // AnimatorComponent'a kaydeder.
    {
        namespace fs = std::filesystem;
        std::string dirPath = assetsPath + "/Monsters/" + mi.Data.ModelDir + "/";
        std::error_code ec;
        if (fs::exists(dirPath, ec))
        {
            for (auto& entry : fs::directory_iterator(dirPath, ec))
            {
                if (!entry.is_regular_file()) continue;
                auto ext = entry.path().extension().string();
                if (ext != ".fbx" && ext != ".FBX") continue;

                std::string fname = entry.path().filename().string();
                if (fname == mi.Data.ModelFile) continue;
                if (fname == mi.Data.IdleAnim)  continue;
                if (!mi.Data.RunAnim.empty() && fname == mi.Data.RunAnim) continue;

                std::string stem = entry.path().stem().string();
                std::string slow = stem;
                for (auto& c : slow) c = (char)std::tolower((unsigned char)c);

                bool isAnim =
                    slow.find("attack") != std::string::npos ||
                    slow.find("death")  != std::string::npos ||
                    slow.find("die")    != std::string::npos ||
                    slow.find("walk")   != std::string::npos;
                if (!isAnim) continue;

                std::string animPath = dirPath + fname;
                mi.Model->LoadAnimFromFile(animPath, slow);
                mi.ExtraClips.push_back(slow);
            }
        }
    }

    mi.Model->SetActiveClip("idle");
    return true;
}

bool MonsterSystem::LoadFromJSON(const std::string& jsonPath)
{
    std::ifstream ifs(jsonPath);
    if (!ifs.is_open()) return false;

    try
    {
        nlohmann::json root;
        ifs >> root;
        ifs.close();

        if (!root.contains("spawns")) return false;
        auto& spawns = root["spawns"];

        for (auto& s : spawns)
        {
            MonsterSpawnData data;
            data.ModelDir    = s.value("model_dir", "test");
            data.ModelFile   = s.value("model_file", "hunter.fbx");
            data.IdleAnim    = s.value("idle_anim", "Idle.fbx");
            data.RunAnim     = s.value("run_anim", "");
            data.Scale       = s.value("scale", 0.02f);
            data.MaxHP       = s.value("max_hp", 100);
            data.ExpReward   = s.value("exp_reward", 1000);
            data.RespawnTime = s.value("respawn_time", 5.0f);

            if (s.contains("position") && s["position"].size() >= 3)
            {
                data.Position = {
                    s["position"][0].get<float>(),
                    s["position"][1].get<float>(),
                    s["position"][2].get<float>()
                };
            }

            AddMonster(data);
        }

        OutputDebugStringA(("[MonsterSystem] JSON'dan " + std::to_string(m_Monsters.size()) + " monster yuklendi.\n").c_str());
        return true;
    }
    catch (...)
    {
        OutputDebugStringA("[MonsterSystem] JSON parse hatasi!\n");
        return false;
    }
}

int MonsterSystem::AddMonster(const MonsterSpawnData& data)
{
    MonsterInstance mi;
    mi.Data = data;

    if (!LoadModel(mi))
        return -1;

    int idx = (int)m_Monsters.size();
    m_Monsters.push_back(std::move(mi));
    SpawnMonster(idx);
    return idx;
}

void MonsterSystem::RemoveMonster(int index)
{
    if (index < 0 || index >= (int)m_Monsters.size()) return;

    DespawnMonster(index);
    delete m_Monsters[index].Model;
    m_Monsters.erase(m_Monsters.begin() + index);
}

void MonsterSystem::SpawnMonster(int index)
{
    auto& mi = m_Monsters[index];

    std::string entName = "Monster_" + std::to_string(index);
    mi.Ent = new Entity(entName, "Monster");

    auto* tf = mi.Ent->AddComponent<TransformComponent>();
    tf->Position = mi.Data.Position;
    tf->Scale    = { mi.Data.Scale, mi.Data.Scale, mi.Data.Scale };

    auto* rc = mi.Ent->AddComponent<RenderComponent>();
    rc->SetModel(mi.Model);

    // Yeni FSM-tabanli animator: Idle / Walk / Attack / Death state'leri.
    auto* anim = mi.Ent->AddComponent<AnimatorComponent>();
    anim->SetModel(mi.Model);
    anim->SetOwnsModel(false);

    // Idle clip her zaman var ("idle" olarak kayitli).
    anim->RegisterClip(MonsterAnimState::Idle, "idle", true);

    // Walk clip: tercihen "run" (RunAnim doluysa), yoksa ExtraClips icinde walk.
    if (!mi.Data.RunAnim.empty())
    {
        anim->RegisterClip(MonsterAnimState::Walk, "run", true);
    }
    else
    {
        bool walkRegistered = false;
        for (auto& c : mi.ExtraClips)
        {
            if (c.find("walk") != std::string::npos)
            {
                anim->RegisterClip(MonsterAnimState::Walk, c, true);
                walkRegistered = true;
                break;
            }
        }
        if (!walkRegistered)
            anim->RegisterClip(MonsterAnimState::Walk, "idle", true);
    }

    // Attack clip(ler)i: ExtraClips icinde "attack" gecen tum klipleri kaydet.
    bool hasAttack = false;
    for (auto& c : mi.ExtraClips)
    {
        if (c.find("attack") != std::string::npos)
        {
            anim->RegisterClip(MonsterAnimState::Attack, c, false);
            hasAttack = true;
        }
    }
    if (!hasAttack)
        anim->RegisterClip(MonsterAnimState::Attack, "idle", false);

    // Death clip: "death" veya "die".
    std::string deathClip;
    for (auto& c : mi.ExtraClips)
    {
        if (c.find("death") != std::string::npos || c.find("die") != std::string::npos)
        { deathClip = c; break; }
    }
    if (!deathClip.empty())
        anim->RegisterClip(MonsterAnimState::Death, deathClip, false);
    else
        anim->RegisterClip(MonsterAnimState::Death, "idle", false);

    // Idle ile basla.
    anim->Play(MonsterAnimState::Idle, /*force*/ true);

    // AI controller: patrol + chase + attack + death FSM
    auto* ai = mi.Ent->AddComponent<MonsterAIController>();
    ai->MaxHP           = mi.Data.MaxHP;
    ai->HP              = mi.Data.MaxHP;
    ai->AttackDamage    = 10;
    ai->DetectionRange  = 15.0f;
    ai->AttackRange     = 2.5f;
    ai->PatrolRadius    = 8.0f;
    ai->MoveSpeed       = 3.0f;
    ai->RotationLerp    = 8.0f;
    ai->GroundY         = mi.Data.Position.y;
    ai->AttackCooldown  = 1.5f;
    ai->IdleDuration    = 2.0f;
    if (m_Scene)
        ai->SetTarget(m_Scene->FindEntityByName("Player"));

    m_Scene->AddEntity(mi.Ent);

    mi.HP            = mi.Data.MaxHP;
    mi.Alive         = true;
    mi.WaitingRespawn = false;
    mi.WaitingDeath  = false;
    mi.DeathTimer    = 0.0f;

    OutputDebugStringA(("[MonsterSystem] Monster spawn: " + entName +
        " attackClips=" + std::to_string(hasAttack ? 1 : 0) +
        " death=" + (deathClip.empty() ? std::string("-") : deathClip) + "\n").c_str());
}

void MonsterSystem::DespawnMonster(int index)
{
    auto& mi = m_Monsters[index];
    if (mi.Ent && m_Scene)
    {
        m_Scene->RemoveEntity(mi.Ent);
        mi.Ent = nullptr;
    }
    mi.Alive = false;
    mi.WaitingRespawn = true;
    mi.RespawnTimer   = 0.0f;
}

void MonsterSystem::Update(float deltaTime)
{
    for (int i = 0; i < (int)m_Monsters.size(); i++)
    {
        auto& mi = m_Monsters[i];

        // Death animasyonu icin gecikmeli despawn.
        if (mi.WaitingDeath)
        {
            mi.DeathTimer += deltaTime;
            if (mi.DeathTimer >= mi.DeathDelay)
            {
                mi.WaitingDeath = false;
                DespawnMonster(i);
            }
            continue;
        }

        if (mi.WaitingRespawn)
        {
            mi.RespawnTimer += deltaTime;
            if (mi.RespawnTimer >= mi.Data.RespawnTime)
            {
                SpawnMonster(i);
            }
        }
    }
}

int MonsterSystem::TakeDamage(int index, int amount)
{
    if (index < 0 || index >= (int)m_Monsters.size()) return 0;
    auto& mi = m_Monsters[index];
    if (!mi.Alive || amount <= 0) return 0;

    int dealt = (std::min)(amount, mi.HP);
    mi.HP -= dealt;

    // AI controller'a hasari yansit (animator state'ini yonlendirir).
    if (mi.Ent)
    {
        if (auto* ai = mi.Ent->GetComponent<MonsterAIController>())
            ai->TakeDamage(dealt);
    }

    if (mi.HP <= 0)
    {
        mi.HP = 0;
        // Hemen despawn etme; death animasyonu oynayabilsin diye DeathDelay
        // sonunda Update() despawn edecek.
        if (!mi.WaitingDeath)
        {
            mi.WaitingDeath = true;
            mi.DeathTimer   = 0.0f;
            mi.Alive        = false; // HP bar gizlensin
        }
    }

    return dealt;
}

bool MonsterSystem::IsAlive(int i) const
{
    if (i < 0 || i >= (int)m_Monsters.size()) return false;
    return m_Monsters[i].Alive;
}

int MonsterSystem::GetHP(int i) const
{
    if (i < 0 || i >= (int)m_Monsters.size()) return 0;
    return m_Monsters[i].HP;
}

int MonsterSystem::GetMaxHP(int i) const
{
    if (i < 0 || i >= (int)m_Monsters.size()) return 1;
    return m_Monsters[i].Data.MaxHP;
}

DirectX::XMFLOAT3 MonsterSystem::GetPosition(int i) const
{
    if (i < 0 || i >= (int)m_Monsters.size()) return { 0,0,0 };
    const auto& mi = m_Monsters[i];
    // Canli ise canli transform pozisyonunu dondur (AI hareket ettirdikce
    // selection daire, isim ve HP bar bu yeni pozisyonu takip etsin).
    if (mi.Ent)
    {
        if (auto* tf = mi.Ent->GetComponent<TransformComponent>())
            return tf->Position;
    }
    return mi.Data.Position;
}

Entity* MonsterSystem::GetEntity(int i) const
{
    if (i < 0 || i >= (int)m_Monsters.size()) return nullptr;
    return m_Monsters[i].Ent;
}

float MonsterSystem::GetHeight(int i) const
{
    if (i < 0 || i >= (int)m_Monsters.size()) return 3.0f;
    const auto& mi = m_Monsters[i];
    if (mi.Model)
    {
        const auto& bmin = mi.Model->GetBoundsMin();
        const auto& bmax = mi.Model->GetBoundsMax();
        float dy = bmax.y - bmin.y;
        if (dy > 0.0f)
            return dy * mi.Data.Scale;
    }
    return 3.0f;
}

int MonsterSystem::GetExpReward(int i) const
{
    if (i < 0 || i >= (int)m_Monsters.size()) return 0;
    return m_Monsters[i].Data.ExpReward;
}

const MonsterSpawnData& MonsterSystem::GetSpawnData(int i) const
{
    return m_Monsters[i].Data;
}

void MonsterSystem::SetAllMaxHP(int maxHP)
{
    for (auto& mi : m_Monsters)
    {
        mi.Data.MaxHP = maxHP;
        if (mi.Alive)
            mi.HP = maxHP;
    }
}

int MonsterSystem::FindNearest(const DirectX::XMFLOAT3& playerPos, float maxRange) const
{
    int   bestIdx  = -1;
    float bestDist = maxRange * maxRange;

    for (int i = 0; i < (int)m_Monsters.size(); i++)
    {
        if (!m_Monsters[i].Alive) continue;
        float dx = playerPos.x - m_Monsters[i].Data.Position.x;
        float dz = playerPos.z - m_Monsters[i].Data.Position.z;
        float d2 = dx * dx + dz * dz;
        if (d2 < bestDist)
        {
            bestDist = d2;
            bestIdx  = i;
        }
    }
    return bestIdx;
}
