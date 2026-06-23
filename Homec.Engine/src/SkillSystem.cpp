#include "Homec/Engine/SkillSystem.h"
#include "Homec/Engine/Scene.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/MonsterSystem.h"
#include "Homec/Engine/CombatLog.h"
#include "Homec/Engine/GameDataManager.h"
#include "Homec/Engine/PlayerController.h"
#include "Homec/Engine/CharacterAnimatorComponent.h"
#include "Homec/Engine/ModularCharacterComponent.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Model.h"

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>
#include <utility>

using namespace Homec::Engine;
using namespace DirectX;

namespace
{
    bool IsAbsolutePath(const std::string& path)
    {
        return (path.size() > 1 && path[1] == ':') ||
               (!path.empty() && (path[0] == '/' || path[0] == '\\'));
    }

    std::string JoinAssetPath(const std::string& assetsPath, const std::string& relativePath)
    {
        if (relativePath.empty() || IsAbsolutePath(relativePath))
            return relativePath;
        if (assetsPath.empty())
            return relativePath;
        if (assetsPath.back() == '/' || assetsPath.back() == '\\')
            return assetsPath + relativePath;
        return assetsPath + "/" + relativePath;
    }

    void SetModelClip(Homec::Renderer::Model* model, const std::initializer_list<const char*>& clips)
    {
        if (!model)
            return;

        for (const char* clip : clips)
        {
            if (clip && model->HasClip(clip))
            {
                model->SetActiveClip(clip);
                return;
            }
        }
    }

    void SetMovementAnimation(Entity* player, Homec::Renderer::Model* model, bool moving)
    {
        if (moving)
            SetModelClip(model, { "run", "walk", "walking", "forward" });

        if (!player)
            return;

        if (auto* animator = player->GetComponent<CharacterAnimatorComponent>())
        {
            animator->SetMovementState(moving
                ? CharacterAnimatorComponent::MovementState::Forward
                : CharacterAnimatorComponent::MovementState::Idle);
        }

        if (auto* modular = player->GetComponent<ModularCharacterComponent>())
        {
            modular->SetMovementState(moving
                ? ModularCharacterComponent::MovementState::Forward
                : ModularCharacterComponent::MovementState::Idle);
        }
    }
}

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

void CombatSystem::SetPlayerClass(CharacterClass playerClass)
{
    m_Player.Class = playerClass;
}

void CombatSystem::SetServerAttackFunc(ServerAttackFunc func)
{
    m_ServerAttack = std::move(func);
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
    m_Player.SkillClipName    = "punch";
    m_Player.ActiveSkillName  = "Punch";
    m_Player.ActiveSkillId    = 0;
    m_Player.ActiveSkillBaseDamage = 0;
    m_Player.ActiveSkillDamagePercent = 1.0f;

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
    HandleSkill(0);
}

void CombatSystem::HandleSkill(uint32_t skillId)
{
    if (m_Player.State == PlayerState::MovingToTarget)
    {
        if (m_CombatLog && skillId != 0)
            m_CombatLog->AddMessage(L"Skill too far.", 1.0f, 0.75f, 0.25f);
        return;
    }

    // Prevent re-trigger while attacking
    if (m_Player.State != PlayerState::Idle) return;
    if (!m_Player.PlayerEnt || !m_Monsters) return;
    if (!ConfigureActiveSkill(skillId)) return;

    auto* ptf = m_Player.PlayerEnt->GetComponent<TransformComponent>();
    if (!ptf) return;

    // Skills use the player's explicit target. Do not auto-pull the nearest
    // monster when nothing is selected.
    int target = -1;
    if (m_SelectedTarget >= 0 && m_Monsters->IsAlive(m_SelectedTarget))
    {
        target = m_SelectedTarget;
    }

    if (target < 0)
    {
        if (m_CombatLog)
            m_CombatLog->AddMessage(L"Hedef secili degil.", 1.0f, 0.4f, 0.4f);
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
        if (m_CombatLog && skillId != 0)
            m_CombatLog->AddMessage(L"Skill too far.", 1.0f, 0.75f, 0.25f);
        SetMovementAnimation(m_Player.PlayerEnt, m_Player.PlayerModel, true);
        m_Player.State = PlayerState::MovingToTarget;
        OutputDebugStringA("[SkillSystem] Moving to target...\n");
    }
}

