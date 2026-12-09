param(
    [Parameter(Mandatory=$true)][string]$BuildDir,
    [Parameter(Mandatory=$true)][string]$DependencyDir,
    [Parameter(Mandatory=$true)][string]$OutputDir,
    [Parameter(Mandatory=$true)][string]$QtDir
)
$ErrorActionPreference = 'Stop'
$root = (Get-Location).Path
$build = (Resolve-Path $BuildDir).Path
$deps = (Resolve-Path $DependencyDir).Path
if (Test-Path $OutputDir) { throw 'Output directory must not exist' }
$out = (New-Item -ItemType Directory $OutputDir).FullName
$name = 'Morrowind-Together-0.9.9.3-Windows-x64'
$stage = Join-Path $out $name
New-Item -ItemType Directory $stage | Out-Null
& cmake --install $build --config Release --prefix $stage
if ($LASTEXITCODE -ne 0) { throw 'CMake runtime install failed' }
$server = Get-ChildItem $build -Recurse -Filter tes3mp-server.exe | Select-Object -First 1
if (-not $server) { throw 'Missing server executable' }
Copy-Item $server.FullName $stage
Copy-Item (Join-Path $root 'files/tes3mp/tes3mp-server-default.cfg') $stage
# Use the same release DLL search directories as the verified CI build, never debug DLLs.
# Collect release dependency files and their corresponding vcpkg notices.
foreach ($dir in @("$deps/bin", "$deps/bin/Release")) {
    if (Test-Path $dir) {
        Get-ChildItem $dir -File -Filter '*.dll' | ForEach-Object {
            $destination = Join-Path $stage $_.Name
            if (-not (Test-Path $destination)) { Copy-Item $_.FullName $destination }
        }
    }
}
$plugins = Join-Path $deps 'bin/osgPlugins-3.6.5'
if (-not (Test-Path $plugins)) { throw 'OSG plugins missing' }
Copy-Item $plugins $stage -Recurse -Force
$notices = Join-Path $stage 'third-party-notices'
New-Item -ItemType Directory $notices | Out-Null
Get-ChildItem (Join-Path $deps 'share') -Directory | ForEach-Object {
    $license = Join-Path $_.FullName 'copyright'
    if (Test-Path $license -PathType Leaf) { Copy-Item $license (Join-Path $notices ($_.Name + '.txt')) }
}
if (-not (Get-ChildItem $notices -File | Select-Object -First 1)) { throw 'Dependency notices missing' }
$qt = (Resolve-Path $QtDir).Path
$deploy = Join-Path $qt 'bin/windeployqt.exe'
if (-not (Test-Path $deploy -PathType Leaf)) { throw 'Qt deployment tool missing' }
$oldDeployPath = $env:PATH
try {
    $env:PATH = "$qt/bin;$stage;$deps/bin;$deps/bin/Release;$env:PATH"
    foreach ($exe in @('openmw-launcher.exe','openmw-wizard.exe')) {
        & $deploy --release --no-compiler-runtime --no-opengl-sw --no-translations --dir $stage (Join-Path $stage $exe)
        if ($LASTEXITCODE -ne 0) { throw "Qt deployment failed for $exe" }
    }
} finally { $env:PATH = $oldDeployPath }
foreach ($licenseDir in @("$qt/LICENSES","$qt/licenses")) {
    if (Test-Path $licenseDir -PathType Container) {
        Copy-Item $licenseDir (Join-Path $notices 'Qt-LICENSES') -Recurse -Force
        break
    }
}
@"
Qt runtime deployed from the pinned Qt SDK used for this build.
Qt licensing and source: https://www.qt.io/licensing/
Qt source: https://code.qt.io/cgit/qt/
Review Qt and all third-party license/source obligations before public redistribution.
"@ | Set-Content (Join-Path $notices 'Qt-runtime.txt') -Encoding ascii
Copy-Item tools/morrowind-together/release/prepare_local.py $stage
Copy-Item tools/morrowind-together/release/verify_profile.py $stage
Copy-Item tools/morrowind-together/release/mt_master.py $stage
Copy-Item docs/morrowind-together/RELEASE-PREPARATION-0.9.9.3.md (Join-Path $stage 'MT-README.md')
Copy-Item docs/morrowind-together/RELEASE-NOTES-0.9.9.3.md (Join-Path $stage 'MT-RELEASE-NOTES.md')
Copy-Item tools/morrowind-together/release/start-client.cmd $stage
$commit = (& git rev-parse HEAD).Trim()
if ($LASTEXITCODE -ne 0 -or $commit -notmatch '^[0-9a-f]{40}$') { throw 'Missing source commit' }
@{version='0.9.9.3';protocol=49;platform='Windows-x64';sourceCommit=$commit;channel='release-candidate'} |
    ConvertTo-Json | Set-Content (Join-Path $stage 'MT-BUILD.json') -Encoding ascii
