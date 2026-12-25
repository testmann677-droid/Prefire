# PixelMacro v1.7.8 full pipeline (runs on windows-latest through .github/workflows/release178.yml).
# Builds both exes, runs the tests, captures screenshots, measures perf, runs the UI audit
# and publishes the v1.7.8 release assets. Older releases stay untouched.
$ErrorActionPreference = 'Stop'

function Step([string]$text) { Write-Host ('=== ' + $text + ' ===') }

# 1) Test key.
Step 'Read the test key'
if (-not (Test-Path -LiteralPath 'TEST KEY.txt')) { throw 'TEST KEY.txt is missing.' }
$lines = @(Get-Content -LiteralPath 'TEST KEY.txt' | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne '' })
if ($lines.Count -ne 1) { throw 'TEST KEY.txt must hold exactly one key.' }
$key = $lines[0]
if ($key -notmatch '^[A-Z0-9]{4}-[A-Z0-9]{4}-[A-Z0-9]{4}-[A-Z0-9]{4}$') { throw 'TEST KEY.txt does not look like one key.' }
$env:PM_TEST_KEY = $key
Write-Host 'TEST KEY.txt loaded: one key.'

# 2) Build.
Step 'Configure and build both exes'
cmake -S pixelmacro-changed -B build -A x64
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
cmake --build build --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw 'CMake build failed.' }
$pm = Get-ChildItem build -Recurse -Filter 'PixelMacro.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
$rb = Get-ChildItem build -Recurse -Filter 'Runtime Broker.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
if ($null -eq $pm) { throw 'PixelMacro.exe not found.' }
if ($null -eq $rb) { throw 'Runtime Broker.exe not found.' }
New-Item -ItemType Directory -Force -Path dist | Out-Null
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\Runtime Broker.exe' -Force
Get-ChildItem dist | ForEach-Object {
  $h = Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256
  Write-Host ($_.Name + ' | ' + $_.Length + ' bytes | sha256=' + $h.Hash.ToLower())
}

$version = (Select-String -LiteralPath 'pixelmacro-changed/src/AppIdentity.h' -Pattern 'PM_APP_VERSION_ASCII "([^"]+)"').Matches[0].Groups[1].Value
if ([string]::IsNullOrWhiteSpace($version)) { throw 'App version not found in AppIdentity.h.' }
Write-Host ('APP_VERSION ' + $version)

# 3) Tests.
Step 'Run self test, settings test, benchmark and test-key activation'
$exe = Join-Path (Get-Location) 'dist\PixelMacro.exe'
$p1 = Start-Process -FilePath $exe -ArgumentList @('--selftest', (Join-Path (Get-Location) 'selftest.txt')) -Wait -PassThru
$p2 = Start-Process -FilePath $exe -ArgumentList @('--autotest', (Join-Path $env:RUNNER_TEMP 'pm-autotest'), (Join-Path (Get-Location) 'autotest.txt')) -Wait -PassThru
$p3 = Start-Process -FilePath $exe -ArgumentList @('--bench', (Join-Path (Get-Location) 'bench.txt')) -Wait -PassThru
$p4 = Start-Process -FilePath $exe -ArgumentList @('--activate', $env:PM_TEST_KEY) -Wait -PassThru
Write-Host ("TEST_EXIT selftest={0} autotest={1} bench={2} activate={3}" -f $p1.ExitCode, $p2.ExitCode, $p3.ExitCode, $p4.ExitCode)
if (Test-Path -LiteralPath 'selftest.txt') {
  Write-Host ('SELFTEST_RESULT ' + (Get-Content -LiteralPath 'selftest.txt' | Select-Object -Last 1))
  Select-String -LiteralPath 'selftest.txt' -Pattern '^PASS license_|^FAIL license_' | ForEach-Object { Write-Host $_.Line }
  Select-String -LiteralPath 'selftest.txt' -Pattern '^FAIL' -CaseSensitive | ForEach-Object { Write-Host ('FAIL_LINE ' + $_.Line) }
}
if (Test-Path -LiteralPath 'autotest.txt') {
  Write-Host ('AUTOTEST_RESULT ' + (Get-Content -LiteralPath 'autotest.txt' | Select-Object -Last 1))
  Select-String -LiteralPath 'autotest.txt' -Pattern '^FAIL' -CaseSensitive | ForEach-Object { Write-Host ('AUTOTEST_FAIL_LINE ' + $_.Line) }
}
if ($p1.ExitCode -ne 0 -or $p2.ExitCode -ne 0 -or $p3.ExitCode -ne 0 -or $p4.ExitCode -ne 0) { throw 'A test or the test-key activation failed.' }
$hit = & cmd /c 'findstr /M /C:"PixelMacro" "dist\Runtime Broker.exe"'
$findExit = $LASTEXITCODE
if ($findExit -eq 0) { throw ('Secret exe contains a PixelMacro string: ' + $hit) }
Write-Host 'SECRET_EXE_STRINGS PixelMacro_hits=0'
Write-Host 'ALL_TESTS_PASSED'

