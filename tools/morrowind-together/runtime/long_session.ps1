param([Parameter(Mandatory=$true)][string]$BuildDir)
$ErrorActionPreference = 'Stop'
$root = (Get-Location).Path
# Use a real non-loopback IPv4 assigned to this runner. No external server is contacted.
$adapter = Get-NetIPAddress -AddressFamily IPv4 -AddressState Preferred |
    Where-Object { $_.IPAddress -notmatch '^(127\.|169\.254\.|0\.)' -and -not $_.SkipAsSource } |
    Sort-Object InterfaceIndex | Select-Object -First 1
if (-not $adapter) { throw 'No non-loopback IPv4 available for LAN validation' }
$address = $adapter.IPAddress
Write-Host "MT_LAN_TEST_ENDPOINT ${address}:35677"
$server = Get-ChildItem $BuildDir -Filter tes3mp-server.exe -Recurse | Select-Object -First 1
$client = Get-ChildItem $BuildDir -Filter mt-client-check.exe -Recurse | Select-Object -First 1
if (-not $server -or -not $client) { throw 'Long session binaries missing' }
$work = Join-Path $root ('long-session-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force "$work/scripts", "$work/data" | Out-Null
$lua = (Get-Content tools/morrowind-together/runtime/runtime.lua -Raw).Replace('50000','135000')
$lua | Set-Content "$work/scripts/runtime.lua" -Encoding ascii
$cfg = (Get-Content tools/morrowind-together/runtime/runtime.cfg -Raw).Replace('35675','35677').Replace('127.0.0.1',$address).Replace('./runtime-server',($work.Replace('\','/')))
$cfg | Set-Content "$work/runtime.cfg" -Encoding ascii
$save = "$work/world.mtw"
$serverArgs = @('--no-logs','--headless','--config',('"' + "$work/runtime.cfg" + '"'),'--world-save',('"' + $save + '"'),'--world-save-id','mt-long-session')
$p = $null; $hostPeer = $null; $guestPeer = $null
$samples = @()
$clock = [System.Diagnostics.Stopwatch]::StartNew()
try {
    $p = Start-Process -FilePath $server.FullName -ArgumentList $serverArgs -WorkingDirectory $root -RedirectStandardOutput "$work/server.log" -RedirectStandardError "$work/server-error.log" -PassThru -NoNewWindow
    $ready = $false
    for ($i=0; $i -lt 300; $i++) {
        $p.Refresh()
        if ($p.HasExited) { throw "Long session server exited before ready: $($p.ExitCode)" }
        if ((Get-Content "$work/server.log" -Raw -ErrorAction SilentlyContinue) -match 'Server initialization finished; entering network loop') { $ready = $true; break }
        Start-Sleep -Milliseconds 100
    }
    if (-not $ready) { throw 'Long session server readiness timeout' }
    $hostPeer = Start-Process -FilePath $client.FullName -ArgumentList @('--mt-player-probe','35677','E',$address) -RedirectStandardOutput "$work/host.log" -RedirectStandardError "$work/host-error.log" -PassThru -NoNewWindow
    Start-Sleep -Milliseconds 500
    $guestPeer = Start-Process -FilePath $client.FullName -ArgumentList @('--mt-player-probe','35677','F',$address) -RedirectStandardOutput "$work/guest.log" -RedirectStandardError "$work/guest-error.log" -PassThru -NoNewWindow
    while ($clock.Elapsed.TotalSeconds -lt 180) {
        foreach ($entry in @(@{name='server';proc=$p},@{name='host';proc=$hostPeer},@{name='guest';proc=$guestPeer})) {
            $process = $entry.proc
            $process.Refresh()
            if ($process.HasExited) {
                if ($process.ExitCode -ne 0) { throw "$($entry.name) exited with $($process.ExitCode)" }
            } else {
                $samples += [pscustomobject]@{seconds=[math]::Round($clock.Elapsed.TotalSeconds,1); process=$entry.name; privateBytes=$process.PrivateMemorySize64; workingSetBytes=$process.WorkingSet64}
            }
        }
        if ($p.HasExited -and $hostPeer.HasExited -and $guestPeer.HasExited) { break }
        Start-Sleep -Seconds 5
    }
    if (-not $p.HasExited -or -not $hostPeer.HasExited -or -not $guestPeer.HasExited) { throw 'Long session exceeded deadline' }
    $hostLog = Get-Content "$work/host.log" -Raw
    $guestLog = Get-Content "$work/guest.log" -Raw
    $endpointPattern = [regex]::Escape("MT_CLIENT_ENDPOINT ${address}:35677")
    if ([regex]::Matches($hostLog,$endpointPattern).Count -ne 1 -or [regex]::Matches($guestLog,$endpointPattern).Count -ne 5) {
        throw 'LAN connection or reconnect endpoint evidence missing'
    }
    Write-Host 'MT_LAN_ENDPOINT_OK'
    $serverLog = Get-Content "$work/server.log" -Raw
    if ($hostLog -notmatch 'MT_LONG_SESSION_OK LongHost rounds=1' -or $guestLog -notmatch 'MT_LONG_SESSION_OK LongGuest rounds=5') { throw 'Missing long session completion markers' }
    if ([regex]::Matches($guestLog,'MT_LONG_SESSION_ROUND_OK LongGuest').Count -ne 5) { throw 'Missing guest reconnect rounds' }
    foreach ($marker in @('MT_SERVER_HANDSHAKE_OK','MT_PLAYER_SNAPSHOT_JOIN','MT_PLAYER_SNAPSHOT_LEAVE','MT_WORLD_REPLAY_ACK_OK')) {
        if ([regex]::Matches($serverLog,$marker).Count -ne 6) { throw "Long session lifecycle mismatch: $marker" }
    }
    if ($serverLog -match 'MT_WORLD_STORAGE_SAVE_FAILED|MT_SCRIPT_CRASH' -or $serverLog -notmatch 'MT_SERVER_EXIT_OK') { throw 'Long session server storage or script failed' }
    if ([regex]::Matches($serverLog,'MT_WORLD_STORAGE_SAVED').Count -lt 3) { throw 'Expected at least three successful periodic saves' }
    foreach ($generation in @($save, "$save.bak")) {
        $check = & $server.FullName --check-world-save $generation mt-long-session
        if ($LASTEXITCODE -ne 0 -or ($check -join ' ') -notmatch 'MT_WORLD_STORAGE_CHECK_OK world=1') { throw "Invalid persisted generation: $generation $check" }
        Write-Host $check
    }
    if (@($samples | Where-Object process -eq 'host').Count -lt 10) { throw 'Insufficient host memory sampling' }
    Write-Host 'MT_LONG_SESSION_VALIDATION_OK'
} finally {
    $samples | Export-Csv "$work/memory.csv" -NoTypeInformation
    foreach ($process in @($guestPeer,$hostPeer,$p)) {
        if ($null -ne $process -and -not $process.HasExited) { Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue }
    }
    foreach ($file in @('host.log','host-error.log','guest.log','guest-error.log','server-error.log')) {
        Write-Host "=== $file ==="
        Get-Content "$work/$file" -ErrorAction SilentlyContinue
    }
}
exit 0
