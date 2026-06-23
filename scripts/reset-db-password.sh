#!/usr/bin/env bash
# =============================================================================
#  scripts/reset-db-password.sh
#
#  Resets the PostgreSQL 'homec' user password to match the current .env file.
#  Run this whenever DB_PASSWORD is changed in .env.
#
#  Usage (from project root):
#      bash scripts/reset-db-password.sh
# =============================================================================
set -euo pipefail

# Load .env
ENV_FILE="$(dirname "$0")/../.env"
if [[ ! -f "$ENV_FILE" ]]; then
    echo "[ERROR] .env file not found at $ENV_FILE"
    exit 1
fi

# Extract DB_PASSWORD
DB_PASSWORD=$(grep -E "^DB_PASSWORD=" "$ENV_FILE" | cut -d= -f2- | tr -d '"' | tr -d "'")
if [[ -z "$DB_PASSWORD" ]]; then
    echo "[ERROR] DB_PASSWORD not found in .env"
    exit 1
fi

echo "[INFO] Resetting PostgreSQL 'homec' password..."

# Uses Unix socket (trust auth) — no old password needed
docker exec homec_postgres psql -U homec -d homec_game \
    -c "ALTER USER homec WITH PASSWORD '${DB_PASSWORD}';"

echo "[INFO] Password updated in PostgreSQL."
echo "[INFO] Restarting API container..."
docker compose restart api

echo ""
echo "[OK] Done. Check logs with: docker compose logs -f api --tail=30"
