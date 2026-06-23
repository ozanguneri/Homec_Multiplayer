using Npgsql;

namespace Homec.ApiServer.Services;

public class DatabaseService
{
    private readonly string _connectionString;

    public DatabaseService(string connectionString)
    {
        _connectionString = connectionString;
    }

    public NpgsqlConnection CreateConnection()
    {
        return new NpgsqlConnection(_connectionString);
    }

    public async Task InitializeAsync()
    {
        await using var conn = CreateConnection();
        await conn.OpenAsync();

        var sql = @"
            -- ?? Core account & character tables ??????????????????????????????

            CREATE TABLE IF NOT EXISTS accounts (
                id            SERIAL PRIMARY KEY,
                username      VARCHAR(32)  UNIQUE NOT NULL,
                email         VARCHAR(128) UNIQUE NOT NULL,
                password_hash VARCHAR(256) NOT NULL,
                is_banned     BOOLEAN DEFAULT FALSE,
                created_at    TIMESTAMP DEFAULT NOW(),
                last_login    TIMESTAMP
            );

            CREATE TABLE IF NOT EXISTS characters (
                id              BIGSERIAL PRIMARY KEY,
                account_id      BIGINT NOT NULL REFERENCES accounts(id),
                server_id       BIGINT,
                nickname        VARCHAR(50) NOT NULL,
                class_type      SMALLINT DEFAULT 0,
                level           INTEGER DEFAULT 1,
                experience      BIGINT DEFAULT 0,
                pos_x           DOUBLE PRECISION DEFAULT 0.0,
                pos_y           DOUBLE PRECISION DEFAULT 0.0,
                pos_z           DOUBLE PRECISION DEFAULT 0.0,
                map_name        VARCHAR(100) DEFAULT 'starter_zone',
                is_online       BOOLEAN DEFAULT FALSE,
                last_online_at  TIMESTAMP,
                created_at      TIMESTAMP DEFAULT NOW(),
                deleted_at      TIMESTAMP
            );

            CREATE TABLE IF NOT EXISTS level_exp (
                level        INT PRIMARY KEY,
                required_exp BIGINT NOT NULL
            );

            -- ?? Server & channel tables ???????????????????????????????????????

            CREATE TABLE IF NOT EXISTS servers (
                id              SERIAL PRIMARY KEY,
                name            VARCHAR(100) NOT NULL,
                ip_address      VARCHAR(100) NOT NULL DEFAULT '127.0.0.1',
                port            INT NOT NULL DEFAULT 7777,
                status          SMALLINT DEFAULT 0,
                max_players     INT DEFAULT 100,
                current_players INT DEFAULT 0
            );

            CREATE TABLE IF NOT EXISTS channels (
                id              SERIAL PRIMARY KEY,
                server_id       INT NOT NULL REFERENCES servers(id),
                channel_no      INT NOT NULL DEFAULT 1,
                name            VARCHAR(100) NOT NULL,
                max_players     INT DEFAULT 100,
                current_players INT DEFAULT 0,
                status          SMALLINT DEFAULT 0,
                ip_address      VARCHAR(100) NOT NULL DEFAULT '127.0.0.1',
                port            INT NOT NULL DEFAULT 7777
            );

            -- ?? Character stat & combat tables ???????????????????????????????

            CREATE TABLE IF NOT EXISTS char_stats (
                character_id BIGINT PRIMARY KEY REFERENCES characters(id),
                stat_points  INT DEFAULT 0,
                hp_points    INT DEFAULT 0,
                mp_points    INT DEFAULT 0,
                str          INT DEFAULT 10,
                dex          INT DEFAULT 10,
                int_stat     INT DEFAULT 10,
                base_hp      INT DEFAULT 100,
                base_mp      INT DEFAULT 50
            );

            CREATE TABLE IF NOT EXISTS char_combat_cache (
                character_id  BIGINT PRIMARY KEY REFERENCES characters(id),
                total_hp      INT DEFAULT 0,
                total_mp      INT DEFAULT 0,
                total_attack  INT DEFAULT 0,
                total_defense INT DEFAULT 0,
                updated_at    TIMESTAMP DEFAULT NOW()
            );

            -- ?? Item tables ???????????????????????????????????????????????????

            CREATE TABLE IF NOT EXISTS items (
                id             BIGSERIAL PRIMARY KEY,
                name           VARCHAR(100) NOT NULL,
                item_type      SMALLINT DEFAULT 0,
                weapon_damage  INT DEFAULT 0,
                defense        INT DEFAULT 0,
                required_level INT DEFAULT 1
            );

            CREATE TABLE IF NOT EXISTS character_items (
                id           BIGSERIAL PRIMARY KEY,
                character_id BIGINT NOT NULL REFERENCES characters(id),
                item_id      BIGINT NOT NULL REFERENCES items(id),
                is_equipped  BOOLEAN DEFAULT FALSE,
                slot_type    SMALLINT DEFAULT 0
            );

            -- ?? Skill tables ??????????????????????????????????????????????????

            CREATE TABLE IF NOT EXISTS skills (
                id             BIGSERIAL PRIMARY KEY,
                name           VARCHAR(100) NOT NULL,
                base_damage    INT DEFAULT 0,
                damage_percent FLOAT DEFAULT 1.0,
                cooldown       FLOAT DEFAULT 1.0,
                required_level INT DEFAULT 1
            );

            CREATE TABLE IF NOT EXISTS character_skills (
                id           BIGSERIAL PRIMARY KEY,
                character_id BIGINT NOT NULL REFERENCES characters(id),
                skill_id     BIGINT NOT NULL REFERENCES skills(id),
                UNIQUE (character_id, skill_id)
            );

            CREATE TABLE IF NOT EXISTS passive_skills (
                id               BIGSERIAL PRIMARY KEY,
                name             VARCHAR(100) NOT NULL,
                attack_percent   FLOAT DEFAULT 0.0,
                defense_percent  FLOAT DEFAULT 0.0,
                evasion_percent  FLOAT DEFAULT 0.0
            );

            CREATE TABLE IF NOT EXISTS character_passives (
                id               BIGSERIAL PRIMARY KEY,
                character_id     BIGINT NOT NULL REFERENCES characters(id),
                passive_skill_id BIGINT NOT NULL REFERENCES passive_skills(id),
                UNIQUE (character_id, passive_skill_id)
            );

            -- ?? Chat logs ?????????????????????????????????????????????????????

            CREATE TABLE IF NOT EXISTS chat_logs (
                id           BIGSERIAL PRIMARY KEY,
                character_id BIGINT REFERENCES characters(id),
                message      TEXT NOT NULL,
                created_at   TIMESTAMP DEFAULT NOW()
            );
        ";

        await using var cmd = new NpgsqlCommand(sql, conn);
        await cmd.ExecuteNonQueryAsync();

        await MigrateAsync(conn);
    }