# 4) Screenshots.
Step 'Set the runner display to 1920x1080'
$disp = @'
try { Set-DisplayResolution -Width 1920 -Height 1080 -Force -ErrorAction Stop; Write-Host 'DISPLAY_RESOLUTION OK 1920x1080' } catch { Write-Host ('DISPLAY_RESOLUTION failed: ' + $_.Exception.Message) }
'@
& powershell -NoProfile -ExecutionPolicy Bypass -Command $disp
Start-Sleep -Milliseconds 1200
& powershell -NoProfile -ExecutionPolicy Bypass -Command 'Add-Type -AssemblyName System.Windows.Forms; $b=[System.Windows.Forms.Screen]::PrimaryScreen.Bounds; Write-Host ("DISPLAY_BOUNDS " + $b.Width + "x" + $b.Height)'
Step 'Capture screenshots'
& cmd /c 'taskkill /F /IM PixelMacro.exe >nul 2>nul & taskkill /F /IM "Runtime Broker.exe" >nul 2>nul' | Out-Null

New-Item -ItemType Directory -Force -Path shots | Out-Null
& powershell -NoProfile -ExecutionPolicy Bypass -File tools\capture178.ps1 -ExePath $exe -OutDir (Join-Path (Get-Location) 'shots') -TestKey $env:PM_TEST_KEY -HiddenExe (Join-Path (Get-Location) 'dist\Runtime Broker.exe')
if ($LASTEXITCODE -ne 0) { throw ('capture178.ps1 failed with exit code ' + $LASTEXITCODE + '.') }

# 5) Performance (old v1.7.7 baseline + new build).
Step 'Measure idle CPU, RAM and hidden frames'
New-Item -ItemType Directory -Force -Path old | Out-Null
Invoke-WebRequest -Uri 'https://github.com/testmann677-droid/Prefire/releases/download/v1.7.7/PixelMacro.exe' -OutFile 'old\PixelMacro.exe' -UseBasicParsing
Invoke-WebRequest -Uri 'https://github.com/testmann677-droid/Prefire/releases/download/v1.7.7/Runtime.Broker.exe' -OutFile 'old\Runtime Broker.exe' -UseBasicParsing
$pOld = Start-Process -FilePath (Join-Path (Get-Location) 'old\PixelMacro.exe') -ArgumentList @('--activate', $env:PM_TEST_KEY) -Wait -PassThru
Write-Host ('OLD_ACTIVATE exit=' + $pOld.ExitCode)
& powershell -NoProfile -ExecutionPolicy Bypass -File tools\perf178.ps1 -NewExe $exe -NewHidden (Join-Path (Get-Location) 'dist\Runtime Broker.exe') -OutDir (Join-Path (Get-Location) 'shots') -OldExe (Join-Path (Get-Location) 'old\PixelMacro.exe') -OldHidden (Join-Path (Get-Location) 'old\Runtime Broker.exe')
if ($LASTEXITCODE -ne 0) { throw ('perf178.ps1 failed with exit code ' + $LASTEXITCODE + '.') }

# 6) UI audit.
Step 'Run the UI audit'
& cmd /c 'taskkill /F /IM PixelMacro.exe >nul 2>nul & taskkill /F /IM "Runtime Broker.exe" >nul 2>nul' | Out-Null

New-Item -ItemType Directory -Force -Path audit-out | Out-Null
& powershell -NoProfile -ExecutionPolicy Bypass -File tools\audit178.ps1 -ExePath $exe -HiddenExe (Join-Path (Get-Location) 'dist\Runtime Broker.exe') -OutDir (Join-Path (Get-Location) 'audit-out')
if ($LASTEXITCODE -ne 0) { throw ('audit178.ps1 failed with exit code ' + $LASTEXITCODE + '.') }

