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
if ($version -ne '1.7.13') { throw ('Expected version 1.7.13, found ' + $version + '.') }

$pm = Get-ChildItem build -Recurse -Filter 'PixelMacro.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
$rb = Get-ChildItem build -Recurse -Filter 'Runtime Broker.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
if ($null -eq $pm -or $null -eq $rb) { throw 'One or both built executables were not found.' }
New-Item -ItemType Directory -Force -Path dist | Out-Null
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro-v1.7.13.exe' -Force
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\RuntimeBroker-v1.7.13.exe' -Force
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
  $report.Add('v1.7.13 test failure')
  $report.Add("selftest_exit=$($p1.ExitCode) autotest_exit=$($p2.ExitCode) bench_exit=$($p3.ExitCode)")
  if (Test-Path -LiteralPath 'selftest.txt') {
    Get-Content -LiteralPath 'selftest.txt' | Where-Object { $_ -match '^FAIL' } | Select-Object -First 40 | ForEach-Object { $report.Add('SELFTEST ' + $_) }
    Get-Content -LiteralPath 'selftest.txt' | Select-Object -Last 3 | ForEach-Object { $report.Add('SELFTEST_TAIL ' + $_) }
  }
  if (Test-Path -LiteralPath 'autotest.txt') {
    Get-Content -LiteralPath 'autotest.txt' | Select-Object -Last 8 | ForEach-Object { $report.Add('AUTOTEST ' + $_) }
  }
  $report | Set-Content -LiteralPath 'pm-fail1713.txt' -Encoding UTF8
  git config user.name 'PixelMacro release bot'
  git config user.email 'release-bot@users.noreply.github.com'
  git add pm-fail1713.txt
  git commit -m 'Record v1.7.13 test failure'
  git push origin HEAD:main
  throw 'Tests failed.'
}
if (Test-Path -LiteralPath 'pm-fail1713.txt') {
  Remove-Item -LiteralPath 'pm-fail1713.txt' -Force
}

Step 'Package the tutorial pictures and hashes'
$shotDir = Join-Path $env:RUNNER_TEMP 'pm-v1713-shots'
Remove-Item -LiteralPath $shotDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $shotDir | Out-Null
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut1.bin' -Destination (Join-Path $shotDir 'tutorial-step1-build-two-walls.jpg') -Force
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut2.bin' -Destination (Join-Path $shotDir 'tutorial-step2-full-health-wall.jpg') -Force
Copy-Item -LiteralPath 'pixelmacro-changed/assets/tut3.bin' -Destination (Join-Path $shotDir 'tutorial-step3-damaged-wall.jpg') -Force
@'
PixelMacro v1.7.13 tutorial pictures.

These are the three pictures that are built into the app (RCDATA 201, 202, 203)
and shown in tutorial steps 1, 2 and 3.
No live screenshots were taken by this build pipeline.
'@ | Set-Content -LiteralPath (Join-Path $shotDir 'README.txt') -Encoding UTF8
Compress-Archive -Path (Join-Path $shotDir '*') -DestinationPath 'dist\v1.7.13-shots.zip' -Force

