using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Npgsql;
using Homec.ApiServer.Models;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Controllers;

[ApiController]
[Route("api/[controller]")]
[Authorize]
public class CharacterController : ControllerBase
{
    private readonly DatabaseService _db;
    private readonly JwtService _jwt;
    private readonly ILogger<CharacterController> _logger;

    public CharacterController(DatabaseService db, JwtService jwt, ILogger<CharacterController> logger)
    {
        _db = db;
        _jwt = jwt;
        _logger = logger;
    }

    [HttpGet("list")]
    public async Task<IActionResult> List([FromQuery] int serverId = 0)
    {
        var accountId = GetAccountId();
        if (accountId <= 0)
            return Unauthorized();

        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        string sql = serverId > 0
            ? "SELECT id, nickname, level, map_name FROM characters WHERE account_id = @a AND server_id = @s AND deleted_at IS NULL ORDER BY id"
            : "SELECT id, nickname, level, map_name FROM characters WHERE account_id = @a AND deleted_at IS NULL ORDER BY id";

        await using var cmd = new NpgsqlCommand(sql, conn);
        cmd.Parameters.AddWithValue("a", accountId);
        if (serverId > 0)
            cmd.Parameters.AddWithValue("s", serverId);

        var characters = new List<CharacterInfo>();
        await using var reader = await cmd.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            characters.Add(new CharacterInfo(
                reader.GetInt64(0),
                reader.GetString(1),
                Convert.ToInt32(reader.GetValue(2)),
                reader.GetString(3)));
        }

        return Ok(new CharacterListResponse(true, characters));
    }

    [HttpPost("create")]
    public async Task<IActionResult> Create([FromBody] CreateCharacterRequest req)
    {
        var accountId = GetAccountId();
        if (accountId <= 0)
            return Unauthorized();

        if (string.IsNullOrWhiteSpace(req.Name) || req.Name.Length < 2 || req.Name.Length > 32)
            return BadRequest(new ApiResponse(false, "Character name must be 2-32 characters"));

        if (req.ServerId <= 0)
            return BadRequest(new ApiResponse(false, "Invalid server id"));

        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        // Max 5 characters per account on this server
        await using (var countCmd = new NpgsqlCommand(
            "SELECT COUNT(*) FROM characters WHERE account_id = @a AND server_id = @s AND deleted_at IS NULL", conn))
        {
            countCmd.Parameters.AddWithValue("a", accountId);
            countCmd.Parameters.AddWithValue("s", req.ServerId);
            var count = (long)(await countCmd.ExecuteScalarAsync())!;
            if (count >= 5)
                return BadRequest(new ApiResponse(false, "Maximum 5 characters per server"));
        }

        // Check name uniqueness on this server
        await using (var checkCmd = new NpgsqlCommand(
            "SELECT COUNT(*) FROM characters WHERE server_id = @s AND nickname = @n AND deleted_at IS NULL", conn))
        {
            checkCmd.Parameters.AddWithValue("s", req.ServerId);
            checkCmd.Parameters.AddWithValue("n", req.Name);
            var exists = (long)(await checkCmd.ExecuteScalarAsync())!;
            if (exists > 0)
                return Conflict(new ApiResponse(false, "Character name already taken on this server"));
        }

        await using var insertCmd = new NpgsqlCommand(
            @"INSERT INTO characters (account_id, nickname, server_id, class_type, map_name, created_at)
              VALUES (@a, @n, @s, @ct, @m, NOW()) RETURNING id", conn);
        insertCmd.Parameters.AddWithValue("a", accountId);
        insertCmd.Parameters.AddWithValue("n", req.Name);
        insertCmd.Parameters.AddWithValue("s", req.ServerId);
        insertCmd.Parameters.AddWithValue("ct", req.ClassType);
        insertCmd.Parameters.AddWithValue("m", "OakHollow");

        var charId = Convert.ToInt64(await insertCmd.ExecuteScalarAsync());

        _logger.LogInformation("Character created: {Name} (id={Id}) for account {AccountId} on server {ServerId}",
            req.Name, charId, accountId, req.ServerId);

        return Ok(new CreateCharacterResponse(true, charId, null));
    }

    [HttpPost("select/{characterId}")]
    public async Task<IActionResult> Select(long characterId)
    {
        var accountId = GetAccountId();
        if (accountId <= 0)
            return Unauthorized();

        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        // Verify ownership
        await using var cmd = new NpgsqlCommand(
            "SELECT nickname FROM characters WHERE id = @c AND account_id = @a AND deleted_at IS NULL", conn);
        cmd.Parameters.AddWithValue("c", characterId);
        cmd.Parameters.AddWithValue("a", accountId);

        var name = await cmd.ExecuteScalarAsync() as string;
        if (name == null)
            return NotFound(new ApiResponse(false, "Character not found"));

        var username = User.FindFirst("username")?.Value ?? "";
        var token = _jwt.GenerateToken(accountId, username, characterId, User.IsInRole("admin"));

        return Ok(new LoginResponse(true, token, null, accountId, characterId));
    }

    private int GetAccountId()
    {
        var claim = User.FindFirst("account_id")?.Value;
        return claim != null ? int.Parse(claim) : 0;
    }
}
