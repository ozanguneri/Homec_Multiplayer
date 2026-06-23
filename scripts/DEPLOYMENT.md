# =============================================================================
#  Homec MMO — Production Deployment Runbook
#  Ubuntu 22.04/24.04 on Hetzner (or any VPS)
# =============================================================================
#
#  Bu dosya: Güvenlik sertleştirme adımları (UFW, SSH, Fail2Ban, DB init)
#  API + Game Server deploy rehberi için bkz: GAMESERVER_LINUX_DEPLOY.md
# =============================================================================

## Why the previous setup was insecure

| Problem | Impact |
|---------|--------|
| `ports: "5432:5432"` in docker-compose | PostgreSQL reachable from the entire internet |
| `ports: "6379:6379"` in docker-compose | Redis reachable from the entire internet |
| Default password `homec_password` in `.env` | Trivial brute-force — bots already have wordlists with this |
| No Redis password (`--requirepass` missing) | Any host on the internet could read/write game cache |
| `POSTGRES_USER=homec` + no `postgres` lock | Role-not-found errors from bots probing as `postgres` |
| No UFW / firewall rules | All ports open by default on Hetzner |
| No fail2ban | SSH brute-force attempts go unrestricted |

---

## Step 0 — Prerequisites (on your local machine)

```bash
# Generate strong secrets
openssl rand -base64 32   # use for DB_PASSWORD
openssl rand -base64 32   # use for REDIS_PASSWORD
openssl rand -base64 48   # use for JWT_SECRET
```

---

## Step 1 — Clone and configure secrets on the server

```bash
# SSH into your Hetzner server
ssh root@YOUR_SERVER_IP

# Clone the repo
git clone https://github.com/ozanguneri/homecPhysc.git /opt/homec
cd /opt/homec

# Create .env from template
cp .env.example .env

# Fill in the secrets (use values from Step 0)
nano .env
```

`.env` must contain (no defaults, no empty values):
```
DB_PASSWORD=<generated-32-char-secret>
REDIS_PASSWORD=<generated-32-char-secret>
JWT_SECRET=<generated-48-char-secret>
```

---

## Step 2 — Run the hardening script

```bash
# Makes UFW, SSH, fail2ban production-ready
sudo bash scripts/harden-server.sh
```

**What it does:**
- UFW: allows only `22`, `5000`, `7777` — blocks `5432`, `6379`
- Docker daemon: `iptables: false` so Docker can't bypass UFW
- SSH: disables root login + password auth (key-only)
- Fail2ban: 3 failed SSH attempts → 24-hour ban
- Unattended security upgrades: enabled

---

## Step 3 — UFW rules (manual / reference)

```bash
# Reset and configure from scratch
sudo ufw --force reset
sudo ufw default deny incoming
sudo ufw default allow outgoing

sudo ufw allow 22/tcp    comment "SSH"
sudo ufw allow 5000/tcp  comment "Homec API"
sudo ufw allow 7777/tcp  comment "Homec Game Server TCP"
sudo ufw allow 7777/udp  comment "Homec Game Server UDP"

# Defense-in-depth: explicitly block DB ports even though Docker uses expose
sudo ufw deny 5432/tcp   comment "PostgreSQL — Docker-internal only"
sudo ufw deny 6379/tcp   comment "Redis — Docker-internal only"

sudo ufw --force enable
sudo ufw status verbose
```

---

## Step 4 — Start the stack

```bash
cd /opt/homec

# Pull latest images
docker compose pull

# Build API image
docker compose build api

# Start everything (postgres healthcheck must pass before api starts)
docker compose up -d

# Watch logs
docker compose logs -f --tail=50
```

Expected startup sequence:
1. `homec_postgres` starts → healthcheck `pg_isready -U homec -d homec_game` passes
2. `homec_redis` starts → healthcheck `redis-cli -a $REDIS_PASSWORD ping` passes
3. `homec_api` starts → runs `InitializeAsync` (schema + migrations + seed data)

---

## Step 5 — PostgreSQL least-privilege setup

```bash
# Copy the init SQL into the running container
docker cp scripts/postgres-init.sql homec_postgres:/tmp/

# Run it (connects as homec — already the db owner)
docker exec -it homec_postgres psql -U homec -d homec_game -f /tmp/postgres-init.sql
```

Manual commands if needed:

```sql
-- Verify the homec role is NOT a superuser
SELECT rolname, rolsuper, rolcreatedb, rolcanlogin
FROM pg_roles WHERE rolname = 'homec';

-- Lock the built-in postgres superuser from network login
ALTER USER postgres CONNECTION LIMIT 0;
ALTER USER postgres WITH PASSWORD 'some-strong-random-password';
```

---

## Step 6 — Redis password verification

```bash
# Test Redis auth from inside the container
docker exec -it homec_redis redis-cli -a "$REDIS_PASSWORD" ping
# Expected: PONG

# Confirm Redis does NOT respond without password
docker exec -it homec_redis redis-cli ping
# Expected: NOAUTH Authentication required.
```

---

## Step 7 — SSH key authentication (if not already set)

```bash
# On your LOCAL machine — generate a key pair if you don't have one
ssh-keygen -t ed25519 -C "hetzner-homec"

# Copy your public key to the server BEFORE disabling password auth
ssh-copy-id -i ~/.ssh/id_ed25519.pub root@YOUR_SERVER_IP

# Verify key login works
ssh -i ~/.ssh/id_ed25519 root@YOUR_SERVER_IP

# Only then run the hardening script (it disables PasswordAuthentication)
```

---

## Step 8 — Fail2ban status

```bash
# Check SSH jail
sudo fail2ban-client status sshd

# List currently banned IPs
sudo fail2ban-client status sshd | grep "Banned IP"

# Manually unban an IP (if you locked yourself out)
sudo fail2ban-client set sshd unbanip YOUR_IP
```

---

## Network topology (after hardening)

```
Internet
    │
    ├─ :22   → SSH (key-only, fail2ban protected)
    ├─ :5000 → homec_api (Docker container)
    └─ :7777 → Game Server (TCP/UDP)

    ✗ :5432  → BLOCKED (UFW deny)
    ✗ :6379  → BLOCKED (UFW deny)

Docker internal network: homec_net (bridge)
    homec_api  ──→  postgres:5432  (service name DNS)
    homec_api  ──→  redis:6379     (service name DNS)
```

---

## Connection strings (for reference)

**API container** (set via docker-compose environment):
```
Host=postgres;Port=5432;Database=homec_game;Username=homec;Password=<DB_PASSWORD>
redis:6379,password=<REDIS_PASSWORD>,ssl=false,abortConnect=false
```

**Local development** (appsettings.json — only if postgres is exposed locally):
```
Host=127.0.0.1;Port=5432;Database=homec_game;Username=homec;Password=<DB_PASSWORD>
```

---

## Maintenance commands

```bash
# Restart only the API (after code update)
docker compose up -d --build api

# View API logs
docker compose logs -f api

# Connect to PostgreSQL (from server, not from internet)
docker exec -it homec_postgres psql -U homec -d homec_game

# Backup the database
docker exec homec_postgres pg_dump -U homec homec_game > backup_$(date +%Y%m%d).sql

# Check firewall status
sudo ufw status numbered

# Check fail2ban
sudo fail2ban-client status
```
