$ErrorActionPreference = 'Stop'

function Step([string]$text) { Write-Host ('=== ' + $text + ' ===') }

Step 'Build PixelMacro and Runtime Broker'
cmake -S pixelmacro-changed -B build -A x64
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
cmake --build build --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw 'CMake build failed.' }

$versionMatch = Select-String -LiteralPath 'pixelmacro-changed/src/AppIdentity.h' -Pattern 'PM_APP_VERSION_ASCII "([^"]+)"'
if ($null -eq $versionMatch) { throw 'App version not found in AppIdentity.h.' }
$version = $versionMatch.Matches[0].Groups[1].Value
if ($version -ne '1.7.11') { throw ('Expected version 1.7.11, found ' + $version + '.') }

$pm = Get-ChildItem build -Recurse -Filter 'PixelMacro.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
$rb = Get-ChildItem build -Recurse -Filter 'Runtime Broker.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
if ($null -eq $pm -or $null -eq $rb) { throw 'One or both built executables were not found.' }
New-Item -ItemType Directory -Force -Path dist | Out-Null
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro-v1.7.11.exe' -Force
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\RuntimeBroker-v1.7.11.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\Runtime Broker.exe' -Force

Step 'Package build-only screenshots artifact and hashes'
$shotDir = Join-Path $env:RUNNER_TEMP 'pm-v1711-shots'
Remove-Item -LiteralPath $shotDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $shotDir | Out-Null
@'
PixelMacro v1.7.11 was built with the build-only workflow requested by the owner.
Screenshot capture, UI audit, ratings, self-tests, autotests, benchmark, and perf checks were not run.
'@ | Set-Content -LiteralPath (Join-Path $shotDir 'BUILD_ONLY.txt') -Encoding UTF8
Compress-Archive -Path (Join-Path $shotDir '*') -DestinationPath 'dist\v1.7.11-shots.zip' -Force

$checksumAssets = @(
  @{ File = 'PixelMacro-v1.7.11.exe'; Name = 'PixelMacro-v1.7.11.exe' },
  @{ File = 'RuntimeBroker-v1.7.11.exe'; Name = 'RuntimeBroker-v1.7.11.exe' },
  @{ File = 'v1.7.11-shots.zip'; Name = 'v1.7.11-shots.zip' },
  @{ File = 'PixelMacro.exe'; Name = 'PixelMacro.exe' },
  @{ File = 'Runtime Broker.exe'; Name = 'Runtime.Broker.exe' }
)
$sums = foreach ($asset in $checksumAssets) {
  $path = Join-Path 'dist' $asset.File
  $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLower()
  Write-Host ('SHA256 ' + $asset.Name + ' ' + $hash)
  $hash + '  ' + $asset.Name
}
Set-Content -LiteralPath 'dist\SHA256SUMS.txt' -Value $sums -Encoding ASCII

$repo = $env:GITHUB_REPOSITORY
$tag = 'v1.7.11'
$title = 'PixelMacro v1.7.11'
$notes = @"
PixelMacro v1.7.11

Changes:
- KBM, PS5 and Xbox keep separate bind profiles. The KBM Wall bind defaults to Mouse 5.
- Experimental builds wait for pixel detection before sending Place and the selected build bind; build selection returns to the pumpgun.
- Tutorial Replay is visible on every step. The HUD resize grip and lower content spacing are fixed.
- Existing controller input, recording, PS5/Xbox names and presets, and virtual pad output remain available.

Notes en français :
- Profils de touches KBM, PS5 et Xbox séparés ; Mur en KBM = Souris 5 par défaut.
- Les builds expérimentales attendent la détection avant d'envoyer Place et la touche de construction ; le choix de build revient au fusil.
- Rejouer le tutoriel reste visible à chaque étape ; la poignée de redimensionnement du HUD et la marge basse sont corrigées.

Hinweise auf Deutsch:
- Getrennte Tastenprofile für KBM, PS5 und Xbox; Wand in KBM standardmäßig Maustaste 5.
- Experimentelle Builds warten mit Place bis zur Pixelerkennung; die Build-Auswahl wechselt zurück zur Pumpgun.
- Tutorial-Wiederholung auf jedem Schritt sichtbar; HUD-Griff und unterer Beschnitt behoben.

Заметки на русском:
- Раздельные профили KBM, PS5 и Xbox; для стены в KBM по умолчанию — кнопка мыши 5.
- Экспериментальная постройка ждёт обнаружения пикселя перед отправкой Place; после выбора постройки выполняется переключение на дробовик.
- Повтор учебника доступен на каждом шаге; исправлены изменение размера HUD и нижнее обрезание.

This release used the build-only workflow. No tests, screenshot capture, audit, ratings or perf checks were run.
"@

Step 'Publish v1.7.11 assets'
gh release view $tag --repo $repo 2>$null | Out-Null
if ($LASTEXITCODE -eq 0) {
  gh release edit $tag --repo $repo --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release edit failed.' }
} else {
  gh release create $tag --repo $repo --target $env:GITHUB_SHA --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }
}
$files = @(
  'dist\PixelMacro-v1.7.11.exe',
  'dist\RuntimeBroker-v1.7.11.exe',
  'dist\v1.7.11-shots.zip',
  'dist\SHA256SUMS.txt',
  'dist\PixelMacro.exe',
  'dist\Runtime Broker.exe'
)
gh release upload $tag @files --clobber --repo $repo
if ($LASTEXITCODE -ne 0) { throw 'gh release upload failed.' }
gh release view $tag --repo $repo --json name,url,assets
