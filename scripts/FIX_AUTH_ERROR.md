# Fix: PostgreSQL `28P01` — password authentication failed

## Ne zaman uygulanır?

`docker logs homec_api` çıktısında şu hata görünüyorsa:

```
Npgsql.PostgresException: 28P01: password authentication failed for user "homec"
```

---

## Neden oluşur?

`postgres_data` Docker volume'u **bir kez** oluşturulur ve içindeki şifre
`POSTGRES_PASSWORD` ile ilk başlatmada yazılır.

Sonradan `.env` dosyasında `DB_PASSWORD` değiştirilirse PostgreSQL bunu **bilmez** —
volume'daki eski şifre sabit kalır, yeni şifre sadece connection string'e gider → uyuşmazlık.

| Katman | Şifre |
|--------|-------|
| `postgres_data` volume | Eski şifre (initialize anındaki) |
| `.env` → `DB_PASSWORD` | Yeni şifre |
| Connection string | Yeni şifre ← **Bu iki taraf eşleşmeli** |

---

## Çözüm — Sunucuda Çalıştırılacak Komutlar

```bash
cd /home/Projects/homecPhysc

# 1. Volume'daki şifreyi .env ile senkronize et
#    (Unix socket üzerinden bağlanır — şifre gerekmez)
docker exec homec_postgres psql -U homec -d homec_game \
  -c "ALTER USER homec WITH PASSWORD 'DB_PASSWORD_BURAYA';"

# 2. Güncel kodu sunucuya al
git pull

# 3. API'yi yeniden build edip başlat
docker compose up -d --build api

# 4. Logları izle — auth hatası görünmemeli
docker compose logs -f api --tail=30
```

> **Not:** `DB_PASSWORD_BURAYA` yerine `.env` dosyasındaki gerçek `DB_PASSWORD` değerini yaz.

---

## Alternatif — Otomatik Script

Proje kökünde aşağıdaki script her zaman `.env`'i okuyup şifreyi senkronize eder:

```bash
bash scripts/reset-db-password.sh
```

---

## İleride Tekrar Yaşamamak İçin

`.env` içinde `DB_PASSWORD` değiştirildiğinde **mutlaka** şunu çalıştır:

```bash
bash scripts/reset-db-password.sh
```

Volume silinmeden şifre değişikliği **sadece** bu yöntemle uygulanır.

---

## Beklenen Başarılı Log Çıktısı

```
[Startup] Docker container modunda.
=== Homec API Server Hazir ===
[Seed] level_exp already seeded (50 rows).
[Seed] Initial data ready: 2 servers, 9 items, 6 skills, 5 passives.
Now listening on: http://0.0.0.0:5000
Application started.
```
