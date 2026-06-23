-- =============================================================================
--  Homec MMO — PostgreSQL Production Setup
--  Run inside the postgres container:
--      docker exec -it homec_postgres psql -U homec -d homec_game -f /tmp/postgres-init.sql
--
--  Or from host:
--      docker cp scripts/postgres-init.sql homec_postgres:/tmp/
--      docker exec -it homec_postgres psql -U homec -d homec_game -f /tmp/postgres-init.sql
-- =============================================================================

-- ── 1. Revoke public schema access (security baseline) ─────────────────────
-- By default any user can create objects in the public schema.
-- Revoking this prevents privilege escalation via schema injection.
REVOKE CREATE ON SCHEMA public FROM PUBLIC;
REVOKE ALL    ON DATABASE homec_game FROM PUBLIC;

-- ── 2. Application role (least-privilege) ───────────────────────────────────
-- The API connects as 'homec'. It only needs DML on the game database.
-- It must NOT have SUPERUSER, CREATEDB, or CREATEROLE.
DO $$
BEGIN
    -- Create the role only if it does not already exist
    IF NOT EXISTS (SELECT 1 FROM pg_roles WHERE rolname = 'homec') THEN
        CREATE ROLE homec
            LOGIN
            NOSUPERUSER
            NOCREATEDB
            NOCREATEROLE
            NOREPLICATION
            PASSWORD 'REPLACE_WITH_DB_PASSWORD';  -- same as DB_PASSWORD in .env
        RAISE NOTICE 'Role homec created.';
    ELSE
        RAISE NOTICE 'Role homec already exists — skipping creation.';
    END IF;
END
$$;

-- ── 3. Database ownership ───────────────────────────────────────────────────
-- The database was created by Docker init (POSTGRES_USER=homec),
-- so homec already owns it. Re-assert for clarity.
ALTER DATABASE homec_game OWNER TO homec;

-- ── 4. Schema privileges ────────────────────────────────────────────────────
GRANT USAGE  ON SCHEMA public TO homec;
GRANT CREATE ON SCHEMA public TO homec;

-- ── 5. Table/sequence privileges (current + future) ─────────────────────────
-- GRANT on existing objects
GRANT SELECT, INSERT, UPDATE, DELETE ON ALL TABLES    IN SCHEMA public TO homec;
GRANT USAGE, SELECT, UPDATE          ON ALL SEQUENCES IN SCHEMA public TO homec;
GRANT EXECUTE                        ON ALL FUNCTIONS IN SCHEMA public TO homec;

-- Default privileges: any NEW table/sequence created later also grants to homec
ALTER DEFAULT PRIVILEGES IN SCHEMA public
    GRANT SELECT, INSERT, UPDATE, DELETE ON TABLES    TO homec;
ALTER DEFAULT PRIVILEGES IN SCHEMA public
    GRANT USAGE, SELECT, UPDATE          ON SEQUENCES TO homec;

-- ── 6. Lock down the default 'postgres' superuser ───────────────────────────
-- The 'postgres' role is the built-in superuser. We don't use it in the app,
-- but we can't drop it. Instead: set a strong random password and restrict login.
-- Run this as the postgres superuser (connect via POSTGRES_USER from Docker env).
-- ALTER USER postgres WITH PASSWORD 'REPLACE_WITH_STRONG_RANDOM_PASSWORD';
-- To fully block network login for postgres:
-- ALTER USER postgres CONNECTION LIMIT 0;

-- ── 7. Verify setup ─────────────────────────────────────────────────────────
SELECT
    rolname,
    rolsuper,
    rolcreaterole,
    rolcreatedb,
    rolcanlogin,
    rolconnlimit
FROM pg_roles
WHERE rolname IN ('homec', 'postgres')
ORDER BY rolname;
