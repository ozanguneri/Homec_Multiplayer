using Microsoft.Extensions.Configuration;
using Npgsql;

namespace Homec.ApiServer.Services;

public class DatabaseService
{
    private const int DefaultCoopMaxPlayers = 4;
    private const int DefaultGamePort = 7777;

    private readonly string _connectionString;
    private readonly int _coopMaxPlayers;
    private readonly string _gameServerHost;
    private readonly int _gameServerPort;

    public DatabaseService(string connectionString, IConfiguration? configuration = null)
    {
        _connectionString = connectionString;
        _coopMaxPlayers = Math.Clamp(
            ReadInt(configuration, "Game:MaxPlayers", "MAX_PLAYERS", DefaultCoopMaxPlayers),
            1,
            DefaultCoopMaxPlayers);
        _gameServerPort = Math.Clamp(
            ReadInt(configuration, "Game:Port", "GAMESERVER_PORT", DefaultGamePort),
            1,
            65535);
        _gameServerHost = NormalizePublicHost(
            ReadString(configuration, "Game:PublicHost", "SERVER_PUBLIC_IP", "127.0.0.1"));
    }

    public NpgsqlConnection CreateConnection()
    {
        return new NpgsqlConnection(_connectionString);
    }

    private static string ReadString(IConfiguration? configuration, string key, string envName, string fallback)
    {
        var configured = configuration?[key];
        if (!string.IsNullOrWhiteSpace(configured))
            return configured.Trim();

        var env = Environment.GetEnvironmentVariable(envName);
        return string.IsNullOrWhiteSpace(env) ? fallback : env.Trim();
    }

    private static int ReadInt(IConfiguration? configuration, string key, string envName, int fallback)
    {
        var value = ReadString(configuration, key, envName, "");
        return int.TryParse(value, out var parsed) ? parsed : fallback;
    }

    private static string NormalizePublicHost(string value)
    {
        if (string.IsNullOrWhiteSpace(value) ||
            value.StartsWith("YOUR_", StringComparison.OrdinalIgnoreCase) ||
            value.StartsWith("CHANGE_ME", StringComparison.OrdinalIgnoreCase))
        {
            return "127.0.0.1";
        }

        return value.Trim();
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
                is_admin      BOOLEAN DEFAULT FALSE,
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
                map_name        VARCHAR(100) DEFAULT 'OakHollow',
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
                max_players     INT DEFAULT 4,
                current_players INT DEFAULT 0
            );

            CREATE TABLE IF NOT EXISTS channels (
                id              SERIAL PRIMARY KEY,
                server_id       INT NOT NULL REFERENCES servers(id),
                channel_no      INT NOT NULL DEFAULT 1,
                name            VARCHAR(100) NOT NULL,
                max_players     INT DEFAULT 4,
                current_players INT DEFAULT 0,
                status          SMALLINT DEFAULT 0,
                ip_address      VARCHAR(100) NOT NULL DEFAULT '127.0.0.1',
                port            INT NOT NULL DEFAULT 7777
            );

            -- ?? Character stat & combat tables ???????????????????????????????

            CREATE TABLE IF NOT EXISTS char_stats (
                character_id BIGINT PRIMARY KEY REFERENCES characters(id),
                stat_points  INT DEFAULT 0,
                skill_points INT DEFAULT 0,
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
                equip_slot     SMALLINT DEFAULT 0,
                weapon_damage  INT DEFAULT 0,
                defense        INT DEFAULT 0,
                required_level INT DEFAULT 1,
                visual_model_path VARCHAR(255) DEFAULT ''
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
                code           VARCHAR(100),
                name           VARCHAR(100) NOT NULL,
                class_type     SMALLINT DEFAULT 0,
                skill_tree_type SMALLINT DEFAULT 0,
                base_damage    INT DEFAULT 0,
                damage_percent FLOAT DEFAULT 1.0,
                cooldown       FLOAT DEFAULT 1.0,
                cast_range     FLOAT DEFAULT 1.5,
                required_level INT DEFAULT 1,
                skill_points_required INT DEFAULT 0,
                animation_path VARCHAR(255) DEFAULT '',
                icon_path      VARCHAR(255) DEFAULT '',
                effect_type    SMALLINT DEFAULT 0,
                effect_chance  FLOAT DEFAULT 0.0,
                effect_base_damage INT DEFAULT 0,
                effect_damage_percent FLOAT DEFAULT 0.0,
                effect_duration FLOAT DEFAULT 0.0,
                effect_tick_interval FLOAT DEFAULT 1.0,
                enabled        BOOLEAN DEFAULT TRUE,
                updated_at     TIMESTAMP DEFAULT NOW()
            );

            CREATE TABLE IF NOT EXISTS character_skills (
                id           BIGSERIAL PRIMARY KEY,
                character_id BIGINT NOT NULL REFERENCES characters(id),
                skill_id     BIGINT NOT NULL REFERENCES skills(id),
                allocated_points INT DEFAULT 0,
                UNIQUE (character_id, skill_id)
            );

            CREATE TABLE IF NOT EXISTS character_skill_tree_points (
                character_id BIGINT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
                skill_tree_type INT NOT NULL,
                allocated_points INT NOT NULL DEFAULT 0,
                PRIMARY KEY (character_id, skill_tree_type)
            );