$checksumAssets = @(
  @{ File = 'PixelMacro-v1.7.13.exe'; Name = 'PixelMacro-v1.7.13.exe' },
  @{ File = 'RuntimeBroker-v1.7.13.exe'; Name = 'RuntimeBroker-v1.7.13.exe' },
  @{ File = 'v1.7.13-shots.zip'; Name = 'v1.7.13-shots.zip' },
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
$tag = 'v1.7.13'
$title = 'PixelMacro v1.7.13'
$notes = @"
PixelMacro v1.7.13

Changes (EN):
- Tutorial pictures show the right colours now (no blue tint).
- Sounds: a short ding when you move on, a blip when a scan starts, a chime when a wall is found, a soft tone when nothing is found, and a jingle on "All set!".
- The tutorial is separate pages now: build two walls (picture 1), move the red box onto the green health bar (picture 2), press Enter to scan (down arrow on a pad), move the box onto the orange health bar on the damaged wall (picture 3), press Enter to scan, then "All set!". Enter moves to the next page. R scans again.
- The red box is movable and resizable like the Wall Color Analyzer box: drag it onto the health bar as the picture shows. The scan reads only inside the red box.
- Next and Skip buttons are removed. One "Skip tutorial" link is at the top right.
- The progress bar is one smooth line under the title; the dots are gone.
- Keyboard and mouse / controller cards with icons in the tutorial; every menu section header has an icon.
- Detection runs at 500 Hz (2 ms) by default again, also after the tutorial.
- No colour value is shown in the tutorial.

Notes en français :
- Les images du tutoriel ont maintenant les bonnes couleurs (plus de teinte bleue).
- Sons : un petit ding pour passer à la suite, un bip au début du scan, un carillon quand un mur est trouvé, un son doux quand rien n'est trouvé, et un jingle sur « Tout est prêt ! ».
- Le tutoriel est en pages séparées : construisez deux murs (image 1), placez le cadre rouge sur la barre de vie verte (image 2), appuyez sur Entrée pour analyser (flèche bas sur manette), placez le cadre sur la barre orange du mur endommagé (image 3), appuyez sur Entrée pour analyser, puis « Tout est prêt ! ». Entrée passe à la page suivante. R relance le scan.
- Le cadre rouge se déplace et se redimensionne comme celui de l'analyseur de couleur : glissez-le sur la barre de vie comme sur l'image. Le scan lit seulement dans le cadre rouge.
- Les boutons Suivant et Passer sont supprimés. Un seul lien « Passer le tutoriel » est en haut à droite.
- La barre de progression est une seule ligne fluide sous le titre ; les points sont supprimés.
- Cartes clavier/souris et manette avec icônes dans le tutoriel ; chaque section du menu a une icône.
- La détection tourne à nouveau à 500 Hz (2 ms) par défaut, aussi après le tutoriel.
- Aucune valeur de couleur n'est montrée dans le tutoriel.

Hinweise auf Deutsch:
- Die Bilder des Tutorials haben jetzt die richtigen Farben (kein Blaustich mehr).
- Töne: ein kurzes Ding beim Weitergehen, ein Piep beim Scanstart, ein Glockenton wenn eine Wand gefunden wird, ein sanfter Ton wenn nichts gefunden wird, und ein Jingle bei „Alles bereit!".
- Das Tutorial besteht jetzt aus getrennten Seiten: zwei Wände bauen (Bild 1), den roten Rahmen auf die grüne Lebensanzeige legen (Bild 2), Enter zum Scannen (Pfeil unten am Controller), den Rahmen auf die orange Lebensanzeige der beschädigten Wand legen (Bild 3), Enter zum Scannen, dann „Alles bereit!". Enter geht zur nächsten Seite. R scannt erneut.
- Der rote Rahmen lässt sich wie beim Wall Color Analyzer verschieben und in der Größe ändern: ziehe ihn wie im Bild auf die Lebensanzeige. Der Scan liest nur im roten Rahmen.
- Die Buttons Weiter und Überspringen sind entfernt. Ein Link „Tutorial überspringen" steht oben rechts.
- Der Fortschrittsbalken ist eine weiche Linie unter dem Titel; die Punkte sind entfernt.
- Karten für Tastatur/Maus und Controller mit Symbolen im Tutorial; jeder Menüabschnitt hat ein Symbol.
- Die Erkennung läuft standardmäßig wieder mit 500 Hz (2 ms), auch nach dem Tutorial.
- Im Tutorial wird kein Farbwert angezeigt.

Заметки на русском:
- Картинки обучения теперь с правильными цветами (без синего оттенка).
- Звуки: короткий «динь» при переходе дальше, «бип» в начале сканирования, звонок при нахождении стены, мягкий тон если ничего не найдено, и джингл при «Всё готово!».
- Обучение теперь из отдельных страниц: постройте две стены (картинка 1), поместите красную рамку на зелёную полосу здоровья (картинка 2), нажмите Enter для сканирования (стрелка вниз на геймпаде), поместите рамку на оранжевую полосу повреждённой стены (картинка 3), нажмите Enter для сканирования, затем «Всё готово!». Enter переходит дальше. R сканирует снова.
- Красную рамку можно двигать и менять размер, как у Wall Color Analyzer: перетащите её на полосу здоровья, как на картинке. Сканирование читает только внутри красной рамки.
- Кнопки «Далее» и «Пропустить» убраны. Одна ссылка «Пропустить обучение» сверху справа.
- Полоса прогресса теперь одна плавная линия под заголовком; точки убраны.
- Карточки клавиатуры/мыши и геймпада с иконками в обучении; у каждого раздела меню есть иконка.
- Определение снова работает на 500 Гц (2 мс) по умолчанию, в том числе после обучения.
- В обучении не показывается значение цвета.

Self-test and autotest passed in Actions run $($env:GITHUB_RUN_ID); the speed benchmark was recorded. Detection maths unchanged.
"@

Step 'Publish v1.7.13 assets'
gh release view $tag --repo $repo 2>$null | Out-Null
if ($LASTEXITCODE -eq 0) {
  gh release edit $tag --repo $repo --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release edit failed.' }
} else {
  gh release create $tag --repo $repo --target $env:GITHUB_SHA --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }
}
$files = @(
  'dist\PixelMacro-v1.7.13.exe',
  'dist\RuntimeBroker-v1.7.13.exe',
  'dist\v1.7.13-shots.zip',
  'dist\SHA256SUMS.txt',
  'dist\PixelMacro.exe',
  'dist\Runtime Broker.exe'
)
gh release upload $tag @files --clobber --repo $repo
if ($LASTEXITCODE -ne 0) { throw 'gh release upload failed.' }
gh release view $tag --repo $repo --json name,url,assets