    /// <summary>
    /// Idempotent schema migrations: adds missing columns to existing tables.
    /// Safe to run on every startup — uses ADD COLUMN IF NOT EXISTS.
    /// </summary>
    private static async Task MigrateAsync(NpgsqlConnection conn)
    {
        // ?? accounts ??????????????????????????????????????????????????????????
        var migrations = @"
            ALTER TABLE accounts ADD COLUMN IF NOT EXISTS is_banned   BOOLEAN   DEFAULT FALSE;
            ALTER TABLE accounts ADD COLUMN IF NOT EXISTS last_login  TIMESTAMP;

            -- ?? characters: rename 'name' ? 'nickname' if needed, then add missing cols ??
            DO $$
            BEGIN
                IF NOT EXISTS (
                    SELECT 1 FROM information_schema.columns
                    WHERE table_name = 'characters' AND column_name = 'nickname'
                ) THEN
                    IF EXISTS (
                        SELECT 1 FROM information_schema.columns
                        WHERE table_name = 'characters' AND column_name = 'name'
                    ) THEN
                        ALTER TABLE characters RENAME COLUMN name TO nickname;
                    ELSE
                        ALTER TABLE characters ADD COLUMN nickname VARCHAR(50) NOT NULL DEFAULT '';
                    END IF;
                END IF;
            END $$;

            ALTER TABLE characters ADD COLUMN IF NOT EXISTS server_id      BIGINT;
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS class_type     SMALLINT          DEFAULT 0;
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS level          INTEGER           DEFAULT 1;
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS experience     BIGINT            DEFAULT 0;
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS pos_x          DOUBLE PRECISION  DEFAULT 0.0;
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS pos_y          DOUBLE PRECISION  DEFAULT 0.0;
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS pos_z          DOUBLE PRECISION  DEFAULT 0.0;
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS map_name       VARCHAR(100)      DEFAULT 'starter_zone';
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS is_online      BOOLEAN           DEFAULT FALSE;
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS last_online_at TIMESTAMP;
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS created_at     TIMESTAMP         DEFAULT NOW();
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS deleted_at     TIMESTAMP;

            -- ?? servers ???????????????????????????????????????????????????????
            ALTER TABLE servers ADD COLUMN IF NOT EXISTS ip_address      VARCHAR(100) DEFAULT '127.0.0.1';
            ALTER TABLE servers ADD COLUMN IF NOT EXISTS port            INT          DEFAULT 7777;
            ALTER TABLE servers ADD COLUMN IF NOT EXISTS status          SMALLINT     DEFAULT 0;
            ALTER TABLE servers ADD COLUMN IF NOT EXISTS max_players     INT          DEFAULT 100;
            ALTER TABLE servers ADD COLUMN IF NOT EXISTS current_players INT          DEFAULT 0;

            -- ?? channels ?????????????????????????????????????????????????????
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS channel_no      INT          DEFAULT 1;
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS max_players     INT          DEFAULT 100;
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS current_players INT          DEFAULT 0;
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS status          SMALLINT     DEFAULT 0;
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS ip_address      VARCHAR(100) DEFAULT '127.0.0.1';
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS port            INT          DEFAULT 7777;

            -- ?? char_stats ???????????????????????????????????????????????????
            ALTER TABLE char_stats ADD COLUMN IF NOT EXISTS stat_points INT DEFAULT 0;
            ALTER TABLE char_stats ADD COLUMN IF NOT EXISTS hp_points   INT DEFAULT 0;
            ALTER TABLE char_stats ADD COLUMN IF NOT EXISTS mp_points   INT DEFAULT 0;
            ALTER TABLE char_stats ADD COLUMN IF NOT EXISTS str         INT DEFAULT 10;
            ALTER TABLE char_stats ADD COLUMN IF NOT EXISTS dex         INT DEFAULT 10;
            ALTER TABLE char_stats ADD COLUMN IF NOT EXISTS int_stat    INT DEFAULT 10;
            ALTER TABLE char_stats ADD COLUMN IF NOT EXISTS base_hp     INT DEFAULT 100;
            ALTER TABLE char_stats ADD COLUMN IF NOT EXISTS base_mp     INT DEFAULT 50;

            -- ?? char_combat_cache ????????????????????????????????????????????
            ALTER TABLE char_combat_cache ADD COLUMN IF NOT EXISTS total_hp      INT       DEFAULT 0;
            ALTER TABLE char_combat_cache ADD COLUMN IF NOT EXISTS total_mp      INT       DEFAULT 0;
            ALTER TABLE char_combat_cache ADD COLUMN IF NOT EXISTS total_attack  INT       DEFAULT 0;
            ALTER TABLE char_combat_cache ADD COLUMN IF NOT EXISTS total_defense INT       DEFAULT 0;
            ALTER TABLE char_combat_cache ADD COLUMN IF NOT EXISTS updated_at    TIMESTAMP DEFAULT NOW();

            -- ?? items ????????????????????????????????????????????????????????
            ALTER TABLE items ADD COLUMN IF NOT EXISTS item_type      SMALLINT DEFAULT 0;
            ALTER TABLE items ADD COLUMN IF NOT EXISTS weapon_damage  INT      DEFAULT 0;
            ALTER TABLE items ADD COLUMN IF NOT EXISTS defense        INT      DEFAULT 0;
            ALTER TABLE items ADD COLUMN IF NOT EXISTS required_level INT      DEFAULT 1;

            -- ?? skills ???????????????????????????????????????????????????????
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS base_damage    INT   DEFAULT 0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS damage_percent FLOAT DEFAULT 1.0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS cooldown       FLOAT DEFAULT 1.0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS required_level INT   DEFAULT 1;

            -- ?? passive_skills ???????????????????????????????????????????????
            ALTER TABLE passive_skills ADD COLUMN IF NOT EXISTS attack_percent  FLOAT DEFAULT 0.0;
            ALTER TABLE passive_skills ADD COLUMN IF NOT EXISTS defense_percent FLOAT DEFAULT 0.0;
            ALTER TABLE passive_skills ADD COLUMN IF NOT EXISTS evasion_percent FLOAT DEFAULT 0.0;

            -- ?? characters: server_id must be nullable (no server assigned at creation) ???
            ALTER TABLE characters ALTER COLUMN server_id DROP NOT NULL;
        ";

        await using var migCmd = new NpgsqlCommand(migrations, conn);
        await migCmd.ExecuteNonQueryAsync();
    }

