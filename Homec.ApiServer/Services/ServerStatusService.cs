using Npgsql;

namespace Homec.ApiServer.Services;

/// <summary>
/// Background service that logs server/channel/online-user status every 15 seconds.
/// </summary>
public sealed class ServerStatusService : BackgroundService
{
    private readonly DatabaseService _db;
    private readonly ILogger<ServerStatusService> _logger;
    private static readonly TimeSpan Interval = TimeSpan.FromSeconds(15);

    public ServerStatusService(DatabaseService db, ILogger<ServerStatusService> logger)
    {
        _db = db;
        _logger = logger;
    }

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        _logger.LogInformation("[StatusService] Started — reporting every {Sec}s", Interval.TotalSeconds);

        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                await LogStatusAsync();
            }
            catch (Exception ex)
            {
                _logger.LogWarning(ex, "[StatusService] Status query failed");
            }

            await Task.Delay(Interval, stoppingToken);
        }
    }

    private async Task LogStatusAsync()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        // Query servers + channels + current_players in one go
        const string sql = @"
            SELECT s.id   AS server_id,
                   s.name AS server_name,
                   c.id   AS channel_id,
                   c.name AS channel_name,
                   c.current_players,
                   c.max_players,
                   c.status
            FROM servers s
            LEFT JOIN channels c ON c.server_id = s.id
            ORDER BY s.id, c.id";

        await using var cmd = new NpgsqlCommand(sql, conn);
        await using var reader = await cmd.ExecuteReaderAsync();

        var lines = new List<string>();
        int totalOnline = 0;
        int? lastServerId = null;

        while (await reader.ReadAsync())
        {
            var serverId     = Convert.ToInt32(reader.GetValue(0));
            var serverName   = reader.GetString(1);
            var channelId    = reader.IsDBNull(2) ? (int?)null : Convert.ToInt32(reader.GetValue(2));
            var channelName  = reader.IsDBNull(3) ? "-" : reader.GetString(3);
            var currentPlayers = reader.IsDBNull(4) ? 0 : Convert.ToInt32(reader.GetValue(4));
            var maxPlayers   = reader.IsDBNull(5) ? 0 : Convert.ToInt32(reader.GetValue(5));
            var status       = reader.IsDBNull(6) ? 0 : Convert.ToInt32(reader.GetValue(6));

            if (lastServerId != serverId)
            {
                lines.Add($"  Server [{serverId}] {serverName}");
                lastServerId = serverId;
            }

            if (channelId.HasValue)
            {
                lines.Add($"    Ch [{channelId}] {channelName} : {currentPlayers}/{maxPlayers} online (status={status})");
                totalOnline += currentPlayers;
            }
        }

        Console.WriteLine($"--- [STATUS] {DateTime.Now:HH:mm:ss} | Total Online: {totalOnline} ---");
        foreach (var line in lines)
            Console.WriteLine(line);
        Console.WriteLine($"--- [/STATUS] ---");
    }
}
