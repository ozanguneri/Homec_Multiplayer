using System.Diagnostics;
using Npgsql;

namespace Homec.ApiServer.Services;

public static class DockerStartupService
{
    private sealed record DockerComposeResult(bool CommandFound, int? ExitCode, string? ErrorMessage);

    // docker-compose.yml'yi proje dizininden yukarý doðru arar
    public static string FindComposeDir(string startPath)
    {
        var dir = new DirectoryInfo(startPath);
        while (dir != null)
        {
            if (File.Exists(Path.Combine(dir.FullName, "docker-compose.yml")))
                return dir.FullName;
            dir = dir.Parent;
        }
        return startPath;
    }

    public static async Task EnsurePostgresRunningAsync(
        string connectionString,
        string composeDir,
        ILogger logger)
    {
        // Zaten baðlanabiliyorsa bir þey yapma
        if (await TryConnectAsync(connectionString))
        {
            logger.LogInformation("[Docker] PostgreSQL zaten calisiyor, atlandý.");
            return;
        }

        logger.LogInformation("[Docker] PostgreSQL çalýþmýyor, docker compose baþlatýlýyor...");
        logger.LogInformation("[Docker] Compose dizini: {Dir}", composeDir);

        var composeResult = await RunDockerComposeAsync(composeDir, logger);
        if (!composeResult.CommandFound)
        {
            throw new InvalidOperationException(
                "docker veya docker-compose komutu bulunamadý. " +
                "Docker Desktop kurulu ve PATH'te mi?");
        }

        if (composeResult.ExitCode is not 0)
        {
            throw new InvalidOperationException(
                "docker compose baþlatýlamadý. " +
                $"Ayrýntý: {composeResult.ErrorMessage}");
        }

        // PostgreSQL hazýr olana kadar bekle (max 60 sn)
        logger.LogInformation("[Docker] PostgreSQL hazýr olana kadar bekleniyor (max 60 sn)...");
        for (int i = 1; i <= 30; i++)
        {
            await Task.Delay(2000);
            if (await TryConnectAsync(connectionString))
            {
                logger.LogInformation("[Docker] PostgreSQL hazýr! ({Attempt}. denemede)", i);
                return;
            }
            logger.LogInformation("[Docker] Bekleniyor... ({Attempt}/30)", i);
        }

        throw new InvalidOperationException(
            "PostgreSQL 60 saniye içinde baþlatýlamadý. " +
            "Docker Desktop çalýþýyor mu? 'docker compose ps' ile kontrol edin.");
    }

    private static async Task<bool> TryConnectAsync(string connectionString)
    {
        try
        {
            await using var conn = new NpgsqlConnection(connectionString);
            await conn.OpenAsync();
            return true;
        }
        catch
        {
            return false;
        }
    }

    private static async Task<DockerComposeResult> RunDockerComposeAsync(string composeDir, ILogger logger)
    {
        // Hem "docker compose" (yeni) hem "docker-compose" (eski) dene
        var variants = new[]
        {
            ("docker",          "compose up -d postgres redis"),
            ("docker-compose",  "up -d postgres redis"),
        };

        var commandFound = false;
        string? lastError = null;

        foreach (var (exe, args) in variants)
        {
            try
            {
                var psi = new ProcessStartInfo(exe, args)
                {
                    WorkingDirectory  = composeDir,
                    UseShellExecute   = false,
                    CreateNoWindow    = true,
                    RedirectStandardOutput = true,
                    RedirectStandardError  = true,
                };

                using var proc = Process.Start(psi);
                if (proc is null) continue;

                var stdout = await proc.StandardOutput.ReadToEndAsync();
                var stderr = await proc.StandardError.ReadToEndAsync();
                await proc.WaitForExitAsync();

                if (proc.ExitCode == 0)
                {
                    logger.LogInformation("[Docker] '{Cmd}' baþarýlý.", $"{exe} {args}");
                    if (!string.IsNullOrWhiteSpace(stdout))
                        logger.LogDebug("[Docker] {Output}", stdout.Trim());
                    return new DockerComposeResult(true, 0, null);
                }

                commandFound = true;
                lastError = string.IsNullOrWhiteSpace(stderr) ? stdout.Trim() : stderr.Trim();
                logger.LogWarning("[Docker] '{Cmd}' hata kodu {Code}: {Err}",
                    $"{exe} {args}", proc.ExitCode, lastError);
            }
            catch (Exception ex)
            {
                lastError = ex.Message;
                logger.LogDebug("[Docker] '{Exe}' bulunamadý veya çalýþtýrýlamadý: {Msg}", exe, ex.Message);
            }
        }

        return new DockerComposeResult(commandFound, commandFound ? 1 : null, lastError);
    }
}
