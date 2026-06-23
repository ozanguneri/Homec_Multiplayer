# Homec MMO — Proje Görev Listesi

> Son güncelleme: 2025  
> Branch: `feature/homec_engine_create`  
> ✅ Tamamlandı · 🔄 Devam Ediyor · ⬜ Bekliyor · 🔥 Kritik

---

## 🖥️ SUNUCU / DevOps

### ✅ Tamamlananlar
- [x] PostgreSQL ve Redis public portları kapatıldı (`ports` → `expose`)
- [x] Docker internal network oluşturuldu (`homec_net` bridge)
- [x] Redis şifre koruması eklendi (`--requirepass`)
- [x] `.env` zorunlu hale getirildi (`${VAR:?error}` syntax)
- [x] UFW firewall kuralları yazıldı (`scripts/harden-server.sh`)
- [x] SSH hardening scripti yazıldı (root login kapalı, key-only)
- [x] Fail2Ban konfigürasyonu yazıldı (3 hatalı giriş → 24h ban)
- [x] `scripts/reset-db-password.sh` — şifre senkronizasyon scripti
- [x] `scripts/DEPLOYMENT.md` — sunucu kurulum runbook'u
- [x] Config yükleme sırası düzeltildi (`AddEnvironmentVariables()` son sıraya taşındı)
- [x] `appsettings.Docker.json` hardcoded şifre kaldırıldı
- [x] `GssEncMode=disable` eklendi (libgssapi_krb5 uyarısı giderildi)

### 🔥 Kritik — Sunucuda Yapılacak (Bir Kez)
- [ ] `bash scripts/harden-server.sh` çalıştır (UFW + SSH + Fail2Ban)
- [ ] Postgres şifresini senkronize et:
  ```sh
  docker exec homec_postgres psql -U homec -d homec_game \
    -c "ALTER USER homec WITH PASSWORD 'şifren';"
  docker compose restart api
  ```
- [ ] `scripts/postgres-init.sql` çalıştır (REVOKE PUBLIC + least-privilege):
  ```sh
  docker cp scripts/postgres-init.sql homec_postgres:/tmp/
  docker exec -it homec_postgres psql -U homec -d homec_game \
    -f /tmp/postgres-init.sql
  ```
- [ ] SSH public key'ini sunucuya ekle, ardından password auth kapat
- [ ] UFW kurallarını doğrula: `sudo ufw status verbose`

### ⬜ Gelecek DevOps Görevleri
- [ ] Nginx reverse proxy ekle (SSL termination, rate limiting)
- [ ] Let's Encrypt SSL sertifikası (certbot)
- [ ] PostgreSQL otomatik yedekleme (pg_dump cron job)
- [ ] Docker container log rotation ayarla (`max-size`, `max-file`)
- [ ] GitHub Actions CI/CD pipeline (build → test → deploy)
- [ ] Watchtower veya manuel deploy scripti (`scripts/deploy.sh`)
- [ ] Prometheus + Grafana monitoring (API ve DB metrikleri)
- [ ] UFW'ye port 7777 aç (game server deploy sonrası): `sudo ufw allow 7777/tcp && sudo ufw allow 7777/udp`

---

## 🗄️ API SERVER (.NET 10)

