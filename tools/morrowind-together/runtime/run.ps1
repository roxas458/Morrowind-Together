param([Parameter(Mandatory=$true)][string]$BuildDir, [switch]$ClientIntegration, [switch]$EngineClient)
$ErrorActionPreference = 'Stop'
$root = (Get-Location).Path
$server = Get-ChildItem $BuildDir -Filter tes3mp-server.exe -Recurse | Select-Object -First 1
$probe = Get-ChildItem $BuildDir -Filter mt-runtime-probe.exe -Recurse | Select-Object -First 1
if (-not $server -or -not $probe) { throw 'Runtime binaries missing' }
New-Item -ItemType Directory -Force runtime-server/scripts, runtime-server/data | Out-Null
Copy-Item tools/morrowind-together/runtime/runtime.lua runtime-server/scripts/runtime.lua -Force
$stdout = Join-Path $root 'runtime-stdout.log'
$stderr = Join-Path $root 'runtime-stderr.log'
$p = Start-Process -FilePath $server.FullName -ArgumentList @('--no-logs','--headless','--config','tools/morrowind-together/runtime/runtime.cfg') -WorkingDirectory $root -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru -NoNewWindow
try {
    $ready = $false
    for ($i=0; $i -lt 300; $i++) {
        $p.Refresh()
        if ($p.HasExited) { throw "Server exited before ready: $($p.ExitCode)" }
        if ((Get-Content $stdout -Raw -ErrorAction SilentlyContinue) -match 'Server initialization finished; entering network loop') { $ready = $true; break }
        Start-Sleep -Milliseconds 100
    }
    if (-not $ready) { throw 'Server readiness timeout: network loop was not entered; inspect the startup stage logs' }
    & $probe.FullName 35675
    if ($LASTEXITCODE -ne 0) { throw "CrabNet probe failed: $LASTEXITCODE" }
    if ($ClientIntegration) {
        $clientName = if ($EngineClient) { 'tes3mp.exe' } else { 'mt-client-check.exe' }
        $client = Get-ChildItem $BuildDir -Filter $clientName -Recurse | Select-Object -First 1
        if (-not $client) { throw 'Client check executable missing' }
        # Known CRC32 vector, generated locally; not a copyrighted game file.
        $fixture = Join-Path $root 'runtime-server/MT-test.esm'
        [System.IO.File]::WriteAllBytes($fixture, [System.Text.Encoding]::ASCII.GetBytes('123456789'))
        $accepted = Start-Process -FilePath $client.FullName -ArgumentList @('--mt-file-check','35675',('"' + $fixture + '"'),'RuntimeClient') -NoNewWindow -PassThru -Wait
        if ($accepted.ExitCode -ne 0) { throw "Application handshake failed: $($accepted.ExitCode)" }
        # A nonzero process exit is the expected result of this negative test.
        # Capture it separately so it does not leak into the workflow exit status.
        $rejected = Start-Process -FilePath $client.FullName -ArgumentList @('--mt-connect-check','35675','MT-test.esm','54321','RuntimeClient') -NoNewWindow -PassThru -Wait
        if ($rejected.ExitCode -ne 6) { throw "Mismatched data file checksum was not rejected as expected: $($rejected.ExitCode)" }
        Write-Host "Expected checksum rejection confirmed (exit code 6)"
    }
    if (-not $p.WaitForExit(50000)) { throw 'Server failed to stop via Lua timer' }
    if ($p.ExitCode -ne 0) { throw "Server exit code $($p.ExitCode)" }
    $output = Get-Content $stdout -Raw
    foreach ($marker in @('MT_LUA_SCRIPT_LOADED','MT_LUA_INIT_OK','MT_DATA_CALLBACK_OK','MT_SERVER_READY','MT_TIMER_OK','MT_SERVER_EXIT_OK')) {
        if ($output -notmatch $marker) { throw "Missing marker $marker" }
    }
    if ($output -match 'MT_SCRIPT_CRASH') { throw 'Lua script crash' }
    if ([regex]::Matches($output,'A connection is incoming').Count -lt 2) { throw 'Missing server-side incoming connections' }
    if ([regex]::Matches($output,'has disconnected').Count -lt 2) { throw 'Missing server-side disconnects' }
    if ($ClientIntegration -and [regex]::Matches($output, 'MT_SERVER_HANDSHAKE_OK').Count -ne 1) { throw 'Expected exactly one accepted application handshake' }
    if ($ClientIntegration -and $output -notmatch 'Client was not allowed to connect due to incompatible data files') { throw 'Missing server-side checksum rejection' }
    Write-Host 'Local server runtime validation passed'
} finally {
    if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
    Get-Content $stdout -ErrorAction SilentlyContinue
    Get-Content $stderr -ErrorAction SilentlyContinue
}

# Reached only if every assertion and the cleanup succeeded.
exit 0