    /// <summary>
    /// Seeds the level_exp table with default progression data (200 * level^3).
    /// Only inserts if the table is empty.
    /// </summary>
    public async Task SeedLevelExpAsync(ILogger logger)
    {
        await using var conn = CreateConnection();
        await conn.OpenAsync();

        await using var countCmd = new NpgsqlCommand("SELECT COUNT(*) FROM level_exp", conn);
        var count = (long)(await countCmd.ExecuteScalarAsync())!;
        if (count > 0)
        {
            logger.LogInformation("[Seed] level_exp already seeded ({Count} rows).", count);
            return;
        }

        const int maxLevel = 50;
        await using var tx = await conn.BeginTransactionAsync();

        for (int lvl = 1; lvl <= maxLevel; lvl++)
        {
            long requiredExp = 200L * lvl * lvl * lvl; // 200 * level^3
            await using var insert = new NpgsqlCommand(
                "INSERT INTO level_exp (level, required_exp) VALUES (@l, @r)", conn, tx);
            insert.Parameters.AddWithValue("l", lvl);
            insert.Parameters.AddWithValue("r", requiredExp);
            await insert.ExecuteNonQueryAsync();
        }

        await tx.CommitAsync();
        logger.LogInformation("[Seed] level_exp seeded with {Count} levels.", maxLevel);
    }