bool CombatSystem::ConfigureActiveSkill(uint32_t skillId)
{
    m_Player.ActiveSkillId = 0;
    m_Player.ActiveSkillBaseDamage = 0;
    m_Player.ActiveSkillDamagePercent = 1.0f;
    m_Player.ActiveSkillName = "Punch";
    m_Player.SkillClipName = "punch";
    m_Player.SkillAnimLoaded = m_Player.PlayerModel && m_Player.PlayerModel->HasClip("punch");
    m_Player.AttackRange = 1.0f;

    if (skillId == 0)
        return true;

    if (!m_GameData || !m_GameData->IsLoaded())
    {
        if (m_CombatLog)
            m_CombatLog->AddMessage(L"Skill verisi hazir degil.", 1.0f, 0.4f, 0.4f);
        return false;
    }

    const SkillData* skill = nullptr;
    for (const auto& candidate : m_GameData->GetData().Skills)
    {
        if (static_cast<uint32_t>(candidate.SkillId) == skillId)
        {
            skill = &candidate;
            break;
        }
    }

    if (!skill)
    {
        if (m_CombatLog)
            m_CombatLog->AddMessage(L"Skill bulunamadi.", 1.0f, 0.4f, 0.4f);
        return false;
    }

    if (skill->ClassType != static_cast<int32_t>(m_Player.Class))
    {
        if (m_CombatLog)
            m_CombatLog->AddMessage(L"Bu skill bu job icin kullanilamaz.", 1.0f, 0.4f, 0.4f);
        return false;
    }

    const uint16_t playerLevel = m_GameData->GetData().Level;
    const int32_t requiredLevel = (std::max)(1, skill->RequiredLevel);
    const int32_t requiredPoints = (std::max)(0, skill->SkillPointsRequired);
    int32_t treePoints = 0;
    for (const auto& candidate : m_GameData->GetData().Skills)
    {
        if (candidate.SkillTreeType == skill->SkillTreeType)
            treePoints = (std::max)(treePoints, candidate.AllocatedPoints);
    }
    if (playerLevel < static_cast<uint16_t>(requiredLevel) ||
        treePoints < requiredPoints)
    {
        if (m_CombatLog)
            m_CombatLog->AddMessage(L"Skill henuz acik degil.", 1.0f, 0.4f, 0.4f);
        return false;
    }

    m_Player.ActiveSkillId = skillId;
    m_Player.ActiveSkillBaseDamage = skill->BaseDamage;
    m_Player.ActiveSkillDamagePercent = skill->DamagePercent > 0.0f ? skill->DamagePercent : 1.0f;
    m_Player.AttackRange = skill->CastRange > 0.0f ? skill->CastRange : 1.0f;
    m_Player.ActiveSkillName = skill->Name.empty()
        ? (!skill->Code.empty() ? skill->Code : "Skill")
        : skill->Name;

    if (!skill->AnimationPath.empty() && m_Player.PlayerModel)
    {
        const std::string clipName = "skill_" + std::to_string(skillId);
        if (m_Player.PlayerModel->HasClip(clipName) ||
            m_Player.PlayerModel->LoadAnimFromFile(JoinAssetPath(m_AssetsPath, skill->AnimationPath), clipName))
        {
            m_Player.SkillClipName = clipName;
            m_Player.SkillAnimLoaded = true;
            return true;
        }

        OutputDebugStringA(("[SkillSystem] Skill anim yuklenemedi, punch fallback: " +
            skill->AnimationPath + "\n").c_str());
    }

    m_Player.SkillAnimLoaded = m_Player.PlayerModel && m_Player.PlayerModel->HasClip("punch");
    return true;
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
    SetMovementAnimation(m_Player.PlayerEnt, m_Player.PlayerModel, true);

    XMFLOAT3 targetPos = GetTargetPosition();

    float dx = targetPos.x - ptf->Position.x;
    float dz = targetPos.z - ptf->Position.z;
    float len = sqrtf(dx * dx + dz * dz);

    if (len > 0.001f)
    {
        dx /= len;
        dz /= len;

        float moveSpeed = m_Player.MoveSpeed;
        if (deltaTime > 0.0f && moveSpeed * deltaTime > (dist - m_Player.AttackRange))
            moveSpeed = (dist - m_Player.AttackRange) / deltaTime;

        if (auto* playerCtrl = m_Player.PlayerEnt->GetComponent<PlayerController>())
        {
            if (!m_Scene || !playerCtrl->MoveAndSlide({ dx, 0.0f, dz }, moveSpeed, deltaTime, m_Scene->GetCollisionManager()))
            {
                ReturnToIdle();
                return;
            }
        }
        else
        {
            ptf->Position.x += dx * moveSpeed * deltaTime;
            ptf->Position.z += dz * moveSpeed * deltaTime;
        }

        // Rotate toward target
        ptf->Rotation.y = atan2f(dx, dz);
    }
}

// ==================== Attacking ====================

void CombatSystem::StartAttack()
{
    // Rotate player toward target before starting animation
    RotateTowardTarget();

    // Switch to active skill animation
    if (m_Player.PlayerModel && m_Player.SkillAnimLoaded)
    {
        m_Player.PlayerModel->ResetAnimTime();
        m_Player.PlayerModel->SetActiveClip(m_Player.SkillClipName);
    }

    m_Player.State        = PlayerState::Attacking;
    m_Player.AnimTimer    = 0.0f;
    m_Player.DamageApplied = false;

    // Combat log: "using Punch"
    if (m_CombatLog)
    {
        std::wstring skillName(m_Player.ActiveSkillName.begin(), m_Player.ActiveSkillName.end());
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

    if (m_ServerAttack && m_ServerAttack(m_Player.TargetMonsterIdx, m_Player.ActiveSkillId))
    {
        if (m_CombatLog)
            m_CombatLog->AddMessage(L"Attack sent", 0.3f, 0.8f, 1.0f);
        return;
    }

    int damage = (m_GameData && m_GameData->IsLoaded() && m_GameData->GetAttack() > 0)
                 ? m_GameData->GetAttack() : 50;
    if (m_Player.ActiveSkillId != 0)
    {
        damage = static_cast<int>(
            (damage + m_Player.ActiveSkillBaseDamage) *
            (std::max)(0.01f, m_Player.ActiveSkillDamagePercent));
        damage = (std::max)(1, damage);
    }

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
    SetMovementAnimation(m_Player.PlayerEnt, nullptr, false);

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
    m_Player.ActiveSkillId    = 0;
    m_Player.ActiveSkillBaseDamage = 0;
    m_Player.ActiveSkillDamagePercent = 1.0f;
    m_Player.ActiveSkillName  = "Punch";
    m_Player.SkillClipName    = "punch";
    m_Player.SkillAnimLoaded  = m_Player.PlayerModel && m_Player.PlayerModel->HasClip("punch");
    m_Player.AttackRange      = 1.0f;

    OutputDebugStringA("[SkillSystem] Returned to idle.\n");
}

void CombatSystem::CancelCurrentAction()
{
    if (m_Player.State == PlayerState::Idle)
        return;

    ReturnToIdle();
    OutputDebugStringA("[SkillSystem] Current action cancelled by player input.\n");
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
