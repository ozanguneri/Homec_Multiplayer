-- Homec Online - Co-op survival world object persistence foundation
-- PostgreSQL. Safe to run multiple times.
-- Standalone schema for future load/save; no migration runner integration here.

CREATE TABLE IF NOT EXISTS survival_object_templates (
    id                  BIGSERIAL PRIMARY KEY,
    template_key        VARCHAR(120) NOT NULL UNIQUE,
    display_name        VARCHAR(160) NOT NULL,
    object_type         VARCHAR(32) NOT NULL,
    default_state       VARCHAR(32) NOT NULL DEFAULT 'active',
    resource_key        VARCHAR(160) NOT NULL DEFAULT '',
    max_health          INTEGER NOT NULL DEFAULT 1,
    harvest_metadata    JSONB NOT NULL DEFAULT '{}'::jsonb,
    build_metadata      JSONB NOT NULL DEFAULT '{}'::jsonb,
    container_metadata  JSONB NOT NULL DEFAULT '{}'::jsonb,
    metadata            JSONB NOT NULL DEFAULT '{}'::jsonb,
    enabled             BOOLEAN NOT NULL DEFAULT TRUE,
    created_at          TIMESTAMP NOT NULL DEFAULT NOW(),
    updated_at          TIMESTAMP NOT NULL DEFAULT NOW(),
    CHECK (object_type IN ('resource', 'placed_building', 'container')),
    CHECK (default_state IN ('active', 'depleted', 'destroyed', 'removed')),
    CHECK (max_health > 0)
);

CREATE INDEX IF NOT EXISTS idx_survival_object_templates_type
    ON survival_object_templates(object_type)
    WHERE enabled = TRUE;

CREATE INDEX IF NOT EXISTS idx_survival_object_templates_enabled
    ON survival_object_templates(template_key)
    WHERE enabled = TRUE;

CREATE TABLE IF NOT EXISTS survival_world_objects (
    id                  BIGSERIAL PRIMARY KEY,
    template_id         BIGINT NOT NULL REFERENCES survival_object_templates(id),
    world_id            VARCHAR(120) NOT NULL,
    map_name            VARCHAR(120) NOT NULL,
    object_type         VARCHAR(32) NOT NULL,
    state               VARCHAR(32) NOT NULL DEFAULT 'active',
    pos_x               DOUBLE PRECISION NOT NULL,
    pos_y               DOUBLE PRECISION NOT NULL,
    pos_z               DOUBLE PRECISION NOT NULL,
    rotation_x          REAL NOT NULL DEFAULT 0.0,
    rotation_y          REAL NOT NULL DEFAULT 0.0,
    rotation_z          REAL NOT NULL DEFAULT 0.0,
    current_health      INTEGER NOT NULL DEFAULT 1,
    max_health          INTEGER NOT NULL DEFAULT 1,
    owner_player_id     BIGINT,
    metadata            JSONB NOT NULL DEFAULT '{}'::jsonb,
    created_at          TIMESTAMP NOT NULL DEFAULT NOW(),
    updated_at          TIMESTAMP NOT NULL DEFAULT NOW(),
    CHECK (object_type IN ('resource', 'placed_building', 'container')),
    CHECK (state IN ('active', 'depleted', 'destroyed', 'removed')),
    CHECK (max_health > 0),
    CHECK (current_health >= 0 AND current_health <= max_health)
);

CREATE INDEX IF NOT EXISTS idx_survival_world_objects_world_map
    ON survival_world_objects(world_id, map_name);

CREATE INDEX IF NOT EXISTS idx_survival_world_objects_active
    ON survival_world_objects(world_id, map_name, state)
    WHERE state = 'active';

CREATE INDEX IF NOT EXISTS idx_survival_world_objects_template
    ON survival_world_objects(template_id);

CREATE INDEX IF NOT EXISTS idx_survival_world_objects_owner
    ON survival_world_objects(owner_player_id)
    WHERE owner_player_id IS NOT NULL;

INSERT INTO survival_object_templates
    (template_key, display_name, object_type, default_state, resource_key, max_health,
     harvest_metadata, build_metadata, container_metadata, metadata)
VALUES
    (
        'island_tree_basic',
        'Island Tree',
        'resource',
        'active',
        'env/tree_basic',
        60,
        '{"tool_tags":["axe"],"yields":[{"item":"wood","min":2,"max":5}],"depleted_state":"depleted","respawn_seconds":900}'::jsonb,
        '{}'::jsonb,
        '{}'::jsonb,
        '{"category":"tree"}'::jsonb
    ),
    (
        'island_rock_basic',
        'Island Rock',
        'resource',
        'active',
        'env/rock_basic',
        80,
        '{"tool_tags":["pickaxe"],"yields":[{"item":"stone","min":2,"max":5}],"depleted_state":"depleted","respawn_seconds":1200}'::jsonb,
        '{}'::jsonb,
        '{}'::jsonb,
        '{"category":"rock"}'::jsonb
    ),
    (
        'island_bush_basic',
        'Island Bush',
        'resource',
        'active',
        'env/bush_basic',
        20,
        '{"tool_tags":["hand","knife"],"yields":[{"item":"fiber","min":1,"max":3},{"item":"berries","min":0,"max":2}],"depleted_state":"depleted","respawn_seconds":600}'::jsonb,
        '{}'::jsonb,
        '{}'::jsonb,
        '{"category":"plant"}'::jsonb
    ),
    (
        'basic_shelter_foundation',
        'Basic Shelter Foundation',
        'placed_building',
        'active',
        'build/foundation_basic',
        250,
        '{}'::jsonb,
        '{"build_cost":[{"item":"wood","quantity":10},{"item":"stone","quantity":4}],"snap_tags":["foundation"],"blocks_movement":true}'::jsonb,
        '{}'::jsonb,
        '{"category":"shelter"}'::jsonb
    ),
    (
        'storage_chest_basic',
        'Storage Chest',
        'container',
        'active',
        'build/storage_chest_basic',
        120,
        '{}'::jsonb,
        '{"build_cost":[{"item":"wood","quantity":8}],"placeable_on":["foundation","terrain"]}'::jsonb,
        '{"slot_count":16}'::jsonb,
        '{"category":"storage"}'::jsonb
    )
ON CONFLICT (template_key) DO UPDATE SET
    display_name = EXCLUDED.display_name,
    object_type = EXCLUDED.object_type,
    default_state = EXCLUDED.default_state,
    resource_key = EXCLUDED.resource_key,
    max_health = EXCLUDED.max_health,
    harvest_metadata = EXCLUDED.harvest_metadata,
    build_metadata = EXCLUDED.build_metadata,
    container_metadata = EXCLUDED.container_metadata,
    metadata = EXCLUDED.metadata,
    enabled = TRUE,
    updated_at = NOW();
