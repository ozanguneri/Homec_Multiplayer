INSERT INTO "ItemTemplates"
    ("Code", "Name", "Description", "ItemType", "Rarity", "MaxStack", "IsStackable", "RequiredLevel", "IconPath", "BaseStatsJson", "MetadataJson")
VALUES
    ('training_sword', 'Training Sword', 'Starter one-handed sword.', 'Weapon', 'Common', 1, FALSE, 1, 'items/training_sword.png', '{"Attack": 5}'::jsonb, '{}'::jsonb),
    ('small_health_potion', 'Small Health Potion', 'Restores a small amount of health.', 'Consumable', 'Common', 20, TRUE, 1, 'items/small_health_potion.png', '{"Heal": 50}'::jsonb, '{}'::jsonb),
    ('copper_ore', 'Copper Ore', 'Basic crafting material.', 'Material', 'Common', 100, TRUE, 1, 'items/copper_ore.png', '{}'::jsonb, '{"CraftingTier": 1}'::jsonb)
ON CONFLICT ("Code") DO NOTHING;
