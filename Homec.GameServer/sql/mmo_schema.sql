-- Homec Online - MMO Backend Schema Extension
-- PostgreSQL
-- Run AFTER schema.sql

-- ============================================
-- Character Stats (detailed stat allocation)
-- ============================================
CREATE TABLE IF NOT EXISTS char_stats (
    character_id    INTEGER PRIMARY KEY REFERENCES characters(id) ON DELETE CASCADE,
    stat_points     INTEGER DEFAULT 0,
    skill_points    INTEGER DEFAULT 0,
    hp_points       INTEGER DEFAULT 0,
    mp_points       INTEGER DEFAULT 0,
    str             INTEGER DEFAULT 0,
    dex             INTEGER DEFAULT 0,
    int_stat        INTEGER DEFAULT 0,
    base_hp         INTEGER NOT NULL DEFAULT 148,
    base_mp         INTEGER NOT NULL DEFAULT 124
);

-- ============================================
-- Character Combat Cache (precomputed stats)
-- ============================================
CREATE TABLE IF NOT EXISTS char_combat_cache (
    character_id    INTEGER PRIMARY KEY REFERENCES characters(id) ON DELETE CASCADE,
    total_hp        INTEGER DEFAULT 0,
    total_mp        INTEGER DEFAULT 0,
    total_attack    INTEGER DEFAULT 0,
    total_defense   INTEGER DEFAULT 0,
    updated_at      TIMESTAMP DEFAULT NOW()
);

-- ============================================
-- Class Type column on characters
-- ============================================
DO $$
BEGIN
    IF NOT EXISTS (
        SELECT 1 FROM information_schema.columns
        WHERE table_name = 'characters' AND column_name = 'class_type'
    ) THEN
        ALTER TABLE characters ADD COLUMN class_type SMALLINT NOT NULL DEFAULT 0;
    END IF;
END $$;

-- ============================================
-- Items (master item definitions)
-- ============================================
CREATE TABLE IF NOT EXISTS items (
    id              BIGSERIAL PRIMARY KEY,
    name            VARCHAR(100) NOT NULL,
    item_type       SMALLINT NOT NULL DEFAULT 0,  -- 0=weapon, 1=armor, 2=accessory, 3=consumable
    equip_slot      SMALLINT NOT NULL DEFAULT 0,  -- 0=main_hand, 1=off_hand, 2=head, 3=chest, 4=legs, 5=hands, 6=feet, 7=ring, 8=necklace
    weapon_damage   INTEGER DEFAULT 0,
    defense         INTEGER DEFAULT 0,
    required_level  INTEGER DEFAULT 1,
    visual_model_path VARCHAR(255) DEFAULT '',
    created_at      TIMESTAMP DEFAULT NOW()
);

-- ============================================
-- Character Items (inventory + equipped)
-- ============================================
CREATE TABLE IF NOT EXISTS character_items (
    id              BIGSERIAL PRIMARY KEY,
    character_id    INTEGER NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
    item_id         BIGINT NOT NULL REFERENCES items(id),
    is_equipped     BOOLEAN DEFAULT FALSE,
    slot_type       SMALLINT DEFAULT 0,  -- 0=main_hand, 1=off_hand, 2=head, 3=chest, 4=legs, 5=hands, 6=feet, 7=ring, 8=necklace
    created_at      TIMESTAMP DEFAULT NOW()
);

CREATE INDEX IF NOT EXISTS idx_character_items_char ON character_items(character_id);
CREATE INDEX IF NOT EXISTS idx_character_items_equipped ON character_items(character_id, is_equipped);

-- ============================================
-- Passive Skills (definitions)
-- ============================================
CREATE TABLE IF NOT EXISTS passive_skills (
    id              BIGSERIAL PRIMARY KEY,
    name            VARCHAR(100) NOT NULL,
    attack_percent  REAL DEFAULT 0,
    defense_percent REAL DEFAULT 0,
    evasion_percent REAL DEFAULT 0
);

