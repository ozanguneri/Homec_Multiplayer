using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Npgsql;
using Homec.ApiServer.Models;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Controllers;

[ApiController]
[Route("api/admin/monsters")]
[Authorize(Roles = "admin")]
public sealed class AdminMonstersController : ControllerBase
{
    private readonly DatabaseService _db;

    public AdminMonstersController(DatabaseService db)
    {
        _db = db;
    }

    [HttpGet("summary")]
    public async Task<IActionResult> GetSummary([FromQuery] string? mapName = null)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        var types = await ReadTypesAsync(conn);
        var spawns = await ReadSpawnsAsync(conn, mapName);
        var lootTables = await ReadLootTablesAsync(conn);
        var items = await ReadItemsAsync(conn);

        return Ok(new
        {
            success = true,
            types,
            spawns,
            lootTables,
            items
        });
    }

    [HttpGet("types")]
    public async Task<IActionResult> GetTypes()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();
        return Ok(new { success = true, types = await ReadTypesAsync(conn) });
    }

    [HttpPost("types/upsert")]
    public async Task<IActionResult> UpsertType([FromBody] MonsterTypeUpsertRequest req)
    {
        if (string.IsNullOrWhiteSpace(req.Code))
            return BadRequest(new ApiResponse(false, "code is required"));
        if (string.IsNullOrWhiteSpace(req.DisplayName))
            return BadRequest(new ApiResponse(false, "displayName is required"));
        if (string.IsNullOrWhiteSpace(req.ModelDir) || string.IsNullOrWhiteSpace(req.ModelFile))
            return BadRequest(new ApiResponse(false, "modelDir/modelFile are required"));

        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        string sql = req.Id > 0
            ? """
              UPDATE monster_types SET
                  code = @code,
                  display_name = @displayName,
                  model_dir = @modelDir,
                  model_file = @modelFile,
                  texture_path = @texturePath,
                  model_rotation_x = @modelRotationX,
                  model_rotation_y = @modelRotationY,
                  model_rotation_z = @modelRotationZ,
                  idle_anim = @idleAnim,
                  run_anim = @runAnim,
                  attack1_anim = @attack1Anim,
                  attack2_anim = @attack2Anim,
                  death_anim = @deathAnim,
                  scale = @scale,
                  max_hp = @maxHp,
                  attack_damage = @attackDamage,
                  defense = @defense,
                  exp_reward = @expReward,
                  respawn_seconds = @respawnSeconds,
                  enabled = @enabled,
                  updated_at = NOW()
              WHERE id = @id
              RETURNING id;
              """
            : """
              INSERT INTO monster_types
                  (code, display_name, model_dir, model_file, texture_path,
                   model_rotation_x, model_rotation_y, model_rotation_z, idle_anim, run_anim,
                   attack1_anim, attack2_anim, death_anim, scale, max_hp, attack_damage,
                   defense, exp_reward, respawn_seconds, enabled, updated_at)
              VALUES
                  (@code, @displayName, @modelDir, @modelFile, @texturePath,
                   @modelRotationX, @modelRotationY, @modelRotationZ, @idleAnim, @runAnim,
                   @attack1Anim, @attack2Anim, @deathAnim, @scale, @maxHp, @attackDamage,
                   @defense, @expReward, @respawnSeconds, @enabled, NOW())
              ON CONFLICT (code) DO UPDATE SET
                  display_name = EXCLUDED.display_name,
                  model_dir = EXCLUDED.model_dir,
                  model_file = EXCLUDED.model_file,
                  texture_path = EXCLUDED.texture_path,
                  model_rotation_x = EXCLUDED.model_rotation_x,
                  model_rotation_y = EXCLUDED.model_rotation_y,
                  model_rotation_z = EXCLUDED.model_rotation_z,
                  idle_anim = EXCLUDED.idle_anim,
                  run_anim = EXCLUDED.run_anim,
                  attack1_anim = EXCLUDED.attack1_anim,
                  attack2_anim = EXCLUDED.attack2_anim,
                  death_anim = EXCLUDED.death_anim,
                  scale = EXCLUDED.scale,
                  max_hp = EXCLUDED.max_hp,
                  attack_damage = EXCLUDED.attack_damage,
                  defense = EXCLUDED.defense,
                  exp_reward = EXCLUDED.exp_reward,
                  respawn_seconds = EXCLUDED.respawn_seconds,
                  enabled = EXCLUDED.enabled,
                  updated_at = NOW()
              RETURNING id;
              """;

        await using var cmd = new NpgsqlCommand(sql, conn);
        cmd.Parameters.AddWithValue("id", req.Id);
        cmd.Parameters.AddWithValue("code", req.Code.Trim());
        cmd.Parameters.AddWithValue("displayName", req.DisplayName.Trim());
        cmd.Parameters.AddWithValue("modelDir", req.ModelDir.Trim());
        cmd.Parameters.AddWithValue("modelFile", req.ModelFile.Trim());
        cmd.Parameters.AddWithValue("texturePath", req.TexturePath?.Trim() ?? "");
        cmd.Parameters.AddWithValue("modelRotationX", req.ModelRotationX);
        cmd.Parameters.AddWithValue("modelRotationY", req.ModelRotationY);
        cmd.Parameters.AddWithValue("modelRotationZ", req.ModelRotationZ);
        cmd.Parameters.AddWithValue("idleAnim", req.IdleAnim ?? "");
        cmd.Parameters.AddWithValue("runAnim", req.RunAnim ?? "");
        cmd.Parameters.AddWithValue("attack1Anim", req.Attack1Anim ?? "");
        cmd.Parameters.AddWithValue("attack2Anim", req.Attack2Anim ?? "");
        cmd.Parameters.AddWithValue("deathAnim", req.DeathAnim ?? "");
        cmd.Parameters.AddWithValue("scale", Math.Max(req.Scale, 0.001f));
        cmd.Parameters.AddWithValue("maxHp", Math.Max(req.MaxHp, 1));
        cmd.Parameters.AddWithValue("attackDamage", Math.Max(req.AttackDamage, 0));
        cmd.Parameters.AddWithValue("defense", Math.Max(req.Defense, 0));
        cmd.Parameters.AddWithValue("expReward", Math.Max(req.ExpReward, 0));
        cmd.Parameters.AddWithValue("respawnSeconds", Math.Max(req.RespawnSeconds, 0.0f));
        cmd.Parameters.AddWithValue("enabled", req.Enabled);

        var id = (long)(await cmd.ExecuteScalarAsync() ?? 0L);
        return Ok(new { success = true, id });
    }

    [HttpPost("types/delete/{id:long}")]
    public async Task<IActionResult> DeleteType(long id)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        await using var cmd = new NpgsqlCommand(
            "UPDATE monster_types SET enabled = FALSE, updated_at = NOW() WHERE id = @id", conn);
        cmd.Parameters.AddWithValue("id", id);
        var rows = await cmd.ExecuteNonQueryAsync();
        return rows == 0 ? NotFound(new ApiResponse(false, "monster type not found")) : Ok(new ApiResponse(true, "disabled"));
    }

    [HttpGet("spawns")]
    public async Task<IActionResult> GetSpawns([FromQuery] string? mapName = null)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();
        return Ok(new { success = true, spawns = await ReadSpawnsAsync(conn, mapName) });
    }

    [HttpPost("spawns/upsert")]
    public async Task<IActionResult> UpsertSpawn([FromBody] MonsterSpawnUpsertRequest req)
    {
        if (req.MonsterTypeId <= 0)
            return BadRequest(new ApiResponse(false, "monsterTypeId is required"));
        if (string.IsNullOrWhiteSpace(req.MapName))
            return BadRequest(new ApiResponse(false, "mapName is required"));

        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        string sql = req.Id > 0
            ? """
              UPDATE monster_spawns SET
                  monster_type_id = @monsterTypeId,
                  map_name = @mapName,
                  spawn_key = NULLIF(@spawnKey, ''),
                  spawn_group = NULLIF(@spawnGroup, ''),
                  pos_x = @posX,
                  pos_y = @posY,
                  pos_z = @posZ,
                  rotation_y = @rotationY,
                  scale_override = @scaleOverride,
                  max_hp_override = @maxHpOverride,
                  attack_damage_override = @attackDamageOverride,
                  defense_override = @defenseOverride,
                  exp_reward_override = @expRewardOverride,
                  respawn_seconds_override = @respawnSecondsOverride,
                  enabled = @enabled,
                  updated_at = NOW()
              WHERE id = @id
              RETURNING id;
              """
            : """
              INSERT INTO monster_spawns
                  (monster_type_id, map_name, spawn_key, spawn_group, pos_x, pos_y, pos_z,
                   rotation_y, scale_override, max_hp_override, attack_damage_override,
                   defense_override, exp_reward_override, respawn_seconds_override, enabled, updated_at)
              VALUES
                  (@monsterTypeId, @mapName, NULLIF(@spawnKey, ''), NULLIF(@spawnGroup, ''),
                   @posX, @posY, @posZ, @rotationY, @scaleOverride, @maxHpOverride, @attackDamageOverride,
                   @defenseOverride, @expRewardOverride, @respawnSecondsOverride, @enabled, NOW())
              RETURNING id;
              """;

        await using var cmd = new NpgsqlCommand(sql, conn);
        cmd.Parameters.AddWithValue("id", req.Id);
        cmd.Parameters.AddWithValue("monsterTypeId", req.MonsterTypeId);
        cmd.Parameters.AddWithValue("mapName", req.MapName.Trim());
        cmd.Parameters.AddWithValue("spawnKey", req.SpawnKey ?? "");
        cmd.Parameters.AddWithValue("spawnGroup", req.SpawnGroup ?? "");
        cmd.Parameters.AddWithValue("posX", req.PosX);
        cmd.Parameters.AddWithValue("posY", req.PosY);
        cmd.Parameters.AddWithValue("posZ", req.PosZ);
        cmd.Parameters.AddWithValue("rotationY", req.RotationY);
        AddNullable(cmd, "scaleOverride", req.ScaleOverride);
        AddNullable(cmd, "maxHpOverride", req.MaxHpOverride);
        AddNullable(cmd, "attackDamageOverride", req.AttackDamageOverride);
        AddNullable(cmd, "defenseOverride", req.DefenseOverride);
        AddNullable(cmd, "expRewardOverride", req.ExpRewardOverride);
        AddNullable(cmd, "respawnSecondsOverride", req.RespawnSecondsOverride);
        cmd.Parameters.AddWithValue("enabled", req.Enabled);

        var id = (long)(await cmd.ExecuteScalarAsync() ?? 0L);
        return Ok(new { success = true, id });
    }

    [HttpPost("spawns/delete/{id:long}")]
    public async Task<IActionResult> DeleteSpawn(long id)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        await using var cmd = new NpgsqlCommand(
            "DELETE FROM monster_spawns WHERE id = @id", conn);
        cmd.Parameters.AddWithValue("id", id);
        var rows = await cmd.ExecuteNonQueryAsync();
        return rows == 0 ? NotFound(new ApiResponse(false, "spawn not found")) : Ok(new ApiResponse(true, "deleted"));
    }

    [HttpPost("reset")]
    public async Task<IActionResult> ResetMonsterTables()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        const string sql = """
            TRUNCATE TABLE monster_spawns, monster_loot_tables, monster_types
            RESTART IDENTITY CASCADE;
            """;

        await using var cmd = new NpgsqlCommand(sql, conn);
        await cmd.ExecuteNonQueryAsync();
        return Ok(new ApiResponse(true, "monster tables reset"));
    }

    [HttpGet("loot-tables")]
    public async Task<IActionResult> GetLootTables()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();
        return Ok(new { success = true, lootTables = await ReadLootTablesAsync(conn) });
    }

    [HttpPost("loot-tables/upsert")]
    public async Task<IActionResult> UpsertLootTable([FromBody] LootTableUpsertRequest req)
    {
        if (string.IsNullOrWhiteSpace(req.Name))
            return BadRequest(new ApiResponse(false, "name is required"));

        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        string sql = req.Id > 0
            ? """
              UPDATE loot_tables SET
                  name = @name,
                  description = @description,
                  max_slots = @maxSlots,
                  enabled = @enabled,
                  updated_at = NOW()
              WHERE id = @id
              RETURNING id;
              """
            : """
              INSERT INTO loot_tables (name, description, max_slots, enabled, updated_at)
              VALUES (@name, @description, @maxSlots, @enabled, NOW())
              RETURNING id;
              """;

        await using var cmd = new NpgsqlCommand(sql, conn);
        cmd.Parameters.AddWithValue("id", req.Id);
        cmd.Parameters.AddWithValue("name", req.Name.Trim());
        AddNullable(cmd, "description", req.Description);
        cmd.Parameters.AddWithValue("maxSlots", Math.Max(req.MaxSlots, 1));
        cmd.Parameters.AddWithValue("enabled", req.Enabled);

        var id = (long)(await cmd.ExecuteScalarAsync() ?? 0L);
        return Ok(new { success = true, id });
    }

    [HttpPost("loot-tables/link")]
    public async Task<IActionResult> LinkLootTable([FromBody] MonsterLootLinkRequest req)
    {
        if (req.MonsterTypeId <= 0 || req.LootTableId <= 0)
            return BadRequest(new ApiResponse(false, "monsterTypeId and lootTableId are required"));

        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        const string sql = """
            INSERT INTO monster_loot_tables (monster_type_id, loot_table_id, enabled, updated_at)
            VALUES (@monsterTypeId, @lootTableId, @enabled, NOW())
            ON CONFLICT (monster_type_id, loot_table_id) DO UPDATE SET
                enabled = EXCLUDED.enabled,
                updated_at = NOW();
            """;

        await using var cmd = new NpgsqlCommand(sql, conn);
        cmd.Parameters.AddWithValue("monsterTypeId", req.MonsterTypeId);
        cmd.Parameters.AddWithValue("lootTableId", req.LootTableId);
        cmd.Parameters.AddWithValue("enabled", req.Enabled);
        await cmd.ExecuteNonQueryAsync();

        return Ok(new ApiResponse(true, "linked"));
    }

    [HttpGet("drops")]
    public async Task<IActionResult> GetDrops([FromQuery] long monsterTypeId = 0, [FromQuery] long lootTableId = 0)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();
        return Ok(new { success = true, entries = await ReadLootEntriesAsync(conn, monsterTypeId, lootTableId) });
    }

    [HttpPost("drops/upsert")]
    public async Task<IActionResult> UpsertDrop([FromBody] LootEntryUpsertRequest req)
    {
        if (req.LootTableId <= 0 || req.ItemTemplateId <= 0)
            return BadRequest(new ApiResponse(false, "lootTableId and itemTemplateId are required"));

        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        string sql = req.Id > 0
            ? """
              UPDATE loot_table_entries SET
                  loot_table_id = @lootTableId,
                  item_template_id = @itemTemplateId,
                  min_quantity = @minQuantity,
                  max_quantity = @maxQuantity,
                  drop_chance_bps = @dropChanceBps,
                  rarity = NULLIF(@rarity, ''),
                  priority = @priority,
                  enabled = @enabled,
                  updated_at = NOW()
              WHERE id = @id
              RETURNING id;
              """
            : """
              INSERT INTO loot_table_entries
                  (loot_table_id, item_template_id, min_quantity, max_quantity,
                   drop_chance_bps, rarity, priority, enabled, updated_at)
              VALUES
                  (@lootTableId, @itemTemplateId, @minQuantity, @maxQuantity,
                   @dropChanceBps, NULLIF(@rarity, ''), @priority, @enabled, NOW())
              RETURNING id;
              """;

        int minQty = Math.Max(req.MinQuantity, 1);
        int maxQty = Math.Max(req.MaxQuantity, minQty);

        await using var cmd = new NpgsqlCommand(sql, conn);
        cmd.Parameters.AddWithValue("id", req.Id);
        cmd.Parameters.AddWithValue("lootTableId", req.LootTableId);
        cmd.Parameters.AddWithValue("itemTemplateId", req.ItemTemplateId);
        cmd.Parameters.AddWithValue("minQuantity", minQty);
        cmd.Parameters.AddWithValue("maxQuantity", maxQty);
        cmd.Parameters.AddWithValue("dropChanceBps", Math.Clamp(req.DropChanceBps, 0, 10000));
        cmd.Parameters.AddWithValue("rarity", req.Rarity ?? "");
        cmd.Parameters.AddWithValue("priority", req.Priority);
        cmd.Parameters.AddWithValue("enabled", req.Enabled);

        var id = (long)(await cmd.ExecuteScalarAsync() ?? 0L);
        return Ok(new { success = true, id });
    }

    [HttpPost("drops/delete/{id:long}")]
    public async Task<IActionResult> DeleteDrop(long id)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        await using var cmd = new NpgsqlCommand(
            "UPDATE loot_table_entries SET enabled = FALSE, updated_at = NOW() WHERE id = @id", conn);
        cmd.Parameters.AddWithValue("id", id);
        var rows = await cmd.ExecuteNonQueryAsync();
        return rows == 0 ? NotFound(new ApiResponse(false, "drop entry not found")) : Ok(new ApiResponse(true, "disabled"));
    }

    [HttpGet("items")]
    public async Task<IActionResult> GetItems()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();
        return Ok(new { success = true, items = await ReadItemsAsync(conn) });
    }

    private static async Task<List<MonsterTypeDto>> ReadTypesAsync(NpgsqlConnection conn)
    {
        const string sql = """
            SELECT id, code, display_name, model_dir, model_file, texture_path,
                   model_rotation_x, model_rotation_y, model_rotation_z, idle_anim, run_anim,
                   attack1_anim, attack2_anim, death_anim, scale, max_hp, attack_damage,
                   defense, exp_reward, respawn_seconds, enabled
            FROM monster_types
            ORDER BY code;
            """;

        var result = new List<MonsterTypeDto>();
        await using var cmd = new NpgsqlCommand(sql, conn);
        await using var reader = await cmd.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            result.Add(new MonsterTypeDto(
                reader.GetInt64(0),
                reader.GetString(1),
                reader.GetString(2),
                reader.GetString(3),
                reader.GetString(4),
                reader.GetString(5),
                reader.GetFloat(6),
                reader.GetFloat(7),
                reader.GetFloat(8),
                reader.GetString(9),
                reader.GetString(10),
                reader.GetString(11),
                reader.GetString(12),
                reader.GetString(13),
                reader.GetFloat(14),
                reader.GetInt32(15),
                reader.GetInt32(16),
                reader.GetInt32(17),
                reader.GetInt32(18),
                reader.GetFloat(19),
                reader.GetBoolean(20)));
        }
        return result;
    }

    private static async Task<List<MonsterSpawnDto>> ReadSpawnsAsync(NpgsqlConnection conn, string? mapName)
    {
        const string sql = """
            SELECT ms.id, ms.monster_type_id, mt.code, mt.display_name,
                   ms.map_name, ms.spawn_key, ms.spawn_group,
                   ms.pos_x, ms.pos_y, ms.pos_z, ms.rotation_y,
                   ms.scale_override, ms.max_hp_override, ms.attack_damage_override,
                   ms.defense_override, ms.exp_reward_override, ms.respawn_seconds_override,
                   ms.enabled
            FROM monster_spawns ms
            JOIN monster_types mt ON mt.id = ms.monster_type_id
            WHERE (@mapName::text IS NULL OR ms.map_name = @mapName::text)
            ORDER BY ms.map_name, mt.code, ms.id;
            """;

        var result = new List<MonsterSpawnDto>();
        await using var cmd = new NpgsqlCommand(sql, conn);
        AddNullable(cmd, "mapName", string.IsNullOrWhiteSpace(mapName) ? null : mapName);
        await using var reader = await cmd.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            result.Add(new MonsterSpawnDto(
                reader.GetInt64(0),
                reader.GetInt64(1),
                reader.GetString(2),
                reader.GetString(3),
                reader.GetString(4),
                reader.IsDBNull(5) ? null : reader.GetString(5),
                reader.IsDBNull(6) ? null : reader.GetString(6),
                reader.GetDouble(7),
                reader.GetDouble(8),
                reader.GetDouble(9),
                reader.GetFloat(10),
                reader.IsDBNull(11) ? null : reader.GetFloat(11),
                reader.IsDBNull(12) ? null : reader.GetInt32(12),
                reader.IsDBNull(13) ? null : reader.GetInt32(13),
                reader.IsDBNull(14) ? null : reader.GetInt32(14),
                reader.IsDBNull(15) ? null : reader.GetInt32(15),
                reader.IsDBNull(16) ? null : reader.GetFloat(16),
                reader.GetBoolean(17)));
        }
        return result;
    }

    private static async Task<List<LootTableDto>> ReadLootTablesAsync(NpgsqlConnection conn)
    {
        const string sql = """
            SELECT id, name, description, max_slots, enabled
            FROM loot_tables
            ORDER BY name;
            """;

        var result = new List<LootTableDto>();
        await using var cmd = new NpgsqlCommand(sql, conn);
        await using var reader = await cmd.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            result.Add(new LootTableDto(
                reader.GetInt64(0),
                reader.GetString(1),
                reader.IsDBNull(2) ? null : reader.GetString(2),
                reader.GetInt32(3),
                reader.GetBoolean(4)));
        }
        return result;
    }

    private static async Task<List<LootEntryDto>> ReadLootEntriesAsync(NpgsqlConnection conn, long monsterTypeId, long lootTableId)
    {
        const string sql = """
            SELECT lte.id, lte.loot_table_id, lte.item_template_id, i.name,
                   lte.min_quantity, lte.max_quantity, lte.drop_chance_bps,
                   lte.rarity, lte.priority, lte.enabled
            FROM loot_table_entries lte
            JOIN items i ON i.id = lte.item_template_id
            WHERE (@lootTableId = 0 OR lte.loot_table_id = @lootTableId)
              AND (@monsterTypeId = 0 OR EXISTS (
                  SELECT 1 FROM monster_loot_tables mlt
                  WHERE mlt.loot_table_id = lte.loot_table_id
                    AND mlt.monster_type_id = @monsterTypeId
                    AND mlt.enabled = TRUE
              ))
            ORDER BY lte.priority DESC, i.name;
            """;

        var result = new List<LootEntryDto>();
        await using var cmd = new NpgsqlCommand(sql, conn);
        cmd.Parameters.AddWithValue("monsterTypeId", monsterTypeId);
        cmd.Parameters.AddWithValue("lootTableId", lootTableId);
        await using var reader = await cmd.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            result.Add(new LootEntryDto(
                reader.GetInt64(0),
                reader.GetInt64(1),
                reader.GetInt64(2),
                reader.GetString(3),
                reader.GetInt32(4),
                reader.GetInt32(5),
                reader.GetInt32(6),
                reader.IsDBNull(7) ? null : reader.GetString(7),
                reader.GetInt32(8),
                reader.GetBoolean(9)));
        }
        return result;
    }

    private static async Task<List<MonsterAdminItemDto>> ReadItemsAsync(NpgsqlConnection conn)
    {
        const string sql = """
            SELECT id, name, item_type, equip_slot, weapon_damage, defense, required_level
            FROM items
            ORDER BY name;
            """;

        var result = new List<MonsterAdminItemDto>();
        await using var cmd = new NpgsqlCommand(sql, conn);
        await using var reader = await cmd.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            result.Add(new MonsterAdminItemDto(
                reader.GetInt64(0),
                reader.GetString(1),
                Convert.ToInt32(reader.GetValue(2)),
                Convert.ToInt32(reader.GetValue(3)),
                Convert.ToInt32(reader.GetValue(4)),
                Convert.ToInt32(reader.GetValue(5)),
                Convert.ToInt32(reader.GetValue(6))));
        }
        return result;
    }

    private static void AddNullable(NpgsqlCommand cmd, string name, object? value)
    {
        cmd.Parameters.AddWithValue(name, value is null ? DBNull.Value : value);
    }
}
