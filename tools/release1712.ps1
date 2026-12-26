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
if ($version -ne '1.7.12') { throw ('Expected version 1.7.12, found ' + $version + '.') }

$pm = Get-ChildItem build -Recurse -Filter 'PixelMacro.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
$rb = Get-ChildItem build -Recurse -Filter 'Runtime Broker.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
if ($null -eq $pm -or $null -eq $rb) { throw 'One or both built executables were not found.' }
New-Item -ItemType Directory -Force -Path dist | Out-Null
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro-v1.7.12.exe' -Force
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\RuntimeBroker-v1.7.12.exe' -Force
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
  $report.Add('v1.7.12 test failure')
  $report.Add("selftest_exit=$($p1.ExitCode) autotest_exit=$($p2.ExitCode) bench_exit=$($p3.ExitCode)")
  if (Test-Path -LiteralPath 'selftest.txt') {
    Get-Content -LiteralPath 'selftest.txt' | Where-Object { $_ -match '^FAIL' } | Select-Object -First 40 | ForEach-Object { $report.Add('SELFTEST ' + $_) }
    Get-Content -LiteralPath 'selftest.txt' | Select-Object -Last 3 | ForEach-Object { $report.Add('SELFTEST_TAIL ' + $_) }
  }
  if (Test-Path -LiteralPath 'autotest.txt') {
    Get-Content -LiteralPath 'autotest.txt' | Select-Object -Last 8 | ForEach-Object { $report.Add('AUTOTEST ' + $_) }
  }
  $report | Set-Content -LiteralPath 'pm-fail1712.txt' -Encoding UTF8
  git config user.name 'PixelMacro release bot'
  git config user.email 'release-bot@users.noreply.github.com'
  git add pm-fail1712.txt
  git commit -m 'Record v1.7.12 test failure'
  git push origin HEAD:main
  throw 'Tests failed.'
}
if (Test-Path -LiteralPath 'pm-fail1712.txt') {
  Remove-Item -LiteralPath 'pm-fail1712.txt' -Force
}

Step 'Package the tutorial pictures and hashes'
$shotDir = Join-Path $env:RUNNER_TEMP 'pm-v1712-shots'
Remove-Item -LiteralPath $shotDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $shotDir | Out-Null
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut1.bin' -Destination (Join-Path $shotDir 'tutorial-step1-build-two-walls.jpg') -Force
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut2.bin' -Destination (Join-Path $shotDir 'tutorial-step2-full-health-wall.jpg') -Force
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut3.bin' -Destination (Join-Path $shotDir 'tutorial-step3-damaged-wall.jpg') -Force
@'
PixelMacro v1.7.12 tutorial pictures.

These are the three pictures that are built into the app (RCDATA 201, 202, 203)
and shown in tutorial steps 1, 2 and 3.
No live screenshots were taken by this build pipeline.
'@ | Set-Content -LiteralPath (Join-Path $shotDir 'README.txt') -Encoding UTF8
Compress-Archive -Path (Join-Path $shotDir '*') -DestinationPath 'dist\v1.7.12-shots.zip' -Force

