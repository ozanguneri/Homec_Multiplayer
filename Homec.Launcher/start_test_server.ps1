# ═══════════════════════════════════════════════════════════
#  Homec Launcher — Lokal Test Sunucusu
#  Python 3 ile basit HTTP sunucusu başlatır.
#  Kullanım:  .\start_test_server.ps1
#  Durdurmak: Ctrl+C
# ═══════════════════════════════════════════════════════════

$port = 8080
$root = Join-Path $PSScriptRoot "test_server"

if (!(Test-Path $root)) {
    Write-Host "HATA: test_server klasoru bulunamadi!" -ForegroundColor Red
    exit 1
}

Write-Host ""
Write-Host "========================================" -ForegroundColor Yellow
Write-Host "  Homec Launcher Test Sunucusu" -ForegroundColor Yellow
Write-Host "========================================" -ForegroundColor Yellow
Write-Host ""
Write-Host "  Dizin  : $root" -ForegroundColor Cyan
Write-Host "  Port   : $port" -ForegroundColor Cyan
Write-Host ""
Write-Host "  launcher.ini ayarlari:" -ForegroundColor Green
Write-Host "    ManifestUrl     = http://localhost:$port/patch/manifest.json" -ForegroundColor White
Write-Host "    BaseDownloadUrl = http://localhost:$port/patch/files/" -ForegroundColor White
Write-Host "    NewsUrl         = http://localhost:$port/news.json" -ForegroundColor White
Write-Host ""
Write-Host "  Durdurmak icin: Ctrl+C" -ForegroundColor DarkGray
Write-Host "========================================" -ForegroundColor Yellow
Write-Host ""

# Python ile HTTP sunucusu baslat (yoksa .NET fallback)
$hasPython = $false
try { python --version 2>$null; $hasPython = $true } catch {}

Push-Location $root
try {
    if ($hasPython) {
        python -m http.server $port
    }
    else {

    $listener = New-Object System.Net.HttpListener
    $listener.Prefixes.Add("http://localhost:$port/")
    $listener.Start()
    Write-Host "Sunucu dinliyor: http://localhost:$port/" -ForegroundColor Green

    try {
        while ($listener.IsListening) {
            $context = $listener.GetContext()
            $request = $context.Request
            $response = $context.Response

            $localPath = Join-Path $root ($request.Url.LocalPath.TrimStart('/'))

            if (Test-Path $localPath -PathType Leaf) {
                $bytes = [System.IO.File]::ReadAllBytes($localPath)
                $response.StatusCode = 200

                # Content-Type ayarla
                if ($localPath.EndsWith(".json")) {
                    $response.ContentType = "application/json"
                }
                $response.ContentLength64 = $bytes.Length
                $response.OutputStream.Write($bytes, 0, $bytes.Length)
                Write-Host "200 OK  : $($request.Url.LocalPath)" -ForegroundColor Green
            }
            else {
                $response.StatusCode = 404
                Write-Host "404 MISS: $($request.Url.LocalPath)" -ForegroundColor Red
            }
            $response.Close()
        }
    }
    finally {
        $listener.Stop()
    }
    }
}
finally {
    Pop-Location
}
