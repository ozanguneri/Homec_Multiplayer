#include "Homec/Engine/SkillSystem.h"
#include "Homec/Engine/Scene.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/MonsterSystem.h"
#include "Homec/Engine/CombatLog.h"
#include "Homec/Engine/GameDataManager.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Model.h"

#include <Windows.h>
#include <cmath>
#include <string>

using namespace Homec::Engine;
using namespace DirectX;

// ==================== Skill Path Helper ====================

std::string Homec::Engine::GetSkillPath(CharacterClass playerClass)
{
    switch (playerClass)
    {
    case CharacterClass::Hunter:  return "skills/hunter/punch.fbx";
    case CharacterClass::Mage:    return "skills/mage/punch.fbx";
    case CharacterClass::Priest:  return "skills/priest/punch.fbx";
    case CharacterClass::Warrior: return "skills/warrior/punch.fbx";
    default:                      return "skills/hunter/punch.fbx";
    }
}

// ==================== CombatSystem ====================

CombatSystem::CombatSystem() = default;
CombatSystem::~CombatSystem() = default;

void CombatSystem::SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene)
{
    m_Renderer = renderer;
    m_Scene    = scene;
}

void CombatSystem::SetMonsterSystem(MonsterSystem* monsters)
{
    m_Monsters = monsters;
}

void CombatSystem::SetCombatLog(CombatLog* log)
{
    m_CombatLog = log;
}

void CombatSystem::SetGameData(GameDataManager* gameData)
{
    m_GameData = gameData;
}

void CombatSystem::SetAssetsPath(const std::string& assetsPath)
{
    m_AssetsPath = assetsPath;
}

void CombatSystem::SetSelectedTarget(int monsterIdx)
{
    m_SelectedTarget = monsterIdx;
}

void CombatSystem::InitPlayer(Entity* playerEntity,
                              Homec::Renderer::Model* playerModel,
                              CharacterClass playerClass)
{
    m_Player.PlayerEnt   = playerEntity;
    m_Player.PlayerModel = playerModel;
    m_Player.Class       = playerClass;
    m_Player.State       = PlayerState::Idle;
    m_Player.TargetMonsterIdx = -1;
    m_Player.DamageApplied    = false;
    m_Player.SkillAnimLoaded  = false;
    m_Player.AnimTimer        = 0.0f;

    // Pre-load skill animation for this class
    if (playerModel && m_Renderer)
    {
        std::string relPath = Homec::Engine::GetSkillPath(playerClass);
        std::string fullPath = m_AssetsPath + "/" + relPath;

        if (playerModel->LoadAnimFromFile(fullPath, "punch"))
        {
            m_Player.SkillAnimLoaded = true;
            OutputDebugStringA(("[SkillSystem] Skill anim yuklendi: " + fullPath + "\n").c_str());
        }
        else
        {
            OutputDebugStringA(("[SkillSystem] Skill anim yuklenemedi: " + fullPath + "\n").c_str());
        }
    }

    // Animation timing: 40 frames at 30 FPS
    m_Player.AnimDuration = 40.0f / 30.0f;   // ~1.333 seconds
    m_Player.DamageTime   = 20.0f / 30.0f;   // ~0.667 seconds
}

// ==================== R Key Handler ====================

void CombatSystem::HandleRKey()
{
    // Prevent re-trigger while attacking or moving to target
    if (m_Player.State != PlayerState::Idle) return;
    if (!m_Player.PlayerEnt || !m_Monsters) return;

    auto* ptf = m_Player.PlayerEnt->GetComponent<TransformComponent>();
    if (!ptf) return;

    // Use pre-selected target if available, otherwise find nearest
    int target = -1;
    if (m_SelectedTarget >= 0 && m_Monsters->IsAlive(m_SelectedTarget))
    {
        target = m_SelectedTarget;
    }
    else
    {
        target = m_Monsters->FindNearest(ptf->Position, 50.0f);
    }

    if (target < 0)
    {
        if (m_CombatLog)
            m_CombatLog->AddMessage(L"Etrafta canavar yok!", 1.0f, 0.4f, 0.4f);
        return;
    }

    m_Player.TargetMonsterIdx = target;

    float dist = DistanceToTarget();
    if (dist <= m_Player.AttackRange)
    {
        StartAttack();
    }
    else
    {
        m_Player.State = PlayerState::MovingToTarget;
        OutputDebugStringA("[SkillSystem] Moving to target...\n");
    }
}

