using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Npgsql;
using Homec.ApiServer.Models;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Controllers;

[ApiController]
[Route("api/[controller]")]
[Authorize]
public class ServersController : ControllerBase
{
    private readonly DatabaseService _db;
    private readonly ILogger<ServersController> _logger;

    public ServersController(DatabaseService db, ILogger<ServersController> logger)
    {
        _db = db;
        _logger = logger;
    }

    [HttpGet]
    public async Task<IActionResult> GetServers()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        await using var cmd = new NpgsqlCommand(
            "SELECT id, name, ip_address, port, status, max_players, current_players " +
            "FROM servers ORDER BY id",
            conn);

        var servers = new List<ServerDto>();
        await using var reader = await cmd.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            servers.Add(new ServerDto(
                reader.GetInt32(0),
                reader.GetString(1),
                reader.GetString(2),
                reader.GetInt32(3),
                Convert.ToInt32(reader.GetValue(4)),
                reader.GetInt32(5),
                reader.GetInt32(6)));
        }

        return Ok(new ServerListResponse(true, servers));
    }

    [HttpGet("{id}/channels")]
    public async Task<IActionResult> GetChannels(int id)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        await using var cmd = new NpgsqlCommand(
            "SELECT id, server_id, channel_no, name, max_players, current_players, status, ip_address, port " +
            "FROM channels WHERE server_id = @s ORDER BY channel_no",
            conn);
        cmd.Parameters.AddWithValue("s", id);

        var channels = new List<ChannelDto>();
        await using var reader = await cmd.ExecuteReaderAsync();
        while (await reader.ReadAsync())
        {
            channels.Add(new ChannelDto(
                reader.GetInt32(0),
                reader.GetInt32(1),
                reader.GetInt32(2),
                reader.GetString(3),
                reader.GetInt32(4),
                reader.GetInt32(5),
                Convert.ToInt32(reader.GetValue(6)),
                reader.GetString(7),
                reader.GetInt32(8)));
        }

        return Ok(new ChannelListResponse(true, channels));
    }
}
