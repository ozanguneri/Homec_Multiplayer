# Homec Online - Geliþtirme Baþlatma Rehberi
# PowerShell ile çalýþtýr: .\start-dev.ps1

param(
    [switch]$DockerMode,    # PostgreSQL + Redis + ApiServer docker ile
    [switch]$ApiOnly,       # Sadece ApiServer baþlat
    [switch]$ServerOnly,    # Sadece GameServer baþlat
    [switch]$All            # Hepsini baþlat (tam lokal)
)

$RootDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$GameServerExe = "$RootDir\Homec.GameServer\x64\Debug\Homec.GameServer.exe"
$ApiServerDir  = "$RootDir\Homec.ApiServer"

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  Homec Online - Dev Launcher" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan

# ?? Docker modu: PostgreSQL + Redis + ApiServer ??????????????????
if ($DockerMode) {
    Write-Host "[Docker] PostgreSQL + Redis + ApiServer baslatiliyor..." -ForegroundColor Yellow
    Set-Location $RootDir
    docker-compose up -d
    Write-Host "[Docker] Hazir! ApiServer: http://localhost:5000" -ForegroundColor Green

    Write-Host ""
    Write-Host "[GameServer] Baslatiliyor..." -ForegroundColor Yellow
    if (Test-Path $GameServerExe) {
        Start-Process $GameServerExe -WindowStyle Normal
        Write-Host "[GameServer] Baslatildi. TCP :7777" -ForegroundColor Green
    } else {
        Write-Host "[GameServer] EXE bulunamadi: $GameServerExe" -ForegroundColor Red
        Write-Host "  -> Once Visual Studio'da Debug|x64 build alin" -ForegroundColor DarkYellow
    }
    exit
}

# ?? Tam lokal mod ????????????????????????????????????????????????
if ($All -or $ApiOnly) {
    Write-Host "[ApiServer] dotnet run baslatiliyor..." -ForegroundColor Yellow
    Start-Process powershell -ArgumentList "-NoExit", "-Command", "cd '$ApiServerDir'; dotnet run" -WindowStyle Normal
    Write-Host "[ApiServer] Baslatildi. http://localhost:5000" -ForegroundColor Green
    Start-Sleep -Seconds 3
}

if ($All -or $ServerOnly) {
    Write-Host "[GameServer] Baslatiliyor..." -ForegroundColor Yellow
    if (Test-Path $GameServerExe) {
        Start-Process $GameServerExe -WindowStyle Normal
        Write-Host "[GameServer] Baslatildi. TCP :7777" -ForegroundColor Green
    } else {
        Write-Host "[GameServer] EXE bulunamadi: $GameServerExe" -ForegroundColor Red
        Write-Host "  -> Once Visual Studio'da Debug|x64 build alin" -ForegroundColor DarkYellow
    }
}

if (-not $DockerMode -and -not $All -and -not $ApiOnly -and -not $ServerOnly) {
    Write-Host ""
    Write-Host "Kullanim:" -ForegroundColor White
    Write-Host "  .\start-dev.ps1 -DockerMode   # PostgreSQL+Redis+Api docker, GameServer lokal"
    Write-Host "  .\start-dev.ps1 -All           # Hepsi lokal (PostgreSQL manuel baslatilmis olmali)"
    Write-Host "  .\start-dev.ps1 -ApiOnly       # Sadece ApiServer"
    Write-Host "  .\start-dev.ps1 -ServerOnly    # Sadece GameServer"
    Write-Host ""
    Write-Host "Baslangic sirasi:" -ForegroundColor Yellow
    Write-Host "  1. PostgreSQL + Redis  (ya da: docker-compose up -d)"
    Write-Host "  2. Homec.ApiServer     (HTTP :5000)"
    Write-Host "  3. Homec.GameServer    (TCP  :7777)"
    Write-Host "  4. GameClient.exe      (son olarak)"
}
