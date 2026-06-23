-- Drop existing table (if recreating)
DROP TABLE IF EXISTS characters;

CREATE TABLE characters (
    id              BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    account_id      BIGINT      NOT NULL REFERENCES accounts(id),
    nickname         VARCHAR(50) NOT NULL,
    server_id       BIGINT      NOT NULL REFERENCES servers(id),
    level           INTEGER     DEFAULT 1,
    experience      BIGINT      DEFAULT 0,
    pos_x           DOUBLE PRECISION DEFAULT 0,
    pos_y           DOUBLE PRECISION DEFAULT 0,
    pos_z           DOUBLE PRECISION DEFAULT 0,
    map_id          VARCHAR(100) NOT NULL DEFAULT 'starter_zone',
    is_online       BOOLEAN     DEFAULT FALSE,
    created_at      TIMESTAMP WITHOUT TIME ZONE DEFAULT NOW(),
    deleted_at      TIMESTAMP WITHOUT TIME ZONE,
    last_online_at  TIMESTAMP WITHOUT TIME ZONE
);

-- Nickname must be unique within a server
CREATE UNIQUE INDEX idx_characters_server_nickname ON characters(server_id, nickname);
