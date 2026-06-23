<#
.SYNOPSIS
Smoke-checks the 4-player co-op survival API discovery and game-server auth cap.

.DESCRIPTION
Verifies:
  - API /health is reachable, unless -SkipApi is supplied.
  - Authenticated API server/channel discovery, when -Token or -Username/-Password is supplied.
  - Game-server guest auth by holding ExpectedCap authenticated coop:<nickname> clients open.
  - The ExpectedCap+1 guest is rejected, disconnected, or refused.

The discovery endpoint is protected by JWT auth. Without credentials or a token, discovery is skipped
with a warning instead of failing the smoke run.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File .\scripts\smoke-coop-survival.ps1

.EXAMPLE
powershell -ExecutionPolicy Bypass -File .\scripts\smoke-coop-survival.ps1 `
  -ApiBaseUrl http://localhost:5000 `
  -GameHost 127.0.0.1 `
  -GamePort 7777 `
  -Username testuser `
  -Password testpass
#>

[CmdletBinding()]
param(
    [string]$ApiBaseUrl = "http://localhost:5000",
    [string]$GameHost = "127.0.0.1",
    [int]$GamePort = 7777,
    [int]$ExpectedCap = 4,
    [string]$Token = $env:HOMEC_JWT,
    [string]$Username = "",
    [string]$Password = "",
    [int]$ConnectTimeoutMs = 1500,
    [int]$ReadTimeoutMs = 3000,
    [int]$SettleDelayMs = 300,
    [switch]$SkipApi,
    [switch]$SkipTcpCap
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

if ($ExpectedCap -lt 1) {
    throw "ExpectedCap must be at least 1."
}

$ApiBaseUrl = $ApiBaseUrl.TrimEnd("/")

function Write-Step {
    param([string]$Message)
    Write-Host "[smoke] $Message"
}

function Write-Pass {
    param([string]$Message)
    Write-Host "[pass]  $Message" -ForegroundColor Green
}

function Write-WarnLine {
    param([string]$Message)
    Write-Host "[warn]  $Message" -ForegroundColor Yellow
}

function Write-Fail {
    param([string]$Message)
    Write-Host "[fail]  $Message" -ForegroundColor Red
}

function Invoke-Json {
    param(
        [Parameter(Mandatory = $true)][string]$Uri,
        [ValidateSet("GET", "POST")][string]$Method = "GET",
        [hashtable]$Headers = @{},
        [object]$Body = $null
    )

    $args = @{
        Uri = $Uri
        Method = $Method
        Headers = $Headers
        TimeoutSec = 8
    }

    if ($null -ne $Body) {
        $args.ContentType = "application/json"
        $args.Body = ($Body | ConvertTo-Json -Depth 8)
    }

    Invoke-RestMethod @args
}

function Connect-TcpClient {
    param(
        [Parameter(Mandatory = $true)][string]$HostName,
        [Parameter(Mandatory = $true)][int]$Port,
        [Parameter(Mandatory = $true)][int]$TimeoutMs
    )

    $client = [System.Net.Sockets.TcpClient]::new()
    $async = $client.BeginConnect($HostName, $Port, $null, $null)
    if (-not $async.AsyncWaitHandle.WaitOne($TimeoutMs)) {
        $client.Close()
        return $null
    }

    try {
        $client.EndConnect($async)
        $client.NoDelay = $true
        $client.ReceiveTimeout = $TimeoutMs
        $client.SendTimeout = $TimeoutMs
        return $client
    }
    catch {
        $client.Close()
        return $null
    }
    finally {
        $async.AsyncWaitHandle.Close()
    }
}

function Test-TcpClientAlive {
    param([System.Net.Sockets.TcpClient]$Client)

    if ($null -eq $Client -or -not $Client.Connected) {
        return $false
    }

    try {
        $socket = $Client.Client
        $remoteClosed = $socket.Poll(1000, [System.Net.Sockets.SelectMode]::SelectRead) -and $socket.Available -eq 0
        return -not $remoteClosed
    }
    catch {
        return $false
    }
}

function Read-Exact {
    param(
        [Parameter(Mandatory = $true)][System.Net.Sockets.NetworkStream]$Stream,
        [Parameter(Mandatory = $true)][int]$Length
    )

    $buffer = [byte[]]::new($Length)
    $offset = 0
    while ($offset -lt $Length) {
        try {
            $read = $Stream.Read($buffer, $offset, $Length - $offset)
        }
        catch {
            return $null
        }

        if ($read -le 0) {
            return $null
        }

        $offset += $read
    }

    return $buffer
}

function New-CoopAuthPacket {
    param([Parameter(Mandatory = $true)][string]$Nickname)

    $tokenBytes = [System.Text.Encoding]::UTF8.GetBytes("coop:$Nickname")
    $totalLen = 4 + 2 + $tokenBytes.Length
    $packet = [byte[]]::new($totalLen)
    [System.BitConverter]::GetBytes([uint16]$totalLen).CopyTo($packet, 0)
    [System.BitConverter]::GetBytes([uint16]0x0001).CopyTo($packet, 2)
    [System.BitConverter]::GetBytes([uint16]$tokenBytes.Length).CopyTo($packet, 4)
    [Array]::Copy($tokenBytes, 0, $packet, 6, $tokenBytes.Length)
    return $packet
}

function Read-HomecPacket {
    param([Parameter(Mandatory = $true)][System.Net.Sockets.NetworkStream]$Stream)

    $header = Read-Exact -Stream $Stream -Length 4
    if ($null -eq $header) {
        return $null
    }

    $packetLen = [System.BitConverter]::ToUInt16($header, 0)
    $opcode = [System.BitConverter]::ToUInt16($header, 2)
    if ($packetLen -lt 4 -or $packetLen -gt 8192) {
        return $null
    }

    $payloadLen = $packetLen - 4
    $payload = if ($payloadLen -gt 0) {
        Read-Exact -Stream $Stream -Length $payloadLen
    }
    else {
        [byte[]]::new(0)
    }

    if ($null -eq $payload) {
        return $null
    }

    [pscustomobject]@{
        Opcode = $opcode
        Payload = $payload
    }
}

function Convert-AuthResult {
    param([Parameter(Mandatory = $true)]$Packet)

    if ($Packet.Opcode -ne 0x0100 -or $Packet.Payload.Length -lt 5) {
        return [pscustomobject]@{
            Received = $false
            Success = $false
            PlayerId = 0
            Message = "Expected SMSG_AUTH_RESULT, received opcode=$($Packet.Opcode)."
        }
    }

    $payload = [byte[]]$Packet.Payload
    $message = ""
    if ($payload.Length -ge 7) {
        $msgLen = [System.BitConverter]::ToUInt16($payload, 5)
        if ($msgLen -gt 0 -and $payload.Length -ge (7 + $msgLen)) {
            $message = [System.Text.Encoding]::UTF8.GetString($payload, 7, $msgLen)
        }
    }

    [pscustomobject]@{
        Received = $true
        Success = ($payload[0] -eq 1)
        PlayerId = [System.BitConverter]::ToUInt32($payload, 1)
        Message = $message
    }
}

function Connect-CoopGuest {
    param(
        [Parameter(Mandatory = $true)][string]$Nickname,
        [Parameter(Mandatory = $true)][string]$HostName,
        [Parameter(Mandatory = $true)][int]$Port,
        [Parameter(Mandatory = $true)][int]$TimeoutMs,
        [Parameter(Mandatory = $true)][int]$AuthReadTimeoutMs
    )

    $client = Connect-TcpClient -HostName $HostName -Port $Port -TimeoutMs $TimeoutMs
    if ($null -eq $client) {
        return [pscustomobject]@{
            Client = $null
            Connected = $false
            Auth = $null
        }
    }

    try {
        $client.ReceiveTimeout = $AuthReadTimeoutMs
        $client.SendTimeout = $TimeoutMs
        $stream = $client.GetStream()
        $packet = New-CoopAuthPacket -Nickname $Nickname
        $stream.Write($packet, 0, $packet.Length)
        $stream.Flush()

        $response = Read-HomecPacket -Stream $stream
        $auth = if ($null -ne $response) { Convert-AuthResult -Packet $response } else { $null }

        return [pscustomobject]@{
            Client = $client
            Connected = $true
            Auth = $auth
        }
    }
    catch {
        return [pscustomobject]@{
            Client = $client
            Connected = $true
            Auth = $null
        }
    }
}

function Close-TcpClients {
    param([System.Collections.IEnumerable]$Clients)

    foreach ($client in $Clients) {
        if ($null -ne $client) {
            try { $client.Close() } catch { }
        }
    }
}

$failures = [System.Collections.Generic.List[string]]::new()
$heldClients = [System.Collections.Generic.List[System.Net.Sockets.TcpClient]]::new()
$overflowClient = $null

try {
    if (-not $SkipApi) {
        Write-Step "Checking API health at $ApiBaseUrl/health"
        $health = Invoke-Json -Uri "$ApiBaseUrl/health"
        if ($health.status -ne "ok") {
            $failures.Add("API health returned unexpected status.")
            Write-Fail "API health returned unexpected status."
        }
        else {
            Write-Pass "API health is ok."
        }

        if ([string]::IsNullOrWhiteSpace($Token) -and
            -not [string]::IsNullOrWhiteSpace($Username) -and
            -not [string]::IsNullOrWhiteSpace($Password)) {
            Write-Step "Logging in to obtain discovery token."
            $login = Invoke-Json -Method POST -Uri "$ApiBaseUrl/api/auth/login" -Body @{
                username = $Username
                password = $Password
            }

            if ($login.success -and -not [string]::IsNullOrWhiteSpace($login.token)) {
                $Token = [string]$login.token
                Write-Pass "Login succeeded."
            }
            else {
                $failures.Add("Login did not return a token.")
                Write-Fail "Login did not return a token."
            }
        }

        if ([string]::IsNullOrWhiteSpace($Token)) {
            Write-WarnLine "Skipping authenticated server discovery; pass -Token or -Username/-Password."
        }
        else {
            Write-Step "Checking authenticated API server discovery."
            $headers = @{ Authorization = "Bearer $Token" }
            $serverResponse = Invoke-Json -Uri "$ApiBaseUrl/api/servers" -Headers $headers

            if (-not $serverResponse.success) {
                $failures.Add("Server discovery returned success=false.")
                Write-Fail "Server discovery returned success=false."
            }
            elseif ($null -eq $serverResponse.servers -or $serverResponse.servers.Count -eq 0) {
                Write-WarnLine "Server discovery returned no servers."
            }
            else {
                Write-Pass "Server discovery returned $($serverResponse.servers.Count) server(s)."
                foreach ($server in $serverResponse.servers) {
                    Write-Host ("        server id={0} name={1} current={2} max={3} {4}:{5}" -f `
                        $server.id, $server.name, $server.currentPlayers, $server.maxPlayers, $server.ipAddress, $server.port)

                    if ($server.currentPlayers -gt $server.maxPlayers) {
                        $failures.Add("Server $($server.id) advertises currentPlayers above maxPlayers.")
                        Write-Fail "Server $($server.id) advertises currentPlayers above maxPlayers."
                    }

                    $channels = Invoke-Json -Uri "$ApiBaseUrl/api/servers/$($server.id)/channels" -Headers $headers
                    if ($channels.success -and $null -ne $channels.channels) {
                        foreach ($channel in $channels.channels) {
                            Write-Host ("        channel id={0} no={1} current={2} max={3} {4}:{5}" -f `
                                $channel.id, $channel.channelNo, $channel.currentPlayers, $channel.maxPlayers, $channel.ipAddress, $channel.port)

                            if ($channel.currentPlayers -gt $channel.maxPlayers) {
                                $failures.Add("Channel $($channel.id) advertises currentPlayers above maxPlayers.")
                                Write-Fail "Channel $($channel.id) advertises currentPlayers above maxPlayers."
                            }

                            if ($channel.maxPlayers -gt $ExpectedCap) {
                                Write-WarnLine "Channel $($channel.id) advertises maxPlayers=$($channel.maxPlayers); runtime cap is checked via guest auth below."
                            }
                        }
                    }
                }
            }
        }
    }
    else {
        Write-WarnLine "Skipping API checks."
    }

    if (-not $SkipTcpCap) {
        Write-Step "Authenticating and holding $ExpectedCap co-op guest client(s) on $GameHost`:$GamePort."
        for ($i = 1; $i -le $ExpectedCap; $i++) {
            $guest = Connect-CoopGuest `
                -Nickname "Smoke$i" `
                -HostName $GameHost `
                -Port $GamePort `
                -TimeoutMs $ConnectTimeoutMs `
                -AuthReadTimeoutMs $ReadTimeoutMs
            Start-Sleep -Milliseconds $SettleDelayMs

            if (-not $guest.Connected -or $null -eq $guest.Auth -or -not $guest.Auth.Success) {
                if ($null -ne $guest.Client) {
                    $guest.Client.Close()
                }

                $message = if ($null -ne $guest.Auth) { $guest.Auth.Message } else { "no auth response" }
                $failures.Add("Co-op guest Smoke$i did not authenticate: $message")
                Write-Fail "Co-op guest Smoke$i did not authenticate: $message"
                break
            }

            if (-not (Test-TcpClientAlive -Client $guest.Client)) {
                $guest.Client.Close()
                $failures.Add("Co-op guest Smoke$i authenticated but connection did not stay open.")
                Write-Fail "Co-op guest Smoke$i authenticated but connection did not stay open."
                break
            }

            $heldClients.Add($guest.Client)
            Write-Pass "Smoke$i authenticated as playerId=$($guest.Auth.PlayerId)."
        }

        if ($heldClients.Count -eq $ExpectedCap) {
            Write-Step "Probing overflow co-op guest Smoke$($ExpectedCap + 1)."
            $overflow = Connect-CoopGuest `
                -Nickname "Smoke$($ExpectedCap + 1)" `
                -HostName $GameHost `
                -Port $GamePort `
                -TimeoutMs $ConnectTimeoutMs `
                -AuthReadTimeoutMs $ReadTimeoutMs
            $overflowClient = $overflow.Client
            Start-Sleep -Milliseconds ($SettleDelayMs * 2)

            if (-not $overflow.Connected) {
                Write-Pass "Overflow guest connection was refused as expected."
            }
            elseif ($null -ne $overflow.Auth -and -not $overflow.Auth.Success) {
                Write-Pass "Overflow guest was rejected as expected: $($overflow.Auth.Message)"
            }
            elseif (-not (Test-TcpClientAlive -Client $overflowClient)) {
                Write-Pass "Overflow guest connection was closed as expected."
            }
            else {
                $failures.Add("Overflow co-op guest authenticated or stayed open; expected cap of $ExpectedCap.")
                Write-Fail "Overflow co-op guest authenticated or stayed open; expected cap of $ExpectedCap."
            }
        }
    }
    else {
        Write-WarnLine "Skipping co-op guest auth cap check."
    }
}
finally {
    if ($null -ne $overflowClient) {
        try { $overflowClient.Close() } catch { }
    }
    Close-TcpClients -Clients $heldClients
}

if ($failures.Count -gt 0) {
    Write-Host ""
    Write-Fail "$($failures.Count) smoke check(s) failed:"
    foreach ($failure in $failures) {
        Write-Host "        - $failure"
    }
    exit 1
}

Write-Host ""
Write-Pass "Co-op survival smoke checks passed."
exit 0
