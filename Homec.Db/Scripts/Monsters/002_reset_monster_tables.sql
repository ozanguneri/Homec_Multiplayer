-- Homec Online - reset only monster editor data.
-- Keeps loot_tables, loot_table_entries, items, and other non-monster data.

TRUNCATE TABLE monster_spawns, monster_loot_tables, monster_types
    RESTART IDENTITY CASCADE;