// ==================== Update ====================

void CombatSystem::Update(float deltaTime)
{
    if (!m_Player.PlayerEnt) return;

    switch (m_Player.State)
    {
    case PlayerState::Idle:
        // Nothing to do
        break;

    case PlayerState::MovingToTarget:
        UpdateMovingToTarget(deltaTime);
        break;

    case PlayerState::Attacking:
        UpdateAttacking(deltaTime);
        break;
    }
}

// ==================== Moving To Target ====================

void CombatSystem::UpdateMovingToTarget(float deltaTime)
{
    if (!m_Monsters || m_Player.TargetMonsterIdx < 0)
    {
        ReturnToIdle();
        return;
    }

    // Check if target is still alive
    if (!m_Monsters->IsAlive(m_Player.TargetMonsterIdx))
    {
        if (m_CombatLog)
            m_CombatLog->AddMessage(L"Hedef oldu!", 1.0f, 0.4f, 0.4f);
        ReturnToIdle();
        return;
    }

    float dist = DistanceToTarget();
    if (dist <= m_Player.AttackRange)
    {
        StartAttack();
        return;
    }

    // Move toward target
    auto* ptf = m_Player.PlayerEnt->GetComponent<TransformComponent>();
    if (!ptf) { ReturnToIdle(); return; }

    XMFLOAT3 targetPos = GetTargetPosition();

    float dx = targetPos.x - ptf->Position.x;
    float dy = targetPos.y - ptf->Position.y;
    float dz = targetPos.z - ptf->Position.z;
    float len = sqrtf(dx * dx + dy * dy + dz * dz);

    if (len > 0.001f)
    {
        dx /= len;
        dy /= len;
        dz /= len;

        float moveStep = m_Player.MoveSpeed * deltaTime;
        // Don't overshoot: stop at attack range
        if (moveStep > (dist - m_Player.AttackRange))
            moveStep = dist - m_Player.AttackRange;

        ptf->Position.x += dx * moveStep;
        ptf->Position.y += dy * moveStep;
        ptf->Position.z += dz * moveStep;

        // Rotate toward target
        ptf->Rotation.y = atan2f(dx, dz);
    }
}

// ==================== Attacking ====================

void CombatSystem::StartAttack()
{
    // Rotate player toward target before starting animation
    RotateTowardTarget();

    // Switch to punch animation
    if (m_Player.PlayerModel && m_Player.SkillAnimLoaded)
    {
        m_Player.PlayerModel->ResetAnimTime();
        m_Player.PlayerModel->SetActiveClip("punch");
    }

    m_Player.State        = PlayerState::Attacking;
    m_Player.AnimTimer    = 0.0f;
    m_Player.DamageApplied = false;

    // Combat log: "using Punch"
    if (m_CombatLog)
    {
        std::wstring skillName(m_Player.SkillClipName.begin(), m_Player.SkillClipName.end());
        // Capitalize first letter
        if (!skillName.empty()) skillName[0] = towupper(skillName[0]);
        m_CombatLog->AddMessage(L"Using " + skillName, 0.3f, 0.8f, 1.0f);
    }

    OutputDebugStringA("[SkillSystem] Attack started!\n");
}

void CombatSystem::UpdateAttacking(float deltaTime)
{
    m_Player.AnimTimer += deltaTime;

    // Update animation on the model
    if (m_Player.PlayerModel && m_Renderer)
    {
        m_Player.PlayerModel->UpdateAnimation(deltaTime, m_Renderer->GetContext());
    }

    // Apply damage at the right time (frame 20 / 30 fps)
    if (!m_Player.DamageApplied && m_Player.AnimTimer >= m_Player.DamageTime)
    {
        ApplyDamage();
        m_Player.DamageApplied = true;
    }

    // Animation finished?
    if (m_Player.AnimTimer >= m_Player.AnimDuration)
    {
        ReturnToIdle();
    }
}

