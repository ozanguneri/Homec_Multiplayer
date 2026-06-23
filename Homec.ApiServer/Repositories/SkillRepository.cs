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
            SELECT cs.id AS "Id", cs.character_id AS "CharacterId", cs.skill_id AS "SkillId",
                   COALESCE(cs.allocated_points, 0) AS "AllocatedPoints",
                   s.name AS "SkillName", COALESCE(s.base_damage, 0) AS "BaseDamage",
                   COALESCE(s.skill_tree_type, 0) AS "SkillTreeType",
                   COALESCE(s.damage_percent, 1.0) AS "DamagePercent",
                   COALESCE(s.cooldown, 1.0) AS "Cooldown",
                   COALESCE(s.cast_range, 1.5) AS "CastRange",
                   COALESCE(s.animation_path, '') AS "AnimationPath",
                   COALESCE(s.icon_path, '') AS "IconPath",
                   COALESCE(s.effect_type, 0) AS "EffectType",
                   COALESCE(s.effect_chance, 0.0) AS "EffectChance",
                   COALESCE(s.effect_base_damage, 0) AS "EffectBaseDamage",
                   COALESCE(s.effect_damage_percent, 0.0) AS "EffectDamagePercent",
                   COALESCE(s.effect_duration, 0.0) AS "EffectDuration",
                   COALESCE(s.effect_tick_interval, 1.0) AS "EffectTickInterval"
            FROM character_skills cs
            JOIN skills s ON s.id = cs.skill_id
            JOIN characters c ON c.id = cs.character_id
            WHERE cs.character_id = @Id
              AND COALESCE(s.enabled, TRUE) = TRUE
              AND COALESCE(s.class_type, 0) = COALESCE(c.class_type, 0)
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
                INSERT INTO character_skills (character_id, skill_id, allocated_points)
                SELECT @CharId, s.id, 0
                FROM skills s
                JOIN characters c ON c.id = @CharId
                WHERE s.id = @SkillId
                  AND COALESCE(s.enabled, TRUE) = TRUE
                  AND COALESCE(s.class_type, 0) = COALESCE(c.class_type, 0)
                ON CONFLICT (character_id, skill_id) DO NOTHING
                """, new { CharId = characterId, SkillId = skillId });

            return affected > 0;
        }
        catch
        {
            return false;
        }
    }

    public async Task<List<SkillEntity>> GetAllSkillsAsync(short? classType = null)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        return (await conn.QueryAsync<SkillEntity>(
            """
            SELECT id AS "Id", COALESCE(code, '') AS "Code", name AS "Name",
                   COALESCE(class_type, 0) AS "ClassType",
                   COALESCE(skill_tree_type, 0) AS "SkillTreeType",
                   COALESCE(base_damage, 0) AS "BaseDamage",
                   COALESCE(damage_percent, 1.0) AS "DamagePercent",
                   COALESCE(cooldown, 1.0) AS "Cooldown",
                   COALESCE(cast_range, 1.5) AS "CastRange",
                   COALESCE(required_level, 1) AS "RequiredLevel",
                   COALESCE(skill_points_required, 0) AS "SkillPointsRequired",
                   COALESCE(animation_path, '') AS "AnimationPath",
                   COALESCE(icon_path, '') AS "IconPath",
                   COALESCE(effect_type, 0) AS "EffectType",
                   COALESCE(effect_chance, 0.0) AS "EffectChance",
                   COALESCE(effect_base_damage, 0) AS "EffectBaseDamage",
                   COALESCE(effect_damage_percent, 0.0) AS "EffectDamagePercent",
                   COALESCE(effect_duration, 0.0) AS "EffectDuration",
                   COALESCE(effect_tick_interval, 1.0) AS "EffectTickInterval",
                   COALESCE(enabled, TRUE) AS "Enabled"
            FROM skills
            WHERE COALESCE(enabled, TRUE) = TRUE
              AND (@ClassType::smallint IS NULL OR COALESCE(class_type, 0) = @ClassType::smallint)
            ORDER BY class_type, skill_tree_type, skill_points_required, required_level, name
            """,
            new { ClassType = classType })).AsList();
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
