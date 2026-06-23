-- Homec Online - Test / Seed Verileri
-- Sadece geliþtirme ortamýnda kullan!
-- Çalýþtýr: psql -U homec -d homec_game -f seed.sql

-- ============================================
-- Test Hesaplarý
-- Þifreler BCrypt ile hashlenmiþ:
--   admin123  ? test admin hesabý
--   test123   ? test oyuncu hesabý
-- ============================================

INSERT INTO accounts (username, email, password_hash, is_banned, created_at)
VALUES
  ('admin',
   'admin@homec.local',
   '$2a$11$92IXUNpkjO0rOQ5byMi.Ye4oKoEa3Ro9llC/.og/at2.uheWG/igi', -- admin123
   FALSE,
   NOW()),

  ('testplayer',
   'test@homec.local',
   '$2a$11$T7QmrFYLF/1k3yUg5G4r5.T7iGPTzFmovWcI1B8PxH/UbT9.i1vwu', -- test123
   FALSE,
   NOW())
ON CONFLICT (username) DO NOTHING;

-- Test karakterleri
INSERT INTO characters (account_id, name, level, hp, max_hp, mp, max_mp, pos_x, pos_y, pos_z, map_id, created_at)
SELECT
    a.id,
    'AdminChar',
    10,
    200, 200,
    100, 100,
    0.0, 0.0, 0.0,
    'starter_zone',
    NOW()
FROM accounts a WHERE a.username = 'admin'
ON CONFLICT (name) DO NOTHING;

INSERT INTO characters (account_id, name, level, hp, max_hp, mp, max_mp, pos_x, pos_y, pos_z, map_id, created_at)
SELECT
    a.id,
    'TestChar',
    1,
    100, 100,
    50, 50,
    0.0, 0.0, 0.0,
    'starter_zone',
    NOW()
FROM accounts a WHERE a.username = 'testplayer'
ON CONFLICT (name) DO NOTHING;

-- Sonucu göster
SELECT
    a.username,
    a.email,
    c.name  AS character_name,
    c.level AS character_level
FROM accounts a
LEFT JOIN characters c ON c.account_id = a.id
ORDER BY a.id;

-- ============================================
-- Sunucu & Kanal Verisi
-- NOT: Hamachi ile baglanmak icin ip_address'i
--      sunucunun Hamachi IP'si (25.x.x.x) ile
--      guncelleyin ya da --advertise-ip kullanin:
--        HomecGameServer.exe --advertise-ip 25.32.34.8
-- ============================================
INSERT INTO servers (name, ip_address, port, status, max_players, current_players)
VALUES ('Homec-1', '25.32.34.8', 7777, 1, 5000, 0)
ON CONFLICT DO NOTHING;

INSERT INTO channels (server_id, channel_no, name, ip_address, port, status, max_players, current_players)
SELECT s.id, 1, 'Kanal-1', '25.32.34.8', 7777, 1, 1000, 0
FROM servers s WHERE s.name = 'Homec-1'
ON CONFLICT (server_id, channel_no) DO NOTHING;

SELECT s.name AS server, c.name AS channel, c.ip_address, c.port
FROM servers s JOIN channels c ON c.server_id = s.id
ORDER BY s.id, c.channel_no;
