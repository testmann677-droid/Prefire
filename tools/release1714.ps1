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
if ($version -ne '1.7.14') { throw ('Expected version 1.7.14, found ' + $version + '.') }

$pm = Get-ChildItem build -Recurse -Filter 'PixelMacro.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
$rb = Get-ChildItem build -Recurse -Filter 'Runtime Broker.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
if ($null -eq $pm -or $null -eq $rb) { throw 'One or both built executables were not found.' }
New-Item -ItemType Directory -Force -Path dist | Out-Null
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro-v1.7.14.exe' -Force
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\RuntimeBroker-v1.7.14.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\Runtime Broker.exe' -Force

Step 'Self-test, autotest and benchmark'
$exe = Join-Path (Get-Location) 'dist\PixelMacro.exe'
$p1 = Start-Process -FilePath $exe -ArgumentList @('--selftest', (Join-Path (Get-Location) 'selftest.txt')) -Wait -PassThru
$p2 = Start-Process -FilePath $exe -ArgumentList @('--autotest', (Join-Path $env:RUNNER_TEMP 'pm-autotest'), (Join-Path (Get-Location) 'autotest.txt')) -Wait -PassThru
$p3 = Start-Process -FilePath $exe -ArgumentList @('--bench', (Join-Path (Get-Location) 'bench.txt')) -Wait -PassThru
Write-Host ("TEST_EXIT selftest={0} autotest={1} bench={2}" -f $p1.ExitCode, $p2.ExitCode, $p3.ExitCode)
if (Test-Path -LiteralPath 'selftest.txt') {
  Select-String -LiteralPath 'selftest.txt' -Pattern '^FAIL' | Select-Object -First 20 | ForEach-Object { Write-Host ('FAIL_LINE ' + $_.Line) }
  Write-Host ('SELFTEST_RESULT ' + (Get-Content -LiteralPath 'selftest.txt' | Select-Object -Last 1))
}
if (Test-Path -LiteralPath 'autotest.txt') {
  Write-Host ('AUTOTEST_RESULT ' + (Get-Content -LiteralPath 'autotest.txt' | Select-Object -Last 1))
}
if (Test-Path -LiteralPath 'bench.txt') {
  Select-String -LiteralPath 'bench.txt' -Pattern '^FAIL' | Select-Object -First 20 | ForEach-Object { Write-Host ('BENCH_FAIL_LINE ' + $_.Line) }
  Write-Host ('BENCH_RESULT ' + (Get-Content -LiteralPath 'bench.txt' | Select-Object -Last 1))
}
# gates: selftest and autotest must pass; bench is recorded for information only.
if ($p1.ExitCode -ne 0 -or $p2.ExitCode -ne 0) {
  $report = New-Object System.Collections.Generic.List[string]
  $report.Add('v1.7.14 test failure')
  $report.Add("selftest_exit=$($p1.ExitCode) autotest_exit=$($p2.ExitCode) bench_exit=$($p3.ExitCode)")
  if (Test-Path -LiteralPath 'selftest.txt') {
    Get-Content -LiteralPath 'selftest.txt' | Where-Object { $_ -match '^FAIL' } | Select-Object -First 40 | ForEach-Object { $report.Add('SELFTEST ' + $_) }
    Get-Content -LiteralPath 'selftest.txt' | Select-Object -Last 3 | ForEach-Object { $report.Add('SELFTEST_TAIL ' + $_) }
  }
  if (Test-Path -LiteralPath 'autotest.txt') {
    Get-Content -LiteralPath 'autotest.txt' | Select-Object -Last 8 | ForEach-Object { $report.Add('AUTOTEST ' + $_) }
  }
  $report | Set-Content -LiteralPath 'pm-fail1714.txt' -Encoding UTF8
  git config user.name 'PixelMacro release bot'
  git config user.email 'release-bot@users.noreply.github.com'
  git add pm-fail1714.txt
  git commit -m 'Record v1.7.14 test failure'
  git push origin HEAD:main
  throw 'Tests failed.'
}
if (Test-Path -LiteralPath 'pm-fail1714.txt') {
  Remove-Item -LiteralPath 'pm-fail1714.txt' -Force
}

Step 'Package the tutorial pictures and hashes'
$shotDir = Join-Path $env:RUNNER_TEMP 'pm-v1714-shots'
Remove-Item -LiteralPath $shotDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $shotDir | Out-Null
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut1.bin' -Destination (Join-Path $shotDir 'tutorial-step1-build-two-walls.jpg') -Force
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut2.bin' -Destination (Join-Path $shotDir 'tutorial-step2-full-health-wall.jpg') -Force
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut3.bin' -Destination (Join-Path $shotDir 'tutorial-step3-damaged-wall.jpg') -Force
@'
PixelMacro v1.7.14 tutorial pictures.

These are the three pictures that are built into the app (RCDATA 201, 202, 203)
and shown in tutorial steps 1, 2 and 3.
No live screenshots were taken by this build pipeline.
'@ | Set-Content -LiteralPath (Join-Path $shotDir 'README.txt') -Encoding UTF8
Compress-Archive -Path (Join-Path $shotDir '*') -DestinationPath 'dist\v1.7.14-shots.zip' -Force

