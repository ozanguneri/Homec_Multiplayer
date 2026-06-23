CREATE TABLE IF NOT EXISTS "ItemTemplates" (
    "Id" BIGSERIAL PRIMARY KEY,
    "Code" VARCHAR(100) NOT NULL UNIQUE,
    "Name" VARCHAR(150) NOT NULL,
    "Description" TEXT NULL,
    "ItemType" VARCHAR(50) NOT NULL,
    "Rarity" VARCHAR(50) NOT NULL DEFAULT 'Common',
    "MaxStack" INTEGER NOT NULL DEFAULT 1 CHECK ("MaxStack" > 0),
    "IsStackable" BOOLEAN NOT NULL DEFAULT FALSE,
    "RequiredLevel" INTEGER NOT NULL DEFAULT 1 CHECK ("RequiredLevel" >= 1),
    "ClassRestriction" VARCHAR(50) NULL,
    "IconPath" VARCHAR(250) NULL,
    "BaseStatsJson" JSONB NOT NULL DEFAULT '{}'::jsonb,
    "MetadataJson" JSONB NOT NULL DEFAULT '{}'::jsonb,
    "CreatedAt" TIMESTAMP NOT NULL DEFAULT NOW(),
    "UpdatedAt" TIMESTAMP NULL
);

CREATE INDEX IF NOT EXISTS "IX_ItemTemplates_ItemType"
    ON "ItemTemplates" ("ItemType");

CREATE INDEX IF NOT EXISTS "IX_ItemTemplates_Rarity"
    ON "ItemTemplates" ("Rarity");
