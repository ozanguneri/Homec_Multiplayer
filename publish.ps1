# Homec Game Engine - Release Packaging Script
# Kullanim: .\publish.ps1

$ErrorActionPreference = "Stop"

$SolutionDir = $PSScriptRoot
$Config      = "Release"
$Platform    = "x64"
$OutputDir   = Join-Path $SolutionDir "publish"
$BuildDir    = Join-Path $SolutionDir "x64\$Config"

Write-Host "=== Homec Engine Release Build & Package ===" -ForegroundColor Cyan

# 1) Release build
Write-Host "`n[1/3] Building Release|x64..." -ForegroundColor Yellow
$msbuild = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
if (-not $msbuild) {
    Write-Host "MSBuild bulunamadi! Visual Studio Developer Command Prompt kullanin." -ForegroundColor Red
    exit 1
}

$sln = Get-ChildItem $SolutionDir -Filter "*.sln" | Select-Object -First 1
& $msbuild $sln.FullName /p:Configuration=$Config /p:Platform=$Platform /m /v:minimal
# Post-build xcopy uyarilari build'i basarisiz gosterebilir — EXE/DLL kontrolu yapalim
$gameExe = Get-ChildItem $BuildDir -Filter "GameClient.exe" -ErrorAction SilentlyContinue
$engineDll = Get-ChildItem $BuildDir -Filter "Homec.Engine.dll" -ErrorAction SilentlyContinue
$rendererDll = Get-ChildItem $BuildDir -Filter "Homec.Renderer.dll" -ErrorAction SilentlyContinue
if (-not $gameExe -or -not $engineDll -or -not $rendererDll) {
    Write-Host "Build basarisiz! Gerekli dosyalar olusturulamadi." -ForegroundColor Red
    if (-not $gameExe) { Write-Host "  EKSIK: GameClient.exe" -ForegroundColor Red }
    if (-not $engineDll) { Write-Host "  EKSIK: Homec.Engine.dll" -ForegroundColor Red }
    if (-not $rendererDll) { Write-Host "  EKSIK: Homec.Renderer.dll" -ForegroundColor Red }
    exit 1
}
Write-Host "Build basarili." -ForegroundColor Green

# 2) Publish klasorunu olustur
Write-Host "`n[2/3] Dosyalari kopyalaniyor -> $OutputDir" -ForegroundColor Yellow
if (Test-Path $OutputDir) { Remove-Item $OutputDir -Recurse -Force }
New-Item $OutputDir -ItemType Directory | Out-Null

# EXE ve DLL'leri kopyala
Copy-Item (Join-Path $BuildDir "GameClient.exe")     $OutputDir
Copy-Item (Join-Path $BuildDir "Homec.Engine.dll")    $OutputDir
Copy-Item (Join-Path $BuildDir "Homec.Renderer.dll")  $OutputDir

# vcpkg DLL'leri (assimp vb.)
Get-ChildItem $BuildDir -Filter "*.dll" | ForEach-Object {
    if ($_.Name -notin @("GameClient.exe","Homec.Engine.dll","Homec.Renderer.dll")) {
        Copy-Item $_.FullName $OutputDir
    }
}

# vcpkg'den eksik DLL'leri kopyala (assimp vb.)
$vcpkgBin = "C:\vcpkg\installed\x64-windows\bin"
if (Test-Path $vcpkgBin) {
    Get-ChildItem $vcpkgBin -Filter "*.dll" | ForEach-Object {
        $dst = Join-Path $OutputDir $_.Name
        if (-not (Test-Path $dst)) {
            Copy-Item $_.FullName $OutputDir
            Write-Host "  vcpkg: $($_.Name)" -ForegroundColor Gray
        }
    }
}

# Assets klasorunu kopyala
$assetsSrc = Join-Path $SolutionDir "Homec.Renderer\assets"
$assetsDst = Join-Path $OutputDir "Homec.Renderer\assets"
if (Test-Path $assetsSrc) {
    Copy-Item $assetsSrc $assetsDst -Recurse
    Write-Host "  Assets kopyalandi." -ForegroundColor Gray
}

# 2.5) Model dosyalarini sifrele
Write-Host "`n[2.5/4] Model dosyalari sifreleniyor..." -ForegroundColor Yellow