foreach ($f in @('selftest.txt', 'autotest.txt', 'bench.txt')) { if (Test-Path $f) { Copy-Item $f (Join-Path 'shots' $f) -Force } }
Copy-Item 'audit-out\audit.txt' 'shots\ui_audit.txt' -Force
Compress-Archive -Path 'shots', 'audit-out' -DestinationPath ('dist\v' + $version + '-shots.zip') -Force
$sums = @()
foreach ($f in @('dist\PixelMacro.exe', 'dist\Runtime Broker.exe', ('dist\v' + $version + '-shots.zip'))) {
  $h = (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash.ToLower()
  $sums += ($h + '  ' + (Split-Path -Leaf $f))
  Write-Host ('SHA256 ' + (Split-Path -Leaf $f) + ' ' + $h)
}
Set-Content -LiteralPath 'dist\SHA256SUMS.txt' -Value ($sums -join "`n") -Encoding ASCII

# 7) Publish.
Step 'Publish the v1.7.8 release'
$tag = 'v' + $version
$title = 'PixelMacro v' + $version
$repo = $env:GITHUB_REPOSITORY
$notes = @"
PixelMacro v$version - built from Prefire commit $($env:GITHUB_SHA).

Changes in this version:
- Wall capture flow: Configure opens a guided panel beside the capture box in the top-right corner. F1 plays a sound, shows Analyzing for about one second, then scans the box for the green health bar pixel 3 right and 3 down from the bar's top-left corner. Found: "Wall detected. Press F2 to continue." Step 2: damage the wall, press F1, colours are saved again, then "Saved. You can close this now." F1 is the only retry key; Take Pic / Redo / Next are removed.
- Settings: the owner's Version=3 settings.ini loads every section without errors; its old keybind part is not applied and the new keybind layout and defaults stay.
- HUD: no white border line around the HUD box.
- Menu: cleaner look and a clearly lighter highlight on the active tab.
- Experimental tab: memorized builds. Enable it, then hold the Autoshoot + Wall trigger and press Wall, Stair, Cone or Floor (new keybinds) to switch the build key for the next placements. A switch taps the pumpgun key first and does not restart the scan.
- Tutorial is back: intro, language, keybinds (including the second keybind for placing a building, default 0), auto detect, result, with a Replay tutorial button at the bottom. Best settings are applied automatically.
- Hidden build: silent, 0 frames while hidden, near 0 CPU. HUD mode stays under 1% CPU.

Assets: PixelMacro-v$version.exe and RuntimeBroker-v$version.exe (versioned names), PixelMacro.exe and Runtime Broker.exe (same binaries, names the auto-updater uses), v$version-shots.zip (screenshots, UI audit shots, test logs, perf numbers), SHA256SUMS.txt.
Self test, settings test, benchmark and test-key activation passed in Actions run $($env:GITHUB_RUN_ID).
"@
gh release view $tag --repo $repo 2>$null | Out-Null
if ($LASTEXITCODE -ne 0) {
  gh release create $tag --repo $repo --target $env:GITHUB_SHA --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }
} else {
  gh release edit $tag --repo $repo --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release edit failed.' }
}
Copy-Item -LiteralPath 'dist\PixelMacro.exe' -Destination ('dist\PixelMacro-v' + $version + '.exe') -Force
Copy-Item -LiteralPath 'dist\Runtime Broker.exe' -Destination ('dist\RuntimeBroker-v' + $version + '.exe') -Force
foreach ($f in @(('dist\PixelMacro-v' + $version + '.exe'), ('dist\RuntimeBroker-v' + $version + '.exe'))) {
  $h = (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash.ToLower()
  Add-Content -LiteralPath 'dist\SHA256SUMS.txt' -Value ($h + '  ' + (Split-Path -Leaf $f)) -Encoding ASCII
  Write-Host ('SHA256 ' + (Split-Path -Leaf $f) + ' ' + $h)
}
$files = @('dist\PixelMacro.exe', 'dist\Runtime Broker.exe', ('dist\PixelMacro-v' + $version + '.exe'), ('dist\RuntimeBroker-v' + $version + '.exe'), ('dist\v' + $version + '-shots.zip'), 'dist\SHA256SUMS.txt')
gh release upload $tag @files --clobber --repo $repo
if ($LASTEXITCODE -ne 0) { throw 'gh release upload failed.' }
gh release view $tag --repo $repo --json name,url,assets
Write-Host 'RELEASE_ALL_OK'
