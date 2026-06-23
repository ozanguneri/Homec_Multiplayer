using Npgsql;

const string connStr = "Host=127.0.0.1;Port=5432;Database=homec_game;Username=homec;Password=homec_password";

Console.WriteLine("=== Homec DB Schema Inspector ===\n");

try
{
    await using var conn = new NpgsqlConnection(connStr);
    await conn.OpenAsync();
    Console.WriteLine("[OK] Connected to database.\n");

    // 1) List all tables
    Console.WriteLine("========== ALL TABLES ==========");
    await using (var cmd = new NpgsqlCommand(
        "SELECT table_name FROM information_schema.tables WHERE table_schema = 'public' ORDER BY table_name", conn))
    await using (var r = await cmd.ExecuteReaderAsync())
    {
        while (await r.ReadAsync())
            Console.WriteLine($"  - {r.GetString(0)}");
    }
    Console.WriteLine();

    // 2) Detailed schema for key tables
    string[] tables = ["servers", "channels", "accounts", "characters", "char_stats", "char_combat_cache", "items", "character_items", "passive_skills", "character_passives", "skills", "character_skills"];

    foreach (var table in tables)
    {
        Console.WriteLine($"========== TABLE: {table} ==========");

        // Check if table exists
        await using var existsCmd = new NpgsqlCommand(
            "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema='public' AND table_name=@t", conn);
        existsCmd.Parameters.AddWithValue("t", table);
        var exists = Convert.ToInt64(await existsCmd.ExecuteScalarAsync()) > 0;

        if (!exists)
        {
            Console.WriteLine("  *** TABLE DOES NOT EXIST ***\n");
            continue;
        }

        // Columns
        await using var colCmd = new NpgsqlCommand(@"
            SELECT column_name, data_type, is_nullable, column_default,
                   character_maximum_length, numeric_precision, udt_name
            FROM information_schema.columns
            WHERE table_schema = 'public' AND table_name = @t
            ORDER BY ordinal_position", conn);
        colCmd.Parameters.AddWithValue("t", table);

        await using var colReader = await colCmd.ExecuteReaderAsync();
        Console.WriteLine($"  {"Column",-25} {"Type",-20} {"UDT",-12} {"Nullable",-10} {"Default"}");
        Console.WriteLine($"  {new string('-', 25)} {new string('-', 20)} {new string('-', 12)} {new string('-', 10)} {new string('-', 30)}");

        while (await colReader.ReadAsync())
        {
            var colName   = colReader.GetString(0);
            var dataType  = colReader.GetString(1);
            var nullable  = colReader.GetString(2);
            var defVal    = colReader.IsDBNull(3) ? "" : colReader.GetString(3);
            var maxLen    = colReader.IsDBNull(4) ? "" : colReader.GetInt32(4).ToString();
            var udtName   = colReader.IsDBNull(6) ? "" : colReader.GetString(6);

            var typeStr = string.IsNullOrEmpty(maxLen) ? dataType : $"{dataType}({maxLen})";

            Console.WriteLine($"  {colName,-25} {typeStr,-20} {udtName,-12} {nullable,-10} {defVal}");
        }

        await colReader.CloseAsync();

        // Row count + sample
        await using var countCmd = new NpgsqlCommand($"SELECT COUNT(*) FROM \"{table}\"", conn);
        var rowCount = Convert.ToInt64(await countCmd.ExecuteScalarAsync());
        Console.WriteLine($"\n  Row count: {rowCount}");

        if (rowCount > 0)
        {
            Console.WriteLine($"\n  Sample data (first 3 rows):");
            await using var sampleCmd = new NpgsqlCommand($"SELECT * FROM \"{table}\" ORDER BY id LIMIT 3", conn);
            await using var sampleReader = await sampleCmd.ExecuteReaderAsync();

            // Print column headers
            var headers = new List<string>();
            for (int i = 0; i < sampleReader.FieldCount; i++)
                headers.Add(sampleReader.GetName(i));
            Console.WriteLine($"    | {string.Join(" | ", headers)} |");

            while (await sampleReader.ReadAsync())
            {
                var vals = new List<string>();
                for (int i = 0; i < sampleReader.FieldCount; i++)
                    vals.Add(sampleReader.IsDBNull(i) ? "NULL" : sampleReader.GetValue(i)?.ToString() ?? "NULL");
                Console.WriteLine($"    | {string.Join(" | ", vals)} |");
            }
        }

        Console.WriteLine();
    }

    // 3) Quick sanity check: what does the GameServer auto-detect query return?
    Console.WriteLine("========== GAMESERVER AUTO-DETECT TEST ==========");
    int[] testPorts = [7777, 8001, 8002, 8003];
    foreach (var port in testPorts)
    {
        await using var detectCmd = new NpgsqlCommand(
            "SELECT id, name, server_id, ip_address, port FROM channels WHERE port = @p LIMIT 1", conn);
        detectCmd.Parameters.AddWithValue("p", port);
        await using var detectReader = await detectCmd.ExecuteReaderAsync();

        if (await detectReader.ReadAsync())
        {
            Console.WriteLine($"  Port {port} -> channel id={detectReader.GetValue(0)}, " +
                $"name={detectReader.GetValue(1)}, server_id={detectReader.GetValue(2)}, " +
                $"ip={detectReader.GetValue(3)}, port={detectReader.GetValue(4)}");
        }
        else
        {
            Console.WriteLine($"  Port {port} -> NO CHANNEL FOUND");
        }
        await detectReader.CloseAsync();
    }

    // 4) MIGRATION: Add missing columns and tables
    Console.WriteLine("\n========== APPLYING MIGRATIONS ==========");

    // Add server_id column to characters if missing
    await using (var migCmd = new NpgsqlCommand(@"
        DO $$
        BEGIN
            IF NOT EXISTS (SELECT 1 FROM information_schema.columns WHERE table_name='characters' AND column_name='server_id') THEN
                ALTER TABLE characters ADD COLUMN server_id BIGINT;
            END IF;
        END $$;", conn))
    {
        await migCmd.ExecuteNonQueryAsync();
        Console.WriteLine("[MIGRATION] server_id column ensured on characters table.");
    }

    // Create character_skills table if missing
    await using (var skillsCmd = new NpgsqlCommand(@"
        CREATE TABLE IF NOT EXISTS character_skills (
            id              BIGSERIAL PRIMARY KEY,
            character_id    BIGINT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
            skill_id        BIGINT NOT NULL REFERENCES skills(id),
            UNIQUE(character_id, skill_id)
        );
        CREATE INDEX IF NOT EXISTS idx_character_skills_char ON character_skills(character_id);", conn))
    {
        await skillsCmd.ExecuteNonQueryAsync();
        Console.WriteLine("[MIGRATION] character_skills table ensured.");
    }

    // 5) FIX: Update all channel ports to 7777 so single GameServer process works
    Console.WriteLine("\n========== APPLYING FIX ==========");
    Console.WriteLine("[FIX] Updating channel ports to 7777 (match GameServer default)...");
    await using (var fixCmd = new NpgsqlCommand("UPDATE channels SET port = 7777 WHERE port != 7777", conn))
    {
        int rows = await fixCmd.ExecuteNonQueryAsync();
        Console.WriteLine($"  Updated {rows} channel(s).");
    }

    Console.WriteLine("[FIX] Resetting current_players to 0...");
    await using (var resetCmd = new NpgsqlCommand("UPDATE channels SET current_players = 0", conn))
    {
        int rows = await resetCmd.ExecuteNonQueryAsync();
        Console.WriteLine($"  Reset {rows} channel(s).");
    }

    Console.WriteLine("\n[VERIFY] Channels after fix:");
    await using (var verifyCmd = new NpgsqlCommand(
        "SELECT id, name, ip_address, port, current_players FROM channels ORDER BY id", conn))
    await using (var vr = await verifyCmd.ExecuteReaderAsync())
    {
        while (await vr.ReadAsync())
            Console.WriteLine($"  Ch [{vr.GetValue(0)}] {vr.GetValue(1)} -> {vr.GetValue(2)}:{vr.GetValue(3)} online={vr.GetValue(4)}");
    }

    Console.WriteLine("\n[VERIFY] Auto-detect for port 7777 after fix:");
    await using (var checkCmd = new NpgsqlCommand(
        "SELECT id, name FROM channels WHERE port = 7777 ORDER BY id LIMIT 1", conn))
    await using (var cr = await checkCmd.ExecuteReaderAsync())
    {
        if (await cr.ReadAsync())
            Console.WriteLine($"  FOUND: id={cr.GetValue(0)}, name={cr.GetValue(1)} -> Auto-detect WILL work!");
        else
            Console.WriteLine($"  NOT FOUND -> Auto-detect will FAIL!");
    }

    Console.WriteLine("\n=== Done ===");
}
catch (Exception ex)
{
    Console.ForegroundColor = ConsoleColor.Red;
    Console.WriteLine($"[ERROR] {ex.Message}");
    Console.ResetColor();
}

Console.WriteLine("\n=== Done ===");
