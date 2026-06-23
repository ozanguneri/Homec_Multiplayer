# Homec Terrain Editor — Kullanım Kılavuzu

GPU hızlandırmalı (D3D11 + tessellation) terrain editör. Dear ImGui tabanlı arayüz.

---

## 1. Hızlı Başlangıç

1. **Preset** seç (örn. `512 x 512`) → veya `Width` / `Height` slider'larını ayarla.
2. Sol paneldeki **MAP** bölümünden **Create** butonuna bas.
3. Ortadaki canvas'ta düz çim zemin belirir → fırçalar artık aktif.
4. **BRUSH** bölümünden bir fırça seç (örn. `Mountain`), sol tıkla + sürükle → terrain'i şekillendir.
5. Üst toolbar'dan **Save** → harita `Maps/<isim>/` klasörüne yazılır.

> **NOT:** Save butonu artık her zaman üzerine yazar (overwrite). Onay penceresi yoktur — istemeden kaydetme yapma.

---

## 2. Üst Toolbar

| Buton | İşlev |
|-------|-------|
| **New** | Mevcut Width/Height ile yeni boş harita oluşturur |
| **Open** | Saved Maps listesindeki seçili haritayı yükler |
| **Save** | Aktif haritayı diske yazar (overwrite) |
| **Undo** | Son fırça vuruşunu geri alır (Ctrl+Z) |
| **Smooth All** | Tüm haritada 4 pass global yumuşatma |
| **Fill Grass** | Tüm zemini çim layer'ı ile boyar |
| **Reset Camera** | Kamerayı haritanın merkezine taşır |
| **Settings** | Ayarlar dialog'u (export klasörü, player scale, water level, layer tile'ları) |
| **About** | Sürüm bilgisi |

---

## 3. Sol Panel — Bölümler

### MAP
- **Map Name**: Kayıt ismi.
- **Preset / Width / Height**: Yeni harita boyutu.
- **Saved Maps**: Diskteki haritalar — tıklayınca yüklenir.
- **Create / Save / Load / Refresh**: Harita CRUD işlemleri.
- **Export R16 / Pack / Normal / Slope**: Sidecar dışa aktarımları.
- **Load Splat...**: Harici RGBA splatmap yükler (yüklenirse splat editing kilitlenir). *(Bkz. Bölüm 12)*

### BRUSH
- **Aktif fırça**: Raise, Lower, Smooth, Lake, Mountain, River, Road, Plateau, Lift, Flatten, Noise.
- **Shape**: Circle / Square / Diamond / Ellipse / Trapezoid.
- **Size / Strength / Target Height**: Slider'lar.
- **Pick Target**: ALT + canvas tıklama → o pikselin yüksekliğini Target'a kopyalar.

### TOOL OPTIONS
Aktif fırçaya göre dinamik (Mountain → Peak/Curve, River → Width/Depth/BankSoft, Lake → Radius/Depth/BasinSoft, vb.).

### VIEW
- **Wireframe (F2)**, **Show Minimap**, **Tessellation LOD (F3)**, **Chunk Grid Overlay**.
- **Debug Mode**: Off / Height Bands / Slope Shading.
- **Player Scale**, **Water Level**.

### TERRAIN TEXTURE
- **Active Layer** (0..9): Hangi layer'a boyanacak.
- **Texture Library**: Disk'teki texture'ları listeler → `Assign to Layer` ile aktif layer'a atar.
- **Tile (world units / repeat)**: Layer'ın tile boyutu (metre).
- **Refresh**: Texture klasörünü yeniden tarar.

### ACTIONS
- **Undo**, **Autosave 60s**, **Save Settings**, **Open Settings**.
- **Export Folder**: Harita paketleri buraya yazılır.

---

## 4. Klavye Kısayolları

| Tuş | İşlev |
|-----|-------|
| `Q` / `W` / `E` | Raise / Lower / Smooth |
| `R` / `T` | Lake / Mountain |
| `Y` / `U` | River / Road |
| `P` / `L` | Plateau / Lift Plateau |
| `F` / `N` | Flatten / Noise |
| `F2` | Wireframe toggle |
| `F3` | Tessellation toggle |
| `F4` / `F5` | Debug Height / Debug Slope |
| `Ctrl+Z` | Undo |
| `ALT + Sol Tık` | Target height pick |

---

## 5. Mouse

| Aksiyon | İşlev |
|---------|-------|
| Sol tık + sürükle | Aktif fırçayı uygula |
| Sağ tık + sürükle | Kamerayı döndür (yaw / pitch) |
| Orta tık (veya Shift+Sağ) + sürükle | Kamerayı yer düzleminde kaydır (pan) |
| Mouse Wheel | Yakınlaş / uzaklaş |
| Ctrl + Wheel | Hassas zoom |

---

## 6. Export — Map Pack

`Export Pack` butonu seçili klasör altında `Maps/<isim>/` oluşturur ve içine şunları yazar:

