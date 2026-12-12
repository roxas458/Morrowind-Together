param([Parameter(Mandatory=$true)][string]$BuildDir, [switch]$ClientIntegration, [switch]$EngineClient, [switch]$PlayerSync)
$ErrorActionPreference = 'Stop'
$root = (Get-Location).Path
$server = Get-ChildItem $BuildDir -Filter tes3mp-server.exe -Recurse | Select-Object -First 1
$probe = Get-ChildItem $BuildDir -Filter mt-runtime-probe.exe -Recurse | Select-Object -First 1
if (-not $server -or -not $probe) { throw 'Runtime binaries missing' }
New-Item -ItemType Directory -Force runtime-server/scripts, runtime-server/data | Out-Null
Copy-Item tools/morrowind-together/runtime/runtime.lua runtime-server/scripts/runtime.lua -Force
$stdout = Join-Path $root 'runtime-stdout.log'
$stderr = Join-Path $root 'runtime-stderr.log'
$budgetCheck = & $server.FullName --runtime-budget-self-test
if ($LASTEXITCODE -ne 0 -or ($budgetCheck -join ' ') -notmatch 'MT_RUNTIME_BUDGET_SELF_TEST_OK') { throw "Runtime budget self-test failed: $budgetCheck" }
Write-Host $budgetCheck
$storageFixture = 'runtime-server/storage-test-' + [guid]::NewGuid().ToString('N')
& $server.FullName --world-storage-self-test (Join-Path $root $storageFixture)
if ($LASTEXITCODE -ne 0) { throw 'World storage self-test failed' }
$worldSave = 'runtime-server/world-' + [guid]::NewGuid().ToString('N') + '.mtw'
$serverArgs = @('--no-logs','--headless','--config','tools/morrowind-together/runtime/runtime.cfg')
if ($PlayerSync) { $serverArgs += @('--world-save',$worldSave,'--world-save-id','mt-runtime-probe') }
$p = Start-Process -FilePath $server.FullName -ArgumentList $serverArgs -WorkingDirectory $root -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru -NoNewWindow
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
        if ($PlayerSync) {
            $a = Start-Process -FilePath $client.FullName -ArgumentList @('--mt-player-probe','35675','A') -RedirectStandardOutput player-a.log -RedirectStandardError player-a-error.log -PassThru -NoNewWindow
            try {
                # Deliberately stagger the guest beyond the old dialogue choice windows.
                Start-Sleep -Milliseconds 1500
                $b = Start-Process -FilePath $client.FullName -ArgumentList @('--mt-player-probe','35675','B') -RedirectStandardOutput player-b.log -RedirectStandardError player-b-error.log -PassThru -NoNewWindow
                try {
                    $bExited = $b.WaitForExit(25000)
                    if (-not $bExited -or $b.ExitCode -ne 0) {
                        $reason = if ($bExited) { "exit code $($b.ExitCode)" } else { 'process timeout' }
                        # Give A a chance to emit its own timeout evidence before cleanup.
                        $null = $a.WaitForExit(2000)
                        foreach ($file in @('player-a.log','player-a-error.log','player-b.log','player-b-error.log')) {
                            Write-Host "=== $file ==="
                            Get-Content $file -ErrorAction SilentlyContinue
                        }
                        throw "Player B snapshot test failed: $reason"
                    }
                    $aExited = $a.WaitForExit(15000)
                    if (-not $aExited -or $a.ExitCode -ne 0) {
                        $reason = if ($aExited) { "exit code $($a.ExitCode)" } else { 'process timeout' }
                        foreach ($file in @('player-a.log','player-a-error.log','player-b.log','player-b-error.log')) {
                            Write-Host "=== $file ==="
                            Get-Content $file -ErrorAction SilentlyContinue
                        }
                        throw "Player A snapshot or departure test failed: $reason"
                    }
                    $logA = Get-Content player-a.log -Raw
                    $logB = Get-Content player-b.log -Raw
                    if ($logA -notmatch 'MT_SNAPSHOT_DIALOGUE_BARRIER_OK A' -or $logB -notmatch 'MT_SNAPSHOT_DIALOGUE_BARRIER_OK B') { throw 'Missing observed dialogue phase barrier' }
                    if ($logA -notmatch 'MT_MULTIPLAYER_UI_POLICY_OK' -or $logB -notmatch 'MT_MULTIPLAYER_UI_POLICY_OK') { throw 'Missing multiplayer UI policy validation marker' }
                    if ($logA -notmatch 'MT_GAMEPLAY_COMPATIBILITY_OK' -or $logB -notmatch 'MT_GAMEPLAY_COMPATIBILITY_OK') { throw 'Missing gameplay compatibility validation marker' }
                    if ($logA -notmatch 'MT_CLIENT_RUNTIME_POLICY_OK' -or $logB -notmatch 'MT_CLIENT_RUNTIME_POLICY_OK') { throw 'Missing client runtime policy validation' }
                    if ($logA -notmatch 'MT_INTERPOLATION_POLICY_OK' -or $logB -notmatch 'MT_INTERPOLATION_POLICY_OK') { throw 'Missing interpolation policy validation' }
                    if ($logA -notmatch 'MT_PLAYER_TRAFFIC_POLICY_OK' -or $logB -notmatch 'MT_PLAYER_TRAFFIC_POLICY_OK') { throw 'Missing snapshot traffic policy validation' }
                    if ($logA -notmatch 'MT_PLAYER_REMOTE_UPDATE_OK A' -or $logA -notmatch 'MT_PLAYER_REMOTE_LEAVE_OK A' -or $logB -notmatch 'MT_PLAYER_REMOTE_UPDATE_OK B') { throw 'Missing player sync marker' }
                    if ($logA -notmatch 'MT_INVENTORY_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_INVENTORY_ROUNDTRIP_OK B') { throw 'Missing inventory roundtrip marker' }
                    if ($logA -notmatch 'MT_STATISTICS_CODEC_OK' -or $logB -notmatch 'MT_STATISTICS_CODEC_OK' -or $logA -notmatch 'MT_STATISTICS_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_STATISTICS_ROUNDTRIP_OK B') { throw 'Missing statistics validation marker' }
                    if ($logA -notmatch 'MT_CELL_CODEC_OK' -or $logB -notmatch 'MT_CELL_CODEC_OK' -or $logA -notmatch 'MT_CELL_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_CELL_ROUNDTRIP_OK B') { throw 'Missing cell validation marker' }
                    if ($logA -notmatch 'MT_INTERACTION_CODEC_OK' -or $logB -notmatch 'MT_INTERACTION_CODEC_OK' -or $logA -notmatch 'MT_INTERACTION_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_INTERACTION_ROUNDTRIP_OK B') { throw 'Missing interaction validation marker' }
                    if ($logA -notmatch 'MT_NPC_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_NPC_ROUNDTRIP_OK B') { throw 'Missing NPC roundtrip validation marker' }
                    if ($logA -notmatch 'MT_NPC_BINDING_OK' -or $logB -notmatch 'MT_NPC_BINDING_OK') { throw 'Missing NPC identity binding validation marker' }
                    if ($logA -notmatch 'MT_NPC_TRANSFORM_OK' -or $logB -notmatch 'MT_NPC_TRANSFORM_OK') { throw 'Missing NPC transform validation marker' }
                    if ($logA -notmatch 'MT_NPC_ANIMATION_CODEC_OK' -or $logB -notmatch 'MT_NPC_ANIMATION_CODEC_OK') { throw 'Missing NPC animation validation marker' }
                    if ($logA -notmatch 'MT_NPC_AUTHORITY_RECLAIM_OK A' -or $logB -notmatch 'MT_NPC_AUTHORITY_HANDOFF_OK B') { throw 'Missing NPC authority handoff marker' }
                    if ($logA -notmatch 'MT_NPC_LIFECYCLE_OK' -or $logB -notmatch 'MT_NPC_LIFECYCLE_OK') { throw 'Missing NPC lifecycle validation marker' }
                    if ($logA -notmatch 'MT_NPC_STATISTICS_OK' -or $logB -notmatch 'MT_NPC_STATISTICS_OK') { throw 'Missing NPC statistics validation marker' }
                    if ($logA -notmatch 'MT_NPC_COMBAT_OK' -or $logB -notmatch 'MT_NPC_COMBAT_OK') { throw 'Missing NPC combat validation marker' }
                    if ($logA -notmatch 'MT_NPC_CELL_SCOPE_OK' -or $logB -notmatch 'MT_NPC_CELL_SCOPE_OK' -or $logA -notmatch 'MT_NPC_MULTICELL_OK A' -or $logB -notmatch 'MT_NPC_MULTICELL_OK B') { throw 'Missing NPC multicell validation marker' }
                    if ($logA -notmatch 'MT_NPC_STABILITY_OK' -or $logB -notmatch 'MT_NPC_STABILITY_OK' -or $logA -notmatch 'MT_NPC_TRAFFIC_SUPPRESSION_OK A' -or $logB -notmatch 'MT_NPC_CACHE_EXPIRY_OK B') { throw 'Missing NPC stability marker' }
                    if ($logA -notmatch 'MT_OBJECT_CODEC_OK' -or $logB -notmatch 'MT_OBJECT_CODEC_OK' -or $logA -notmatch 'MT_OBJECT_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_OBJECT_ROUNDTRIP_OK B') { throw 'Missing object synchronization marker' }
                    if ($logA -notmatch 'MT_OBJECT_BINDING_OK' -or $logB -notmatch 'MT_OBJECT_BINDING_OK') { throw 'Missing object identity validation marker' }
                    if ($logA -notmatch 'MT_DOOR_CODEC_STEP_OK' -or $logB -notmatch 'MT_DOOR_CODEC_STEP_OK' -or $logA -notmatch 'MT_DOOR_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_DOOR_ROUNDTRIP_OK B') { throw 'Missing door synchronization marker' }
                    if ($logA -notmatch 'MT_CONTAINER_CODEC_DELTA_OK' -or $logB -notmatch 'MT_CONTAINER_CODEC_DELTA_OK' -or $logA -notmatch 'MT_CONTAINER_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_CONTAINER_ROUNDTRIP_OK B') { throw 'Missing container synchronization marker' }
                    if ($logA -notmatch 'MT_GROUND_ITEM_CODEC_OK' -or $logB -notmatch 'MT_GROUND_ITEM_CODEC_OK' -or $logA -notmatch 'MT_GROUND_ITEM_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_GROUND_ITEM_ROUNDTRIP_OK B') { throw 'Missing ground item synchronization marker' }
                    if ($logA -notmatch 'MT_ACTIVATION_CODEC_OK' -or $logB -notmatch 'MT_ACTIVATION_CODEC_OK' -or $logA -notmatch 'MT_ACTIVATION_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_ACTIVATION_ROUNDTRIP_OK B') { throw 'Missing activator synchronization marker' }
                    if ($logA -notmatch 'MT_OBJECT_TRANSFORM_OK' -or $logB -notmatch 'MT_OBJECT_TRANSFORM_OK' -or $logA -notmatch 'MT_OBJECT_TRANSFORM_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_OBJECT_TRANSFORM_ROUNDTRIP_OK B') { throw 'Missing object transform validation marker' }
                    if ($logA -notmatch 'MT_OBJECT_LIFECYCLE_OK' -or $logB -notmatch 'MT_OBJECT_LIFECYCLE_OK' -or $logA -notmatch 'MT_OBJECT_LIFECYCLE_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_OBJECT_LIFECYCLE_ROUNDTRIP_OK B') { throw 'Missing object lifecycle marker' }
                    if ($logA -notmatch 'MT_OBJECT_AUTHORITY_OK' -or $logB -notmatch 'MT_OBJECT_AUTHORITY_OK' -or $logA -notmatch 'MT_OBJECT_AUTHORITY_HANDOFF_OK A' -or $logB -notmatch 'MT_OBJECT_AUTHORITY_HANDOFF_OK B') { throw 'Missing object authority marker' }
                    if ($logB -notmatch 'MT_OBJECT_STALE_CLAIM_REJECTED B') { throw 'Missing stale object acquisition rejection marker' }
                    if ($logA -notmatch 'MT_OBJECT_STABILITY_OK' -or $logB -notmatch 'MT_OBJECT_STABILITY_OK' -or $logA -notmatch 'MT_OBJECT_TRAFFIC_SUPPRESSION_OK A') { throw 'Missing object stability marker' }
                    if ($logA -notmatch 'MT_JOURNAL_CODEC_OK' -or $logB -notmatch 'MT_JOURNAL_CODEC_OK' -or $logA -notmatch 'MT_JOURNAL_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_JOURNAL_ROUNDTRIP_OK B') { throw 'Missing journal synchronization markers' }
                    if ($logA -notmatch 'MT_WORLD_RECOVERY_PLAN_OK' -or $logB -notmatch 'MT_WORLD_RECOVERY_PLAN_OK') { throw 'Missing world recovery planning markers' }
                    if ($logA -notmatch 'MT_CELL_PROGRESS_PLAN_OK' -or $logB -notmatch 'MT_CELL_PROGRESS_PLAN_OK' -or $logA -notmatch 'MT_CELL_PROGRESS_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_CELL_PROGRESS_ROUNDTRIP_OK B') { throw 'Missing cell progression validation markers' }
                    if ($logA -notmatch 'MT_GLOBAL_SYNC_PLAN_OK' -or $logB -notmatch 'MT_GLOBAL_SYNC_PLAN_OK' -or $logA -notmatch 'MT_GLOBAL_SYNC_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_GLOBAL_SYNC_ROUNDTRIP_OK B') { throw 'Missing global variable validation markers' }
                    if ($logA -notmatch 'MT_REGION_WEATHER_PLAN_OK' -or $logB -notmatch 'MT_REGION_WEATHER_PLAN_OK' -or $logA -notmatch 'MT_REGION_WEATHER_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_REGION_WEATHER_ROUNDTRIP_OK B') { throw 'Missing regional weather validation markers' }
                    if ($logA -notmatch 'MT_WORLD_TIME_PLAN_OK' -or $logB -notmatch 'MT_WORLD_TIME_PLAN_OK') { throw 'Missing world time planning markers' }
                    if ($logA -notmatch 'MT_WORLD_FOUNDATION_OK' -or $logB -notmatch 'MT_WORLD_FOUNDATION_OK' -or $logA -notmatch 'MT_WORLD_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_WORLD_ROUNDTRIP_OK B') { throw 'Missing world foundation validation markers' }
                    if ($logA -notmatch 'MT_QUEST_STABILITY_OK' -or $logB -notmatch 'MT_QUEST_STABILITY_OK') { throw 'Missing quest stability validation markers' }
                    if ($logA -notmatch 'MT_QUEST_AUTHORITY_PLAN_OK' -or $logB -notmatch 'MT_QUEST_AUTHORITY_PLAN_OK' -or $logA -notmatch 'MT_QUEST_AUTHORITY_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_QUEST_AUTHORITY_ROUNDTRIP_OK B') { throw 'Missing quest authority validation markers' }
                    if ($logA -notmatch 'MT_QUEST_REWARD_PLAN_OK' -or $logB -notmatch 'MT_QUEST_REWARD_PLAN_OK' -or $logA -notmatch 'MT_QUEST_REWARD_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_QUEST_REWARD_ROUNDTRIP_OK B') { throw 'Missing quest reward validation markers' }
                    if ($logA -notmatch 'MT_JOURNAL_BINDING_OK' -or $logB -notmatch 'MT_JOURNAL_BINDING_OK') { throw 'Missing journal binding validation markers' }
                    if ($logA -notmatch 'MT_QUEST_STAGE_PLAN_OK' -or $logB -notmatch 'MT_QUEST_STAGE_PLAN_OK') { throw 'Missing quest stage plan validation markers' }
                    if ($logA -notmatch 'MT_QUEST_COMPLETION_PLAN_OK' -or $logB -notmatch 'MT_QUEST_COMPLETION_PLAN_OK') { throw 'Missing quest completion validation markers' }
                    if ($logA -notmatch 'MT_DIALOGUE_CODEC_OK' -or $logB -notmatch 'MT_DIALOGUE_CODEC_OK' -or $logA -notmatch 'MT_DIALOGUE_ROUNDTRIP_OK A' -or $logB -notmatch 'MT_DIALOGUE_ROUNDTRIP_OK B') { throw 'Missing dialogue session validation markers' }
                    Write-Host $logA
                    Write-Host $logB
                } finally { if (-not $b.HasExited) { Stop-Process -Id $b.Id -Force } }
            } finally { if (-not $a.HasExited) { Stop-Process -Id $a.Id -Force } }
            $c = Start-Process -FilePath $client.FullName -ArgumentList @('--mt-player-probe','35675','C') -RedirectStandardOutput player-session.log -RedirectStandardError player-session-error.log -PassThru -NoNewWindow
            try {
                if (-not $c.WaitForExit(20000) -or $c.ExitCode -ne 0) { throw 'Player session reconnect test failed' }
                $sessionLog = Get-Content player-session.log -Raw
                if ($sessionLog -notmatch 'MT_SESSION_RECONNECT_OK') { throw 'Missing reconnect validation marker' }
                if ($sessionLog -notmatch 'MT_SESSION_GENERATION_OK') { throw 'Missing session generation validation marker' }
                if ($sessionLog -notmatch 'MT_MULTIPLAYER_UI_SESSION_OK') { throw 'Missing UI session transition marker' }
                if ($sessionLog -notmatch 'MT_PLAYER_TRAFFIC_SESSION_OK') { throw 'Missing snapshot suppression reconnect validation' }
                Write-Host $sessionLog
            } finally { if (-not $c.HasExited) { Stop-Process -Id $c.Id -Force } }
            $boxClient = Get-ChildItem $BuildDir -Filter mt-client-check.exe -Recurse | Select-Object -First 1
            if (-not $boxClient) { throw 'Container validation client missing' }
            $boxLog = & $boxClient.FullName --mt-container-probe
            if ($LASTEXITCODE -ne 0 -or ($boxLog -join ' ') -notmatch 'MT_CONTAINER_CONFLICT_AND_RECOVERY_OK' -or ($boxLog -join ' ') -notmatch 'MT_DIALOGUE_CONTENTION_OK' -or ($boxLog -join ' ') -notmatch 'MT_NPC_TWO_PHASE_HANDOFF_OK') {
                throw "Concurrent container transaction probe failed: $LASTEXITCODE"
            }
            Write-Host $boxLog
        }
    }
    if (-not $p.WaitForExit(65000)) { throw 'Server failed to stop via Lua timer' }
    if ($p.ExitCode -ne 0) { throw "Server exit code $($p.ExitCode)" }
    $output = Get-Content $stdout -Raw
    foreach ($marker in @('MT_LUA_SCRIPT_LOADED','MT_LUA_INIT_OK','MT_DATA_CALLBACK_OK','MT_SERVER_READY','MT_TIMER_OK','MT_SERVER_EXIT_OK')) {
        if ($output -notmatch $marker) { throw "Missing marker $marker" }
    }
    if ($output -match 'MT_SCRIPT_CRASH') { throw 'Lua script crash' }
    if ($output -notmatch 'MT_RUNTIME_STATS ticks=[1-9][0-9]* packets=[1-9][0-9]* budgetStops=[0-9]+ maxWorkUs=[0-9]+ maxSaveUs=[0-9]+') { throw 'Missing runtime metrics evidence' }
    if ($PlayerSync) {
        if ($output -notmatch 'MT_WORLD_STORAGE_READY' -or $output -notmatch 'MT_WORLD_STORAGE_SAVED' -or $output -match 'MT_WORLD_STORAGE_SAVE_FAILED') { throw 'Missing successful persistent world save' }
        $saveCheck = & $server.FullName --check-world-save (Join-Path $root $worldSave) mt-runtime-probe
        if ($LASTEXITCODE -ne 0 -or ($saveCheck -join ' ') -notmatch 'MT_WORLD_STORAGE_CHECK_OK world=1 globals=3 regions=2 cells=[3-9][0-9]*\b|MT_WORLD_STORAGE_CHECK_OK world=1 globals=3 regions=2 cells=[1-9][0-9]+\b') { throw "World save content verification failed: $saveCheck" }
        if (($saveCheck -join ' ') -notmatch 'quests=2 rewards=2 receipts=2\b') { throw "Persisted quest evidence missing: $saveCheck" }
        Write-Host $saveCheck
    }
    if ([regex]::Matches($output,'A connection is incoming').Count -lt 2) { throw 'Missing server-side incoming connections' }
    if ([regex]::Matches($output,'has disconnected').Count -lt 2) { throw 'Missing server-side disconnects' }
    # A/B each join once; C opens three fresh sessions and rejects one invalid manifest.
    $sessionRounds = if ($PlayerSync) { 3 } else { 0 }
    $chatParticipants = 2 + $sessionRounds
    # The container probe adds two peers and one reconnect, without extra chat.
    $expectedParticipants = $chatParticipants + $(if ($PlayerSync) { 3 } else { 0 })
    if ($PlayerSync -and ([regex]::Matches($output, 'MT_NPC_COMBAT_HANDOFF_OFFERED').Count -ne 2 -or [regex]::Matches($output, 'MT_NPC_COMBAT_HANDOFF_CONFIRMED').Count -ne 1)) {
        throw 'NPC handoff changed ownership before acknowledgement or replayed a confirmation'
    }
    if ($PlayerSync -and [regex]::Matches($output, 'MT_CONTAINER_TRANSFER_COMMITTED').Count -ne 4) {
        throw 'A conflicting request or reconnect changed the number of transfers'
    }
    $expectedHandshakes = if ($PlayerSync) { 1 + $expectedParticipants } else { 1 }
    if ($PlayerSync -and [regex]::Matches($output, 'MT_WORLD_REPLAY_ACK_OK').Count -ne $expectedParticipants) { throw 'World replay acknowledgement count mismatch' }
    $expectedRejections = if ($PlayerSync) { 2 } else { 1 }
    $actualHandshakes = [regex]::Matches($output, 'MT_SERVER_HANDSHAKE_OK').Count
    if ($ClientIntegration -and $actualHandshakes -ne $expectedHandshakes) { throw "Unexpected accepted application handshake count: $actualHandshakes, expected $expectedHandshakes" }
    if ($PlayerSync -and ([regex]::Matches($output, 'MT_PLAYER_SNAPSHOT_JOIN').Count -ne $expectedParticipants -or [regex]::Matches($output, 'MT_PLAYER_SNAPSHOT_LEAVE').Count -ne $expectedParticipants)) { throw 'Server snapshot lifecycle mismatch' }
    if ($ClientIntegration -and [regex]::Matches($output, 'Client was not allowed to connect due to incompatible data files').Count -ne $expectedRejections) { throw 'Unexpected server-side checksum rejection count' }
    if ($PlayerSync -and ([regex]::Matches($output, 'MT_INVENTORY_ACCEPTED revision=').Count -lt (8 + $sessionRounds))) { throw 'Missing accepted inventory revisions' }
    if ($PlayerSync -and ([regex]::Matches($output, 'MT_STATISTICS_ACCEPTED revision=').Count -lt (6 + $sessionRounds))) { throw 'Missing accepted statistics revisions' }
    if ($PlayerSync -and ([regex]::Matches($output, 'MT_PLAYER_CELL_CHANGE').Count -lt 4)) { throw 'Missing server-side cell changes' }
    if ($PlayerSync -and ([regex]::Matches($output, 'MT_CHAT_ACCEPTED').Count -ne $chatParticipants)) { throw 'Unexpected accepted chat count' }
    if ($PlayerSync -and [regex]::Matches($output, 'MT_OBJECT_SNAPSHOT_ACCEPTED').Count -lt 2) { throw 'Missing accepted object snapshots' }
    if ($PlayerSync -and ($output -notmatch 'MT_OBJECT_AUTHORITY_CONFLICT' -or $output -notmatch 'MT_OBJECT_AUTHORITY_RELEASED' -or [regex]::Matches($output, 'MT_OBJECT_AUTHORITY_ACQUIRED').Count -lt 2)) { throw 'Missing object authority server evidence' }
    if ($PlayerSync -and $output -notmatch 'MT_WORLD_AUTHORITY_DENIED live-cell-items') { throw 'Missing server-side stale object acquisition rejection' }
    if ($PlayerSync -and ($output -notmatch 'MT_NPC_AUTHORITY_CONFLICT' -or $output -notmatch 'MT_NPC_AUTHORITY_EXPIRED' -or [regex]::Matches($output, 'MT_NPC_AUTHORITY_ACQUIRED').Count -lt 3)) { throw 'NPC authority lifecycle mismatch' }
    Write-Host 'Local server runtime validation passed'
} finally {
    if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
    Get-Content $stdout -ErrorAction SilentlyContinue
    Get-Content $stderr -ErrorAction SilentlyContinue
}