-- ============================================
-- Character Passives (assigned passives)
-- ============================================
CREATE TABLE IF NOT EXISTS character_passives (
    id              BIGSERIAL PRIMARY KEY,
    character_id    INTEGER NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
    passive_skill_id BIGINT NOT NULL REFERENCES passive_skills(id),
    UNIQUE(character_id, passive_skill_id)
);

CREATE INDEX IF NOT EXISTS idx_character_passives_char ON character_passives(character_id);

-- ============================================
-- Skills (active skill definitions)
-- ============================================
CREATE TABLE IF NOT EXISTS skills (
    id              BIGSERIAL PRIMARY KEY,
    code            VARCHAR(100),
    name            VARCHAR(100) NOT NULL,
    class_type      SMALLINT DEFAULT 0,
    skill_tree_type SMALLINT DEFAULT 0,
    base_damage     INTEGER DEFAULT 0,
    damage_percent  REAL DEFAULT 0,
    cooldown        REAL DEFAULT 0,
    cast_range      REAL DEFAULT 1.5,
    required_level  INTEGER DEFAULT 1,
    skill_points_required INTEGER DEFAULT 0,
    animation_path  VARCHAR(255) DEFAULT '',
    icon_path       VARCHAR(255) DEFAULT '',
    effect_type     SMALLINT DEFAULT 0,
    effect_chance   REAL DEFAULT 0,
    effect_base_damage INTEGER DEFAULT 0,
    effect_damage_percent REAL DEFAULT 0,
    effect_duration REAL DEFAULT 0,
    effect_tick_interval REAL DEFAULT 1,
    enabled         BOOLEAN DEFAULT TRUE,
    updated_at      TIMESTAMP DEFAULT NOW()
);

-- ============================================
-- Character Skills (learned skills)
-- ============================================
CREATE TABLE IF NOT EXISTS character_skills (
    id              BIGSERIAL PRIMARY KEY,
    character_id    INTEGER NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
    skill_id        BIGINT NOT NULL REFERENCES skills(id),
    allocated_points INTEGER DEFAULT 0,
    UNIQUE(character_id, skill_id)
);

CREATE INDEX IF NOT EXISTS idx_character_skills_char ON character_skills(character_id);

CREATE TABLE IF NOT EXISTS character_skill_tree_points (
    character_id     INTEGER NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
    skill_tree_type  INTEGER NOT NULL,
    allocated_points INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY(character_id, skill_tree_type)
);

CREATE TABLE IF NOT EXISTS character_skill_slots (
    character_id    INTEGER NOT NULL REFERENCES characters(id) ON DELETE CASCADE,
    page_index      INTEGER NOT NULL DEFAULT 0,
    slot_index      INTEGER NOT NULL DEFAULT 0,
    skill_id        BIGINT NOT NULL REFERENCES skills(id),
    updated_at      TIMESTAMP DEFAULT NOW(),
    PRIMARY KEY(character_id, page_index, slot_index)
);

-- ============================================
-- Seed: Starter Items
-- ============================================
INSERT INTO items (name, item_type, equip_slot, weapon_damage, defense, required_level, visual_model_path)
SELECT * FROM (VALUES
    ('Rusty Sword',      0, 0, 10, 0,  1, ''),
    ('Wooden Bow',       0, 0, 8,  0,  1, ''),
    ('Apprentice Staff', 0, 0, 6,  0,  1, ''),
    ('Holy Mace',        0, 0, 7,  0,  1, ''),
    ('Leather Armor',    1, 3, 0,  5,  1, ''),
    ('Iron Shield',      1, 1, 0,  8,  1, '')
) AS v(name, item_type, equip_slot, weapon_damage, defense, required_level, visual_model_path)
WHERE NOT EXISTS (SELECT 1 FROM items WHERE name = 'Rusty Sword');

