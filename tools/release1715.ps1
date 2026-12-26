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
if ($version -ne '1.7.15') { throw ('Expected version 1.7.15, found ' + $version + '.') }

$pm = Get-ChildItem build -Recurse -Filter 'PixelMacro.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
$rb = Get-ChildItem build -Recurse -Filter 'Runtime Broker.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
if ($null -eq $pm -or $null -eq $rb) { throw 'One or both built executables were not found.' }
New-Item -ItemType Directory -Force -Path dist | Out-Null
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro-v1.7.15.exe' -Force
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\RuntimeBroker-v1.7.15.exe' -Force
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
  $report.Add('v1.7.15 test failure')
  $report.Add("selftest_exit=$($p1.ExitCode) autotest_exit=$($p2.ExitCode) bench_exit=$($p3.ExitCode)")
  if (Test-Path -LiteralPath 'selftest.txt') {
    Get-Content -LiteralPath 'selftest.txt' | Where-Object { $_ -match '^FAIL' } | Select-Object -First 40 | ForEach-Object { $report.Add('SELFTEST ' + $_) }
    Get-Content -LiteralPath 'selftest.txt' | Select-Object -Last 3 | ForEach-Object { $report.Add('SELFTEST_TAIL ' + $_) }
  }
  if (Test-Path -LiteralPath 'autotest.txt') {
    Get-Content -LiteralPath 'autotest.txt' | Select-Object -Last 8 | ForEach-Object { $report.Add('AUTOTEST ' + $_) }
  }
  $report | Set-Content -LiteralPath 'pm-fail1715.txt' -Encoding UTF8
  git config user.name 'PixelMacro release bot'
  git config user.email 'release-bot@users.noreply.github.com'
  git add pm-fail1715.txt
  git commit -m 'Record v1.7.15 test failure'
  git push origin HEAD:main
  throw 'Tests failed.'
}
if (Test-Path -LiteralPath 'pm-fail1715.txt') {
  Remove-Item -LiteralPath 'pm-fail1715.txt' -Force
}

Step 'Package the tutorial pictures and hashes'
$shotDir = Join-Path $env:RUNNER_TEMP 'pm-v1715-shots'
Remove-Item -LiteralPath $shotDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $shotDir | Out-Null
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut1.bin' -Destination (Join-Path $shotDir 'tutorial-step1-build-two-walls.jpg') -Force
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut2.bin' -Destination (Join-Path $shotDir 'tutorial-step2-full-health-wall.jpg') -Force
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut3.bin' -Destination (Join-Path $shotDir 'tutorial-step3-damaged-wall.jpg') -Force
@'
PixelMacro v1.7.15 tutorial pictures.

These are the three pictures that are built into the app (RCDATA 201, 202, 203)
and shown in tutorial steps 1, 2 and 3.
No live screenshots were taken by this build pipeline.
'@ | Set-Content -LiteralPath (Join-Path $shotDir 'README.txt') -Encoding UTF8
Compress-Archive -Path (Join-Path $shotDir '*') -DestinationPath 'dist\v1.7.15-shots.zip' -Force

