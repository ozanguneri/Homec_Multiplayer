CREATE TABLE IF NOT EXISTS "ItemInstances" (
    "Id" BIGSERIAL PRIMARY KEY,
    "ItemTemplateId" BIGINT NOT NULL REFERENCES "ItemTemplates" ("Id"),
    "OwnerType" VARCHAR(50) NULL,
    "OwnerId" BIGINT NULL,
    "StackCount" INTEGER NOT NULL DEFAULT 1 CHECK ("StackCount" > 0),
    "Durability" INTEGER NULL CHECK ("Durability" IS NULL OR "Durability" >= 0),
    "IsBound" BOOLEAN NOT NULL DEFAULT FALSE,
    "MetadataJson" JSONB NOT NULL DEFAULT '{}'::jsonb,
    "CreatedAt" TIMESTAMP NOT NULL DEFAULT NOW(),
    "UpdatedAt" TIMESTAMP NULL
);

CREATE INDEX IF NOT EXISTS "IX_ItemInstances_ItemTemplateId"
    ON "ItemInstances" ("ItemTemplateId");

CREATE INDEX IF NOT EXISTS "IX_ItemInstances_Owner"
    ON "ItemInstances" ("OwnerType", "OwnerId");

CREATE TABLE IF NOT EXISTS "ItemInstanceBonuses" (
    "Id" BIGSERIAL PRIMARY KEY,
    "ItemInstanceId" BIGINT NOT NULL REFERENCES "ItemInstances" ("Id") ON DELETE CASCADE,
    "BonusType" VARCHAR(50) NOT NULL,
    "StatKey" VARCHAR(80) NOT NULL,
    "StatValue" NUMERIC(18, 4) NOT NULL,
    "MetadataJson" JSONB NOT NULL DEFAULT '{}'::jsonb,
    "CreatedAt" TIMESTAMP NOT NULL DEFAULT NOW()
);

CREATE INDEX IF NOT EXISTS "IX_ItemInstanceBonuses_ItemInstanceId"
    ON "ItemInstanceBonuses" ("ItemInstanceId");