# Start a new server process from the verified file, not just another client session.
if ($PlayerSync) {
    $recoveryOut = Join-Path $root 'runtime-recovery-stdout.log'
    $recoveryErr = Join-Path $root 'runtime-recovery-stderr.log'
    $restored = Start-Process -FilePath $server.FullName -ArgumentList $serverArgs -WorkingDirectory $root -RedirectStandardOutput $recoveryOut -RedirectStandardError $recoveryErr -PassThru -NoNewWindow
    try {
        $ready = $false
        for ($i=0; $i -lt 300; $i++) {
            $restored.Refresh()
            if ($restored.HasExited) { throw "Recovered server exited before ready: $($restored.ExitCode)" }
            if ((Get-Content $recoveryOut -Raw -ErrorAction SilentlyContinue) -match 'Server initialization finished; entering network loop') { $ready = $true; break }
            Start-Sleep -Milliseconds 100
        }
        if (-not $ready) { throw 'Recovered server readiness timeout' }
        $d = Start-Process -FilePath $client.FullName -ArgumentList @('--mt-player-probe','35675','D') -RedirectStandardOutput player-recovery.log -RedirectStandardError player-recovery-error.log -PassThru -NoNewWindow
        try {
            if (-not $d.WaitForExit(20000) -or $d.ExitCode -ne 0) { throw "World restart recovery probe failed: $($d.ExitCode)" }
            $recoveryLog = Get-Content player-recovery.log -Raw
            if ($recoveryLog -notmatch 'MT_WORLD_RESTART_RECOVERY_OK' -or $recoveryLog -notmatch 'MT_QUEST_RESTART_RECOVERY_OK') { throw 'Missing restart recovery marker' }
            Write-Host $recoveryLog
        } finally { if (-not $d.HasExited) { Stop-Process -Id $d.Id -Force } }
        if (-not $restored.WaitForExit(65000) -or $restored.ExitCode -ne 0) { throw 'Recovered server shutdown failed' }
        $restoredSaveCheck = & $server.FullName --check-world-save (Join-Path $root $worldSave) mt-runtime-probe
        if ($LASTEXITCODE -ne 0 -or ($restoredSaveCheck -join ' ') -notmatch 'quests=2 rewards=2 receipts=2\b') { throw 'Quest or transaction evidence lost after restart' }
        $recoveredLog = Get-Content $recoveryOut -Raw
        if ([regex]::Matches($recoveredLog, 'MT_WORLD_REPLAY_ACK_OK').Count -ne 1 -or $recoveredLog -notmatch 'MT_WORLD_AUTHORITY_DENIED restored-cell') { throw 'Missing recovered authority admission or rejection evidence' }
        if ($recoveredLog -notmatch 'MT_WORLD_STORAGE_READY' -or $recoveredLog -notmatch 'MT_WORLD_STORAGE_SAVED' -or $recoveredLog -match 'MT_WORLD_STORAGE_SAVE_FAILED|MT_SCRIPT_CRASH') { throw 'Recovered server storage lifecycle failed' }
    } finally {
        if (-not $restored.HasExited) { Stop-Process -Id $restored.Id -Force }
        Get-Content $recoveryOut -ErrorAction SilentlyContinue
        Get-Content $recoveryErr -ErrorAction SilentlyContinue
    }
}
if ($PlayerSync) {
    python "$PSScriptRoot/transaction_restart.py" --build $BuildDir
    if ($LASTEXITCODE -ne 0) { throw 'Pending receipt recovery after a server crash failed' }
}
# Reached only if every assertion and the cleanup succeeded.
exit 0
