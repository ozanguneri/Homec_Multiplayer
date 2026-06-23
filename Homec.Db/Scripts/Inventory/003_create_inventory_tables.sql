CREATE TABLE IF NOT EXISTS "CharacterInventoryItems" (
    "Id" BIGSERIAL PRIMARY KEY,
    "CharacterId" BIGINT NOT NULL,
    "ItemInstanceId" BIGINT NOT NULL UNIQUE REFERENCES "ItemInstances" ("Id") ON DELETE CASCADE,
    "BagIndex" INTEGER NOT NULL DEFAULT 0 CHECK ("BagIndex" >= 0),
    "SlotIndex" INTEGER NOT NULL CHECK ("SlotIndex" >= 0),
    "CreatedAt" TIMESTAMP NOT NULL DEFAULT NOW(),
    UNIQUE ("CharacterId", "BagIndex", "SlotIndex")
);

CREATE INDEX IF NOT EXISTS "IX_CharacterInventoryItems_CharacterId"
    ON "CharacterInventoryItems" ("CharacterId");

CREATE TABLE IF NOT EXISTS "CharacterEquipmentItems" (
    "Id" BIGSERIAL PRIMARY KEY,
    "CharacterId" BIGINT NOT NULL,
    "ItemInstanceId" BIGINT NOT NULL UNIQUE REFERENCES "ItemInstances" ("Id") ON DELETE CASCADE,
    "EquipmentSlot" VARCHAR(50) NOT NULL,
    "CreatedAt" TIMESTAMP NOT NULL DEFAULT NOW(),
    UNIQUE ("CharacterId", "EquipmentSlot")
);

CREATE INDEX IF NOT EXISTS "IX_CharacterEquipmentItems_CharacterId"
    ON "CharacterEquipmentItems" ("CharacterId");
