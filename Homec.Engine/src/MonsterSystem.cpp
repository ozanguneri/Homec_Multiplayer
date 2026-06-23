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
#include "Combat/DamageBalance.h"

#include <Windows.h>
#include <string>
#include <fstream>
#include <filesystem>
#include <cctype>
#include <nlohmann/json.hpp>
#include <cmath>
#include <algorithm>

using namespace Homec::Engine;

namespace
{
    std::string ToLowerCopy(std::string value)
    {
        for (char& c : value)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return value;
    }

    std::string ClipNameFromFile(const std::string& fileName)
    {
        std::filesystem::path path(fileName);
        return ToLowerCopy(path.stem().string());
    }

    bool ContainsClip(const std::vector<std::string>& clips, const std::string& clip)
    {
        return std::find(clips.begin(), clips.end(), clip) != clips.end();
    }

    std::filesystem::path ResolveMonsterAssetPath(
        const std::string& assetsPath,
        const std::string& modelDir,
        const std::string& assetFile,
        const std::filesystem::path& preferredMonsterDir = {})
    {
        namespace fs = std::filesystem;

        const fs::path monstersRoot = fs::path(assetsPath) / "Monsters";
        const fs::path requestedMonsterDir = monstersRoot / modelDir;
        fs::path directPath = requestedMonsterDir / fs::path(assetFile);
        const std::string fileName = fs::path(assetFile).filename().string();
        const std::string wantedLower = ToLowerCopy(fileName);

        auto findInMonsterDir = [&](const fs::path& monsterDir) -> fs::path
        {
            std::error_code ec;
            if (monsterDir.empty() || !fs::exists(monsterDir, ec) || !fs::is_directory(monsterDir, ec))
                return {};

            fs::path exactPath = monsterDir / fs::path(assetFile);
            if (fs::exists(exactPath, ec) && fs::is_regular_file(exactPath, ec))
                return exactPath;

            if (fileName.empty())
                return {};

            for (const auto& entry : fs::recursive_directory_iterator(monsterDir, ec))
            {
                if (ec || !entry.is_regular_file())
                    continue;

                const std::string extLower = ToLowerCopy(entry.path().extension().string());
                if (extLower != ".fbx")
                    continue;

                if (ToLowerCopy(entry.path().filename().string()) == wantedLower)
                    return entry.path();
            }

            return {};
        };

        if (auto found = findInMonsterDir(preferredMonsterDir); !found.empty())
            return found;

        if (auto found = findInMonsterDir(requestedMonsterDir); !found.empty())
            return found;

        std::error_code ec;
        if (fs::exists(monstersRoot, ec) && fs::is_directory(monstersRoot, ec))
        {
            // First try the same relative path under every monster folder. This
            // repairs stale DB values such as model_dir="Raptors" while keeping
            // animations in the same asset pack as the resolved base model.
            for (const auto& entry : fs::directory_iterator(monstersRoot, ec))
            {
                if (ec || !entry.is_directory())
                    continue;

                fs::path candidate = entry.path() / fs::path(assetFile);
                if (fs::exists(candidate, ec) && fs::is_regular_file(candidate, ec))
                    return candidate;
            }

            if (!fileName.empty())
            {
                for (const auto& entry : fs::recursive_directory_iterator(monstersRoot, ec))
                {
                    if (ec || !entry.is_regular_file())
                        continue;

                    const std::string extLower = ToLowerCopy(entry.path().extension().string());
                    if (extLower != ".fbx")
                        continue;

                    if (ToLowerCopy(entry.path().filename().string()) == wantedLower)
                        return entry.path();
                }
            }
        }

        return directPath;
    }

    std::filesystem::path ResolveMonsterDirFromAsset(
        const std::string& assetsPath,
        const std::filesystem::path& assetPath,
        const std::string& fallbackModelDir)
    {
        namespace fs = std::filesystem;

        const fs::path monstersRoot = fs::path(assetsPath) / "Monsters";
        std::error_code ec;
        const fs::path relative = fs::relative(assetPath, monstersRoot, ec);
        if (!ec && !relative.empty())
        {
            auto it = relative.begin();
            if (it != relative.end())
                return monstersRoot / *it;
        }

        return monstersRoot / fallbackModelDir;
    }