### ✅ Tamamlananlar
- [x] JWT authentication sistemi
- [x] PostgreSQL bağlantısı (Npgsql)
- [x] `DatabaseService.InitializeAsync()` — schema + migration
- [x] `SeedLevelExpAsync()` — level_exp tablosu (50 level, 200*level^3)
- [x] `SeedInitialDataAsync()` — sunucular, itemlar, skilllar, passive skilllar
- [x] `SeedDevAccountsAsync()` — admin + testplayer hesapları (Dev ortamı)
- [x] `AuthController` — register / login
- [x] `CharacterController` — karakter CRUD
- [x] `ServersController` — sunucu listesi
- [x] `GameDataController` — item/skill verileri
- [x] `AdminController` — yönetim endpoint'leri
- [x] `ServerStatusService` — background service (15s'de bir DB güncelleme)
- [x] Config yükleme sırası düzeltildi

### 🔄 Devam Eden
- [ ] `AdminController` yetkilendirme kontrollerini tamamla (sadece admin rolü)
- [ ] `CharacterController` — karakter silme (soft delete, `deleted_at`)

### ⬜ Bekleyen
- [ ] Refresh token sistemi (JWT expire → yenile)
- [ ] Rate limiting middleware (brute-force koruması)
- [ ] Redis cache entegrasyonu (`Redis__ConnectionString` ayarlandı, kullanılmıyor)
- [ ] Character stat hesaplama endpoint'i (STR/DEX/INT → attack/defense)
- [ ] Inventory endpoint'leri (item ekle/çıkar/kullan)
- [ ] Skill endpoint'leri (karakter skill listesi, öğrenme)
- [ ] `GET /api/characters/{id}/stats` — combat cache sorgulama
- [ ] API response modelleri standardize et (wrapper: `{ success, data, error }`)
- [ ] Request validation (FluentValidation veya DataAnnotations)
- [ ] Swagger/OpenAPI production'da da açık (şu an sadece Development)
- [ ] Health check endpoint (`/health` → DB + Redis ping)
- [ ] DataProtection key'lerini kalıcı volume'a bağla (şu an uyarı veriyor)

---

## ⚙️ ENGINE (C++ / DirectX11)

### ✅ Tamamlananlar
- [x] Fizik sistemi yeniden yazıldı:
  - Double gravity bug'u düzeltildi (RigidbodyComponent ↔ PlayerController çakışması)
  - `dt` clamp eklendi (MAX_DT = 0.05s)
  - Max velocity clamp (80 u/s)
  - Yatay eksen air drag (Y ekseni etkilenmiyor)
- [x] Collision sistemi iyileştirildi:
  - `COLLISION_SLOP` (0.005f) — jitter önleme
  - `ResolveAll` multi-pass (3 iterasyon)
  - Velocity clamping collision response'da
- [x] PlayerController iyileştirmeleri:
  - `MoveAndSlide` — hareket öncesi çarpışma testi (pre-check)
  - İnce platform ground probe (secondary capsule check)
  - Ground friction (zemin sürtünmesi)
  - Collider çarpışmasında anında dur (sliding yok)
  - Move target anında iptal edildi (10 frame bekleme kaldırıldı)
- [x] Tüm ittirme (push) kodu kaldırıldı — çarpışmada sadece dur

### ⬜ Bekleyen Engine Görevleri
- [ ] Knockback sistemi — savaşta ittirme (bilinçli, çarpışma sisteminden ayrı)
- [ ] Platform collision katmanları (Layer mask kullanan zemin vs duvar)
- [ ] Entity-entity durdurma (iki karakter çakışınca birbirini durdursun)
- [ ] Collision callback sistemi (`OnCollisionEnter` / `OnCollisionExit`)
- [ ] CapsuleHeight/Radius runtime değiştirme (ducking, mount)
- [ ] `AnimationComponent` — hareket state'ine göre animasyon geçişleri
- [ ] LOD (Level of Detail) sistemi — uzak objeler için düşük polygon

---

## 🎮 GAME SERVER (C++)

### Mevcut Durum
- `NetworkServer` — TCP/UDP network katmanı
- `PacketHandler` — opcode-based paket yönlendirme
- `PlayerSession` — oyuncu oturum yönetimi
- `WorldManager` — dünya/bölge yönetimi
- `MovementValidator` — sunucu tarafı hareket doğrulama
- `CombatService` — savaş mantığı
- `StatSystem` — stat hesaplama
- `BuffSystem` — buff/debuff sistemi
- `DatabasePool` — async PostgreSQL pool
- `AsyncDBQueue` — non-blocking DB yazma
- `RedisCache` — Redis entegrasyonu
- `JWTValidator` — token doğrulama

### ✅ Tamamlananlar (Docker Entegrasyonu)
- [x] `main.cpp` — env var desteği eklendi (GAMESERVER_PORT, DB_HOST, DB_USER, DB_PASSWORD, REDIS_HOST, REDIS_PASSWORD, JWT_SECRET, ADVERTISE_IP, vb.)
- [x] `CMakeLists.txt` — Linux build sistemi oluşturuldu (libpq, hiredis, OpenSSL, pthread)
- [x] `Homec.GameServer/Dockerfile` — multi-stage Ubuntu 24.04 build (WinSock2 port sonrası çalışır)
- [x] `docker-compose.yml` — `game_server` servisi eklendi (port 7777/tcp+udp, depends_on, healthcheck)
- [x] `.env.example` — `SERVER_PUBLIC_IP` ve client bağlantı rehberi eklendi

### 🔥 KRİTİK ENGEL — NetworkServer Linux (epoll) Portu
- [ ] `src/Network/NetworkServer.cpp` WinSock2/IOCP → POSIX epoll olarak yeniden yaz
  - Kaldırılacak: `WinSock2.h`, `WS2tcpip.h`, `WSAStartup`, `CreateIoCompletionPort`, `WSASocketW`, `GetQueuedCompletionStatus`
  - Eklenecek: `<sys/socket.h>`, `<sys/epoll.h>`, `<netinet/in.h>`, `<arpa/inet.h>`, `<unistd.h>`
  - Mimarisi: epoll edge-triggered + non-blocking sockets + worker thread pool (IOCP ile aynı mantık)
  - Bu tamamlanmadan `docker-compose build game_server` başarısız olur
- [ ] `NetworkServer.h`'daki `#include <WinSock2.h>` ve `#include <WS2tcpip.h>` kaldır, `#ifdef HOMEC_LINUX` bloğu ekle

### ⬜ Bekleyen
- [ ] NetworkServer Linux portunu tamamla (yukarıdaki kritik görev)
- [ ] `docker-compose build game_server` başarılı olunca smoke test yap
- [ ] Game server → API server iletişimi (REST veya gRPC)
- [ ] Oyuncu pozisyon sync protokolü (broadcast)
- [ ] Combat paket akışı (saldır → hasar → can güncelle → broadcast)
- [ ] Zone/Map geçişi sistemi
- [ ] Anti-cheat: sunucu tarafı pozisyon doğrulama genişlet
- [ ] Server → Client delta compression (bandwidth optimize)

---

## 🖥️ ADMIN PANEL (C++)

### ⬜ Bekleyen
- [ ] Admin Panel için API bağlantısı
- [ ] Oyuncu yönetimi (ban / kick / item ver)
- [ ] Server istatistikleri görüntüleme
- [ ] DB explorer (tablo görüntüleme)

---

## 🗃️ VERİTABANI

### ✅ Tamamlananlar
- [x] Tüm tablolar `CREATE TABLE IF NOT EXISTS` ile idempotent
- [x] Migration sistemi (`MigrateAsync` — `ADD COLUMN IF NOT EXISTS`)
- [x] `level_exp` seed (1-50 level)
- [x] `items` seed (9 item)
- [x] `skills` seed (6 skill)
- [x] `passive_skills` seed (5 passive)
- [x] `servers` seed (2 sunucu)

### ⬜ Bekleyen
- [ ] `char_stats` kayıt oluşturma — karakter oluşturulunca otomatik insert
- [ ] `char_combat_cache` hesaplama servisi
- [ ] Soft delete sorgularında `WHERE deleted_at IS NULL` kontrolü ekle
- [ ] DB index'leri ekle (`characters.account_id`, `character_items.character_id`)
- [ ] `channels` tablosuna seed data (server başına 2 kanal)

---

## 📋 GENEL / ÇEŞİTLİ

### ⬜ Bekleyen
- [ ] `.gitignore`'a `.env` ekli mi kontrol et
- [ ] `JWT_SECRET` production'da gerçek random secret ile güncelle
- [ ] `ASPNETCORE_ENVIRONMENT: Production` yap (seed dev hesapları çalışmasın)
- [ ] `appsettings.json`'daki hardcoded `homec_password` değiştir (local dev için)
- [ ] README.md güncelle — kurulum adımları, mimari diyagram

---

## 🚀 YAYIN ÖNCESİ KONTROLİSTESİ

```
[ ] .env dosyasında tüm değerler gerçek (CHANGE_ME / YOUR_HETZNER_PUBLIC_IP yok)
[ ] SERVER_PUBLIC_IP Hetzner sunucusunun gerçek IP'si
[ ] ASPNETCORE_ENVIRONMENT=Production
[ ] SeedDevAccountsAsync sadece Development'ta çalışıyor (✅ mevcut)
[ ] PostgreSQL 5432 dışarıdan erişilemiyor (expose, UFW deny)
[ ] Redis 6379 dışarıdan erişilemiyor (expose, UFW deny)
[ ] SSH sadece key ile giriş
[ ] Fail2Ban aktif
[ ] SSL sertifikası aktif
[ ] DB backup cron'u çalışıyor
[ ] NetworkServer Linux epoll portu tamamlandı (game_server Docker build başarılı)
[ ] UFW 7777/tcp ve 7777/udp açık: sudo ufw allow 7777/tcp && sudo ufw allow 7777/udp
[ ] Game client: API login → port 5000 | Gameplay → port 7777
[ ] docker compose logs'da hata yok
```