$checksumAssets = @(
  @{ File = 'PixelMacro-v1.7.14.exe'; Name = 'PixelMacro-v1.7.14.exe' },
  @{ File = 'RuntimeBroker-v1.7.14.exe'; Name = 'RuntimeBroker-v1.7.14.exe' },
  @{ File = 'v1.7.14-shots.zip'; Name = 'v1.7.14-shots.zip' },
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
$tag = 'v1.7.14'
$title = 'PixelMacro v1.7.14'
$notes = @"
PixelMacro v1.7.14

Changes (EN):
- Sounds: much quieter by default (about 15 dB lower). New "Sound volume" slider in Window settings (0-100 %) with a soft preview ding.
- Menu rebuilt from scratch: real Lucide icons in every section and button, hover animations, animated opening, smooth scrolling with a slim scrollbar. The old paging gaps, jumps and clipped panels are gone.
- HUD redone: clean gradient card, status ring, icons, Arm / Menu buttons with hover animation and a calm Lock / close row.
- Wall capture (analyzer) window refreshed with an icon badge and animated hover glow.
- Tutorial rebuilt as a premium card: step badge, single smooth progress bar, animated page changes, icon buttons, language and device cards, framed pictures that fit the window.
- Detection maths unchanged; 500 Hz (2 ms) default stays.

Notes en français :
- Sons : beaucoup plus discrets par défaut (environ 15 dB de moins). Nouveau curseur « Volume des sons » dans les réglages Fenêtre (0-100 %) avec un petit ding d'aperçu.
- Menu refait : vraies icônes Lucide dans chaque section et bouton, animations au survol, ouverture animée, défilement fluide avec une barre fine. Les espaces vides, sauts et panneaux coupés de l'ancien système ont disparu.
- HUD refait : carte en dégradé, anneau d'état, icônes, boutons Armer / Menu avec animation au survol et ligne Verrouiller / fermer sobre.
- Fenêtre de capture du mur (analyseur) rafraîchie avec un badge icône et une lueur animée au survol.
- Tutoriel refait en carte premium : badge d'étape, une seule barre de progression fluide, pages animées, boutons à icônes, cartes de langues et d'appareils, images encadrées qui s'adaptent à la fenêtre.
- Les calculs de détection sont inchangés ; 500 Hz (2 ms) par défaut.

Hinweise auf Deutsch:
- Töne: standardmäßig viel leiser (etwa 15 dB weniger). Neuer Regler „Lautstärke" in den Fenster-Einstellungen (0-100 %) mit kurzem Vorschau-Ding.
- Menü neu gebaut: echte Lucide-Symbole in jedem Abschnitt und Button, Hover-Animationen, animiertes Öffnen, weiches Scrollen mit schmaler Scrollleiste. Die alten Lücken, Sprünge und abgeschnittenen Bereiche sind weg.
- HUD neu: klare Farbverlauf-Karte, Statusring, Symbole, Armer-/Menü-Buttons mit Hover-Animation und eine ruhige Sperren-/Schließen-Zeile.
- Das Fenster „Wall capture" (Analyzer) hat jetzt ein Symbol-Badge und ein animiertes Hover-Leuchten.
- Tutorial als Premium-Karte neu gebaut: Schritt-Badge, ein weicher Fortschrittsbalken, animierte Seitenwechsel, Icon-Buttons, Sprach- und Gerätekarten, gerahmte Bilder, die ins Fenster passen.
- Die Erkennungsberechnung ist unverändert; 500 Hz (2 ms) bleiben Standard.

Заметки на русском:
- Звуки: по умолчанию намного тише (примерно на 15 дБ). Новый ползунок «Громкость звуков» в настройках Окно (0-100 %) с коротким пробным «динь».
- Меню переделано с нуля: настоящие иконки Lucide в каждом разделе и кнопке, анимации при наведении, анимированное открытие, плавная прокрутка с тонкой полосой. Старые пустоты, скачки и обрезанные панели убраны.
- HUD переделан: аккуратная карточка с градиентом, кольцо статуса, иконки, кнопки Armer / Меню с анимацией при наведении и спокойная строка Блокировка / закрытие.
- Окно захвата стены (анализатор) обновлено: значок-бейдж и анимированное свечение при наведении.
- Обучение переделано в премиальную карточку: бейдж шага, одна плавная полоса прогресса, анимированная смена страниц, кнопки с иконками, карточки языков и устройств, картинки в рамках по размеру окна.
- Математика определения не изменилась; 500 Гц (2 мс) по умолчанию.

Self-test and autotest passed in Actions run $($env:GITHUB_RUN_ID); the speed benchmark was recorded. Detection maths unchanged.
"@

Step 'Publish v1.7.14 assets'
gh release view $tag --repo $repo 2>$null | Out-Null
if ($LASTEXITCODE -eq 0) {
  gh release edit $tag --repo $repo --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release edit failed.' }
} else {
  gh release create $tag --repo $repo --target $env:GITHUB_SHA --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }
}
$files = @(
  'dist\PixelMacro-v1.7.14.exe',
  'dist\RuntimeBroker-v1.7.14.exe',
  'dist\v1.7.14-shots.zip',
  'dist\SHA256SUMS.txt',
  'dist\PixelMacro.exe',
  'dist\Runtime Broker.exe'
)
gh release upload $tag @files --clobber --repo $repo
if ($LASTEXITCODE -ne 0) { throw 'gh release upload failed.' }
gh release view $tag --repo $repo --json name,url,assets