    // Geliþtirme ortamýnda test hesaplarý oluþturur.
    // Üretimde çaðýrma!
    public async Task SeedDevAccountsAsync(ILogger logger)
    {
        await using var conn = CreateConnection();
        await conn.OpenAsync();

        var seedAccounts = new[]
        {
            (Username: "admin",      Email: "admin@homec.local", Password: "admin123"),
            (Username: "testplayer", Email: "test@homec.local",  Password: "test123"),
        };

        foreach (var (username, email, password) in seedAccounts)
        {
            var hash = BCrypt.Net.BCrypt.HashPassword(password, workFactor: 11);

            // UPSERT: hesap yoksa ekle, varsa password_hash'i her zaman doðru yaz
            await using var insertAcc = new NpgsqlCommand(
                @"INSERT INTO accounts (username, email, password_hash, created_at)
                  VALUES (@u, @e, @p, NOW())
                  ON CONFLICT (username) DO UPDATE
                      SET password_hash = EXCLUDED.password_hash
                  RETURNING id", conn);
            insertAcc.Parameters.AddWithValue("u", username);
            insertAcc.Parameters.AddWithValue("e", email);
            insertAcc.Parameters.AddWithValue("p", hash);

            var accountId = await insertAcc.ExecuteScalarAsync();
            if (accountId == null) continue;

            var charName = username == "admin" ? "AdminChar" : "TestChar";
            var level    = username == "admin" ? (short)10 : (short)1;

            await using var insertChar = new NpgsqlCommand(
                @"INSERT INTO characters
                    (account_id, nickname, class_type, level, map_name, created_at)
                  VALUES (@a, @n, @ct, @lv, 'starter_zone', NOW())
                  ON CONFLICT DO NOTHING", conn);
            insertChar.Parameters.AddWithValue("a",  (int)accountId);
            insertChar.Parameters.AddWithValue("n",  charName);
            insertChar.Parameters.AddWithValue("ct", (short)0);
            insertChar.Parameters.AddWithValue("lv", level);
            await insertChar.ExecuteNonQueryAsync();

            logger.LogInformation("[Seed] {Username} / {Password} hazir (karakter: {Char})",
                username, password, charName);
        }
    }

    /// <summary>
    /// Seeds static game data: servers, items, skills, passive skills.
    /// Uses INSERT … ON CONFLICT DO NOTHING — safe to run on every startup.
    /// </summary>
    public async Task SeedInitialDataAsync(ILogger logger)
    {
        await using var conn = CreateConnection();
        await conn.OpenAsync();
        await using var tx = await conn.BeginTransactionAsync();

        // ?? Servers ???????????????????????????????????????????????????????
        var servers = new[]
        {
            (Name: "Homec-1", Ip: "127.0.0.1", Port: 7777, MaxPlayers: 200),
            (Name: "Homec-2", Ip: "127.0.0.1", Port: 7778, MaxPlayers: 200),
        };

        foreach (var s in servers)
        {
            await using var cmd = new NpgsqlCommand(
                @"INSERT INTO servers (name, ip_address, port, status, max_players, current_players)
                  VALUES (@n, @ip, @port, 0, @max, 0)
                  ON CONFLICT DO NOTHING", conn, tx);
            cmd.Parameters.AddWithValue("n",    s.Name);
            cmd.Parameters.AddWithValue("ip",   s.Ip);
            cmd.Parameters.AddWithValue("port", s.Port);
            cmd.Parameters.AddWithValue("max",  s.MaxPlayers);
            await cmd.ExecuteNonQueryAsync();
        }

        // ?? Items ?????????????????????????????????????????????????????????
        // item_type: 0=weapon  1=armor  2=consumable
        var items = new[]
        {
            (Name: "Starter Sword",  Type: 0, Damage: 15, Defense: 0,  ReqLevel: 1),
            (Name: "Starter Shield", Type: 1, Damage: 0,  Defense: 10, ReqLevel: 1),
            (Name: "Starter Robe",   Type: 1, Damage: 0,  Defense: 5,  ReqLevel: 1),
            (Name: "Iron Sword",     Type: 0, Damage: 30, Defense: 0,  ReqLevel: 5),
            (Name: "Iron Shield",    Type: 1, Damage: 0,  Defense: 20, ReqLevel: 5),
            (Name: "Steel Sword",    Type: 0, Damage: 55, Defense: 0,  ReqLevel: 10),
            (Name: "Steel Armor",    Type: 1, Damage: 0,  Defense: 40, ReqLevel: 10),
            (Name: "Health Potion",  Type: 2, Damage: 0,  Defense: 0,  ReqLevel: 1),
            (Name: "Mana Potion",    Type: 2, Damage: 0,  Defense: 0,  ReqLevel: 1),
        };

        foreach (var it in items)
        {
            await using var cmd = new NpgsqlCommand(
                @"INSERT INTO items (name, item_type, weapon_damage, defense, required_level)
                  VALUES (@n, @t, @d, @def, @rl)
                  ON CONFLICT DO NOTHING", conn, tx);
            cmd.Parameters.AddWithValue("n",   it.Name);
            cmd.Parameters.AddWithValue("t",   (short)it.Type);
            cmd.Parameters.AddWithValue("d",   it.Damage);
            cmd.Parameters.AddWithValue("def", it.Defense);
            cmd.Parameters.AddWithValue("rl",  it.ReqLevel);
            await cmd.ExecuteNonQueryAsync();
        }

        // ?? Active Skills ?????????????????????????????????????????????????
        var skills = new[]
        {
            (Name: "Strike",       BaseDmg: 20,  DmgPct: 1.0f, Cooldown: 1.0f, ReqLevel: 1),
            (Name: "Power Strike", BaseDmg: 40,  DmgPct: 1.5f, Cooldown: 3.0f, ReqLevel: 5),
            (Name: "Fireball",     BaseDmg: 60,  DmgPct: 2.0f, Cooldown: 5.0f, ReqLevel: 8),
            (Name: "Shield Bash",  BaseDmg: 25,  DmgPct: 1.2f, Cooldown: 4.0f, ReqLevel: 5),
            (Name: "Whirlwind",    BaseDmg: 80,  DmgPct: 2.5f, Cooldown: 8.0f, ReqLevel: 15),
            (Name: "Heal",         BaseDmg: -50, DmgPct: 0.0f, Cooldown: 6.0f, ReqLevel: 3),
        };

        foreach (var sk in skills)
        {
            await using var cmd = new NpgsqlCommand(
                @"INSERT INTO skills (name, base_damage, damage_percent, cooldown, required_level)
                  VALUES (@n, @bd, @dp, @cd, @rl)
                  ON CONFLICT DO NOTHING", conn, tx);
            cmd.Parameters.AddWithValue("n",  sk.Name);
            cmd.Parameters.AddWithValue("bd", sk.BaseDmg);
            cmd.Parameters.AddWithValue("dp", (double)sk.DmgPct);
            cmd.Parameters.AddWithValue("cd", (double)sk.Cooldown);
            cmd.Parameters.AddWithValue("rl", sk.ReqLevel);
            await cmd.ExecuteNonQueryAsync();
        }

        // ?? Passive Skills ????????????????????????????????????????????????
        var passives = new[]
        {
            (Name: "Toughness",      AtkPct: 0.0f,  DefPct: 0.10f, EvaPct: 0.0f),
            (Name: "Agility",        AtkPct: 0.0f,  DefPct: 0.0f,  EvaPct: 0.10f),
            (Name: "Berserker",      AtkPct: 0.15f, DefPct:-0.05f, EvaPct: 0.0f),
            (Name: "Iron Skin",      AtkPct: 0.0f,  DefPct: 0.20f, EvaPct: 0.0f),
            (Name: "Battle Mastery", AtkPct: 0.10f, DefPct: 0.05f, EvaPct: 0.05f),
        };

        foreach (var ps in passives)
        {
            await using var cmd = new NpgsqlCommand(
                @"INSERT INTO passive_skills (name, attack_percent, defense_percent, evasion_percent)
                  VALUES (@n, @atk, @def, @eva)
                  ON CONFLICT DO NOTHING", conn, tx);
            cmd.Parameters.AddWithValue("n",   ps.Name);
            cmd.Parameters.AddWithValue("atk", (double)ps.AtkPct);
            cmd.Parameters.AddWithValue("def", (double)ps.DefPct);
            cmd.Parameters.AddWithValue("eva", (double)ps.EvaPct);
            await cmd.ExecuteNonQueryAsync();
        }

        await tx.CommitAsync();
        logger.LogInformation(
            "[Seed] Initial data ready: {Servers} servers, {Items} items, {Skills} skills, {Passives} passives.",
            servers.Length, items.Length, skills.Length, passives.Length);
    }
}


