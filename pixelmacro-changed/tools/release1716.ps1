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
if ($version -ne '1.7.16') { throw ('Expected version 1.7.16, found ' + $version + '.') }

$pm = Get-ChildItem build -Recurse -Filter 'PixelMacro.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
$rb = Get-ChildItem build -Recurse -Filter 'Runtime Broker.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
if ($null -eq $pm -or $null -eq $rb) { throw 'One or both built executables were not found.' }
New-Item -ItemType Directory -Force -Path dist | Out-Null
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro-v1.7.16.exe' -Force
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\RuntimeBroker-v1.7.16.exe' -Force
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
  throw 'Tests failed.'
}
if (Test-Path -LiteralPath 'pm-fail1716.txt') {
  Remove-Item -LiteralPath 'pm-fail1716.txt' -Force
}

Step 'Package the tutorial pictures and hashes'
$shotDir = Join-Path $env:RUNNER_TEMP 'pm-v1716-shots'
Remove-Item -LiteralPath $shotDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $shotDir | Out-Null
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut1.bin' -Destination (Join-Path $shotDir 'tutorial-step1-build-two-walls.jpg') -Force
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut2.bin' -Destination (Join-Path $shotDir 'tutorial-step2-full-health-wall.jpg') -Force
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut3.bin' -Destination (Join-Path $shotDir 'tutorial-step3-damaged-wall.jpg') -Force
@'
PixelMacro v1.7.16 tutorial pictures.

These are the three pictures that are built into the app (RCDATA 201, 202, 203)
and shown in tutorial steps 1, 2 and 3.
No live screenshots were taken by this build pipeline.
'@ | Set-Content -LiteralPath (Join-Path $shotDir 'README.txt') -Encoding UTF8
Compress-Archive -Path (Join-Path $shotDir '*') -DestinationPath 'dist\v1.7.16-shots.zip' -Force