$checksumAssets = @(
  @{ File = 'PixelMacro-v1.7.12.exe'; Name = 'PixelMacro-v1.7.12.exe' },
  @{ File = 'RuntimeBroker-v1.7.12.exe'; Name = 'RuntimeBroker-v1.7.12.exe' },
  @{ File = 'v1.7.12-shots.zip'; Name = 'v1.7.12-shots.zip' },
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
$tag = 'v1.7.12'
$title = 'PixelMacro v1.7.12'
$notes = @"
PixelMacro v1.7.12

Changes (EN):
- Tutorial rebuilt: congratulations card with key time (or lifetime), seven languages, device question (keyboard and mouse or controller), Xbox/PS5 choice and virtual pad driver prompt, smooth progress bar, step sounds, three tutorial pictures, Enter to scan (down arrow on a pad), R to rescan. Halfway done and All set appear; no colour value is shown.
- Languages: English, French, German, Russian, Polish, Spanish and Italian.
- Manual colour pickers, miss threshold and colour tolerance moved to Advanced Settings. Values and behaviour stay the same.
- Experimental builds: the place bind is not held while the trigger is held; Stair/Cone/Floor presses are remembered for the next placement; the run returns to the pumpgun.
- Polish: active tab box highlight without the accent line, language selector fixed at the top, bigger HUD text, shorter frame wait on real input. Detection timing and maths are unchanged.

Notes en français :
- Tutoriel refait : carte de félicitations avec le temps restant (ou accès à vie), sept langues, question sur l'appareil (clavier et souris ou manette), choix Xbox/PS5 et invitation à installer le pilote de manette virtuelle, barre de progression fluide, sons d'étape, trois images, Entrée pour analyser (flèche bas sur manette), R pour relancer. « À moitié terminé » et « Tout est prêt » s'affichent ; aucune valeur de couleur n'est montrée.
- Langues : anglais, français, allemand, russe, polonais, espagnol et italien.
- Les sélecteurs de couleur manuels, le seuil de manqués et la tolérance de couleur sont dans Réglages avancés. Les valeurs et le comportement ne changent pas.
- Builds expérimentales : la touche Place n'est pas maintenue pendant le déclencheur ; Escalier/Cône/Sol sont mémorisés pour la pose suivante ; retour au fusil à pompe.
- Finitions : surbrillance du bord de l'onglet actif sans trait d'accent, sélecteur de langue fixé en haut, texte HUD plus grand, attente d'image plus courte à la saisie réelle. La détection ne change pas.

Hinweise auf Deutsch:
- Anleitung neu: Glückwunsch-Karte mit Restzeit (oder Lifetime), sieben Sprachen, Gerätefrage (Tastatur und Maus oder Controller), Xbox/PS5-Auswahl und Hinweis zum Treiber für den virtuellen Controller, weicher Fortschrittsbalken, Schritt-Töne, drei Bilder, Enter zum Scannen (Pfeil unten am Controller), R für erneutes Scannen. „Zur Hälfte fertig“ und „Alles bereit“ erscheinen; kein Farbwert wird gezeigt.
- Sprachen: Englisch, Französisch, Deutsch, Russisch, Polnisch, Spanisch und Italienisch.
- Manuelle Farbauswahl, Fehlerschwelle und Farbtoleranz liegen jetzt in den erweiterten Einstellungen. Werte und Verhalten bleiben gleich.
- Experimentelle Builds: Place wird beim Halten des Auslösers nicht gehalten; Treppe/Kegel/Boden werden für die nächste Platzierung gemerkt; danach zurück zur Schrotflinte.
- Feinschliff: aktiver Tab nur mit Rahmen-Hervorhebung, Sprachauswahl oben fixiert, größere HUD-Schrift, kürzere Bildwartezeit bei echter Eingabe. Die Erkennung bleibt unverändert.

Заметки на русском:
- Обучение переделано: карточка поздравления со временем ключа (или «навсегда»), семь языков, вопрос об устройстве (клавиатура и мышь или контроллер), выбор Xbox/PS5 и подсказка об установке драйвера виртуального контроллера, плавная полоса прогресса, звуки шагов, три картинки, Enter для сканирования (стрелка вниз на геймпаде), R для повторного сканирования. Показываются «Половина пройдена» и «Всё готово»; значение цвета не показывается.
- Языки: английский, французский, немецкий, русский, польский, испанский и итальянский.
- Ручной выбор цвета, порог промахов и допуск цвета перенесены в расширенные настройки. Значения и поведение не изменились.
- Экспериментальные постройки: клавиша Place не удерживается при зажатом триггере; Лестница/Конус/Пол запоминаются для следующей установки; затем возврат к дробовику.
- Полировка: активная вкладка выделена только рамкой, выбор языка закреплён сверху, крупнее текст HUD, короче ожидание кадра при вводе. Детектирование не изменилось.

Self-test and autotest passed in Actions run $($env:GITHUB_RUN_ID); the speed benchmark was recorded. Detection maths unchanged.
"@

Step 'Publish v1.7.12 assets'
gh release view $tag --repo $repo 2>$null | Out-Null
if ($LASTEXITCODE -eq 0) {
  gh release edit $tag --repo $repo --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release edit failed.' }
} else {
  gh release create $tag --repo $repo --target $env:GITHUB_SHA --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }
}
$files = @(
  'dist\PixelMacro-v1.7.12.exe',
  'dist\RuntimeBroker-v1.7.12.exe',
  'dist\v1.7.12-shots.zip',
  'dist\SHA256SUMS.txt',
  'dist\PixelMacro.exe',
  'dist\Runtime Broker.exe'
)
gh release upload $tag @files --clobber --repo $repo
if ($LASTEXITCODE -ne 0) { throw 'gh release upload failed.' }
gh release view $tag --repo $repo --json name,url,assets
