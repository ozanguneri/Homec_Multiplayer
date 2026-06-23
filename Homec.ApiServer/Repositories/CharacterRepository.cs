using Dapper;
using Homec.ApiServer.Models;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Repositories;

public class CharacterRepository
{
    private readonly DatabaseService _db;
    private readonly ILogger<CharacterRepository> _logger;

    public CharacterRepository(DatabaseService db, ILogger<CharacterRepository> logger)
    {
        _db = db;
        _logger = logger;
    }

    /// <summary>
    /// Loads full character state: character row + stats + combat cache + equipment + passives + skills.
    /// Used by the game server when a player connects.
    /// </summary>
    public async Task<FullCharacterResponse> LoadFullCharacterAsync(long characterId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        var character = await conn.QueryFirstOrDefaultAsync<CharacterEntity>(
            """
            SELECT id, account_id, server_id, nickname AS name, level, experience,
                   pos_x, pos_y, pos_z, map_name AS map_id, class_type
            FROM characters WHERE id = @Id AND deleted_at IS NULL
            """, new { Id = characterId });

        if (character is null)
            return new FullCharacterResponse { Success = false };

        var stats = await conn.QueryFirstOrDefaultAsync<CharStatEntity>(
            """
            SELECT character_id, stat_points, COALESCE(skill_points, 0) AS skill_points,
                   hp_points, mp_points,
                   str, dex, int_stat, base_hp, base_mp
            FROM char_stats WHERE character_id = @Id
            """, new { Id = characterId });

        var combat = await conn.QueryFirstOrDefaultAsync<CombatCacheEntity>(
            """
            SELECT character_id, total_hp, total_mp, total_attack, total_defense, updated_at
            FROM char_combat_cache WHERE character_id = @Id
            """, new { Id = characterId });

        var items = (await conn.QueryAsync<CharacterItemEntity>(
            """
            SELECT ci.id AS Id, ci.character_id AS CharacterId, ci.item_id AS ItemId,
                   ci.is_equipped AS IsEquipped, ci.slot_type AS SlotType,
                   i.name AS ItemName, i.item_type AS ItemType,
                   COALESCE(i.equip_slot, ci.slot_type) AS EquipSlot,
                   i.weapon_damage AS WeaponDamage, i.defense AS ItemDefense,
                   COALESCE(i.visual_model_path, '') AS VisualModelPath
            FROM character_items ci
            JOIN items i ON i.id = ci.item_id
            WHERE ci.character_id = @Id
            """, new { Id = characterId })).AsList();

        var passives = (await conn.QueryAsync<CharacterPassiveEntity>(
            """
            SELECT cp.id, cp.character_id, cp.passive_skill_id,
                   ps.name AS skill_name, ps.attack_percent, ps.defense_percent, ps.evasion_percent
            FROM character_passives cp
            JOIN passive_skills ps ON ps.id = cp.passive_skill_id
            WHERE cp.character_id = @Id
            """, new { Id = characterId })).AsList();

        var skills = (await conn.QueryAsync<CharacterSkillEntity>(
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

        return new FullCharacterResponse
        {
            Success   = true,
            Character = character,
            Stats     = stats,
            Combat    = combat,
            Items     = items,
            Passives  = passives,
            Skills    = skills
        };
    }

    /// <summary>
    /// Full save from game server: character row + stats + combat cache + equipment sync.
    /// Runs inside a single transaction for atomicity.
    /// </summary>
    public async Task<bool> SaveFullCharacterAsync(SaveCharacterRequest req)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();
        await using var tx = await conn.BeginTransactionAsync();

        try
        {
            // 1) Update character row
            await conn.ExecuteAsync(
                """
                UPDATE characters SET
                    level = @Level, experience = @Experience,
                    pos_x = @PosX, pos_y = @PosY, pos_z = @PosZ,
                    map_name = @MapId, class_type = @ClassType,
                    last_online_at = NOW()
                WHERE id = @CharacterId AND deleted_at IS NULL
                """, req, tx);

            // 2) Upsert char_stats
            if (req.Stats is not null)
            {
                await conn.ExecuteAsync(
                    """
                    INSERT INTO char_stats (character_id, stat_points, skill_points, hp_points, mp_points, str, dex, int_stat, base_hp, base_mp)
                    VALUES (@CharacterId, @StatPoints, @SkillPoints, @HpPoints, @MpPoints, @Str, @Dex, @IntStat, @BaseHp, @BaseMp)
                    ON CONFLICT (character_id) DO UPDATE SET
                        stat_points = EXCLUDED.stat_points,
                        skill_points = EXCLUDED.skill_points,
                        hp_points   = EXCLUDED.hp_points,
                        mp_points   = EXCLUDED.mp_points,
                        str         = EXCLUDED.str,
                        dex         = EXCLUDED.dex,
                        int_stat    = EXCLUDED.int_stat,
                        base_hp     = EXCLUDED.base_hp,
                        base_mp     = EXCLUDED.base_mp
                    """,
                    new
                    {
                        CharacterId = req.CharacterId,
                        req.Stats.StatPoints,
                        req.Stats.SkillPoints,
                        req.Stats.HpPoints,
                        req.Stats.MpPoints,
                        req.Stats.Str,
                        req.Stats.Dex,
                        req.Stats.IntStat,
                        req.Stats.BaseHp,
                        req.Stats.BaseMp
                    }, tx);
            }

            // 3) Upsert combat cache
            if (req.CombatCache is not null)
            {
                await conn.ExecuteAsync(
                    """
                    INSERT INTO char_combat_cache (character_id, total_hp, total_mp, total_attack, total_defense, updated_at)
                    VALUES (@CharacterId, @TotalHp, @TotalMp, @TotalAttack, @TotalDefense, NOW())
                    ON CONFLICT (character_id) DO UPDATE SET
                        total_hp      = EXCLUDED.total_hp,
                        total_mp      = EXCLUDED.total_mp,
                        total_attack  = EXCLUDED.total_attack,
                        total_defense = EXCLUDED.total_defense,
                        updated_at    = NOW()
                    """,
                    new
                    {
                        CharacterId = req.CharacterId,
                        req.CombatCache.TotalHp,
                        req.CombatCache.TotalMp,
                        req.CombatCache.TotalAttack,
                        req.CombatCache.TotalDefense
                    }, tx);
            }

            // 4) Sync equipment (replace strategy: delete existing, re-insert)
            if (req.Equipment is not null)
            {
                await conn.ExecuteAsync(
                    "DELETE FROM character_items WHERE character_id = @CharacterId",
                    new { req.CharacterId }, tx);

                if (req.Equipment.Count > 0)
                {
                    await conn.ExecuteAsync(
                        """
                        INSERT INTO character_items (character_id, item_id, is_equipped, slot_type)
                        VALUES (@CharacterId, @ItemId, @IsEquipped, @SlotType)
                        """,
                        req.Equipment.Select(e => new
                        {
                            req.CharacterId,
                            e.ItemId,
                            e.IsEquipped,
                            e.SlotType
                        }), tx);
                }
            }

            await tx.CommitAsync();
            return true;
        }
        catch (Exception ex)
        {
            _logger.LogError(ex, "SaveFullCharacterAsync failed for character {Id}", req.CharacterId);
            await tx.RollbackAsync();
            return false;
        }
    }
}
