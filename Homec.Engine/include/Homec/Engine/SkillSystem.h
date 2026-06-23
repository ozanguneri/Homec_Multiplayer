#pragma once

#include "CharacterData.h"
#include <DirectXMath.h>
#include <functional>
#include <string>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Renderer { class DX11Renderer; class Model; }

namespace Homec::Engine
{
    class Entity;
    class Scene;
    class MonsterSystem;
    class CombatLog;
    class GameDataManager;

    // ==================== Player State Machine ====================

    enum class PlayerState
    {
        Idle,
        MovingToTarget,
        Attacking
    };

    // ==================== Skill Path Helper ====================

    // Returns the animation file path for the given class (e.g. "skills/hunter/punch.fbx")
    HOMEC_ENGINE_API std::string GetSkillPath(CharacterClass playerClass);

    // ==================== Player Skill Info ====================

    struct PlayerSkillInfo
    {
        CharacterClass         Class       = CharacterClass::Hunter;
        PlayerState            State       = PlayerState::Idle;
        Entity*                PlayerEnt   = nullptr;
        Homec::Renderer::Model* PlayerModel = nullptr;

        // Target tracking
        int   TargetMonsterIdx = -1;
        float AttackRange      = 1.0f;
        float MoveSpeed        = 20.0f;

        // Animation tracking
        float AnimTimer        = 0.0f;
        float AnimDuration     = 0.0f;   // total duration in seconds (40 frames / 30 fps)
        float DamageTime       = 0.0f;   // frame 20 / 30 fps
        bool  DamageApplied    = false;
        bool  SkillAnimLoaded  = false;

        // Stored idle clip name to return to after attack
        std::string IdleClipName = "idle";
        std::string SkillClipName = "punch";
        std::string ActiveSkillName = "Punch";
        uint32_t ActiveSkillId = 0;
        int32_t ActiveSkillBaseDamage = 0;
        float ActiveSkillDamagePercent = 1.0f;
    };

    // ==================== Combat System ====================

    class HOMEC_ENGINE_API CombatSystem
    {
    public:
        using ServerAttackFunc = std::function<bool(int monsterIdx, uint32_t skillId)>;

        CombatSystem();
        ~CombatSystem();

        void SetRendererAndScene(Homec::Renderer::DX11Renderer* renderer, Scene* scene);
        void SetMonsterSystem(MonsterSystem* monsters);
        void SetCombatLog(CombatLog* log);
        void SetGameData(GameDataManager* gameData);
        void SetAssetsPath(const std::string& assetsPath);
        void SetPlayerClass(CharacterClass playerClass);
        void SetServerAttackFunc(ServerAttackFunc func);

        // Set a pre-selected monster target (from mouse click)
        void SetSelectedTarget(int monsterIdx);

        // Initialize the player skill info (call once after player entity is set up)
        void InitPlayer(Entity* playerEntity,
                        Homec::Renderer::Model* playerModel,
                        CharacterClass playerClass);

        // Call when R key is pressed
        void HandleRKey();

        // Call when a hotbar skill is used
        void HandleSkill(uint32_t skillId);

        // Call every frame
        void Update(float deltaTime);

        // Query current state
        PlayerState GetPlayerState() const { return m_Player.State; }
        bool        IsAttacking()    const { return m_Player.State == PlayerState::Attacking; }
        bool        IsMovingToTarget() const { return m_Player.State == PlayerState::MovingToTarget; }
        void        CancelCurrentAction();

    private:
        void StartAttack();
        void UpdateMovingToTarget(float deltaTime);
        void UpdateAttacking(float deltaTime);
        void RotateTowardTarget();
        void ApplyDamage();
        void ReturnToIdle();
        bool ConfigureActiveSkill(uint32_t skillId);
        float DistanceToTarget() const;
        DirectX::XMFLOAT3 GetTargetPosition() const;

        PlayerSkillInfo m_Player;

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        Scene*                         m_Scene    = nullptr;
        MonsterSystem*                 m_Monsters = nullptr;
        CombatLog*                     m_CombatLog = nullptr;
        GameDataManager*               m_GameData = nullptr;
        ServerAttackFunc               m_ServerAttack;
        std::string                    m_AssetsPath;
        int                            m_SelectedTarget = -1;  // pre-selected via mouse click
    };
}
