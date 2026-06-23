using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Npgsql;
using Homec.ApiServer.Models;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Controllers;

[ApiController]
[Route("api/[controller]")]
[Authorize]
public class AdminController : ControllerBase
{
    private readonly DatabaseService _db;
    private readonly ILogger<AdminController> _logger;

    public AdminController(DatabaseService db, ILogger<AdminController> logger)
    {
        _db = db;
        _logger = logger;
    }

    [HttpPost("ban/{accountId}")]
    public async Task<IActionResult> BanAccount(int accountId)
    {
        // TODO: Add role-based authorization (admin role check)

        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        await using var cmd = new NpgsqlCommand(
            "UPDATE accounts SET is_banned = TRUE WHERE id = @id", conn);
        cmd.Parameters.AddWithValue("id", accountId);
        var rows = await cmd.ExecuteNonQueryAsync();

        if (rows == 0)
            return NotFound(new ApiResponse(false, "Account not found"));

        _logger.LogWarning("Account {AccountId} banned by admin", accountId);
        return Ok(new ApiResponse(true, $"Account {accountId} banned"));
    }

    [HttpPost("unban/{accountId}")]
    public async Task<IActionResult> UnbanAccount(int accountId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        await using var cmd = new NpgsqlCommand(
            "UPDATE accounts SET is_banned = FALSE WHERE id = @id", conn);
        cmd.Parameters.AddWithValue("id", accountId);
        var rows = await cmd.ExecuteNonQueryAsync();

        if (rows == 0)
            return NotFound(new ApiResponse(false, "Account not found"));

        _logger.LogWarning("Account {AccountId} unbanned by admin", accountId);
        return Ok(new ApiResponse(true, $"Account {accountId} unbanned"));
    }

    [HttpGet("online-count")]
    public IActionResult OnlineCount()
    {
        // TODO: Query Redis or game server via gRPC
        return Ok(new { Success = true, Count = 0, Message = "Connect via gRPC for live data" });
    }

    [HttpGet("stats")]
    public async Task<IActionResult> ServerStats()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        int accountCount = 0, charCount = 0;
        long chatLogCount = 0;

        await using (var cmd = new NpgsqlCommand("SELECT COUNT(*) FROM accounts", conn))
            accountCount = Convert.ToInt32(await cmd.ExecuteScalarAsync());

        await using (var cmd = new NpgsqlCommand("SELECT COUNT(*) FROM characters", conn))
            charCount = Convert.ToInt32(await cmd.ExecuteScalarAsync());

        await using (var cmd = new NpgsqlCommand(
            "SELECT COUNT(*) FROM chat_logs WHERE created_at > NOW() - INTERVAL '24 hours'", conn))
            chatLogCount = Convert.ToInt64(await cmd.ExecuteScalarAsync());

        return Ok(new
        {
            Success = true,
            TotalAccounts = accountCount,
            TotalCharacters = charCount,
            ChatMessages24h = chatLogCount
        });
    }
}