    std::string NormalizedExistingPathString(const std::filesystem::path& path)
    {
        std::error_code ec;
        std::filesystem::path normalized = std::filesystem::weakly_canonical(path, ec);
        if (ec || normalized.empty())
            normalized = std::filesystem::absolute(path, ec).lexically_normal();
        return ToLowerCopy(normalized.generic_string());
    }
}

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
    const std::filesystem::path basePathFs = ResolveMonsterAssetPath(assetsPath, mi.Data.ModelDir, mi.Data.ModelFile);
    const std::filesystem::path monsterDirPath = ResolveMonsterDirFromAsset(assetsPath, basePathFs, mi.Data.ModelDir);
    const std::filesystem::path idlePathFs = ResolveMonsterAssetPath(
        assetsPath, mi.Data.ModelDir, mi.Data.IdleAnim, monsterDirPath);
    std::string basePath = basePathFs.string();
    std::string idlePath = idlePathFs.string();

    mi.Model = new Homec::Renderer::Model();
    if (!mi.Model->LoadFromFile(basePath, m_Renderer->GetDevice()))
    {
        OutputDebugStringA(("[MonsterSystem] Model yuklenemedi: " + basePath + "\n").c_str());
        delete mi.Model;
        mi.Model = nullptr;
        return false;
    }
    if (!mi.Data.TexturePath.empty())
    {
        if (!mi.Model->OverrideDiffuseTexture(mi.Data.TexturePath, monsterDirPath.string(), m_Renderer->GetDevice()))
        {
            OutputDebugStringA(("[MonsterSystem] Texture override uygulanamadi: " +
                mi.Data.TexturePath + "\n").c_str());
        }
    }

    mi.Model->LoadAnimFromFile(idlePath, "idle");
    // Client ve AdminPanel ayni MonsterSystem'i kullaniyor. Bazi canavar
    // paketlerinde sadece idle.fbx var; bu dosyayi ayri alias'larla da yukle
    // ki state machine idle disindaki fallback state'lerde ayni klibi yeniden
    // tetikleyebilsin.
    mi.Model->LoadAnimFromFile(idlePath, "idle_2");

    // Run animasyonu varsa yukle
    std::filesystem::path runPathFs;
    if (!mi.Data.RunAnim.empty())
    {
        runPathFs = ResolveMonsterAssetPath(assetsPath, mi.Data.ModelDir, mi.Data.RunAnim, monsterDirPath);
        std::string runPath = runPathFs.string();
        mi.Model->LoadAnimFromFile(runPath, "run");
    }
    else
    {
        mi.Model->LoadAnimFromFile(idlePath, "run");
        mi.Model->LoadAnimFromFile(idlePath, "walking");
    }

    // Klasordeki tum diger animasyonlari (attack_*, death, walking, vb.) yukle.
    // Klipler lowercase-stem ismiyle kaydedilir; SpawnMonster bunlari
    // AnimatorComponent'a kaydeder.
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (fs::exists(monsterDirPath, ec))
        {
            std::vector<std::string> configuredPaths = {
                NormalizedExistingPathString(basePathFs),
                NormalizedExistingPathString(idlePathFs)
            };
            if (!mi.Data.RunAnim.empty())
                configuredPaths.push_back(NormalizedExistingPathString(runPathFs));

            for (auto& entry : fs::recursive_directory_iterator(monsterDirPath, ec))
            {
                if (!entry.is_regular_file()) continue;
                auto ext = entry.path().extension().string();
                if (ext != ".fbx" && ext != ".FBX") continue;

                const std::string entryPath = NormalizedExistingPathString(entry.path());
                if (std::find(configuredPaths.begin(), configuredPaths.end(), entryPath) != configuredPaths.end())
                    continue;

                std::string stem = entry.path().stem().string();
                std::string slow = stem;
                for (auto& c : slow) c = (char)std::tolower((unsigned char)c);

                bool isAnim =
                    slow.find("attack") != std::string::npos ||
                    slow.find("death")  != std::string::npos ||
                    slow.find("die")    != std::string::npos ||
                    slow.find("walk")   != std::string::npos;
                if (!isAnim) continue;

                std::string animPath = entry.path().string();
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
            data.TexturePath = s.value("texture_path", "");
            data.ModelRotationOffset = {
                s.value("model_rotation_x", s.value("modelRotationX", 0.0f)),
                s.value("model_rotation_y", s.value("modelRotationY", 0.0f)),
                s.value("model_rotation_z", s.value("modelRotationZ", 0.0f))
            };
            data.IdleAnim    = s.value("idle_anim", "Idle.fbx");
            data.RunAnim     = s.value("run_anim", "");
            data.Attack1Anim  = s.value("attack1_anim", "");
            data.Attack2Anim  = s.value("attack2_anim", "");
            data.DeathAnim    = s.value("death_anim", "");
            data.Scale       = s.value("scale", 0.02f);
            data.RotationY   = s.value("rotation_y", s.value("rotationY", 0.0f));
            data.MaxHP       = s.value("max_hp", 100);
            data.AttackDamage = s.value("attack_damage", 10);
            data.Defense      = s.value("defense", 0);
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

    mi.Transform = mi.Ent->AddComponent<TransformComponent>();
    mi.Transform->Position = mi.Data.Position;
    mi.Transform->Rotation = { 0.0f, DirectX::XMConvertToRadians(mi.Data.RotationY), 0.0f };
    mi.Transform->Scale    = { mi.Data.Scale, mi.Data.Scale, mi.Data.Scale };

    auto* rc = mi.Ent->AddComponent<RenderComponent>();
    rc->SetModel(mi.Model);
    rc->SetVisualRotationOffset({
        DirectX::XMConvertToRadians(mi.Data.ModelRotationOffset.x),
        DirectX::XMConvertToRadians(mi.Data.ModelRotationOffset.y),
        DirectX::XMConvertToRadians(mi.Data.ModelRotationOffset.z)
    });

    // Yeni FSM-tabanli animator: Idle / Walk / Attack / Death state'leri.
    auto* anim = mi.Ent->AddComponent<AnimatorComponent>();
    anim->SetModel(mi.Model);
    anim->SetOwnsModel(false);

    // Idle clip her zaman var ("idle" olarak kayitli).
    anim->RegisterClip(MonsterAnimState::Idle, "idle", true);

    // Walk clip: tercihen "run"; run_anim yoksa LoadModel idle.fbx'i "run"
    // alias'i olarak da yukler. Boylece Idle->Walk gecisi ayni dosyadan gelse
    // bile ayri clip adiyla calisir.
    anim->RegisterClip(MonsterAnimState::Walk, "run", true);

    // Attack clip(ler)i: DB/JSON secimi varsa once onlari kaydet, sonra klasorden bulunanlari ekle.
    bool hasAttack = false;
    std::vector<std::string> registeredAttackClips;
    auto registerAttackClip = [&](const std::string& clip)
    {
        if (clip.empty() || ContainsClip(registeredAttackClips, clip))
            return;
        anim->RegisterClip(MonsterAnimState::Attack, clip, false);
        registeredAttackClips.push_back(clip);
        hasAttack = true;
    };

    auto registerConfiguredAttackClip = [&](const std::string& fileName)
    {
        const std::string clip = ClipNameFromFile(fileName);
        if (!clip.empty() && ContainsClip(mi.ExtraClips, clip))
            registerAttackClip(clip);
    };

    registerConfiguredAttackClip(mi.Data.Attack1Anim);
    registerConfiguredAttackClip(mi.Data.Attack2Anim);
    for (auto& c : mi.ExtraClips)
    {
        if (c.find("attack") != std::string::npos)
        {
            registerAttackClip(c);
        }
    }
    if (!hasAttack)
        anim->RegisterClip(MonsterAnimState::Attack, "idle", false);

    // Death clip: DB/JSON secimi, yoksa "death" veya "die".
    std::string deathClip = ClipNameFromFile(mi.Data.DeathAnim);
    if (!deathClip.empty() && !ContainsClip(mi.ExtraClips, deathClip))
        deathClip.clear();
    for (auto& c : mi.ExtraClips)
    {
        if (!deathClip.empty())
            break;
        if (c.find("death") != std::string::npos || c.find("die") != std::string::npos)
        { deathClip = c; break; }
    }
    if (!deathClip.empty())
        anim->RegisterClip(MonsterAnimState::Death, deathClip, false);
    else
        anim->RegisterClip(MonsterAnimState::Death, "idle", false);

    // Idle ile basla.
    anim->Play(MonsterAnimState::Idle, /*force*/ true);

    if (!mi.Data.ServerAuthoritative)
    {
        auto* ai = mi.Ent->AddComponent<MonsterAIController>();
        ai->MaxHP           = mi.Data.MaxHP;
        ai->HP              = mi.Data.MaxHP;
        ai->AttackDamage    = mi.Data.AttackDamage;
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
    }

    m_Scene->AddEntity(mi.Ent);

    mi.HP            = mi.Data.MaxHP;
    mi.Alive         = true;
    mi.WaitingRespawn = false;
    mi.WaitingDeath  = false;
    mi.DeathTimer    = 0.0f;

    OutputDebugStringA(("[MonsterSystem] Monster spawn: " + entName +
        " attackClips=" + std::to_string(registeredAttackClips.size()) +
        " serverAuth=" + std::to_string(mi.Data.ServerAuthoritative ? 1 : 0) +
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
    mi.Transform = nullptr;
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
            if (mi.Data.ServerAuthoritative)
                continue;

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

    const int effectiveAmount = Homec::Combat::CalculateFinalDamage(amount, mi.Data.Defense);
    int dealt = (std::min)(effectiveAmount, mi.HP);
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

int MonsterSystem::ApplyServerDamage(int index, int finalDamage, int remainingHP)
{
    if (index < 0 || index >= (int)m_Monsters.size()) return 0;
    auto& mi = m_Monsters[index];
    if (!mi.Alive || finalDamage <= 0) return 0;

    const int clampedRemaining = (std::max)(0, (std::min)(remainingHP, mi.Data.MaxHP));
    const int dealt = (std::max)(0, mi.HP - clampedRemaining);
    mi.HP = clampedRemaining;

    if (mi.Ent)
    {
        if (auto* ai = mi.Ent->GetComponent<MonsterAIController>())
            ai->TakeDamage(dealt > 0 ? dealt : finalDamage);
    }

    if (mi.HP <= 0)
    {
        mi.HP = 0;
        if (!mi.WaitingDeath)
        {
            mi.WaitingDeath = true;
            mi.DeathTimer   = 0.0f;
            mi.Alive        = false;
        }
    }

    return finalDamage;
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
    if (mi.Transform)
        return mi.Transform->Position;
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
