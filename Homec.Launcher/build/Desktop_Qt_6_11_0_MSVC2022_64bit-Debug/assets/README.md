# Homec Launcher

Dark-fantasy temalı, Qt 6 tabanlı MMORPG oyun launcher'ı.  
Gerçek patch sistemi, sistem tepsisi, haber paneli ve animasyonlu arayüz içerir.

![C++17](https://img.shields.io/badge/C%2B%2B-17-blue)
![Qt](https://img.shields.io/badge/Qt-6.11.0-green)
![CMake](https://img.shields.io/badge/CMake-3.20+-orange)
![Platform](https://img.shields.io/badge/Platform-Windows-lightgrey)

---

## 📋 İçindekiler

- [Gereksinimler](#-gereksinimler)
- [Kurulum ve Derleme](#-kurulum-ve-derleme)
- [Çalıştırma](#-çalıştırma)
- [Proje Yapısı](#-proje-yapısı)
- [Mimari](#-mimari)
- [Özellikler](#-özellikler)
- [Konfigürasyon](#-konfigürasyon-launcherini)
- [Sunucu Tarafı Gereksinimler](#-sunucu-tarafı-gereksinimler)
- [Lokal Test Ortamı](#-lokal-test-ortamı)
- [Asset Dosyaları](#-asset-dosyaları)
- [Sorun Giderme](#-sorun-giderme)
- [Gerçek Sunucuya Geçiş](#-gerçek-sunucuya-geçiş)

---

## 🔧 Gereksinimler

| Bileşen        | Minimum Versiyon | Kullanılan        |
|----------------|------------------|-------------------|
| **Qt**         | 6.6+             | Qt 6.11.0         |
| **CMake**      | 3.20+            | 3.31+             |
| **Derleyici**  | MSVC 2022        | VS 2026 (v18.4)   |
| **Platform**   | Windows 10+      | Windows            |

### Qt Modülleri

- `Qt6::Widgets` — Arayüz bileşenleri
- `Qt6::Network` — HTTP indirme, sunucu durumu

---

## 🚀 Kurulum ve Derleme

### 1. Qt 6.11.0 Ortam Değişkeni

Qt kurulum yolunuzu `CMAKE_PREFIX_PATH` olarak ayarlayın. Varsayılan kurulum:

```
C:\Qt\6.11.0\msvc2022_64
```

### 2. CMake ile Derleme (PowerShell)

```powershell
# Proje dizinine gidin
cd C:\Users\Ozan\source\repos\homecPhysc\Homec.Launcher

# CMake konfigürasyonu
& "C:\Program Files\CMake\bin\cmake.exe" -B build `
    -DCMAKE_PREFIX_PATH="C:\Qt\6.11.0\msvc2022_64"

# Release build
& "C:\Program Files\CMake\bin\cmake.exe" --build build --config Release
```

### 3. Debug Build (opsiyonel)

```powershell
& "C:\Program Files\CMake\bin\cmake.exe" --build build --config Debug
```

### 4. Qt DLL'lerini Kopyalama

Çalıştırmadan önce Qt DLL'lerini exe'nin yanına kopyalamanız gerekir:

```powershell
# windeployqt6 ile otomatik kopyalama
& "C:\Qt\6.11.0\msvc2022_64\bin\windeployqt6.exe" `
    build\Release\HomecLauncher.exe
```

> **Not:** `windeployqt6` olmadan exe çalışmaz, Qt DLL'leri bulunamaz hatası alırsınız.

---

## ▶ Çalıştırma

```powershell
# Derleme sonrası çalıştır
.\build\Release\HomecLauncher.exe
```

**İlk çalıştırmada:**
1. Launcher `launcher.ini` dosyasını exe'nin yanında oluşturur (varsayılan ayarlarla)
2. `assets/` klasöründe görsel dosyaları arar (opsiyonel — yoksa gradient arka plan kullanır)
3. Manifest URL'sine bağlanarak güncelleme kontrolü yapar
4. Sunucu durumunu 30 saniyede bir kontrol eder
5. Sistem tepsisine ikon yerleştirir

---

## 📁 Proje Yapısı

```
Homec.Launcher/
├── CMakeLists.txt              # Build konfigürasyonu
├── main.cpp                    # Giriş noktası, QApplication
│
├── MainWindow.h / .cpp         # Ana pencere (~950 satır)
│   ├── Frameless window + custom QPainter
│   ├── Altın parçacık animasyonu (timerEvent)
│   ├── Tüm UI bileşenleri ve signal/slot bağlantıları
│   └── closeEvent → tray'e minimize
│
├── FantasyButton.h / .cpp      # Custom-painted QPushButton
│   └── 5 stil: Play, Quit, Menu, Action, WindowCtrl
│
├── PatchManager.h / .cpp       # Patch orkestratörü
│   ├── manifest.json çekme ve parse etme
│   ├── Lokal dosya SHA-256 doğrulama
│   └── İndirme tetikleme
│
├── DownloadManager.h / .cpp    # HTTP dosya indirme
│   ├── Sıralı kuyruk (sequential queue)
│   ├── 3× otomatik retry (1.5s aralıklı)
│   └── İndirme sonrası SHA-256 doğrulama
│
├── HashUtils.h / .cpp          # SHA-256 hash hesaplama
│   └── 64KB chunk'lı QCryptographicHash
│
├── LauncherConfig.h / .cpp     # Persistent konfigürasyon
│   └── QSettings INI formatı (launcher.ini)
│
├── SettingsDialog.h / .cpp     # Ayarlar diyaloğu
│   └── Frameless, dark-fantasy temalı QDialog
│
├── ServerStatus.h / .cpp       # Sunucu durumu izleme
│   └── HTTP HEAD request, 30s polling
│
├── TrayManager.h / .cpp        # Sistem tepsisi
│   ├── Tray ikonu + sağ-tık menüsü
│   ├── Balloon bildirimler
│   └── Çift-tık ile geri getirme
│
├── NewsPanel.h / .cpp          # Haber/changelog paneli
│   ├── Uzaktan JSON haber çekme
│   └── Kart bazlı scrollable görünüm
│
├── LauncherLog.h / .cpp        # Dosya loglama
│   └── Thread-safe, launcher.log
│
├── assets/
│   └── README.md               # Asset dökümanı (bu dosya)
│
├── test_server/                 # Lokal test dosyaları
│   ├── patch/
│   │   ├── manifest.json        # v1.0.0, 3 test dosyası + SHA-256
│   │   └── files/               # İndirilebilir oyun dosyaları
│   │       ├── bin/GameClient.exe
│   │       ├── data/config.dat
│   │       └── data/world.dat
│   └── news.json                # 3 örnek haber (patch/event/info)
│
├── test_server_app/             # .NET 10 statik dosya sunucusu
│   ├── Program.cs               # ASP.NET Core minimal API
│   └── test_server_app.csproj   # net10.0 Web SDK projesi
│
└── start_test_server.ps1        # PowerShell test sunucusu script'i
```

**Toplam: 30+ dosya** (12 .cpp + 11 .h + CMakeLists.txt + test altyapısı)

---

## 🏗 Mimari

```
┌─────────────┐    ┌──────────────┐    ┌─────────────────┐
│ MainWindow  │───▶│ PatchManager │───▶│ DownloadManager │
│  (UI/Paint) │    │  (Manifest)  │    │  (HTTP Queue)   │
└──────┬──────┘    └──────────────┘    └────────┬────────┘
       │                                        │
       │  ┌──────────────┐                      ▼
       ├─▶│ ServerStatus │          ┌──────────────────┐
       │  │  (HEAD poll) │          │    HashUtils      │
       │  └──────────────┘          │  (SHA-256 verify) │
       │                            └──────────────────┘
       │  ┌──────────────┐
       ├─▶│ TrayManager  │
       │  │  (Sys Tray)  │
       │  └──────────────┘
       │
       │  ┌──────────────┐    ┌────────────────┐
       ├─▶│  NewsPanel   │    │ LauncherConfig │
       │  │ (JSON fetch) │    │ (launcher.ini) │
       │  └──────────────┘    └────────────────┘
       │
       └─▶ FantasyButton (custom paint)
           SettingsDialog (config UI)
           LauncherLog (file logging)
```

**Signal/Slot akışı:**
1. `MainWindow` → `PatchManager::checkForUpdates()`
2. `PatchManager` → `manifestLoaded` signal → UI güncelleme
3. `PatchManager` → `DownloadManager::downloadFiles()` tetikleme
4. `DownloadManager` → `overallProgress` / `allFinished` → UI güncelleme
5. `ServerStatus` → `statusChanged` signal → yeşil/kırmızı nokta
6. `TrayManager` → `showRequested` / `quitRequested` signals

---

## ✨ Özellikler

### 🎨 Arayüz
- **Frameless pencere** (1100×700) — özel QPainter ile çizim
- **Dark-fantasy teması** — gradient arka plan, vignette, altın köşe süsleri, filigran çizgileri
- **Yüzen altın parçacıklar** — 40 partikül, ~30fps timerEvent animasyonu
- **Custom FantasyButton** — 5 farklı stil, hover/pressed/disabled efektleri

### 📦 Patch Sistemi
- **Manifest tabanlı** — `manifest.json` → dosya listesi + SHA-256 hash
- **Lokal doğrulama** — Değişmeyen dosyalar atlanır
- **Gerçek HTTP indirme** — Sequential queue, byte bazlı progress
- **3× otomatik retry** — 1.5 saniye aralıklı, hash doğrulama sonrası
- **Retry butonu** — Başarısız durumda manuel yeniden deneme

### 🌐 Ağ
- **Sunucu durumu** — 30 saniyede bir HEAD request ile kontrol
- **Haber paneli** — Sunucudan JSON formatında haber çekme
- **Konfigüre edilebilir URL'ler** — Tüm endpoint'ler `launcher.ini`'den

### 🖥 Sistem
- **Sistem tepsisi** — Kapatma tray'e minimize eder, çift-tık geri getirir
- **Persistent ayarlar** — `launcher.ini` ile tüm tercihler korunur
- **Dosya loglama** — `launcher.log` ile debug bilgileri
- **Ayarlar diyaloğu** — Runtime'da URL, yol ve davranış değişikliği

---

## ⚙ Konfigürasyon (launcher.ini)

İlk çalıştırmada otomatik oluşturulur. Tüm değerlerin varsayılanları vardır:

```ini
[Patch]
ManifestUrl=https://example.com/patch/manifest.json
BaseDownloadUrl=https://example.com/patch/files/

[Game]
Directory=C:/Users/Ozan/.../game
Executable=bin/MMORPGClient.exe

[Links]
Website=https://example.com
Forum=https://forum.example.com
Social=https://discord.gg/example
Vote=https://example.com/vote
Support=https://example.com/support
NewsUrl=https://example.com/launcher/news.json

[Behavior]
MinimizeOnPlay=true
ShowPatchNotes=true

[State]
LastKnownVersion=
```

### Ayar Açıklamaları

| Anahtar            | Açıklama                                             |
|--------------------|------------------------------------------------------|
| `ManifestUrl`      | Güncelleme manifest dosyasının tam URL'si             |
| `BaseDownloadUrl`  | Dosyaların indirildiği temel URL (sonunda `/`)        |
| `Directory`        | Oyun dosyalarının bulunduğu klasör                    |
| `Executable`       | Oyun exe'sinin Directory'ye göre göreli yolu          |
| `MinimizeOnPlay`   | `true`: oyun açılınca minimize, `false`: launcher kapanır |
| `ShowPatchNotes`   | `false`: patch paneli gizlenir                        |
| `NewsUrl`          | Haber JSON endpoint'i                                 |

---

## 🌐 Sunucu Tarafı Gereksinimler

### manifest.json Formatı

Patch sunucusunun `ManifestUrl` adresinde şu formatı sunması gerekir:

```json
{
    "version": "1.2.3",
    "files": [
        {
            "path": "bin/GameClient.exe",
            "size": 15728640,
            "hash": "a1b2c3d4e5f6..."
        },
        {
            "path": "data/maps/world.dat",
            "size": 52428800,
            "hash": "f6e5d4c3b2a1..."
        }
    ]
}
```

| Alan     | Tip    | Açıklama                        |
|----------|--------|---------------------------------|
| `version`| string | Sürüm numarası (gösterim için)  |
| `path`   | string | Dosyanın göreli yolu             |
| `size`   | int    | Byte cinsinden dosya boyutu      |
| `hash`   | string | SHA-256 hex hash (küçük harf)    |

### news.json Formatı

```json
{
    "news": [
        {
            "title": "Yeni Harita: Karanlık Orman",
            "date": "2025-01-15",
            "body": "Yeni harita eklendi! Seviye 50+ oyuncular için...",
            "type": "patch"
        },
        {
            "title": "Hafta Sonu Etkinliği",
            "date": "2025-01-10",
            "body": "2x XP hafta sonu başladı!",
            "type": "event"
        }
    ]
}
```

| `type` Değeri | Kart Rengi       |
|---------------|------------------|
| `"patch"`     | Yeşil (`#7bc86c`) |
| `"event"`     | Altın (`#d4af37`) |
| `"info"`      | Krem (varsayılan) |

---

## 🎨 Asset Dosyaları

`assets/` klasörüne aşağıdaki görselleri yerleştirin. **Tümü opsiyoneldir** — yoksa launcher gradient arka plan ve boş alanlar kullanır.

| Dosya                 | Görev                                | Boyut          |
|-----------------------|--------------------------------------|----------------|
| `background.jpg`      | Tam pencere arka plan görseli        | 1100 × 700 px  |
| `character.png`       | Sağ panel karakter artwork           | 260 × 220 px   |
| `icon.png`            | Sistem tepsisi ikonu                 | 64 × 64 px     |
| `icon_website.png`    | Sol menü ikon — Website              | 18 × 18 px     |
| `icon_forum.png`      | Sol menü ikon — Forum                | 18 × 18 px     |
| `icon_social.png`     | Sol menü ikon — Social               | 18 × 18 px     |
| `icon_vote.png`       | Sol menü ikon — Vote                 | 18 × 18 px     |

### Renk Paleti

Asset'lerinizi bu tonlara uygun hazırlayın:

| Kullanım       | Renkler                           |
|----------------|-----------------------------------|
| Koyu arka plan | `#0a0e07`, `#14120a`              |
| Ahşap/çerçeve  | `#5a4a2a`, `#8b7355`              |
| Altın vurgular | `#c8a850`, `#d4af37`, `#f0d878`   |
| Yeşil parıltı  | `#3a6b2a`, `#4a8c3f`, `#7bc86c`   |
| Krem yazı      | `#e8dcc8`, `#c8b898`              |
| Kırmızı (hata) | `#8b2020`, `#c04040`              |

---

## 🔍 Sorun Giderme

### "Qt6Widgets.dll bulunamadı" hatası

```powershell
# windeployqt6 ile DLL'leri kopyalayın
& "C:\Qt\6.11.0\msvc2022_64\bin\windeployqt6.exe" build\Release\HomecLauncher.exe
```

### "Cannot reach update server" hatası

- `launcher.ini` → `[Patch] ManifestUrl` değerini kontrol edin
- Sunucunuzun `manifest.json` döndürdüğünden emin olun
- İnternet bağlantınızı kontrol edin

### Build hataları — "most vexing parse"

Qt 6.11+ ile `QNetworkRequest req(QUrl(variable))` ifadesi derleyici tarafından fonksiyon bildirimi olarak yorumlanır. Çözüm:

```cpp
// ❌ Yanlış (most vexing parse)
QNetworkRequest req(QUrl(m_url));

// ✅ Doğru (brace initialization)
QUrl url{m_url};
QNetworkRequest req{url};
```

### Build hataları — "setTransferTimeout"

Qt 6.8+ sürümünde `setTransferTimeout(int)` deprecated edildi:

```cpp
// ❌ Eski (deprecated)
req.setTransferTimeout(5000);

// ✅ Yeni (Qt 6.8+)
req.setTransferTimeout(std::chrono::milliseconds{5000});
```

### Launcher kapanmıyor

`MinimizeOnPlay=true` ise X butonu tray'e minimize eder.
Tamamen kapatmak için:
- Alt barda **QUIT** butonuna tıklayın
- Veya sistem tepsisinde sağ-tık → **Quit**

### Log dosyası nerede?

`launcher.log` exe'nin yanında oluşturulur:
```
build/Release/launcher.log
```

---

## 🧪 Lokal Test Ortamı

Launcher'ı gerçek bir sunucu olmadan test etmek için dahili test altyapısı mevcuttur.

### Test Dosya Yapısı

```
test_server/
├── patch/
│   ├── manifest.json                # Versiyon + dosya listesi + SHA-256 hash
│   └── files/                       # Launcher'ın indireceği dosyalar
│       ├── bin/GameClient.exe       # Örnek oyun exe (74 byte)
│       ├── data/config.dat          # Örnek konfigürasyon (55 byte)
│       └── data/world.dat           # Örnek harita verisi (51 byte)
└── news.json                        # 3 haber kartı (patch/event/info)

test_server_app/
├── Program.cs                       # .NET 10 ASP.NET Core minimal API
└── test_server_app.csproj           # net10.0 Web SDK
```

### Test Sunucusunu Başlatma

**Yöntem 1 — .NET 10 Sunucusu (önerilen):**

```powershell
cd C:\Users\Ozan\source\repos\homecPhysc\Homec.Launcher
dotnet run --project test_server_app
```

**Yöntem 2 — PowerShell Script (Python / .NET HttpListener fallback):**

```powershell
.\start_test_server.ps1
```

Her iki yöntem de `http://localhost:8080` üzerinde sunucu başlatır.

### Sunucu Endpoint'leri

| Endpoint | Açıklama |
|----------|----------|
| `GET /patch/manifest.json` | Güncelleme manifest dosyası |
| `GET /patch/files/bin/GameClient.exe` | Oyun exe dosyası |
| `GET /patch/files/data/config.dat` | Konfigürasyon dosyası |
| `GET /patch/files/data/world.dat` | Harita verisi |
| `GET /news.json` | Haber paneli JSON'u |

### launcher.ini (Test Konfigürasyonu)

`build/Release/launcher.ini` test için önceden yapılandırılmıştır:

```ini
[Patch]
ManifestUrl=http://localhost:8080/patch/manifest.json
BaseDownloadUrl=http://localhost:8080/patch/files/

[Game]
Directory=game
Executable=bin/GameClient.exe

[Links]
NewsUrl=http://localhost:8080/news.json

[Behavior]
MinimizeOnPlay=true
ShowPatchNotes=true
```

### Adım Adım Test Akışı

1. **Sunucuyu başlatın:**
   ```powershell
   dotnet run --project test_server_app
   ```
   Konsolda `Serving from: ...\test_server` ve endpoint listesi görünür.

2. **Endpoint'leri doğrulayın** (opsiyonel):
   ```powershell
   Invoke-WebRequest http://localhost:8080/patch/manifest.json
   Invoke-WebRequest http://localhost:8080/news.json
   ```

3. **Launcher'ı çalıştırın:**
   ```powershell
   .\build\Release\HomecLauncher.exe
   ```

4. **Beklenen davranış:**
   - Launcher açılır, manifest.json'u çeker → `v1.0.0, 3 dosya`
   - Lokal hash kontrolü yapılır → dosyalar yoksa indirme başlar
   - 3 dosya `build/Release/game/` altına indirilir
   - SHA-256 doğrulaması geçer → "Patch complete: success"
   - Haber panelinde 3 kart görünür (yeşil/altın/krem)
   - Sunucu konsolunda `200 OK` logları görünür

5. **Logları kontrol edin:**
   ```
   build/Release/launcher.log
   ```

### Yeni Test Dosyası Ekleme

Manifest'e yeni dosya eklemek için:

1. Dosyayı `test_server/patch/files/` altına koyun
2. SHA-256 hash'ini hesaplayın:
   ```powershell
   (Get-FileHash -Algorithm SHA256 "test_server\patch\files\yeni_dosya.dat").Hash.ToLower()
   ```
3. `test_server/patch/manifest.json` dosyasına ekleyin:
   ```json
   {
       "path": "yeni_dosya.dat",
       "size": 1234,
       "hash": "hesaplanan_sha256_hash"
   }
   ```
4. Launcher'ı yeniden başlatın — yeni dosya otomatik indirilir.

---

## 🚀 Gerçek Sunucuya Geçiş

Lokal test ortamından gerçek sunucuya geçiş için **kod değişikliği gerekmez** — sadece `launcher.ini` URL'leri ve sunucu dosyaları.

### 1. launcher.ini Güncelleme

```ini
# ── Lokal test (varsayılan) ──────────────────────
[Patch]
ManifestUrl=http://localhost:8080/patch/manifest.json
BaseDownloadUrl=http://localhost:8080/patch/files/

[Links]
NewsUrl=http://localhost:8080/news.json

# ── Gerçek sunucu (örnek) ────────────────────────
[Patch]
ManifestUrl=https://patch.homeconline.com/manifest.json
BaseDownloadUrl=https://patch.homeconline.com/files/

[Links]
NewsUrl=https://api.homeconline.com/news.json
```

> **Not:** Ayarlar diyaloğundan da (⚙ butonu) runtime'da değiştirebilirsiniz.

### 2. Sunucuya Yüklenmesi Gereken Dosyalar

| Sunucu Yolu | İçerik | Açıklama |
|---|---|---|
| `/manifest.json` | JSON | Versiyon + dosya listesi + SHA-256 hash |
| `/files/bin/GameClient.exe` | Binary | Gerçek oyun executable |
| `/files/data/*.dat` | Binary | Harita, konfigürasyon vb. oyun verileri |
| `/news.json` | JSON | Haber kartları (patch/event/info) |

### 3. manifest.json Hazırlama

Her güncelleme için:

1. Değişen dosyaları sunucuya yükleyin (`/files/` altına)
2. Her dosyanın SHA-256 hash'ini hesaplayın:
   ```powershell
   (Get-FileHash -Algorithm SHA256 "dosya.exe").Hash.ToLower()
   ```
3. `manifest.json`'u güncelleyin:
   ```json
   {
       "version": "1.2.0",
       "files": [
           {
               "path": "bin/GameClient.exe",
               "size": 52428800,
               "hash": "a1b2c3d4..."
           }
       ]
   }
   ```
4. Launcher otomatik olarak değişen dosyaları tespit edip indirir.

### 4. Güncelleme Akışı

```
Kullanıcı launcher'ı açar
        │
        ▼
manifest.json çekilir (ManifestUrl)
        │
        ▼
Lokal dosyalar SHA-256 ile karşılaştırılır
        │
        ├── Eşleşen dosyalar → atlanır
        └── Farklı/eksik dosyalar → BaseDownloadUrl'den indirilir
                │
                ▼
        İndirme sonrası SHA-256 doğrulama
                │
                ├── Başarılı → PLAY aktif
                └── Başarısız → 3× otomatik retry
```

### 5. Sunucu Gereksinimleri

- **Statik dosya sunucusu** yeterlidir (Nginx, Apache, CDN, Azure Blob Storage vb.)
- HTTPS önerilir (launcher HTTP de destekler)
- `manifest.json` için **cache-control: no-cache** header'ı önerilir
- Dosya boyutu limiti yoktur — launcher byte bazlı progress gösterir

### 6. Örnek Nginx Konfigürasyonu

```nginx
server {
    listen 443 ssl;
    server_name patch.homeconline.com;

    root /var/www/patch;

    # manifest.json her zaman güncel olsun
    location = /manifest.json {
        add_header Cache-Control "no-cache, no-store";
    }

    # Oyun dosyaları cache'lenebilir (hash ile doğrulanıyor)
    location /files/ {
        add_header Cache-Control "public, max-age=86400";
    }
}
```

```nginx
server {
    listen 443 ssl;
    server_name api.homeconline.com;

    location = /news.json {
        add_header Cache-Control "no-cache";
        root /var/www/api;
    }
}
```

---

## 📝 Lisans

Bu proje Homec Online MMORPG projesinin bir parçasıdır.
