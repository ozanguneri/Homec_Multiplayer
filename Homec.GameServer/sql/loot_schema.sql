-- Homec Online - Server-authoritative loot boxes and anti-farm modifiers
-- PostgreSQL
-- Run after schema.sql and mmo_schema.sql. Safe to run multiple times.

ALTER TABLE character_items
    ADD COLUMN IF NOT EXISTS quantity INTEGER NOT NULL DEFAULT 1;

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

CREATE INDEX IF NOT EXISTS idx_loot_drop_audit_created
    ON loot_drop_audit(created_at);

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
