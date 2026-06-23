#!/usr/bin/env bash
# =============================================================================
#  Homec MMO — Ubuntu Server Hardening Script
#  Run as root on a fresh Hetzner Ubuntu 22.04/24.04 instance:
#      sudo bash scripts/harden-server.sh
# =============================================================================
set -euo pipefail

RED='\033[0;31m'; GREEN='\033[0;32m'; YELLOW='\033[1;33m'; NC='\033[0m'
info()  { echo -e "${GREEN}[INFO]${NC}  $*"; }
warn()  { echo -e "${YELLOW}[WARN]${NC}  $*"; }
fatal() { echo -e "${RED}[FAIL]${NC}  $*"; exit 1; }

[[ $EUID -ne 0 ]] && fatal "Run as root: sudo bash $0"

# ── 1. System update ─────────────────────────────────────────────────────────
info "Updating system packages..."
apt-get update -qq && apt-get upgrade -y -qq

# ── 2. UFW Firewall ───────────────────────────────────────────────────────────
info "Configuring UFW firewall..."
apt-get install -y -qq ufw

ufw --force reset

# Default: deny everything in, allow everything out
ufw default deny incoming
ufw default allow outgoing

# Allow SSH (change 22 to your custom port if applicable)
ufw allow 22/tcp    comment "SSH"

# Allow API server
ufw allow 5000/tcp  comment "Homec API"

# Allow game server UDP+TCP (adjust port if needed)
ufw allow 7777/tcp  comment "Homec Game TCP"
ufw allow 7777/udp  comment "Homec Game UDP"

# Explicitly block database ports — Docker bypasses UFW by default,
# but this blocks host-level access and is a defense-in-depth layer.
ufw deny 5432/tcp   comment "Block PostgreSQL from internet"
ufw deny 6379/tcp   comment "Block Redis from internet"

ufw --force enable
ufw status verbose
info "UFW configured."

# ── 3. Docker + UFW integration fix ──────────────────────────────────────────
# Docker modifies iptables directly and bypasses UFW rules for mapped ports.
# The fix: tell Docker NOT to modify iptables for the host, and instead
# rely on the internal Docker network (homec_net) for container-to-container
# traffic. Public ports are only 5000 (API) and 7777 (game server).
info "Patching Docker daemon to respect UFW rules..."
DAEMON_JSON=/etc/docker/daemon.json
if [[ -f "$DAEMON_JSON" ]]; then
    # Merge iptables:false into existing config
    python3 - <<'PYEOF'
import json, sys
path = "/etc/docker/daemon.json"
with open(path) as f:
    d = json.load(f)
d["iptables"] = False
with open(path, "w") as f:
    json.dump(d, f, indent=2)
print("daemon.json updated.")
PYEOF
else
    echo '{ "iptables": false }' > "$DAEMON_JSON"
    info "Created $DAEMON_JSON with iptables=false."
fi

# Add UFW rules to allow Docker bridge traffic
ufw allow in on docker0
ufw allow in on br-+        # all user-defined Docker bridge networks (homec_net)

warn "Docker daemon will restart to apply iptables=false..."
systemctl restart docker
info "Docker restarted."

# ── 4. SSH Hardening ──────────────────────────────────────────────────────────
info "Hardening SSH configuration..."
SSHD_CONFIG=/etc/ssh/sshd_config

# Backup original
cp -n "$SSHD_CONFIG" "${SSHD_CONFIG}.bak"

# Apply hardening settings
declare -A SSH_SETTINGS=(
    ["PermitRootLogin"]="no"
    ["PasswordAuthentication"]="no"
    ["PubkeyAuthentication"]="yes"
    ["PermitEmptyPasswords"]="no"
    ["X11Forwarding"]="no"
    ["MaxAuthTries"]="3"
    ["LoginGraceTime"]="30"
    ["Protocol"]="2"
    ["ClientAliveInterval"]="300"
    ["ClientAliveCountMax"]="2"
)

for key in "${!SSH_SETTINGS[@]}"; do
    val="${SSH_SETTINGS[$key]}"
    if grep -qE "^#?${key}" "$SSHD_CONFIG"; then
        sed -i "s|^#\?${key}.*|${key} ${val}|" "$SSHD_CONFIG"
    else
        echo "${key} ${val}" >> "$SSHD_CONFIG"
    fi
done

# Validate config before restarting
if sshd -t; then
    systemctl restart sshd
    info "SSH hardened and restarted."
else
    fatal "sshd config invalid — restoring backup. Check ${SSHD_CONFIG}.bak"
    cp "${SSHD_CONFIG}.bak" "$SSHD_CONFIG"
fi

warn "SSH password auth is now DISABLED."
warn "Make sure your SSH public key is in ~/.ssh/authorized_keys before logging out!"

# ── 5. Fail2Ban ───────────────────────────────────────────────────────────────
info "Installing and configuring fail2ban..."
apt-get install -y -qq fail2ban

# Write a local jail config (overrides /etc/fail2ban/jail.conf)
cat > /etc/fail2ban/jail.local <<'EOF'
[DEFAULT]
# Ban for 1 hour after 5 failed attempts within 10 minutes
bantime  = 3600
findtime = 600
maxretry = 5
backend  = systemd

[sshd]
enabled  = true
port     = ssh
logpath  = %(sshd_log)s
maxretry = 3
bantime  = 86400   ; 24h ban for SSH brute-force
EOF

systemctl enable fail2ban
systemctl restart fail2ban
info "Fail2ban active. Check status: fail2ban-client status sshd"

# ── 6. Unattended security upgrades ──────────────────────────────────────────
info "Enabling automatic security updates..."
apt-get install -y -qq unattended-upgrades
dpkg-reconfigure -plow unattended-upgrades || true

# ── 7. Disable unused services ────────────────────────────────────────────────
info "Disabling unnecessary services..."
for svc in avahi-daemon cups bluetooth; do
    if systemctl list-units --type=service | grep -q "$svc"; then
        systemctl disable --now "$svc" 2>/dev/null || true
        info "  Disabled: $svc"
    fi
done

# ── 8. Summary ────────────────────────────────────────────────────────────────
echo ""
echo -e "${GREEN}════════════════════════════════════════════════════════${NC}"
echo -e "${GREEN}  Server hardening complete!${NC}"
echo -e "${GREEN}════════════════════════════════════════════════════════${NC}"
echo ""
echo "  Open ports:"
echo "    22/tcp   — SSH (key auth only)"
echo "    5000/tcp — Homec API"
echo "    7777/tcp — Homec Game Server"
echo ""
echo "  Blocked ports:"
echo "    5432/tcp — PostgreSQL (internal Docker only)"
echo "    6379/tcp — Redis     (internal Docker only)"
echo ""
echo "  Services active:"
echo "    ufw      — $(ufw status | head -1)"
echo "    fail2ban — $(systemctl is-active fail2ban)"
echo ""
warn "Remember to add your SSH public key before your next login!"
warn "Run: cat ~/.ssh/id_rsa.pub >> ~/.ssh/authorized_keys"
echo ""
