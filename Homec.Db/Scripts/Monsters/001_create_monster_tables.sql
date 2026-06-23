-- Homec Online - DB-backed monster editor schema
-- PostgreSQL. Safe to run multiple times.
-- Run after the base game schema so the public.items table exists.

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