- `heightmap.png` — 16-bit gri yükseklik
- `splatmap.png` — Layer 1..9 birleşim maskesi
- `colormap.png` — 24-bit BGR (renderer diffuse'u)
- `watermask.png` — Water level altındaki pikseller
- `walkmask.png` — Yürünebilir pikseller (su değil + slope ≤ 45°)
- `slopemap.png` — Eğim haritası
- `map.json` — Sahne tanımı (spawn, lights, entities, weather, vb.)
  - `terrain.layerTextures` ilk 8 terrain layer'ının texture dosyası ve tile bilgisini yazar; runtime splat shader bu listeyi okuyup oyun içinde gerçek zemin dokularını metre bazlı tile ölçeğiyle blend eder.
  - Layer texture dosyaları map klasörüne kopyalanır; böylece export pack başka makineye taşınsa da zemin dokuları kaybolmaz.
  - `weather.fogColor`, `fogStart`, `fogEnd` ada/survival atmosferi için export edilir.
  - Export status satırı `no-layer-textures`, `painted-layer-missing-texture`, `spawn-near-water`, `water-level-outside-height-range` gibi kalite uyarılarını özetler.

---

## 7. Sidecar Formatları

### `.nrm` (Normal map)
```
char[4]  "NRM1"
uint32   width
uint32   height
uint8[3] (n*0.5+0.5)*255  per pixel, row-major
```

### `.r8` (Slope)
```
char[4]  "SLP1"
uint32   width
uint32   height
uint8    saturate(1 - normal.y) * 255  per pixel
```

### `.r16` (Raw heightmap)
- Header'sız, `width*height*uint16` (little-endian), min..max → 0..65535 normalize.

---

## 8. Texture Klasörü

Editör başlangıçta şu yollardan birini arar:

1. `<repo>/Homec.Renderer/assets/Textures/Ground/`  *(öncelikli)*
2. `<repo>/Homec.TerrainEditor/Textures/`

Bulunamazsa `.exe` yanında `Textures/` klasörü oluşturur.

Desteklenen formatlar: `.png`, `.jpg`, `.jpeg`, `.bmp`, `.tga`, `.tif`, `.tiff`.

---

## 9. Ayarlar Dosyası

`<exe>/settings.txt` — `key=value` satırları. İçerikler:

- `exportDir`, `playerScale`, `waterLevel`
- `brushSize`, `brushStrength`, `autosave`, `tessellation`, `wireframe`
- `activeLayer`
- `tool*` parametreleri (Falloff, NoiseAmp, MtnPeak, RoadWidth, LakeRadius, vb.)
- `layerFile<i>`, `layerTile<i>` (i = 0..9)

Düzenleme sonrası `Save Settings` butonu / Ctrl+Z dışı her etkileşim → otomatik yazılır.

---

## 10. Sık Karşılaşılan Sorunlar

| Belirti | Çözüm |
|---------|-------|
| Save butonu programı kapatıyordu | **Düzeltildi.** Artık Save mid-frame Win32 modal açmıyor. |
| Settings / Export / Load Splat butonları crash atıyordu | **Düzeltildi.** Bu çağrılar artık ImGui frame bittikten sonra çalıştırılıyor (deferred action queue). |
| Yüklenen splatmap üzerine boyayamıyorum | Harici splat yüklendiğinde editing kilitlenir. `New` veya başka harita yüklemek kilidi açar. |
| Texture combo boş | `Refresh` bas; `Textures/` klasörünün doğru yerde olduğunu kontrol et. |
| Map çok düz / tek renk görünüyor | En az bir layer texture ata ve boyalı layer'ları kontrol et. Export Pack artık layer texture dosyalarını map klasörüne kopyalar; runtime'da zemin dokuları eksikse `terrain.layerTextures` yollarını kontrol et. |

---

## 12. Load Splat — Harici Splatmap Yükleme

### Ne işe yarar?

Photoshop / Substance Painter / GIMP gibi harici araçlarda **elle çizilmiş** bir RGBA splatmap'i editöre aktarmanı sağlar. Editör bu dosyayı okur, Layer 0–3'e kanal kanal yükler ve GPU'ya gönderir. Terrain'in boyalı görünümü anında güncellenir.

### Kanal → Layer eşlemesi

| PNG kanalı | Editör Layer'ı |
|-----------|---------------|
| **R** (kırmızı) | Layer 0 |
| **G** (yeşil) | Layer 1 |
| **B** (mavi) | Layer 2 |
| **A** (alfa) | Layer 3 |

> Layer 4–9 bu yüklemeden etkilenmez; sıfırlanır.

### Adım adım kullanım

1. Harici araçta haritanla **aynı boyutta** (örn. 512×512) bir RGBA PNG hazırla.  
   - Kırmızı kanal → çim alanları  
   - Yeşil kanal → kum / toprak  
   - Mavi kanal → kaya  
   - Alfa kanal → yol  
2. Editörde haritanı aç veya oluştur (boyut eşleşmesi **zorunlu**).
3. Sol panelde **MAP → Load Splat...** butonuna bas → dosya seç.
4. Splatmap yüklenir; terrain üstünde layer renkleri hemen görünür.

### Kısıtlamalar (Splat Lock)

Harici splat yüklendikten sonra:

| Engellenen işlem | Neden |
|-----------------|-------|
| Fırçayla layer boyama (G tuşu) | Harici dosyayla çakışır |
| Fill Grass | Tüm maskeyi sıfırlar |
| Layer → Assign (zaten boyalı slot) | Veri kaybı riskini önler |

**Kilidi kaldırmak için:** `New` ile yeni harita oluştur ya da başka bir haritayı `Load` et. Splat lock otomatik sıfırlanır.

### Boyut uyuşmazlığı hatası

```
Splat size mismatch: image 1024x1024, map 512x512
```

PNG'nin boyutu haritanla **piksel piksel** aynı olmalı. Farklıysa Photoshop/GIMP'te `Image → Scale Image` ile eşitle.

### Tipik workflow

```
Substance Painter'da 512×512 RGBA PNG hazırla
  → Editörde 512×512 harita oluştur
  → MAP → Load Splat... → dosyayı seç
  → Layer 0..3'e texture ata (Terrain Texture paneli)
  → Export Pack → colormap.png'de karışım görünür
```

---

## 13. Sürüm 2 — Fullscreen + dGPU + Mesh Density

Editör başlangıç davranışı ve render kalitesi yükseltildi:

### Tam ekran (borderless)
- Pencere artık `WS_OVERLAPPEDWINDOW` + `SW_SHOWMAXIMIZED` yerine **`WS_POPUP` + primary monitor rect** ile açılır.
- Title bar yoktur, tüm monitör kullanılır. Kapatmak için `Alt+F4`.
- Çoklu monitör: Şu anda **birincil** monitöre kilitli (`MONITOR_DEFAULTTOPRIMARY`). Başka ekranda açılması istenirse `wWinMain` içindeki `MonitorFromPoint(...)` çağrısı düzenlenir.

### Discrete GPU (dGPU) zorlaması
İki katman:
1. **DLL export hint'leri** (proses başlangıcında driver okur):
   - `NvOptimusEnablement = 1` → NVIDIA Optimus
   - `AmdPowerXpressRequestHighPerformance = 1` → AMD Enduro / PowerXpress
2. **Adapter enumeration** (`GpuRenderer::Init`):
   - `IDXGIFactory1::EnumAdapters1` ile tüm adapter'lar listelenir.
   - `DXGI_ADAPTER_FLAG_SOFTWARE` (Microsoft Basic Render Driver) atlanır.
   - `DedicatedVideoMemory` en yüksek olan seçilir → `D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, ...)`.
   - Hiçbir adapter bulunamazsa `HARDWARE` → `WARP` fallback zinciri devreye girer.

Hibrit laptoplarda (iGPU + dGPU) editör artık iGPU'ya düşmez. Tessellation ve splat sampling dGPU üzerinde çalışır.

### Daha yoğun mesh + tessellation
| Parametre | Eski | Yeni |
|-----------|------|------|
| `GridN` (base mesh side verts) | 192 | **320** |
| Tess factor — uzak/yakın LOD curve | 1..16 | 1..**32** |
| Tess factor — fırça yakını boost | 32 | **64** |
| `[maxtessfactor]` | 64 | 64 (değişmedi) |

Sonuç: ~2.7× daha fazla base vertex + 2× daha agresif tessellation. Minecraft tarzı blok görüntüsü ortadan kalkar; özellikle dağ yamaçları ve fırça etkileşim bölgesi yumuşar.

> **NOT:** Blocky görüntü daha çok `Homec.Renderer` (oyun istemcisi) tarafından üretilen export edilmiş haritada görünür. Editör in-preview mesh'i zaten tessellate'liydi; bu sürümde her ikisi için de yoğunluk arttırıldı.

### Performans
- 320×320 grid + tess factor 32 hibrit dGPU üzerinde 60+ FPS hedefi tutar.
- Düşük profil GPU'da `View → Tessellation LOD (F3)` ile tess kapatılabilir.

---

## 14. Mimari Notu

ImGui frame içinde (`NewFrame()` ↔ `Render()` arası) **asla** Win32 modal API çağrılmaz (`MessageBoxA`, `GetOpenFileNameA`, `GetSaveFileNameA`, `SHBrowseForFolderA`, `EnableWindow` ile kurulan modal HWND). Bu API'ler kendi mesaj döngülerini pompalar → canvas'a `WM_PAINT` re-fire → `ImGui_ImplDX11_NewFrame` re-entry → assertion / silent crash.

Çözüm: `DrawEditorUI.inl` içindeki `DeferAction(fn)` ile kuyruğa eklenir; `CanvasProc::WM_PAINT`'te `ImGui::Render()` döndükten sonra `RunDeferredEditorActions()` boşaltır.

---
