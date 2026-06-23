using Microsoft.AspNetCore.Mvc;
using Npgsql;
using Homec.ApiServer.Models;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Controllers;

[ApiController]
[Route("api/[controller]")]
public class AuthController : ControllerBase
{
    private readonly DatabaseService _db;
    private readonly JwtService _jwt;
    private readonly ILogger<AuthController> _logger;

    public AuthController(DatabaseService db, JwtService jwt, ILogger<AuthController> logger)
    {
        _db = db;
        _jwt = jwt;
        _logger = logger;
    }

    [HttpPost("register")]
    public async Task<IActionResult> Register([FromBody] RegisterRequest req)
    {
        if (string.IsNullOrWhiteSpace(req.Username) || req.Username.Length < 3 || req.Username.Length > 32)
            return BadRequest(new RegisterResponse(false, "Username must be 3-32 characters"));

        if (string.IsNullOrWhiteSpace(req.Email) || !req.Email.Contains('@'))
            return BadRequest(new RegisterResponse(false, "Invalid email"));

        if (string.IsNullOrWhiteSpace(req.Password) || req.Password.Length < 6)
            return BadRequest(new RegisterResponse(false, "Password must be at least 6 characters"));

        var passwordHash = BCrypt.Net.BCrypt.HashPassword(req.Password);

        try
        {
            await using var conn = _db.CreateConnection();
            await conn.OpenAsync();

            await using (var checkCmd = new NpgsqlCommand(
                "SELECT COUNT(*) FROM accounts WHERE username = @u OR email = @e", conn))
            {
                checkCmd.Parameters.AddWithValue("u", req.Username.ToLower());
                checkCmd.Parameters.AddWithValue("e", req.Email.ToLower());
                var exists = (long)(await checkCmd.ExecuteScalarAsync())!;
                if (exists > 0)
                    return Conflict(new RegisterResponse(false, "Username or email already exists"));
            }

            await using var insertCmd = new NpgsqlCommand(
                @"INSERT INTO accounts (username, email, password_hash, created_at)
                  VALUES (@u, @e, @p, NOW()) RETURNING id", conn);
            insertCmd.Parameters.AddWithValue("u", req.Username.ToLower());
            insertCmd.Parameters.AddWithValue("e", req.Email.ToLower());
            insertCmd.Parameters.AddWithValue("p", passwordHash);

            var accountId = (int)(await insertCmd.ExecuteScalarAsync())!;

            _logger.LogInformation("Account registered: {Username} (id={Id})", req.Username, accountId);
            return Ok(new RegisterResponse(true, null, accountId));
        }
        catch (NpgsqlException ex)
        {
            _logger.LogError(ex, "DB hatasi - Register: {Username}", req.Username);
            return StatusCode(503, new RegisterResponse(false, "Veritabani servisi hazir degil. Lutfen sonra tekrar deneyin."));
        }
    }

    [HttpPost("login")]
    public async Task<IActionResult> Login([FromBody] LoginRequest req)
    {
        if (string.IsNullOrWhiteSpace(req.Username) || string.IsNullOrWhiteSpace(req.Password))
            return BadRequest(new LoginResponse(false, null, "Username and password required"));

        try
        {
            await using var conn = _db.CreateConnection();
            await conn.OpenAsync();

            await using var cmd = new NpgsqlCommand(
                "SELECT id, password_hash, is_banned, COALESCE(is_admin, FALSE) FROM accounts WHERE username = @u", conn);
            cmd.Parameters.AddWithValue("u", req.Username.ToLower());

            await using var reader = await cmd.ExecuteReaderAsync();
            if (!await reader.ReadAsync())
                return Unauthorized(new LoginResponse(false, null, "Invalid username or password"));

            var accountId = reader.GetInt32(0);
            var storedHash = reader.GetString(1);
            var isBanned = reader.GetBoolean(2);
            var isAdmin = reader.GetBoolean(3);
            await reader.CloseAsync();

            if (isBanned)
                return Unauthorized(new LoginResponse(false, null, "Account is banned"));

            if (!BCrypt.Net.BCrypt.Verify(req.Password, storedHash))
                return Unauthorized(new LoginResponse(false, null, "Invalid username or password"));

            long characterId = 0;
            await using (var charCmd = new NpgsqlCommand(
                "SELECT id FROM characters WHERE account_id = @a AND deleted_at IS NULL ORDER BY id LIMIT 1", conn))
            {
                charCmd.Parameters.AddWithValue("a", accountId);
                var result = await charCmd.ExecuteScalarAsync();
                if (result != null)
                    characterId = Convert.ToInt64(result);
            }

            await using (var updateCmd = new NpgsqlCommand(
                "UPDATE accounts SET last_login = NOW() WHERE id = @id", conn))
            {
                updateCmd.Parameters.AddWithValue("id", accountId);
                await updateCmd.ExecuteNonQueryAsync();
            }

            var token = _jwt.GenerateToken(accountId, req.Username.ToLower(),
                characterId > 0 ? characterId : null,
                isAdmin);

            _logger.LogInformation("Login successful: {Username} (account={AccountId}, char={CharId})",
                req.Username, accountId, characterId);

            return Ok(new LoginResponse(true, token, null, accountId, characterId));
        }
        catch (NpgsqlException ex)
        {
            _logger.LogError(ex, "DB hatasi - Login: {Username}", req.Username);
            return StatusCode(503, new LoginResponse(false, null, "Veritabani servisi hazir degil. Lutfen sonra tekrar deneyin."));
        }
    }
}