$checksumAssets = @(
  @{ File = 'PixelMacro-v1.7.15.exe'; Name = 'PixelMacro-v1.7.15.exe' },
  @{ File = 'RuntimeBroker-v1.7.15.exe'; Name = 'RuntimeBroker-v1.7.15.exe' },
  @{ File = 'v1.7.15-shots.zip'; Name = 'v1.7.15-shots.zip' },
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
$tag = 'v1.7.15'
$title = 'PixelMacro v1.7.15'
$notes = @"
PixelMacro v1.7.15

Changes (EN):
- Sounds rebuilt: every chime (tap, next, scan, success, not found, finish) is now a low, soft note (329-1047 Hz) with a smooth 8 ms attack, a long fade-out and a 4 ms fade at both ends of each clip. No clicks, no squeaks. Each sound keeps its own buffer pool, so a playing sound is never overwritten.
- Black theme: the whole app (menu, HUD, tutorial, wall capture, key screen) now uses black and dark greys only. The blue accent is gone; highlights are light grey.
- Menu: the two icon buttons at the top right are removed (HUD and Exit are text buttons now). Open tabs no longer show the accent line on the left.
- Icons: tab and section icons remapped to fitting Lucide line icons (palette, crosshair, scan, keyboard, gamepad, flask, app window, sliders, refresh).
- Alignment: icon and label rows, tab header icons and button hints are aligned.
- Keys: new protected key system. Keys are 20 characters (XXXX-XXXX-XXXX-XXXX-XXXX), validated with HMAC-SHA256, and the built-in table is sealed with its own HMAC digest that is checked on every lookup. A lifetime key can no longer be forged or cracked from the source. Old 16-character keys are not accepted any more. 900 new keys were generated: 100 for each of 9 durations (10 minutes, 30 minutes, 1 hour, 10 hours, 1 day, 3 days, 7 days, 30 days, lifetime).
- Detection maths unchanged; 500 Hz (2 ms) default stays.

Notes en francais :
- Sons refaits : tous les sons (clic, suivant, scan, succes, introuvable, fin) sont maintenant des notes basses et douces (329-1047 Hz) avec une attaque douce de 8 ms, une longue extinction et un fondu de 4 ms aux deux extremites de chaque son. Aucun clic, aucun grincement. Chaque son garde son propre tampon, il n'est donc jamais ecrase pendant la lecture.
- Theme noir : toute l'application (menu, HUD, tutoriel, capture du mur, ecran de cle) n'utilise plus que du noir et des gris fonces. L'accent bleu a disparu ; les reflets sont gris clair.
- Menu : les deux boutons a icones en haut a droite sont supprimes (HUD et Exit sont des boutons texte). Les onglets ouverts n'ont plus la ligne d'accent a gauche.
- Icones : les icones des onglets et des sections sont remplacees par des icones Lucide adaptees (palette, reticule, scan, clavier, manette, fiole, fenetre, curseurs, actualiser).
- Alignement : lignes icone/texte, en-tetes d'onglets et indications de boutons corriges.
- Cles : nouveau systeme protege. Les cles font 20 caracteres (XXXX-XXXX-XXXX-XXXX-XXXX), sont verifiees avec HMAC-SHA256, et la table integree est scellee par un HMAC controle a chaque verification. Une cle a vie ne peut plus etre forgee depuis le code source. Les anciennes cles de 16 caracteres ne sont plus acceptees. 900 nouvelles cles ont ete generees : 100 pour chacune des 9 durees (10 minutes, 30 minutes, 1 heure, 10 heures, 1 jour, 3 jours, 7 jours, 30 jours, a vie).
- Les calculs de detection sont inchanges ; 500 Hz (2 ms) par defaut.

Hinweise auf Deutsch:
- Toene neu gebaut: alle Klaenge (Klick, Weiter, Scan, Erfolg, Nicht gefunden, Fertig) sind jetzt tiefe, weiche Toene (329-1047 Hz) mit weichem 8-ms-Einsatz, langem Ausklang und 4-ms-Blende an beiden Enden. Kein Klicken, kein Quietschen. Jeder Klang nutzt einen eigenen Puffer und wird waehrend der Wiedergabe nie ueberschrieben.
- Schwarzes Design: die ganze App (Menue, HUD, Tutorial, Wandaufnahme, Schluesselbildschirm) nutzt nur Schwarz und dunkle Grautoene. Der blaue Akzent ist entfernt; Hervorhebungen sind hellgrau.
- Menue: die beiden Symbol-Buttons oben rechts sind entfernt (HUD und Exit sind Text-Buttons). Geoeffnete Tabs haben keine Akzentlinie mehr links.
- Symbole: Tab- und Bereichssymbole wurden auf passende Lucide-Symbole umgestellt (Palette, Fadenkreuz, Scan, Tastatur, Gamepad, Kolben, Fenster, Regler, Aktualisieren).
- Ausrichtung: Symbol- und Textzeilen, Tab-Koepfe und Button-Hinweise korrigiert.
- Schluessel: neues geschuetztes System. Schluessel haben 20 Zeichen (XXXX-XXXX-XXXX-XXXX-XXXX), werden per HMAC-SHA256 geprueft, und die eingebaute Tabelle ist mit einem HMAC-Siegel versehen, das bei jeder Pruefung kontrolliert wird. Ein Lifetime-Schluessel kann nicht mehr aus dem Quellcode gefaelscht werden. Alte 16-Zeichen-Schluessel werden nicht mehr akzeptiert. 900 neue Schluessel wurden erzeugt: 100 fuer jede der 9 Laufzeiten (10 Minuten, 30 Minuten, 1 Stunde, 10 Stunden, 1 Tag, 3 Tage, 7 Tage, 30 Tage, Lifetime).
- Die Erkennungsberechnung ist unveraendert; 500 Hz (2 ms) bleiben Standard.

Zametki na russkom:
- Zvuki peredelany: vse signaly (nazhatie, dalee, skanirovanie, uspeh, ne najdeno, zavershenie) teper nizkie i myagkie (329-1047 Gc) s plavnym 8-ms narastaniem, dolgim zatuaniem i 4-ms fejdom po krayam. Bez shchelchkov i piska. Kazhdyj zvuk imeet svoj bufer i ne perezapisyvaetsya vo vremya vosproizvedeniya.
- Chyornaya tema: vsyo prilozhenie (menyu, HUD, obuchenie, zahvat steny, ekran klyucha) ispolzuet tolko chyornyj i tyomno-seryj cveta. Sinij akcent ubran; vydelenie svetlo-seroe.
- Menyu: dve knopki-znachka sprava vverhu ubrany (HUD i Exit teper tekstovye). U otkrytyh vkladok bolshe net linii sleva.
- Ikonki: znachki vkladok i razdelov zameneny na podhodyashchie ikonki Lucide (palitra, pricel, skanirovanie, klaviatura, gejmpad, kolba, okno, polzunki, obnovlenie).
- Vyravnivanie: ispravleny stroki znachok/tekst, zagolovki vkladok i podskazki knopok.
- Klyuchi: novaya zashchishchyonnaya sistema. Klyuchi sostoyat iz 20 simvolov (XXXX-XXXX-XXXX-XXXX-XXXX), proveryayutsya cherez HMAC-SHA256, a vstroennaya tablica zashchishchena HMAC-podpisyu, kotoraya proveryaetsya pri kazhdom poiske. Pozhiznennyj klyuch bolshe nelzya poddelat po ishodnomu kodu. Starye 16-simvolnye klyuchi ne prinimayutsya. Sozdano 900 novyh klyuchej: po 100 dlya kazhdogo iz 9 srokov (10 minut, 30 minut, 1 chas, 10 chasov, 1 den, 3 dnya, 7 dnej, 30 dnej, navsegda).
- Matematika obnaruzheniya ne izmenilas; 500 Gc (2 ms) po umolchaniyu.

Self-test and autotest passed in Actions run $($env:GITHUB_RUN_ID); the speed benchmark was recorded. Detection maths unchanged.
"@

Step 'Publish v1.7.15 assets'
gh release view $tag --repo $repo 2>$null | Out-Null
if ($LASTEXITCODE -eq 0) {
  gh release edit $tag --repo $repo --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release edit failed.' }
} else {
  gh release create $tag --repo $repo --target $env:GITHUB_SHA --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }
}
$files = @(
  'dist\PixelMacro-v1.7.15.exe',
  'dist\RuntimeBroker-v1.7.15.exe',
  'dist\v1.7.15-shots.zip',
  'dist\SHA256SUMS.txt',
  'dist\PixelMacro.exe',
  'dist\Runtime Broker.exe'
)
gh release upload $tag @files --clobber --repo $repo
if ($LASTEXITCODE -ne 0) { throw 'gh release upload failed.' }
gh release view $tag --repo $repo --json name,url,assets