// ==================== Rotation ====================

void CombatSystem::RotateTowardTarget()
{
    if (!m_Player.PlayerEnt || !m_Monsters || m_Player.TargetMonsterIdx < 0) return;

    auto* ptf = m_Player.PlayerEnt->GetComponent<TransformComponent>();
    if (!ptf) return;

    XMFLOAT3 targetPos = GetTargetPosition();
    float dx = targetPos.x - ptf->Position.x;
    float dz = targetPos.z - ptf->Position.z;
    ptf->Rotation.y = atan2f(dx, dz);
}

// ==================== Damage ====================

void CombatSystem::ApplyDamage()
{
    if (!m_Monsters || m_Player.TargetMonsterIdx < 0) return;

    if (!m_Monsters->IsAlive(m_Player.TargetMonsterIdx))
        return;

    int damage = (m_GameData && m_GameData->IsLoaded() && m_GameData->GetAttack() > 0)
                 ? m_GameData->GetAttack() : 50;
    int dealt = m_Monsters->TakeDamage(m_Player.TargetMonsterIdx, damage);

    // Class name for combat log
    const wchar_t* className = CharacterClassName(m_Player.Class);

    if (dealt > 0 && m_CombatLog)
    {
        std::wstring msg = std::wstring(className) + L" hit monster for " +
                           std::to_wstring(dealt) + L" damage!";
        m_CombatLog->AddMessage(msg, 1.0f, 0.9f, 0.3f);
    }

    // Print to debug output
    std::string classNameA;
    switch (m_Player.Class)
    {
    case CharacterClass::Hunter:  classNameA = "Hunter";  break;
    case CharacterClass::Mage:    classNameA = "Mage";    break;
    case CharacterClass::Priest:  classNameA = "Priest";  break;
    case CharacterClass::Warrior: classNameA = "Warrior"; break;
    default:                      classNameA = "Unknown"; break;
    }
    OutputDebugStringA(("[SkillSystem] " + classNameA + " hit monster\n").c_str());

    // Check if monster died
    if (!m_Monsters->IsAlive(m_Player.TargetMonsterIdx))
    {
        int expReward = m_Monsters->GetExpReward(m_Player.TargetMonsterIdx);
        if (m_CombatLog)
        {
            m_CombatLog->AddMessage(L"Canavar oldu! +" + std::to_wstring(expReward) + L" EXP",
                0.3f, 1.0f, 0.5f);
        }
        OutputDebugStringA(("[SkillSystem] Monster killed! +" + std::to_string(expReward) + " EXP\n").c_str());
    }
}

// ==================== Return To Idle ====================

void CombatSystem::ReturnToIdle()
{
    // Switch back to idle animation
    if (m_Player.PlayerModel && m_Player.PlayerModel->HasClip(m_Player.IdleClipName))
    {
        m_Player.PlayerModel->ResetAnimTime();
        m_Player.PlayerModel->SetActiveClip(m_Player.IdleClipName);
    }

    m_Player.State            = PlayerState::Idle;
    m_Player.TargetMonsterIdx = -1;
    m_Player.AnimTimer        = 0.0f;
    m_Player.DamageApplied    = false;

    OutputDebugStringA("[SkillSystem] Returned to idle.\n");
}

// ==================== Helpers ====================

float CombatSystem::DistanceToTarget() const
{
    if (!m_Player.PlayerEnt || !m_Monsters || m_Player.TargetMonsterIdx < 0)
        return FLT_MAX;

    auto* ptf = m_Player.PlayerEnt->GetComponent<TransformComponent>();
    if (!ptf) return FLT_MAX;

    XMFLOAT3 targetPos = m_Monsters->GetPosition(m_Player.TargetMonsterIdx);
    float dx = targetPos.x - ptf->Position.x;
    float dy = targetPos.y - ptf->Position.y;
    float dz = targetPos.z - ptf->Position.z;
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

XMFLOAT3 CombatSystem::GetTargetPosition() const
{
    if (!m_Monsters || m_Player.TargetMonsterIdx < 0)
        return { 0, 0, 0 };
    return m_Monsters->GetPosition(m_Player.TargetMonsterIdx);
}