$checksumAssets = @(
  @{ File = 'PixelMacro-v1.7.16.exe'; Name = 'PixelMacro-v1.7.16.exe' },
  @{ File = 'RuntimeBroker-v1.7.16.exe'; Name = 'RuntimeBroker-v1.7.16.exe' },
  @{ File = 'v1.7.16-shots.zip'; Name = 'v1.7.16-shots.zip' },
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
$tag = 'v1.7.16'
$title = 'PixelMacro v1.7.16'
$notes = @"
PixelMacro v1.7.16

Test key (one key, 30 minutes): 3R0DS-D5K0H-3C6MA-3KKWB-ACHKS-Q3Z12-1D1TA-3WAN2-TKCNZ-MJSFW-HMYAS-PBB8H-P2PXR-7EV4N-20B6E-C4HH8-AQSFH-EKMX7-ESMWF-R5A7M-VPTDB-BKGR

Changes (EN):
- Setup: Tutorial is renamed Setup. After a key is entered Setup opens with one extra page for your monitor (1080p, 1440p, 4K) and refresh rate. Below 144 Hz sets a 200 Hz scan rate (5 ms); 144-150 Hz and 360 Hz set 500 Hz (2 ms). The default scan box grows with the monitor choice.
- Wall colours: the Colours section now uses the same wall cards as Setup (Full HP / Damaged HP), each click opens the colour wheel, and one Configure button (F1) runs the guided wall capture.
- Orange wall detection fixed: the damaged-wall bar is found even when the HP numbers split the orange into pieces. The scan box outline is thinner (2 px) and the red box starts larger.
- All RGB number fields are removed (Scan box, Advanced Settings). Every colour uses a colour wheel popup.
- Hotkeys: all rows are in one place (Arm, Menu, Box, Pick 1, Pick 2, Hide, Invis, HUD lock, Auto Pick) and always show the saved key. Setting a key that is already used swaps the two hotkeys instead of rejecting it.
- Keybinds: Lucide icons in one aligned column. The Settings tab (old Window) has a Hover sounds switch. All icons are centred by their ink box, so they sit in line with labels.
- Hover animation is leaner: a quick colour and border change, no glow, no scaling.
- Language row now scrolls with the list like every other row. Updates scroll smoothly while the section expands.
- Detection: the single-shot option is replaced by Hold / Toggle. Hold scans while the trigger key is down. Toggle starts scanning and shooting with one press (Combo if the Wall trigger key is pressed, Click if the Autoshoot key is pressed) and stops when the same key is pressed again.
- Experimental: while the combo trigger is held, pressing any build key pauses scanning for 320 ms so the build being placed is not scanned (no more holding 0). A non-Wall build key cancels the shot, taps the pumpgun key at once and resumes scanning. The combo always fires Wall.
- HUD: no key timer, no inner outline and no brand icon. Bigger title, Armed / Idle with the live scan rate (for example 498, 500, 499 Hz), grey keybind hints, and a lock icon that changes with the locked / unlocked state. The app header and the key screen have no icon tile either.
- Sounds: the static at the end of every chime is fixed (the WAV data size was doubled, so playback read past the buffer). Built-in sounds are quieter, there is one volume slider for all sounds, and the hover sound can be turned off in Settings. The click and hover sounds use your own WAV files from %USERPROFILE%\Downloads\sounds (file names containing click or hover), then the sounds folder next to the exe, then %LOCALAPPDATA%\PixelMacro\sounds.
- Controller driver: a red prompt at the top warns when ViGEmBus is missing, explains how to install it and opens the download page with one button. The 3x3 instructions are removed from Advanced Settings.
- Licence keys: Ed25519 signatures. The app contains only the public key; every key is verified offline on activation and on every launch. A key is 109 Crockford base32 characters in 5-character groups and carries its duration in minutes. Even with the full source code a new key cannot be made without the private key that is not in the repository. Old keys are not accepted.

Changes (FR):
- L aide de configuration (ex-Tutoriel) s ouvre apres la cle, avec une page Ecran : 1080p, 1440p ou 4K et frequence. Moins de 144 Hz = 200 Hz (5 ms), 144-150 Hz et 360 Hz = 500 Hz (2 ms).
- Couleurs des murs : memes cartes que dans la configuration, chaque carte ouvre la roue chromatique, un bouton Configurer (F1) lance la capture guidee.
- Detection du mur orange corrigee (les nombres de PV coupaient la barre). Contour de la boite plus fin (2 px), boite rouge plus grande au depart.
- Plus aucun champ RVB : roue chromatique partout (boite de scan, reglages avances).
- Raccourcis : toutes les lignes au meme endroit (dont Invis et Verrou HUD), toujours synchronisees, echange automatique en cas de conflit.
- Icones Lucide alignees, survol plus leger (couleur et bordure uniquement), ligne Langue defilante avec la liste, defilement fluide de la section Mises a jour.
- Detection : mode Maintenir / Bascule (Touche unique supprime). Bascule : une pression lance le scan et le tir, une seconde pression arrete.
- Experimental : une touche de construction met le scan en pause 320 ms ; une touche autre que Mur annule le tir, tape la pompe et relance le scan. Le combo tire toujours Mur.
- HUD : sans minuteur de cle, sans contour interieur, sans icone de marque ; titre plus grand, frequence de scan en direct, raccourcis en gris, icone de verrou qui change avec l etat.
- Sons : le gresillement de fin est corrige (taille WAV doublee). Sons plus discrets, un curseur de volume pour tous, option Sons de survol dans Reglages. Les sons de clic et de survol utilisent vos fichiers WAV (click / hover) dans %USERPROFILE%\Downloads\sounds.
- Pilote manette : bandeau rouge en haut avec lien de telechargement quand ViGEmBus manque. Consignes 3x3 supprimees.
- Cles : signature Ed25519, seule la cle publique est dans l app, verification hors ligne a chaque lancement. Les anciennes cles ne fonctionnent plus.

Changes (DE):
- Einrichtung (frueher Tutorial) oeffnet nach dem Key mit einer neuen Anzeige-Seite: 1080p, 1440p, 4K und Bildwiederholrate. Unter 144 Hz = 200 Hz (5 ms), 144-150 Hz und 360 Hz = 500 Hz (2 ms).
- Wandfarben: gleiche Karten wie in der Einrichtung, Klick oeffnet den Farbkreis, ein Button Konfigurieren (F1) startet die gefuhrte Erfassung.
- Orange Wand-Erkennung repariert (die HP-Zahlen teilten den Balken). Rahmen duenner (2 px), roter Rahmen startet groesser.
- Keine RGB-Zahlenfelder mehr: Farbkreis ueberall (Scan-Box, Erweiterte Einstellungen).
- Hotkeys: alle Zeilen an einem Ort (inkl. Invis und HUD-Sperre), immer synchron, automatischer Tausch bei Konflikt.
- Lucide-Symbole exakt ausgerichtet, leichterer Hover (nur Farbe und Rahmen), Sprachzeile scrollt mit, Updates scrollen waehrend des Aufklappens.
- Erkennung: Halten / Umschalten statt Einzelschuss. Umschalten: einmal druecken startet Scannen und Schiessen, erneut druecken stoppt.
- Experimental: Bautaste pausiert den Scan 320 ms; eine andere Taste als Wand bricht den Schuss ab, tippt die Pumpgun und scannt weiter. Combo schiesst immer Wand.
- HUD: keine Key-Zeit, kein innerer Rahmen, kein Marken-Symbol; groesserer Titel, Live-Scanrate, graue Key-Hinweise, Schloss-Symbol wechselt mit dem Zustand.
- Sounds: Statisches Ende behoben (WAV-Groesse war doppelt). Leiser, ein Lautstaerkeregler fuer alle, Schalter Hover-Sounds in Einstellungen; Klick- und Hover-Sounds nutzen eigene WAV-Dateien (click / hover) aus %USERPROFILE%\Downloads\sounds.
- Controller-Treiber: roter Hinweis oben mit Download-Button, wenn ViGEmBus fehlt. 3x3-Hinweise entfernt.
- Keys: Ed25519-Signatur, nur der oeffentliche Schluessel ist im App-Code, Offline-Pruefung bei jedem Start. Alte Keys gelten nicht mehr.

Изменения (RU):
- Мастер настройки (бывшее Обучение) открывается после ввода ключа и получил страницу экрана: 1080p, 1440p, 4K и частота. Ниже 144 Гц = 200 Гц (5 мс), 144-150 Гц и 360 Гц = 500 Гц (2 мс).
- Цвета стены: те же карточки, что в мастере; клик открывает цветовой круг, кнопка Настроить (F1) запускает пошаговый захват.
- Исправлено распознавание оранжевой стены (цифры HP разрывали полосу). Рамка тоньше (2 px), красная рамка изначально больше.
- Поля RGB удалены везде: только цветовой круг (рамка сканирования, расширенные настройки).
- Горячие клавиши: все строки в одном месте (включая Invis и блокировку HUD), всегда синхронизированы, при конфликте клавиши меняются местами.
- Значки Lucide выровнены, наведение проще (только цвет и рамка), строка языка прокручивается со списком, обновления плавно прокручиваются при раскрытии.
- Режим обнаружения: Удержание / Переключатель вместо одиночного выстрела. Переключатель: одно нажатие запускает скан и стрельбу, повторное останавливает.
- Experimental: нажатие клавиши постройки ставит скан на паузу 320 мс; клавиша не Стена отменяет выстрел, жмёт дробовик и продолжает скан. Комбо всегда стреляет Стеной.
- HUD: без таймера ключа, без внутренней рамки и значка; крупнее заголовок, частота сканирования в реальном времени, подсказки клавиш серым, значок замка меняется по состоянию.
- Звуки: убран треск в конце (размер WAV был удвоен). Тише, один регулятор громкости для всех, переключатель звуков наведения в Настройках; звуки клика и наведения берутся из ваших WAV-файлов (click / hover) в %USERPROFILE%\Downloads\sounds.
- Драйвер контроллера: красное уведомление сверху с кнопкой загрузки, если нет ViGEmBus. Инструкции 3x3 удалены.
- Ключи: подпись Ed25519, в приложении только открытый ключ, проверка офлайн при каждом запуске. Старые ключи не принимаются.

Self-test and autotest passed in Actions run $($env:GITHUB_RUN_ID). Detection maths unchanged; 500 Hz (2 ms) remains the default for 144 Hz and higher.

"@


Step 'Publish v1.7.16 assets'
gh release view $tag --repo $repo 2>$null | Out-Null
if ($LASTEXITCODE -eq 0) {
  gh release edit $tag --repo $repo --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release edit failed.' }
} else {
  gh release create $tag --repo $repo --target $env:GITHUB_SHA --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }
}
$files = @(
  'dist\PixelMacro-v1.7.16.exe',
  'dist\RuntimeBroker-v1.7.16.exe',
  'dist\v1.7.16-shots.zip',
  'dist\SHA256SUMS.txt',
  'dist\PixelMacro.exe',
  'dist\Runtime Broker.exe'
)
gh release upload $tag @files --clobber --repo $repo
if ($LASTEXITCODE -ne 0) { throw 'gh release upload failed.' }
gh release view $tag --repo $repo --json name,url,assets

Step 'Commit v1.7.16 source to main'
git config user.name 'PixelMacro release bot'
git config user.email 'release-bot@users.noreply.github.com'
git add pixelmacro-changed tools
git commit -m 'v1.7.16 source and release pipeline' || echo 'no source changes'
git push origin HEAD:main
