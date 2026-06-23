CREATE TABLE IF NOT EXISTS "AccountBankItems" (
    "Id" BIGSERIAL PRIMARY KEY,
    "AccountId" BIGINT NOT NULL,
    "ItemInstanceId" BIGINT NOT NULL UNIQUE REFERENCES "ItemInstances" ("Id") ON DELETE CASCADE,
    "BankTabIndex" INTEGER NOT NULL DEFAULT 0 CHECK ("BankTabIndex" >= 0),
    "SlotIndex" INTEGER NOT NULL CHECK ("SlotIndex" >= 0),
    "CreatedAt" TIMESTAMP NOT NULL DEFAULT NOW(),
    UNIQUE ("AccountId", "BankTabIndex", "SlotIndex")
);

CREATE INDEX IF NOT EXISTS "IX_AccountBankItems_AccountId"
    ON "AccountBankItems" ("AccountId");
