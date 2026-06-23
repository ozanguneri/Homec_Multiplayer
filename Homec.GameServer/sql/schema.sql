-- Homec Online - Game Database Schema
-- PostgreSQL

-- ============================================
-- Accounts (managed by API server)
-- ============================================
CREATE TABLE IF NOT EXISTS accounts (
    id          SERIAL PRIMARY KEY,
    username    VARCHAR(32)  UNIQUE NOT NULL,
    email       VARCHAR(128) UNIQUE NOT NULL,
    password_hash VARCHAR(256) NOT NULL,
    is_banned   BOOLEAN DEFAULT FALSE,
    created_at  TIMESTAMP DEFAULT NOW(),
    last_login  TIMESTAMP
);

CREATE INDEX idx_accounts_username ON accounts(username);
CREATE INDEX idx_accounts_email ON accounts(email);

-- ============================================
-- Characters
-- ============================================
CREATE TABLE IF NOT EXISTS characters (
    id          SERIAL PRIMARY KEY,
    account_id  INTEGER NOT NULL REFERENCES accounts(id),
    server_id   INTEGER,          -- FK: servers(id)
    nickname    VARCHAR(32) UNIQUE NOT NULL,
    level       SMALLINT DEFAULT 1,
    experience  INTEGER DEFAULT 0,
    hp          INTEGER DEFAULT 100,
    max_hp      INTEGER DEFAULT 100,
    mp          INTEGER DEFAULT 50,
    max_mp      INTEGER DEFAULT 50,
    attack      INTEGER DEFAULT 10,
    defense     INTEGER DEFAULT 5,
    move_speed  REAL DEFAULT 5.0,
    pos_x       REAL DEFAULT 0.0,
    pos_y       REAL DEFAULT 0.0,
    pos_z       REAL DEFAULT 0.0,
    map_name    VARCHAR(64) DEFAULT 'starter_zone',
    created_at  TIMESTAMP DEFAULT NOW(),
    last_online_at TIMESTAMP,
    deleted_at  TIMESTAMP
);

CREATE INDEX idx_characters_account ON characters(account_id);
CREATE INDEX idx_characters_nickname ON characters(nickname);
CREATE INDEX idx_characters_server ON characters(server_id);

-- ============================================
-- Inventory
-- ============================================
CREATE TABLE IF NOT EXISTS inventory (
    id              SERIAL PRIMARY KEY,
    character_id    INTEGER NOT NULL REFERENCES characters(id),
    slot_index      INTEGER NOT NULL,
    item_id         INTEGER NOT NULL,
    quantity        SMALLINT DEFAULT 1,
    is_equipped     BOOLEAN DEFAULT FALSE,
    UNIQUE(character_id, slot_index)
);

CREATE INDEX idx_inventory_character ON inventory(character_id);

-- ============================================
-- Chat Logs (for moderation)
-- ============================================
CREATE TABLE IF NOT EXISTS chat_logs (
    id          BIGSERIAL PRIMARY KEY,
    player_id   INTEGER NOT NULL,
    channel     SMALLINT NOT NULL,
    message     TEXT NOT NULL,
    created_at  TIMESTAMP DEFAULT NOW()
);

CREATE INDEX idx_chat_logs_player ON chat_logs(player_id);
CREATE INDEX idx_chat_logs_created ON chat_logs(created_at);

-- ============================================
-- Game Logs (async batch inserts)
-- ============================================
CREATE TABLE IF NOT EXISTS game_logs (
    id          BIGSERIAL PRIMARY KEY,
    log_level   SMALLINT NOT NULL,     -- 0=DEBUG, 1=INFO, 2=WARN, 3=ERROR
    category    VARCHAR(64) NOT NULL,
    message     TEXT NOT NULL,
    created_at  TIMESTAMP DEFAULT NOW()
);

CREATE INDEX idx_game_logs_level ON game_logs(log_level);
CREATE INDEX idx_game_logs_created ON game_logs(created_at);

-- ============================================
-- Sessions (managed by API server, validated by game server)
-- ============================================
CREATE TABLE IF NOT EXISTS sessions (
    id          SERIAL PRIMARY KEY,
    account_id  INTEGER NOT NULL REFERENCES accounts(id),
    token_hash  VARCHAR(256) NOT NULL,
    ip_address  VARCHAR(45),
    expires_at  TIMESTAMP NOT NULL,
    created_at  TIMESTAMP DEFAULT NOW()
);

CREATE INDEX idx_sessions_account ON sessions(account_id);
CREATE INDEX idx_sessions_token ON sessions(token_hash);

-- ============================================
-- Servers
-- ============================================
CREATE TABLE IF NOT EXISTS servers (
    id              SERIAL PRIMARY KEY,
    name            VARCHAR(64) NOT NULL,
    ip_address      VARCHAR(45) NOT NULL DEFAULT '127.0.0.1',
    port            INTEGER NOT NULL DEFAULT 7777,
    status          SMALLINT DEFAULT 1,   -- 0=offline, 1=online, 2=maintenance
    max_players     INTEGER DEFAULT 5000,
    current_players INTEGER DEFAULT 0,
    created_at      TIMESTAMP DEFAULT NOW()
);

CREATE INDEX idx_servers_status ON servers(status);

-- ============================================
-- Channels
-- ============================================
CREATE TABLE IF NOT EXISTS channels (
    id              SERIAL PRIMARY KEY,
    server_id       INTEGER NOT NULL REFERENCES servers(id),
    channel_no      INTEGER NOT NULL,
    name            VARCHAR(64) NOT NULL,
    ip_address      VARCHAR(45) NOT NULL DEFAULT '127.0.0.1',
    port            INTEGER NOT NULL DEFAULT 7777,
    status          SMALLINT DEFAULT 1,   -- 0=offline, 1=online, 2=maintenance
    max_players     INTEGER DEFAULT 1000,
    current_players INTEGER DEFAULT 0,
    UNIQUE(server_id, channel_no)
);

CREATE INDEX idx_channels_server ON channels(server_id);
CREATE INDEX idx_channels_port   ON channels(port);

-- ============================================
-- Deferred Foreign Keys
-- ============================================
DO $$
BEGIN
    IF NOT EXISTS (
        SELECT 1 FROM information_schema.table_constraints
        WHERE constraint_name = 'fk_characters_server'
    ) THEN
        ALTER TABLE characters
            ADD CONSTRAINT fk_characters_server
            FOREIGN KEY (server_id) REFERENCES servers(id);
    END IF;
END $$;
