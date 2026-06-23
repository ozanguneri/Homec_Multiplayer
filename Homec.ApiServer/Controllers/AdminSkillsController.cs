using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Npgsql;
using Homec.ApiServer.Models;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Controllers;

[ApiController]
[Route("api/admin/skills")]
[Authorize(Roles = "admin")]
public sealed class AdminSkillsController : ControllerBase
{
    private readonly DatabaseService _db;

    public AdminSkillsController(DatabaseService db)
    {
        _db = db;
    }

    [HttpGet("summary")]
    public async Task<IActionResult> GetSummary()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();
        return Ok(new { success = true, skills = await ReadSkillsAsync(conn) });
    }

    [HttpGet]
    public async Task<IActionResult> GetSkills([FromQuery] short? classType = null)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();
        return Ok(new { success = true, skills = await ReadSkillsAsync(conn, classType) });
    }

    [HttpPost("upsert")]
    public async Task<IActionResult> UpsertSkill([FromBody] JobSkillUpsertRequest req)
    {
        if (string.IsNullOrWhiteSpace(req.Name))
            return BadRequest(new ApiResponse(false, "name is required"));
        if (req.ClassType < 0 || req.ClassType > 3)
            return BadRequest(new ApiResponse(false, "classType must be 0..3"));

        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        string sql = req.Id > 0
            ? """
              UPDATE skills SET
                  code = NULLIF(@code, ''),
                  name = @name,
                  class_type = @classType,
                  skill_tree_type = @skillTreeType,
                  base_damage = @baseDamage,
                  damage_percent = @damagePercent,
                  cooldown = @cooldown,
                  cast_range = @castRange,
                  required_level = @requiredLevel,
                  skill_points_required = @skillPointsRequired,
                  animation_path = @animationPath,
                  icon_path = @iconPath,
                  effect_type = @effectType,
                  effect_chance = @effectChance,
                  effect_base_damage = @effectBaseDamage,
                  effect_damage_percent = @effectDamagePercent,
                  effect_duration = @effectDuration,
                  effect_tick_interval = @effectTickInterval,
                  enabled = @enabled,
                  updated_at = NOW()
              WHERE id = @id
              RETURNING id;
              """
            : """
              INSERT INTO skills
                  (code, name, class_type, skill_tree_type, base_damage, damage_percent, cooldown, cast_range,
                   required_level, skill_points_required, animation_path, icon_path,
                   effect_type, effect_chance, effect_base_damage, effect_damage_percent,
                   effect_duration, effect_tick_interval, enabled, updated_at)
              VALUES
                  (NULLIF(@code, ''), @name, @classType, @skillTreeType, @baseDamage, @damagePercent, @cooldown, @castRange,
                   @requiredLevel, @skillPointsRequired, @animationPath, @iconPath,
                   @effectType, @effectChance, @effectBaseDamage, @effectDamagePercent,
                   @effectDuration, @effectTickInterval, @enabled, NOW())
              RETURNING id;
              """;

        await using var cmd = new NpgsqlCommand(sql, conn);
        cmd.Parameters.AddWithValue("id", req.Id);
        cmd.Parameters.AddWithValue("code", req.Code?.Trim() ?? "");
        cmd.Parameters.AddWithValue("name", req.Name.Trim());
        cmd.Parameters.AddWithValue("classType", req.ClassType);
        cmd.Parameters.AddWithValue("skillTreeType", Math.Clamp(req.SkillTreeType, (short)0, (short)4));
        cmd.Parameters.AddWithValue("baseDamage", req.BaseDamage);
        cmd.Parameters.AddWithValue("damagePercent", Math.Max(req.DamagePercent, 0.0f));
        cmd.Parameters.AddWithValue("cooldown", Math.Max(req.Cooldown, 0.0f));
        cmd.Parameters.AddWithValue("castRange", Math.Clamp(req.CastRange, 0.1f, 100.0f));
        cmd.Parameters.AddWithValue("requiredLevel", Math.Max(req.RequiredLevel, 1));
        cmd.Parameters.AddWithValue("skillPointsRequired", Math.Max(req.SkillPointsRequired, 0));
        cmd.Parameters.AddWithValue("animationPath", req.AnimationPath?.Trim() ?? "");
        cmd.Parameters.AddWithValue("iconPath", req.IconPath?.Trim() ?? "");
        cmd.Parameters.AddWithValue("effectType", Math.Clamp(req.EffectType, (short)0, (short)3));
        cmd.Parameters.AddWithValue("effectChance", Math.Clamp(req.EffectChance, 0.0f, 1.0f));
        cmd.Parameters.AddWithValue("effectBaseDamage", Math.Max(req.EffectBaseDamage, 0));
        cmd.Parameters.AddWithValue("effectDamagePercent", Math.Max(req.EffectDamagePercent, 0.0f));
        cmd.Parameters.AddWithValue("effectDuration", Math.Max(req.EffectDuration, 0.0f));
        cmd.Parameters.AddWithValue("effectTickInterval", Math.Max(req.EffectTickInterval, 0.1f));
        cmd.Parameters.AddWithValue("enabled", req.Enabled);

        var id = (long)(await cmd.ExecuteScalarAsync() ?? 0L);
        return Ok(new { success = true, id });
    }

    [HttpPost("delete/{id:long}")]
    public async Task<IActionResult> DeleteSkill(long id)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        await using var cmd = new NpgsqlCommand(
            "UPDATE skills SET enabled = FALSE, updated_at = NOW() WHERE id = @id", conn);
        cmd.Parameters.AddWithValue("id", id);
        var rows = await cmd.ExecuteNonQueryAsync();
        return rows == 0 ? NotFound(new ApiResponse(false, "skill not found")) : Ok(new ApiResponse(true, "disabled"));
    }

    private static async Task<List<JobSkillDto>> ReadSkillsAsync(NpgsqlConnection conn, short? classType = null)
    {
        const string sql = """
            SELECT id, COALESCE(code, ''), name, COALESCE(class_type, 0),
                   COALESCE(skill_tree_type, 0),
                   COALESCE(base_damage, 0), COALESCE(damage_percent, 1.0),
                   COALESCE(cooldown, 1.0), COALESCE(cast_range, 1.5),
                   COALESCE(required_level, 1),
                   COALESCE(skill_points_required, 0), COALESCE(animation_path, ''),
                   COALESCE(icon_path, ''), COALESCE(effect_type, 0),
                   COALESCE(effect_chance, 0.0), COALESCE(effect_base_damage, 0),
                   COALESCE(effect_damage_percent, 0.0), COALESCE(effect_duration, 0.0),
                   COALESCE(effect_tick_interval, 1.0), COALESCE(enabled, TRUE)
            FROM skills
            WHERE (@classType::smallint IS NULL OR class_type = @classType::smallint)
            ORDER BY class_type, skill_tree_type, skill_points_required, required_level, name;
            """;

        var result = new List<JobSkillDto>();
        await using var cmd = new NpgsqlCommand(sql, conn);
        if (classType.HasValue)
            cmd.Parameters.AddWithValue("classType", classType.Value);
        else
            cmd.Parameters.AddWithValue("classType", DBNull.Value);
        await using var reader = await cmd.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            var ct = Convert.ToInt16(reader.GetValue(3));
            result.Add(new JobSkillDto(
                reader.GetInt64(0),
                reader.GetString(1),
                reader.GetString(2),
                ct,
                ClassName(ct),
                Convert.ToInt16(reader.GetValue(4)),
                SkillTreeName(Convert.ToInt16(reader.GetValue(4))),
                Convert.ToInt32(reader.GetValue(5)),
                Convert.ToSingle(reader.GetValue(6)),
                Convert.ToSingle(reader.GetValue(7)),
                Convert.ToSingle(reader.GetValue(8)),
                Convert.ToInt32(reader.GetValue(9)),
                Convert.ToInt32(reader.GetValue(10)),
                reader.GetString(11),
                reader.GetString(12),
                Convert.ToInt16(reader.GetValue(13)),
                Convert.ToSingle(reader.GetValue(14)),
                Convert.ToInt32(reader.GetValue(15)),
                Convert.ToSingle(reader.GetValue(16)),
                Convert.ToSingle(reader.GetValue(17)),
                Convert.ToSingle(reader.GetValue(18)),
                reader.GetBoolean(19)));
        }
        return result;
    }

    private static string ClassName(short classType) => classType switch
    {
        0 => "Warrior",
        1 => "Hunter",
        2 => "Priest",
        3 => "Mage",
        _ => "Unknown"
    };

    private static string SkillTreeName(short skillTreeType) => skillTreeType switch
    {
        0 => "Sword",
        1 => "Spear",
        2 => "Axe",
        3 => "Attack",
        4 => "Defence",
        _ => "Unknown"
    };
}