-- ============================================
-- Seed: Starter Passive Skills
-- ============================================
INSERT INTO passive_skills (name, attack_percent, defense_percent, evasion_percent)
SELECT * FROM (VALUES
    ('Warrior''s Resolve',  0.05, 0.10, 0.00),
    ('Hunter''s Precision', 0.10, 0.00, 0.05),
    ('Mage''s Focus',       0.15, 0.00, 0.00),
    ('Priest''s Blessing',  0.00, 0.05, 0.03)
) AS v(name, attack_percent, defense_percent, evasion_percent)
WHERE NOT EXISTS (SELECT 1 FROM passive_skills WHERE name = 'Warrior''s Resolve');

-- ============================================
-- Seed: Starter Active Skills
-- ============================================
INSERT INTO skills
    (code, class_type, skill_tree_type, name, base_damage, damage_percent, cooldown, cast_range, required_level,
     skill_points_required, animation_path, icon_path, effect_type, effect_chance,
     effect_base_damage, effect_damage_percent, effect_duration, effect_tick_interval,
     enabled, updated_at)
SELECT * FROM (VALUES
    ('warrior_slash',    0, 0, 'Slash',        20, 1.2, 2.0,  2.5,  1, 5, 'skills/warrior/slash.fbx',      'skills/warrior/icons/slash.png', 0, 0.00,  0, 0.00, 0.0, 1.0, TRUE, NOW()),
    ('warrior_power',    0, 3, 'Power Strike', 40, 1.5, 5.0,  2.5,  5, 3, 'skills/warrior/power_strike.fbx','skills/icons/warrior_power.png', 1, 0.35,  8, 0.06, 5.0, 1.0, TRUE, NOW()),
    ('hunter_arrow',     1, 3, 'Arrow Shot',   18, 1.1, 1.5, 14.0,  1, 0, 'skills/hunter/arrow_shot.fbx',   'skills/icons/hunter_arrow.png',  0, 0.00,  0, 0.00, 0.0, 1.0, TRUE, NOW()),
    ('hunter_multi',     1, 3, 'Multi Shot',   35, 1.4, 6.0, 12.0,  5, 3, 'skills/hunter/multi_shot.fbx',   'skills/icons/hunter_multi.png',  2, 0.45, 10, 0.05, 6.0, 1.0, TRUE, NOW()),
    ('mage_fireball',    3, 3, 'Fireball',     25, 1.3, 3.0, 12.0,  1, 0, 'skills/mage/fireball.fbx',       'skills/icons/mage_fireball.png', 3, 0.40, 12, 0.08, 4.0, 1.0, TRUE, NOW()),
    ('mage_ice_storm',   3, 3, 'Ice Storm',    50, 1.8, 8.0, 10.0,  5, 3, 'skills/mage/ice_storm.fbx',      'skills/icons/mage_ice_storm.png',0, 0.00,  0, 0.00, 0.0, 1.0, TRUE, NOW()),
    ('priest_heal',      2, 4, 'Heal',         30, 1.0, 4.0, 10.0,  1, 0, 'skills/priest/heal.fbx',         'skills/icons/priest_heal.png',   0, 0.00,  0, 0.00, 0.0, 1.0, TRUE, NOW()),
    ('priest_holy',      2, 3, 'Holy Light',   15, 0.8, 2.0, 10.0,  1, 0, 'skills/priest/holy_light.fbx',   'skills/icons/priest_holy.png',   0, 0.00,  0, 0.00, 0.0, 1.0, TRUE, NOW())
) AS v(code, class_type, skill_tree_type, name, base_damage, damage_percent, cooldown, cast_range,
       required_level, skill_points_required, animation_path, icon_path, effect_type, effect_chance,
       effect_base_damage, effect_damage_percent, effect_duration, effect_tick_interval,
       enabled, updated_at)
WHERE NOT EXISTS (SELECT 1 FROM skills s WHERE s.code = v.code);
