using Dapper;
using Homec.ApiServer.Models;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Repositories;

public class SkillRepository
{
    private readonly DatabaseService _db;

    public SkillRepository(DatabaseService db)
    {
        _db = db;
    }

    // ── Active Skills ──

    public async Task<List<CharacterSkillEntity>> GetCharacterSkillsAsync(long characterId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        return (await conn.QueryAsync<CharacterSkillEntity>(
            """
            SELECT cs.id, cs.character_id, cs.skill_id,
                   s.name AS skill_name, s.base_damage, s.damage_percent, s.cooldown
            FROM character_skills cs
            JOIN skills s ON s.id = cs.skill_id
            WHERE cs.character_id = @Id
            """, new { Id = characterId })).AsList();
    }

    public async Task<bool> LearnSkillAsync(long characterId, long skillId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        try
        {
            var affected = await conn.ExecuteAsync(
                """
                INSERT INTO character_skills (character_id, skill_id)
                VALUES (@CharId, @SkillId)
                ON CONFLICT (character_id, skill_id) DO NOTHING
                """, new { CharId = characterId, SkillId = skillId });

            return affected > 0;
        }
        catch
        {
            return false;
        }
    }

    public async Task<List<SkillEntity>> GetAllSkillsAsync()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        return (await conn.QueryAsync<SkillEntity>(
            "SELECT id, name, base_damage, damage_percent, cooldown, required_level FROM skills ORDER BY id"
        )).AsList();
    }

    // ── Passive Skills ──

    public async Task<List<CharacterPassiveEntity>> GetCharacterPassivesAsync(long characterId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        return (await conn.QueryAsync<CharacterPassiveEntity>(
            """
            SELECT cp.id, cp.character_id, cp.passive_skill_id,
                   ps.name AS skill_name, ps.attack_percent, ps.defense_percent, ps.evasion_percent
            FROM character_passives cp
            JOIN passive_skills ps ON ps.id = cp.passive_skill_id
            WHERE cp.character_id = @Id
            """, new { Id = characterId })).AsList();
    }

    public async Task<bool> AssignPassiveAsync(long characterId, long passiveSkillId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        try
        {
            var affected = await conn.ExecuteAsync(
                """
                INSERT INTO character_passives (character_id, passive_skill_id)
                VALUES (@CharId, @PassiveId)
                ON CONFLICT (character_id, passive_skill_id) DO NOTHING
                """, new { CharId = characterId, PassiveId = passiveSkillId });

            return affected > 0;
        }
        catch
        {
            return false;
        }
    }

    public async Task<List<PassiveSkillEntity>> GetAllPassiveSkillsAsync()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        return (await conn.QueryAsync<PassiveSkillEntity>(
            "SELECT id, name, attack_percent, defense_percent, evasion_percent FROM passive_skills ORDER BY id"
        )).AsList();
    }
}
