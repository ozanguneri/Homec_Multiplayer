#include "Homec/GameServer/Game/PlayerSession.h"
#include "Homec/GameServer/Game/StatSystem.h"
#include <algorithm>

namespace Homec::GameServer::Game
{
    PlayerSession::PlayerSession(uint32_t playerId, uint32_t connectionId,
                                  const std::string& username)
        : m_PlayerId(playerId)
        , m_ConnectionId(connectionId)
        , m_Username(username)
    {
        m_State.PlayerId = playerId;
    }

    void PlayerSession::SetPosition(float x, float y, float z)
    {
        m_Position.X = x;
        m_Position.Y = y;
        m_Position.Z = z;
        m_State.PosX = x;
        m_State.PosY = y;
        m_State.PosZ = z;
    }

    void PlayerSession::SetDirection(float dx, float dz)
    {
        m_Position.DirX = dx;
        m_Position.DirZ = dz;
    }

    void PlayerSession::TakeDamage(int32_t damage)
    {
        m_State.CurrentHP = (std::max)(0, m_State.CurrentHP - damage);
        m_State.NeedsSave = true;
        // Sync legacy stats
        m_Stats.CurrentHP = m_State.CurrentHP;
    }

    void PlayerSession::Heal(int32_t amount)
    {
        m_State.CurrentHP = (std::min)(m_State.Combat.TotalHP, m_State.CurrentHP + amount);
        m_Stats.CurrentHP = m_State.CurrentHP;
    }

    void PlayerSession::SyncStatsFromState()
    {
        if (m_State.Combat.Dirty)
            RecalculateCombatStats(m_State);

        m_Stats.Level     = m_State.Level;
        m_Stats.Experience = static_cast<uint32_t>(m_State.Experience);
        m_Stats.CurrentHP = m_State.CurrentHP;
        m_Stats.MaxHP     = m_State.Combat.TotalHP;
        m_Stats.CurrentMP = m_State.CurrentMP;
        m_Stats.MaxMP     = m_State.Combat.TotalMP;
        m_Stats.Attack    = m_State.Combat.TotalAttack;
        m_Stats.Defense   = m_State.Combat.TotalDefense;
    }

    void PlayerSession::SetLastMovePosition(float x, float y, float z)
    {
        m_LastX = x;
        m_LastY = y;
        m_LastZ = z;
    }

    void PlayerSession::GetLastMovePosition(float& x, float& y, float& z) const
    {
        x = m_LastX;
        y = m_LastY;
        z = m_LastZ;
    }
}