foreach ($required in @('tes3mp.exe','tes3mp-server.exe','openmw-launcher.exe','openmw-wizard.exe','openmw-iniimporter.exe','platforms/qwindows.dll','Qt6Core.dll','Qt6Widgets.dll','Qt6Network.dll','openmw.cfg','defaults.bin','gamecontrollerdb.txt','resources/version','LICENSE.txt','AUTHORS.txt','prepare_local.py','verify_profile.py','mt_master.py','start-client.cmd')) {
    if (-not (Test-Path (Join-Path $stage $required) -PathType Leaf)) { throw "Missing package file: $required" }
}
$forbidden = Get-ChildItem $stage -Recurse -File | Where-Object {
    $_.Extension -in @('.esm','.esp','.bsa','.omwgame','.omwaddon','.mtw','.pdb') -or
    $_.Name -in @('opengl32.dll','opengl32sw.dll','libgallium_wgl.dll','libglapi.dll','mt-client-check.exe','mt-runtime-probe.exe')
}
if ($forbidden) { throw "Unexpected game data, test binary or debug/graphics fixture: $($forbidden.FullName)" }
$archive = Join-Path $out "$name.zip"
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $archive, [IO.Compression.CompressionLevel]::Optimal, $true)
$hash = (Get-FileHash $archive -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $name.zip" | Set-Content (Join-Path $out "$name.zip.sha256") -Encoding ascii
$extracted = Join-Path $out 'extracted'
[IO.Compression.ZipFile]::ExtractToDirectory($archive, $extracted)
$testDir = Join-Path $extracted $name
foreach ($file in Get-ChildItem $stage -Recurse -File) {
    $relative = [IO.Path]::GetRelativePath($stage, $file.FullName)
    $copy = Join-Path $testDir $relative
    if (-not (Test-Path $copy -PathType Leaf) -or (Get-FileHash $copy).Hash -ne (Get-FileHash $file.FullName).Hash) {
        throw "Archive verification failed: $relative"
    }
}
# Check executables from the unpacked candidate without the CI dependency directories on PATH.
$oldPath = $env:PATH
Push-Location $testDir
try {
    $env:PATH = "$testDir;$env:SystemRoot/System32;$env:SystemRoot"
    $version = & .\tes3mp-server.exe --version
    if ($LASTEXITCODE -ne 0 -or ($version -join ' ') -notmatch 'Morrowind Together 0\.9\.9\.3.*Protocol 49') { throw "Packaged server version failed: $version" }
    & .\tes3mp-server.exe --check-config tes3mp-server-default.cfg
    if ($LASTEXITCODE -ne 0) { throw 'Packaged server config failed' }
    $client = Start-Process -FilePath (Join-Path $testDir 'tes3mp.exe') -ArgumentList '--version' -PassThru
    if (-not $client.WaitForExit(30000)) { $client.Kill(); throw 'Packaged client version timed out' }
    if ($client.ExitCode -ne 0) { throw "Packaged client failed: $($client.ExitCode)" }
    $launcher = Start-Process -FilePath (Join-Path $testDir "openmw-launcher.exe") -ArgumentList "--mt-launcher-self-test" -PassThru
    if (-not $launcher.WaitForExit(30000)) { $launcher.Kill(); throw "Packaged launcher self-test timed out" }
    if ($launcher.ExitCode -ne 0) { throw "Packaged launcher self-test failed: $($launcher.ExitCode)" }
    Write-Host "MT_LAUNCHER_SELF_TEST_OK"
} finally {
    $env:PATH = $oldPath
    Pop-Location
}
"MT_PACKAGE_TEST_DIR=$testDir" >> $env:GITHUB_ENV
Write-Host "MT_RELEASE_PACKAGE_OK $name.zip SHA256=$hash"