$KEY = [byte[]](
    0x3F,0xA7,0x12,0xD4,0x8B,0x5E,0xC1,0x76,0x29,0xF3,0x0E,0x94,0x4D,0xB8,0x67,0x1A,
    0xE5,0x38,0x7C,0x03,0xAF,0x62,0x9D,0x54,0x1B,0xE8,0x41,0xFC,0x87,0x2E,0x73,0xC9,
    0x05,0xDA,0x6F,0xB2,0x3D,0x90,0x4C,0xF7,0x18,0x63,0xAB,0x25,0x7E,0xD1,0x86,0x33,
    0xEA,0x5D,0xC8,0x07,0x92,0x4E,0xB3,0x68,0x1D,0xF0,0xA5,0x32,0x8F,0x44,0xD9,0x6E,
    0x23,0xB6,0x51,0x0C,0xE7,0x7A,0xCF,0x84,0x39,0xFE,0x43,0xA0,0x55,0x28,0xDD,0x92,
    0x4F,0xC4,0x79,0x16,0x8B,0xE2,0x37,0x6C,0xD1,0x04,0xAF,0x5B,0x20,0xF5,0xCA,0x7F,
    0x34,0x89,0xDE,0x61,0xB4,0x0B,0x56,0x9B,0x48,0xF3,0x1E,0xA3,0x78,0x2D,0xC2,0x65,
    0xBA,0x0F,0x54,0xD7,0x32,0x8D,0xE0,0x75,0x1A,0xCF,0x64,0xB9,0x3E,0x93,0x40,0xFD,
    0xA8,0x15,0x60,0xDB,0x2E,0x81,0xD6,0x4B,0xF6,0x19,0x6C,0xC1,0x36,0xEB,0x50,0xA5,
    0x7A,0x2F,0xC4,0x09,0xBC,0x51,0x0E,0xE3,0x96,0x43,0xF8,0xAD,0x22,0x77,0xCC,0x81,
    0x46,0xFB,0xB0,0x05,0xDA,0x8F,0x24,0x79,0xCE,0x13,0x68,0x3D,0x02,0xA7,0x5C,0x21,
    0xF6,0xBB,0x70,0xC5,0x38,0xED,0x52,0x07,0xBC,0x61,0xD4,0x99,0x4E,0xF3,0xA8,0x1D,
    0xC2,0x87,0x3C,0xF1,0x46,0x0B,0xD0,0x95,0x6A,0x2F,0xE4,0xB9,0x5E,0x23,0xD8,0x8D,
    0x72,0x37,0xCC,0x91,0x56,0x1B,0xE0,0xA5,0x4A,0x0F,0xC4,0x79,0x3E,0xF3,0xA8,0x5D,
    0x12,0xE7,0xBC,0x71,0x36,0xFB,0xC0,0x85,0x4A,0x1F,0xD4,0xA9,0x6E,0x33,0xF8,0xBD,
    0x82,0x47,0x0C,0xD1,0xB6,0x7B,0x40,0x05,0xCA,0x9F,0x74,0x39,0xFE,0xC3,0x88,0x4D
)
$MAGIC = [byte[]](0x48, 0x4D, 0x53, 0x48)

function Invoke-EncryptAsset([string]$path) {
    $bytes = [IO.File]::ReadAllBytes($path)
    if ($bytes.Length -ge 4 -and $bytes[0] -eq 0x48 -and $bytes[1] -eq 0x4D -and $bytes[2] -eq 0x53 -and $bytes[3] -eq 0x48) {
        Write-Host "  [ATLA] $([IO.Path]::GetFileName($path))" -ForegroundColor DarkGray
        return
    }
    $enc = New-Object byte[] $bytes.Length
    for ($i = 0; $i -lt $bytes.Length; $i++) {
        $enc[$i] = [byte]($bytes[$i] -bxor $KEY[$i % 256] -bxor ($i -band 0xFF))
    }
    [IO.File]::WriteAllBytes($path, ($MAGIC + $enc))
    Write-Host "  [OK]   $([IO.Path]::GetFileName($path))" -ForegroundColor Green
}

$modelsDir = Join-Path $assetsDst "Models"
if (Test-Path $modelsDir) {
    Get-ChildItem $modelsDir -Include "*.fbx","*.obj","*.gltf" -Recurse | ForEach-Object {
        Invoke-EncryptAsset $_.FullName
    }
} else {
    Write-Host "  Models klasoru yok, atlaniyor." -ForegroundColor DarkGray
}

# 3) Ozet
Write-Host "`n[3/4] Paketleme tamamlandi!" -ForegroundColor Green
$files = Get-ChildItem $OutputDir -Recurse -File
$totalMB = [math]::Round(($files | Measure-Object -Property Length -Sum).Sum / 1MB, 2)
Write-Host "  Konum : $OutputDir"
Write-Host "  Dosya : $($files.Count) dosya, $totalMB MB"
Write-Host "`nCalistirmak icin: .\publish\GameClient.exe" -ForegroundColor Cyan