            CREATE TABLE IF NOT EXISTS character_skill_slots (
                character_id BIGINT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
                page_index   INT NOT NULL DEFAULT 0,
                slot_index   INT NOT NULL DEFAULT 0,
                skill_id     BIGINT NOT NULL REFERENCES skills(id),
                updated_at   TIMESTAMP DEFAULT NOW(),
                PRIMARY KEY (character_id, page_index, slot_index)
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
    /// Safe to run on every startup � uses ADD COLUMN IF NOT EXISTS.
    /// </summary>
    private async Task MigrateAsync(NpgsqlConnection conn)
    {
        // ?? accounts ??????????????????????????????????????????????????????????
        var migrations = $@"
            ALTER TABLE accounts ADD COLUMN IF NOT EXISTS is_banned   BOOLEAN   DEFAULT FALSE;
            ALTER TABLE accounts ADD COLUMN IF NOT EXISTS is_admin    BOOLEAN   DEFAULT FALSE;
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
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS map_name       VARCHAR(100)      DEFAULT 'OakHollow';
            ALTER TABLE characters ALTER COLUMN map_name SET DEFAULT 'OakHollow';
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS is_online      BOOLEAN           DEFAULT FALSE;
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS last_online_at TIMESTAMP;
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS created_at     TIMESTAMP         DEFAULT NOW();
            ALTER TABLE characters ADD COLUMN IF NOT EXISTS deleted_at     TIMESTAMP;

            -- ?? servers ???????????????????????????????????????????????????????
            ALTER TABLE servers ADD COLUMN IF NOT EXISTS ip_address      VARCHAR(100) DEFAULT '127.0.0.1';
            ALTER TABLE servers ADD COLUMN IF NOT EXISTS port            INT          DEFAULT 7777;
            ALTER TABLE servers ADD COLUMN IF NOT EXISTS status          SMALLINT     DEFAULT 0;
            ALTER TABLE servers ADD COLUMN IF NOT EXISTS max_players     INT          DEFAULT {DefaultCoopMaxPlayers};
            ALTER TABLE servers ADD COLUMN IF NOT EXISTS current_players INT          DEFAULT 0;
            ALTER TABLE servers ALTER COLUMN max_players SET DEFAULT {DefaultCoopMaxPlayers};
            UPDATE servers
            SET max_players = {DefaultCoopMaxPlayers},
                current_players = LEAST(COALESCE(current_players, 0), {DefaultCoopMaxPlayers})
            WHERE max_players IS NULL OR max_players > {DefaultCoopMaxPlayers};

            -- ?? channels ?????????????????????????????????????????????????????
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS channel_no      INT          DEFAULT 1;
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS max_players     INT          DEFAULT {DefaultCoopMaxPlayers};
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS current_players INT          DEFAULT 0;
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS status          SMALLINT     DEFAULT 0;
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS ip_address      VARCHAR(100) DEFAULT '127.0.0.1';
            ALTER TABLE channels ADD COLUMN IF NOT EXISTS port            INT          DEFAULT {DefaultGamePort};
            ALTER TABLE channels ALTER COLUMN max_players SET DEFAULT {DefaultCoopMaxPlayers};
            UPDATE channels
            SET max_players = {DefaultCoopMaxPlayers},
                current_players = LEAST(COALESCE(current_players, 0), {DefaultCoopMaxPlayers})
            WHERE max_players IS NULL OR max_players > {DefaultCoopMaxPlayers};

            -- ?? char_stats ???????????????????????????????????????????????????
            ALTER TABLE char_stats ADD COLUMN IF NOT EXISTS stat_points INT DEFAULT 0;
            ALTER TABLE char_stats ADD COLUMN IF NOT EXISTS skill_points INT DEFAULT 0;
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
            ALTER TABLE items ADD COLUMN IF NOT EXISTS equip_slot     SMALLINT DEFAULT 0;
            ALTER TABLE items ADD COLUMN IF NOT EXISTS weapon_damage  INT      DEFAULT 0;
            ALTER TABLE items ADD COLUMN IF NOT EXISTS defense        INT      DEFAULT 0;
            ALTER TABLE items ADD COLUMN IF NOT EXISTS required_level INT      DEFAULT 1;
            ALTER TABLE items ADD COLUMN IF NOT EXISTS visual_model_path VARCHAR(255) DEFAULT '';
            ALTER TABLE character_items ADD COLUMN IF NOT EXISTS quantity INT NOT NULL DEFAULT 1;

            CREATE TABLE IF NOT EXISTS loot_tables (
                id          BIGSERIAL PRIMARY KEY,
                name        VARCHAR(100) NOT NULL,
                description TEXT,
                max_slots   INTEGER NOT NULL DEFAULT 6,
                enabled     BOOLEAN NOT NULL DEFAULT TRUE,
                created_at  TIMESTAMP NOT NULL DEFAULT NOW(),
                updated_at  TIMESTAMP NOT NULL DEFAULT NOW()
            );

            CREATE TABLE IF NOT EXISTS monster_loot_tables (
                id              BIGSERIAL PRIMARY KEY,
                monster_type_id BIGINT NOT NULL,
                loot_table_id   BIGINT NOT NULL REFERENCES loot_tables(id) ON DELETE CASCADE,
                enabled         BOOLEAN NOT NULL DEFAULT TRUE,
                created_at      TIMESTAMP NOT NULL DEFAULT NOW(),
                updated_at      TIMESTAMP NOT NULL DEFAULT NOW(),
                UNIQUE(monster_type_id, loot_table_id)
            );

            CREATE TABLE IF NOT EXISTS loot_table_entries (
                id                 BIGSERIAL PRIMARY KEY,
                loot_table_id       BIGINT NOT NULL REFERENCES loot_tables(id) ON DELETE CASCADE,
                item_template_id    BIGINT NOT NULL REFERENCES items(id),
                min_quantity        INTEGER NOT NULL DEFAULT 1,
                max_quantity        INTEGER NOT NULL DEFAULT 1,
                drop_chance_bps     INTEGER NOT NULL DEFAULT 0,
                rarity              VARCHAR(32),
                priority            INTEGER NOT NULL DEFAULT 0,
                enabled             BOOLEAN NOT NULL DEFAULT TRUE,
                starts_at           TIMESTAMP,
                ends_at             TIMESTAMP,
                created_at          TIMESTAMP NOT NULL DEFAULT NOW(),
                updated_at          TIMESTAMP NOT NULL DEFAULT NOW(),
                CHECK (min_quantity >= 1),
                CHECK (max_quantity >= min_quantity),
                CHECK (drop_chance_bps >= 0 AND drop_chance_bps <= 10000)
            );

            CREATE INDEX IF NOT EXISTS idx_monster_loot_tables_monster
                ON monster_loot_tables(monster_type_id)
                WHERE enabled = TRUE;

            CREATE INDEX IF NOT EXISTS idx_loot_table_entries_table
                ON loot_table_entries(loot_table_id)
                WHERE enabled = TRUE;

            CREATE TABLE IF NOT EXISTS monster_types (
                id                  BIGSERIAL PRIMARY KEY,
                code                VARCHAR(100) NOT NULL UNIQUE,
                display_name        VARCHAR(120) NOT NULL,
                model_dir           VARCHAR(255) NOT NULL,
                model_file          VARCHAR(255) NOT NULL,
                texture_path        VARCHAR(255) NOT NULL DEFAULT '',
                model_rotation_x    REAL NOT NULL DEFAULT 0.0,
                model_rotation_y    REAL NOT NULL DEFAULT 0.0,
                model_rotation_z    REAL NOT NULL DEFAULT 0.0,
                idle_anim           VARCHAR(255) NOT NULL DEFAULT '',
                run_anim            VARCHAR(255) NOT NULL DEFAULT '',
                attack1_anim        VARCHAR(255) NOT NULL DEFAULT '',
                attack2_anim        VARCHAR(255) NOT NULL DEFAULT '',
                death_anim          VARCHAR(255) NOT NULL DEFAULT '',
                scale               REAL NOT NULL DEFAULT 0.02,
                max_hp              INTEGER NOT NULL DEFAULT 100,
                attack_damage       INTEGER NOT NULL DEFAULT 10,
                defense             INTEGER NOT NULL DEFAULT 0,
                exp_reward          INTEGER NOT NULL DEFAULT 1000,
                respawn_seconds     REAL NOT NULL DEFAULT 5.0,
                detection_range     REAL NOT NULL DEFAULT 15.0,
                attack_range        REAL NOT NULL DEFAULT 2.5,
                patrol_radius       REAL NOT NULL DEFAULT 8.0,
                move_speed          REAL NOT NULL DEFAULT 3.0,
                attack_cooldown     REAL NOT NULL DEFAULT 1.5,
                enabled             BOOLEAN NOT NULL DEFAULT TRUE,
                created_at          TIMESTAMP NOT NULL DEFAULT NOW(),
                updated_at          TIMESTAMP NOT NULL DEFAULT NOW(),
                CHECK (max_hp > 0),
                CHECK (attack_damage >= 0),
                CHECK (defense >= 0),
                CHECK (exp_reward >= 0),
                CHECK (respawn_seconds >= 0)
            );
            ALTER TABLE monster_types
                ADD COLUMN IF NOT EXISTS texture_path VARCHAR(255) NOT NULL DEFAULT '',
                ADD COLUMN IF NOT EXISTS model_rotation_x REAL NOT NULL DEFAULT 0.0,
                ADD COLUMN IF NOT EXISTS model_rotation_y REAL NOT NULL DEFAULT 0.0,
                ADD COLUMN IF NOT EXISTS model_rotation_z REAL NOT NULL DEFAULT 0.0;


            CREATE INDEX IF NOT EXISTS idx_monster_types_enabled
                ON monster_types(code)
                WHERE enabled = TRUE;

            CREATE TABLE IF NOT EXISTS monster_spawns (
                id                          BIGSERIAL PRIMARY KEY,
                monster_type_id             BIGINT NOT NULL REFERENCES monster_types(id) ON DELETE CASCADE,
                map_name                    VARCHAR(120) NOT NULL,
                spawn_key                   VARCHAR(120),
                spawn_group                 VARCHAR(120),
                pos_x                       DOUBLE PRECISION NOT NULL,
                pos_y                       DOUBLE PRECISION NOT NULL,
                pos_z                       DOUBLE PRECISION NOT NULL,
                rotation_y                  REAL NOT NULL DEFAULT 0.0,
                scale_override              REAL,
                max_hp_override             INTEGER,
                attack_damage_override      INTEGER,
                defense_override            INTEGER,
                exp_reward_override         INTEGER,
                respawn_seconds_override    REAL,
                enabled                     BOOLEAN NOT NULL DEFAULT TRUE,
                created_at                  TIMESTAMP NOT NULL DEFAULT NOW(),
                updated_at                  TIMESTAMP NOT NULL DEFAULT NOW(),
                CHECK (scale_override IS NULL OR scale_override > 0),
                CHECK (max_hp_override IS NULL OR max_hp_override > 0),
                CHECK (attack_damage_override IS NULL OR attack_damage_override >= 0),
                CHECK (defense_override IS NULL OR defense_override >= 0),
                CHECK (exp_reward_override IS NULL OR exp_reward_override >= 0),
                CHECK (respawn_seconds_override IS NULL OR respawn_seconds_override >= 0)
            );

            CREATE INDEX IF NOT EXISTS idx_monster_spawns_map
                ON monster_spawns(map_name, enabled);

            CREATE INDEX IF NOT EXISTS idx_monster_spawns_type
                ON monster_spawns(monster_type_id);

            CREATE UNIQUE INDEX IF NOT EXISTS ux_monster_spawns_map_key
                ON monster_spawns(map_name, spawn_key)
                WHERE spawn_key IS NOT NULL;

            DO $$
            BEGIN
                IF NOT EXISTS (
                    SELECT 1
                    FROM pg_constraint
                    WHERE contype = 'f'
                      AND conrelid = 'monster_loot_tables'::regclass
                      AND confrelid = 'monster_types'::regclass
                ) THEN
                    ALTER TABLE monster_loot_tables
                        ADD CONSTRAINT fk_monster_loot_tables_monster_type
                        FOREIGN KEY (monster_type_id)
                        REFERENCES monster_types(id)
                        ON DELETE CASCADE
                        NOT VALID;
                END IF;
            END $$;

            DROP VIEW IF EXISTS monster_editor_spawns;

            CREATE OR REPLACE VIEW monster_editor_spawns AS
            SELECT
                ms.id AS spawn_id,
                ms.map_name,
                ms.spawn_key,
                ms.spawn_group,
                mt.id AS monster_type_id,
                mt.code,
                mt.display_name,
                mt.model_dir,
                mt.model_file,
                mt.texture_path,
                mt.model_rotation_x,
                mt.model_rotation_y,
                mt.model_rotation_z,
                mt.idle_anim,
                mt.run_anim,
                mt.attack1_anim,
                mt.attack2_anim,
                mt.death_anim,
                ms.pos_x,
                ms.pos_y,
                ms.pos_z,
                ms.rotation_y,
                COALESCE(ms.scale_override, mt.scale) AS scale,
                COALESCE(ms.max_hp_override, mt.max_hp) AS max_hp,
                COALESCE(ms.attack_damage_override, mt.attack_damage) AS attack_damage,
                COALESCE(ms.defense_override, mt.defense) AS defense,
                COALESCE(ms.exp_reward_override, mt.exp_reward) AS exp_reward,
                COALESCE(ms.respawn_seconds_override, mt.respawn_seconds) AS respawn_seconds,
                ms.enabled AS spawn_enabled,
                mt.enabled AS type_enabled
            FROM monster_spawns ms
            JOIN monster_types mt ON mt.id = ms.monster_type_id;

            CREATE OR REPLACE VIEW monster_drop_entries AS
            SELECT
                mt.id AS monster_type_id,
                mt.code AS monster_code,
                mt.display_name AS monster_name,
                lt.id AS loot_table_id,
                lt.name AS loot_table_name,
                lte.id AS loot_entry_id,
                lte.item_template_id,
                i.name AS item_name,
                lte.min_quantity,
                lte.max_quantity,
                lte.drop_chance_bps,
                (lte.drop_chance_bps::numeric / 100.0) AS drop_chance_percent,
                lte.rarity,
                lte.priority,
                lte.enabled
            FROM monster_types mt
            JOIN monster_loot_tables mlt ON mlt.monster_type_id = mt.id
            JOIN loot_tables lt ON lt.id = mlt.loot_table_id
            JOIN loot_table_entries lte ON lte.loot_table_id = lt.id
            JOIN items i ON i.id = lte.item_template_id;
            CREATE TABLE IF NOT EXISTS drop_modifier_rules (
                id                          BIGSERIAL PRIMARY KEY,
                name                        VARCHAR(100) NOT NULL,
                enabled                     BOOLEAN NOT NULL DEFAULT TRUE,
                scope_type                  VARCHAR(32) NOT NULL DEFAULT 'global',
                scope_id                    BIGINT,
                same_area_duration_seconds  INTEGER NOT NULL DEFAULT 0,
                kill_count_threshold        INTEGER,
                modifier_bps                INTEGER NOT NULL DEFAULT 10000,
                recovery_seconds            INTEGER NOT NULL DEFAULT 1800,
                created_at                  TIMESTAMP NOT NULL DEFAULT NOW(),
                updated_at                  TIMESTAMP NOT NULL DEFAULT NOW(),
                CHECK (modifier_bps >= 0 AND modifier_bps <= 10000)
            );

            CREATE INDEX IF NOT EXISTS idx_drop_modifier_rules_enabled
                ON drop_modifier_rules(scope_type, scope_id)
                WHERE enabled = TRUE;

            CREATE TABLE IF NOT EXISTS player_farm_state (
                player_id            BIGINT NOT NULL,
                account_id           BIGINT,
                map_id               BIGINT NOT NULL,
                farm_area_key        VARCHAR(128) NOT NULL,
                first_seen_at        TIMESTAMP NOT NULL,
                last_seen_at         TIMESTAMP NOT NULL,
                accumulated_seconds  INTEGER NOT NULL DEFAULT 0,
                kill_count           INTEGER NOT NULL DEFAULT 0,
                current_modifier_bps INTEGER NOT NULL DEFAULT 10000,
                updated_at           TIMESTAMP NOT NULL DEFAULT NOW(),
                PRIMARY KEY(player_id, map_id, farm_area_key)
            );

            CREATE INDEX IF NOT EXISTS idx_player_farm_state_account
                ON player_farm_state(account_id, map_id, farm_area_key)
                WHERE account_id IS NOT NULL;

            CREATE TABLE IF NOT EXISTS loot_drop_audit (
                id                         BIGSERIAL PRIMARY KEY,
                player_id                  BIGINT NOT NULL,
                account_id                 BIGINT,
                monster_type_id            BIGINT NOT NULL,
                loot_table_id              BIGINT,
                item_template_id           BIGINT NOT NULL,
                quantity                   INTEGER NOT NULL,
                base_drop_chance_bps       INTEGER NOT NULL,
                modifier_bps               INTEGER NOT NULL,
                effective_drop_chance_bps  INTEGER NOT NULL,
                farm_area_key              VARCHAR(128),
                created_at                 TIMESTAMP NOT NULL DEFAULT NOW()
            );

            INSERT INTO drop_modifier_rules
                (name, enabled, scope_type, scope_id, same_area_duration_seconds,
                 kill_count_threshold, modifier_bps, recovery_seconds)
            SELECT 'Same spot 3h soft penalty', TRUE, 'global', NULL, 10800, NULL, 5000, 1800
            WHERE NOT EXISTS (
                SELECT 1 FROM drop_modifier_rules WHERE name = 'Same spot 3h soft penalty'
            );

            INSERT INTO drop_modifier_rules
                (name, enabled, scope_type, scope_id, same_area_duration_seconds,
                 kill_count_threshold, modifier_bps, recovery_seconds)
            SELECT 'Same spot 4h hard penalty', TRUE, 'global', NULL, 14400, NULL, 2500, 3600
            WHERE NOT EXISTS (
                SELECT 1 FROM drop_modifier_rules WHERE name = 'Same spot 4h hard penalty'
            );

            UPDATE items SET equip_slot = 1 WHERE name ILIKE '%Shield%';
            UPDATE items SET equip_slot = 3 WHERE name ILIKE '%Armor%' OR name ILIKE '%Robe%';
            UPDATE items SET equip_slot = 0 WHERE equip_slot IS NULL;

            -- ?? skills ???????????????????????????????????????????????????????
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS code           VARCHAR(100);
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS class_type     SMALLINT DEFAULT 0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS skill_tree_type SMALLINT DEFAULT 0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS base_damage    INT   DEFAULT 0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS damage_percent FLOAT DEFAULT 1.0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS cooldown       FLOAT DEFAULT 1.0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS cast_range     FLOAT DEFAULT 1.5;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS required_level INT   DEFAULT 1;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS skill_points_required INT DEFAULT 0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS animation_path VARCHAR(255) DEFAULT '';
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS icon_path      VARCHAR(255) DEFAULT '';
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS effect_type    SMALLINT DEFAULT 0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS effect_chance  FLOAT DEFAULT 0.0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS effect_base_damage INT DEFAULT 0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS effect_damage_percent FLOAT DEFAULT 0.0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS effect_duration FLOAT DEFAULT 0.0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS effect_tick_interval FLOAT DEFAULT 1.0;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS enabled        BOOLEAN DEFAULT TRUE;
            ALTER TABLE skills ADD COLUMN IF NOT EXISTS updated_at     TIMESTAMP DEFAULT NOW();
            UPDATE skills SET class_type = 0 WHERE class_type IS NULL;
            UPDATE skills SET skill_tree_type = 0 WHERE skill_tree_type IS NULL;
            UPDATE skills SET skill_points_required = 0 WHERE skill_points_required IS NULL;
            UPDATE skills SET cast_range = 1.5 WHERE cast_range IS NULL OR cast_range <= 0.0;
            UPDATE skills SET animation_path = '' WHERE animation_path IS NULL;
            UPDATE skills SET icon_path = '' WHERE icon_path IS NULL;
            UPDATE skills SET effect_type = 0 WHERE effect_type IS NULL;
            UPDATE skills SET effect_chance = 0.0 WHERE effect_chance IS NULL;
            UPDATE skills SET effect_base_damage = 0 WHERE effect_base_damage IS NULL;
            UPDATE skills SET effect_damage_percent = 0.0 WHERE effect_damage_percent IS NULL;
            UPDATE skills SET effect_duration = 0.0 WHERE effect_duration IS NULL;
            UPDATE skills SET effect_tick_interval = 1.0 WHERE effect_tick_interval IS NULL OR effect_tick_interval <= 0.0;
            UPDATE skills SET enabled = TRUE WHERE enabled IS NULL;
            ALTER TABLE character_skills ADD COLUMN IF NOT EXISTS allocated_points INT DEFAULT 0;
            UPDATE character_skills SET allocated_points = 0 WHERE allocated_points IS NULL;
            CREATE TABLE IF NOT EXISTS character_skill_tree_points (
                character_id BIGINT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
                skill_tree_type INT NOT NULL,
                allocated_points INT NOT NULL DEFAULT 0,
                PRIMARY KEY (character_id, skill_tree_type)
            );
            INSERT INTO character_skill_tree_points (character_id, skill_tree_type, allocated_points)
            SELECT cs.character_id,
                   COALESCE(s.skill_tree_type, 0),
                   MAX(COALESCE(cs.allocated_points, 0))
            FROM character_skills cs
            JOIN skills s ON s.id = cs.skill_id
            GROUP BY cs.character_id, COALESCE(s.skill_tree_type, 0)
            HAVING MAX(COALESCE(cs.allocated_points, 0)) > 0
            ON CONFLICT (character_id, skill_tree_type) DO UPDATE SET
                allocated_points = GREATEST(character_skill_tree_points.allocated_points, EXCLUDED.allocated_points);
            CREATE TABLE IF NOT EXISTS character_skill_slots (
                character_id BIGINT NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
                page_index   INT NOT NULL DEFAULT 0,
                slot_index   INT NOT NULL DEFAULT 0,
                skill_id     BIGINT NOT NULL REFERENCES skills(id),
                updated_at   TIMESTAMP DEFAULT NOW(),
                PRIMARY KEY (character_id, page_index, slot_index)
            );
            UPDATE char_stats SET skill_points = 0 WHERE skill_points IS NULL;
            INSERT INTO char_stats (character_id, skill_points)
            SELECT c.id, GREATEST(0, (COALESCE(c.level, 1) - 1) * 2)
            FROM characters c
            WHERE c.deleted_at IS NULL
              AND NOT EXISTS (
                  SELECT 1 FROM char_stats cs WHERE cs.character_id = c.id
              );
            UPDATE char_stats cs
            SET skill_points = GREATEST(0, ((COALESCE(c.level, 1) - 1) * 2) - COALESCE(spent.total_points, 0))
            FROM characters c
            LEFT JOIN (
                SELECT character_id, SUM(COALESCE(allocated_points, 0)) AS total_points
                FROM character_skill_tree_points
                GROUP BY character_id
            ) spent ON spent.character_id = c.id
            WHERE cs.character_id = c.id
              AND COALESCE(cs.skill_points, 0) = 0;
            UPDATE skills SET code = 'warrior_strike', class_type = 0, skill_points_required = 0, animation_path = 'skills/warrior/strike.fbx', icon_path = 'skills/icons/warrior_strike.png'
                WHERE (code IS NULL OR code = '') AND name = 'Strike';
            UPDATE skills SET skill_tree_type = 0, icon_path = 'skills/warrior/icons/slash.png'
                WHERE code IN ('warrior_strike', 'warrior_slash') AND (icon_path IS NULL OR icon_path = '' OR icon_path = 'skills/icons/warrior_strike.png' OR icon_path = 'skills/icons/warrior_slash.png');
            UPDATE skills SET skill_points_required = 5
                WHERE code IN ('warrior_strike', 'warrior_slash') AND COALESCE(skill_points_required, 0) = 0;
            UPDATE skills SET skill_tree_type = 3 WHERE code = 'warrior_power' AND COALESCE(skill_tree_type, 0) = 0;
            UPDATE skills SET skill_tree_type = 4 WHERE code = 'warrior_shield' AND COALESCE(skill_tree_type, 0) = 0;
            UPDATE skills SET skill_tree_type = 2 WHERE code = 'warrior_whirl' AND COALESCE(skill_tree_type, 0) = 0;
            UPDATE skills SET code = 'warrior_power', class_type = 0, skill_points_required = 3, animation_path = 'skills/warrior/power_strike.fbx', icon_path = 'skills/icons/warrior_power.png'
                WHERE (code IS NULL OR code = '') AND name = 'Power Strike';
            UPDATE skills SET code = 'warrior_shield', class_type = 0, skill_points_required = 3, animation_path = 'skills/warrior/shield_bash.fbx', icon_path = 'skills/icons/warrior_shield.png'
                WHERE (code IS NULL OR code = '') AND name = 'Shield Bash';
            UPDATE skills SET code = 'warrior_whirl', class_type = 0, skill_points_required = 8, animation_path = 'skills/warrior/whirlwind.fbx', icon_path = 'skills/icons/warrior_whirl.png'
                WHERE (code IS NULL OR code = '') AND name = 'Whirlwind';
            UPDATE skills SET code = 'mage_fireball', class_type = 3, skill_points_required = 5, animation_path = 'skills/mage/fireball.fbx', icon_path = 'skills/icons/mage_fireball.png'
                WHERE (code IS NULL OR code = '') AND name = 'Fireball';
            UPDATE skills SET code = 'priest_heal', class_type = 2, skill_points_required = 2, animation_path = 'skills/priest/heal.fbx', icon_path = 'skills/icons/priest_heal.png'
                WHERE (code IS NULL OR code = '') AND name = 'Heal';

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

    // Geli�tirme ortam�nda test hesaplar� olu�turur.
    // �retimde �a��rma!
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

            // UPSERT: hesap yoksa ekle, varsa password_hash'i her zaman do�ru yaz
            await using var insertAcc = new NpgsqlCommand(
                @"INSERT INTO accounts (username, email, password_hash, is_admin, created_at)
                  VALUES (@u, @e, @p, @isAdmin, NOW())
                  ON CONFLICT (username) DO UPDATE
                      SET password_hash = EXCLUDED.password_hash,
                          is_admin = EXCLUDED.is_admin
                  RETURNING id", conn);
            insertAcc.Parameters.AddWithValue("u", username);
            insertAcc.Parameters.AddWithValue("e", email);
            insertAcc.Parameters.AddWithValue("p", hash);
            insertAcc.Parameters.AddWithValue("isAdmin", username == "admin");

            var accountId = await insertAcc.ExecuteScalarAsync();
            if (accountId == null) continue;

            var charName = username == "admin" ? "AdminChar" : "TestChar";
            var level    = username == "admin" ? (short)10 : (short)1;

            await using var insertChar = new NpgsqlCommand(
                @"INSERT INTO characters
                    (account_id, nickname, class_type, level, map_name, created_at)
                  SELECT @a, @n, @ct, @lv, 'OakHollow', NOW()
                  WHERE NOT EXISTS (
                      SELECT 1
                      FROM characters
                      WHERE account_id = @a
                        AND nickname = @n
                        AND server_id IS NULL
                        AND deleted_at IS NULL
                  )", conn);
            insertChar.Parameters.AddWithValue("a",  (int)accountId);
            insertChar.Parameters.AddWithValue("n",  charName);
            insertChar.Parameters.AddWithValue("ct", (short)0);
            insertChar.Parameters.AddWithValue("lv", level);
            await insertChar.ExecuteNonQueryAsync();

            await using var updateDevCharMap = new NpgsqlCommand(
                @"UPDATE characters
                  SET map_name = 'OakHollow'
                  WHERE account_id = @a
                    AND nickname = @n
                    AND server_id IS NULL
                    AND deleted_at IS NULL
                    AND (map_name IS NULL OR map_name = '' OR map_name = 'starter_zone')", conn);
            updateDevCharMap.Parameters.AddWithValue("a", (int)accountId);
            updateDevCharMap.Parameters.AddWithValue("n", charName);
            await updateDevCharMap.ExecuteNonQueryAsync();

            logger.LogInformation("[Seed] {Username} / {Password} hazir (karakter: {Char})",
                username, password, charName);
        }
    }

    /// <summary>
    /// Seeds static game data: servers, items, skills, passive skills.
    /// Uses INSERT � ON CONFLICT DO NOTHING � safe to run on every startup.
    /// </summary>
    public async Task SeedInitialDataAsync(ILogger logger)
    {
        await using var conn = CreateConnection();
        await conn.OpenAsync();
        await using var tx = await conn.BeginTransactionAsync();

        // Co-op session discovery: one 4-player island entry plus one gameplay channel.
        await using (var legacyCmd = new NpgsqlCommand(
            @"UPDATE servers
              SET status = 0,
                  max_players = @max,
                  current_players = LEAST(COALESCE(current_players, 0), @max)
              WHERE name IN ('Homec-2', 'Homec MMO')", conn, tx))
        {
            legacyCmd.Parameters.AddWithValue("max", _coopMaxPlayers);
            await legacyCmd.ExecuteNonQueryAsync();
        }

        await using (var renameLegacyServerCmd = new NpgsqlCommand(
            @"UPDATE servers
              SET name = 'Co-op Island'
              WHERE name = 'Homec-1'
                AND NOT EXISTS (SELECT 1 FROM servers WHERE name = 'Co-op Island')", conn, tx))
        {
            await renameLegacyServerCmd.ExecuteNonQueryAsync();
        }

        await using (var updateServerCmd = new NpgsqlCommand(
            @"UPDATE servers
              SET ip_address = @ip,
                  port = @port,
                  status = 1,
                  max_players = @max,
                  current_players = LEAST(COALESCE(current_players, 0), @max)
              WHERE name IN ('Co-op Island', 'Homec-1')", conn, tx))
        {
            updateServerCmd.Parameters.AddWithValue("ip", _gameServerHost);
            updateServerCmd.Parameters.AddWithValue("port", _gameServerPort);
            updateServerCmd.Parameters.AddWithValue("max", _coopMaxPlayers);
            await updateServerCmd.ExecuteNonQueryAsync();
        }

        await using (var insertServerCmd = new NpgsqlCommand(
            @"INSERT INTO servers (name, ip_address, port, status, max_players, current_players)
              SELECT 'Co-op Island', @ip, @port, 1, @max, 0
              WHERE NOT EXISTS (SELECT 1 FROM servers WHERE name IN ('Co-op Island', 'Homec-1'))", conn, tx))
        {
            insertServerCmd.Parameters.AddWithValue("ip", _gameServerHost);
            insertServerCmd.Parameters.AddWithValue("port", _gameServerPort);
            insertServerCmd.Parameters.AddWithValue("max", _coopMaxPlayers);
            await insertServerCmd.ExecuteNonQueryAsync();
        }

        await using (var serverCmd = new NpgsqlCommand(
            @"SELECT id
              FROM servers
              WHERE name IN ('Co-op Island', 'Homec-1')
              ORDER BY CASE WHEN name = 'Co-op Island' THEN 0 ELSE 1 END, id
              LIMIT 1", conn, tx))
        {
            var serverId = Convert.ToInt32(await serverCmd.ExecuteScalarAsync());

            await using (var updateChannelCmd = new NpgsqlCommand(
                @"UPDATE channels
                  SET name = 'Island Session',
                      max_players = @max,
                      current_players = LEAST(COALESCE(current_players, 0), @max),
                      status = 1,
                      ip_address = @ip,
                      port = @port
                  WHERE server_id = @serverId AND channel_no = 1", conn, tx))
            {
                updateChannelCmd.Parameters.AddWithValue("serverId", serverId);
                updateChannelCmd.Parameters.AddWithValue("max", _coopMaxPlayers);
                updateChannelCmd.Parameters.AddWithValue("ip", _gameServerHost);
                updateChannelCmd.Parameters.AddWithValue("port", _gameServerPort);
                await updateChannelCmd.ExecuteNonQueryAsync();
            }

            await using var insertChannelCmd = new NpgsqlCommand(
                @"INSERT INTO channels
                    (server_id, channel_no, name, max_players, current_players, status, ip_address, port)
                  SELECT @serverId, 1, 'Island Session', @max, 0, 1, @ip, @port
                  WHERE NOT EXISTS (
                      SELECT 1 FROM channels WHERE server_id = @serverId AND channel_no = 1
                  )", conn, tx);
            insertChannelCmd.Parameters.AddWithValue("serverId", serverId);
            insertChannelCmd.Parameters.AddWithValue("max", _coopMaxPlayers);
            insertChannelCmd.Parameters.AddWithValue("ip", _gameServerHost);
            insertChannelCmd.Parameters.AddWithValue("port", _gameServerPort);
            await insertChannelCmd.ExecuteNonQueryAsync();
        }

        // ?? Items ?????????????????????????????????????????????????????????
        // item_type: 0=weapon  1=armor  2=consumable
        // equip_slot: 0=main_hand,1=off_hand,2=head,3=chest,4=legs,5=hands,6=feet,7=ring,8=necklace
        var items = new[]
        {
            (Name: "Starter Sword",  Type: 0, Slot: 0, Damage: 15, Defense: 0,  ReqLevel: 1,  Visual: ""),
            (Name: "Starter Shield", Type: 1, Slot: 1, Damage: 0,  Defense: 10, ReqLevel: 1,  Visual: ""),
            (Name: "Starter Robe",   Type: 1, Slot: 3, Damage: 0,  Defense: 5,  ReqLevel: 1,  Visual: ""),
            (Name: "Iron Sword",     Type: 0, Slot: 0, Damage: 30, Defense: 0,  ReqLevel: 5,  Visual: ""),
            (Name: "Iron Shield",    Type: 1, Slot: 1, Damage: 0,  Defense: 20, ReqLevel: 5,  Visual: ""),
            (Name: "Steel Sword",    Type: 0, Slot: 0, Damage: 55, Defense: 0,  ReqLevel: 10, Visual: ""),
            (Name: "Steel Armor",    Type: 1, Slot: 3, Damage: 0,  Defense: 40, ReqLevel: 10, Visual: ""),
            (Name: "Health Potion",  Type: 2, Slot: 0, Damage: 0,  Defense: 0,  ReqLevel: 1,  Visual: ""),
            (Name: "Mana Potion",    Type: 2, Slot: 0, Damage: 0,  Defense: 0,  ReqLevel: 1,  Visual: ""),
        };

        foreach (var it in items)
        {
            await using var cmd = new NpgsqlCommand(
                @"INSERT INTO items (name, item_type, equip_slot, weapon_damage, defense, required_level, visual_model_path)
                  SELECT @n, @t, @slot, @d, @def, @rl, @visual
                  WHERE NOT EXISTS (
                      SELECT 1
                      FROM items
                      WHERE name = @n
                        AND item_type = @t
                        AND equip_slot = @slot
                        AND weapon_damage = @d
                        AND defense = @def
                        AND required_level = @rl
                        AND COALESCE(visual_model_path, '') = @visual
                  )", conn, tx);
            cmd.Parameters.AddWithValue("n",   it.Name);
            cmd.Parameters.AddWithValue("t",   (short)it.Type);
            cmd.Parameters.AddWithValue("slot", (short)it.Slot);
            cmd.Parameters.AddWithValue("d",   it.Damage);
            cmd.Parameters.AddWithValue("def", it.Defense);
            cmd.Parameters.AddWithValue("rl",  it.ReqLevel);
            cmd.Parameters.AddWithValue("visual", it.Visual);
            await cmd.ExecuteNonQueryAsync();
        }

        // ?? Active Skills ?????????????????????????????????????????????????
        var skills = new[]
        {
            (Code: "warrior_slash",  ClassType: (short)0, SkillTreeType: (short)0, Name: "Slash",        BaseDmg: 20,  DmgPct: 1.2f, Cooldown: 2.0f, CastRange: 2.5f,  ReqLevel: 1,  Points: 5, Anim: "skills/warrior/slash.fbx",        Icon: "skills/warrior/icons/slash.png", EffectType: (short)0, EffectChance: 0.0f,  EffectBase: 0,  EffectPct: 0.0f,  EffectDuration: 0.0f, EffectTick: 1.0f),
            (Code: "warrior_power",  ClassType: (short)0, SkillTreeType: (short)3, Name: "Power Strike", BaseDmg: 40,  DmgPct: 1.5f, Cooldown: 3.0f, CastRange: 2.5f,  ReqLevel: 5,  Points: 3, Anim: "skills/warrior/power_strike.fbx", Icon: "skills/icons/warrior_power.png", EffectType: (short)1, EffectChance: 0.35f, EffectBase: 8,  EffectPct: 0.06f, EffectDuration: 5.0f, EffectTick: 1.0f),
            (Code: "warrior_shield", ClassType: (short)0, SkillTreeType: (short)4, Name: "Shield Bash",  BaseDmg: 25,  DmgPct: 1.2f, Cooldown: 4.0f, CastRange: 2.0f,  ReqLevel: 5,  Points: 3, Anim: "skills/warrior/shield_bash.fbx",  Icon: "skills/icons/warrior_shield.png", EffectType: (short)0, EffectChance: 0.0f,  EffectBase: 0,  EffectPct: 0.0f,  EffectDuration: 0.0f, EffectTick: 1.0f),
            (Code: "warrior_whirl",  ClassType: (short)0, SkillTreeType: (short)2, Name: "Whirlwind",    BaseDmg: 80,  DmgPct: 2.5f, Cooldown: 8.0f, CastRange: 3.0f,  ReqLevel: 15, Points: 8, Anim: "skills/warrior/whirlwind.fbx",    Icon: "skills/icons/warrior_whirl.png", EffectType: (short)1, EffectChance: 0.25f, EffectBase: 6,  EffectPct: 0.04f, EffectDuration: 4.0f, EffectTick: 1.0f),
            (Code: "hunter_arrow",   ClassType: (short)1, SkillTreeType: (short)3, Name: "Arrow Shot",   BaseDmg: 18,  DmgPct: 1.1f, Cooldown: 1.5f, CastRange: 14.0f, ReqLevel: 1,  Points: 0, Anim: "skills/hunter/arrow_shot.fbx",    Icon: "skills/icons/hunter_arrow.png", EffectType: (short)0, EffectChance: 0.0f,  EffectBase: 0,  EffectPct: 0.0f,  EffectDuration: 0.0f, EffectTick: 1.0f),
            (Code: "hunter_multi",   ClassType: (short)1, SkillTreeType: (short)3, Name: "Multi Shot",   BaseDmg: 35,  DmgPct: 1.4f, Cooldown: 6.0f, CastRange: 12.0f, ReqLevel: 5,  Points: 3, Anim: "skills/hunter/multi_shot.fbx",    Icon: "skills/icons/hunter_multi.png", EffectType: (short)2, EffectChance: 0.45f, EffectBase: 10, EffectPct: 0.05f, EffectDuration: 6.0f, EffectTick: 1.0f),
            (Code: "mage_fireball",  ClassType: (short)3, SkillTreeType: (short)3, Name: "Fireball",     BaseDmg: 60,  DmgPct: 2.0f, Cooldown: 5.0f, CastRange: 12.0f, ReqLevel: 8,  Points: 5, Anim: "skills/mage/fireball.fbx",       Icon: "skills/icons/mage_fireball.png", EffectType: (short)3, EffectChance: 0.40f, EffectBase: 12, EffectPct: 0.08f, EffectDuration: 4.0f, EffectTick: 1.0f),
            (Code: "mage_ice_storm", ClassType: (short)3, SkillTreeType: (short)3, Name: "Ice Storm",    BaseDmg: 50,  DmgPct: 1.8f, Cooldown: 8.0f, CastRange: 10.0f, ReqLevel: 5,  Points: 3, Anim: "skills/mage/ice_storm.fbx",      Icon: "skills/icons/mage_ice_storm.png", EffectType: (short)0, EffectChance: 0.0f,  EffectBase: 0,  EffectPct: 0.0f,  EffectDuration: 0.0f, EffectTick: 1.0f),
            (Code: "priest_heal",    ClassType: (short)2, SkillTreeType: (short)4, Name: "Heal",         BaseDmg: -50, DmgPct: 0.0f, Cooldown: 6.0f, CastRange: 10.0f, ReqLevel: 3,  Points: 2, Anim: "skills/priest/heal.fbx",         Icon: "skills/icons/priest_heal.png", EffectType: (short)0, EffectChance: 0.0f,  EffectBase: 0,  EffectPct: 0.0f,  EffectDuration: 0.0f, EffectTick: 1.0f),
            (Code: "priest_holy",    ClassType: (short)2, SkillTreeType: (short)3, Name: "Holy Light",   BaseDmg: 15,  DmgPct: 0.8f, Cooldown: 2.0f, CastRange: 10.0f, ReqLevel: 1,  Points: 0, Anim: "skills/priest/holy_light.fbx",   Icon: "skills/icons/priest_holy.png", EffectType: (short)0, EffectChance: 0.0f,  EffectBase: 0,  EffectPct: 0.0f,  EffectDuration: 0.0f, EffectTick: 1.0f),
        };

        foreach (var sk in skills)
        {
            await using var cmd = new NpgsqlCommand(
                @"INSERT INTO skills
                    (code, class_type, skill_tree_type, name, base_damage, damage_percent, cooldown, cast_range, required_level,
                     skill_points_required, animation_path, icon_path, effect_type, effect_chance,
                     effect_base_damage, effect_damage_percent, effect_duration, effect_tick_interval, enabled, updated_at)
                  SELECT @code, @ct, @tree, @n, @bd, @dp, @cd, @range, @rl, @points, @anim, @icon, @effectType, @effectChance,
                         @effectBase, @effectPct, @effectDuration, @effectTick, TRUE, NOW()
                  WHERE NOT EXISTS (SELECT 1 FROM skills WHERE code = @code)", conn, tx);
            cmd.Parameters.AddWithValue("code", sk.Code);
            cmd.Parameters.AddWithValue("ct", sk.ClassType);
            cmd.Parameters.AddWithValue("tree", sk.SkillTreeType);
            cmd.Parameters.AddWithValue("n",  sk.Name);
            cmd.Parameters.AddWithValue("bd", sk.BaseDmg);
            cmd.Parameters.AddWithValue("dp", (double)sk.DmgPct);
            cmd.Parameters.AddWithValue("cd", (double)sk.Cooldown);
            cmd.Parameters.AddWithValue("range", (double)sk.CastRange);
            cmd.Parameters.AddWithValue("rl", sk.ReqLevel);
            cmd.Parameters.AddWithValue("points", sk.Points);
            cmd.Parameters.AddWithValue("anim", sk.Anim);
            cmd.Parameters.AddWithValue("icon", sk.Icon);
            cmd.Parameters.AddWithValue("effectType", sk.EffectType);
            cmd.Parameters.AddWithValue("effectChance", (double)sk.EffectChance);
            cmd.Parameters.AddWithValue("effectBase", sk.EffectBase);
            cmd.Parameters.AddWithValue("effectPct", (double)sk.EffectPct);
            cmd.Parameters.AddWithValue("effectDuration", (double)sk.EffectDuration);
            cmd.Parameters.AddWithValue("effectTick", (double)sk.EffectTick);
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
                  SELECT @n, @atk, @def, @eva
                  WHERE NOT EXISTS (
                      SELECT 1
                      FROM passive_skills
                      WHERE name = @n
                  )", conn, tx);
            cmd.Parameters.AddWithValue("n",   ps.Name);
            cmd.Parameters.AddWithValue("atk", (double)ps.AtkPct);
            cmd.Parameters.AddWithValue("def", (double)ps.DefPct);
            cmd.Parameters.AddWithValue("eva", (double)ps.EvaPct);
            await cmd.ExecuteNonQueryAsync();
        }

        await tx.CommitAsync();
        logger.LogInformation(
            "[Seed] Initial data ready: {Servers} servers, {Items} items, {Skills} skills, {Passives} passives.",
            1, items.Length, skills.Length, passives.Length);
    }
}


