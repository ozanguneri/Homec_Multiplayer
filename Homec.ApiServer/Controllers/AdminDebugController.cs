using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Npgsql;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Controllers;

[ApiController]
[Route("api/admin/debug")]
[Authorize(Roles = "admin")]
public sealed class AdminDebugController : ControllerBase
{
    private const int MaxLevel = 50;
    private const int StatPointsPerLevel = 5;
    private const int SkillPointsPerLevel = 2;

    private readonly DatabaseService _db;

    public AdminDebugController(DatabaseService db)
    {
        _db = db;
    }

    [HttpPost("characters/{characterId:long}/level-up")]
    public async Task<IActionResult> LevelUpCharacter(long characterId, [FromQuery] int levels = 1)
    {
        if (characterId <= 0)
            return BadRequest(new { success = false, message = "characterId must be positive" });

        levels = Math.Clamp(levels, 1, 10);

        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        await using var cmd = new NpgsqlCommand("""
            WITH target AS (
                SELECT id, nickname, COALESCE(level, 1) AS old_level
                FROM characters
                WHERE id = @characterId AND deleted_at IS NULL
            ),
            updated_character AS (
                UPDATE characters c
                SET level = LEAST(@maxLevel, GREATEST(1, t.old_level + @requestedLevels)),
                    last_online_at = NOW()
                FROM target t
                WHERE c.id = t.id
                RETURNING c.id, c.nickname, t.old_level, c.level AS new_level
            ),
            gain AS (
                SELECT id,
                       nickname,
                       old_level,
                       new_level,
                       GREATEST(0, new_level - old_level) AS gained_levels
                FROM updated_character
            ),
            stats AS (
                INSERT INTO char_stats
                    (character_id, stat_points, skill_points, hp_points, mp_points, str, dex, int_stat, base_hp, base_mp)
                SELECT id,
                       gained_levels * @statPointsPerLevel,
                       gained_levels * @skillPointsPerLevel,
                       0, 0, 10, 10, 10, 100, 50
                FROM gain
                ON CONFLICT (character_id) DO UPDATE SET
                    stat_points = COALESCE(char_stats.stat_points, 0) + EXCLUDED.stat_points,
                    skill_points = COALESCE(char_stats.skill_points, 0) + EXCLUDED.skill_points
                RETURNING character_id, stat_points, skill_points
            )
            SELECT g.id,
                   g.nickname,
                   g.old_level,
                   g.new_level,
                   g.gained_levels,
                   s.stat_points,
                   s.skill_points
            FROM gain g
            JOIN stats s ON s.character_id = g.id;
            """, conn);
        cmd.Parameters.AddWithValue("characterId", characterId);
        cmd.Parameters.AddWithValue("requestedLevels", levels);
        cmd.Parameters.AddWithValue("maxLevel", MaxLevel);
        cmd.Parameters.AddWithValue("statPointsPerLevel", StatPointsPerLevel);
        cmd.Parameters.AddWithValue("skillPointsPerLevel", SkillPointsPerLevel);

        await using var reader = await cmd.ExecuteReaderAsync();
        if (!await reader.ReadAsync())
            return NotFound(new { success = false, message = "character not found" });

        return Ok(new
        {
            success = true,
            characterId = reader.GetInt64(0),
            nickname = reader.GetString(1),
            oldLevel = reader.GetInt32(2),
            newLevel = reader.GetInt32(3),
            levelsGained = reader.GetInt32(4),
            statPoints = reader.GetInt32(5),
            skillPoints = reader.GetInt32(6)
        });
    }
}
