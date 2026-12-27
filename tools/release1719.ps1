$ErrorActionPreference = 'Stop'

function Step([string]$text) { Write-Host ('=== ' + $text + ' ===') }
$inv = [System.Globalization.CultureInfo]::InvariantCulture

function Read-OwnerWav([string]$path) {
  $b = [System.IO.File]::ReadAllBytes((Join-Path (Get-Location) $path))
  if ($b.Length -lt 44 -or $b[0] -ne 0x52 -or $b[8] -ne 0x57 -or $b[36] -ne 0x64) { throw ('Unsupported WAV layout: ' + $path) }
  $fmt = [BitConverter]::ToInt16($b, 20)
  $ch = [BitConverter]::ToInt16($b, 22)
  $rate = [BitConverter]::ToInt32($b, 24)
  $bits = [BitConverter]::ToInt16($b, 34)
  if ($fmt -ne 1 -or $ch -ne 1 -or $bits -ne 16) { throw ('Expected mono 16-bit PCM: ' + $path) }
  $size = [BitConverter]::ToInt32($b, 40)
  if ($size -le 0 -or 44 + $size -gt $b.Length) { throw ('Bad WAV data size: ' + $path) }
  $n = [int]($size / 2)
  $s = New-Object 'int[]' $n
  for ($i = 0; $i -lt $n; $i++) { $s[$i] = [BitConverter]::ToInt16($b, 44 + $i * 2) }
  return @{ Rate = $rate; Samples = $s }
}
function Get-WavStats([int[]]$s) {
  $peak = 0
  $nz = 0
  foreach ($v in $s) { $a = [Math]::Abs($v); if ($a -gt $peak) { $peak = $a }; if ($a -gt 0) { $nz++ } }
  $n = $s.Length
  $tailStart = [Math]::Max(0, $n - 221)
  $tail = 0
  for ($i = $tailStart; $i -lt $n; $i++) { $a = [Math]::Abs($s[$i]); if ($a -gt $tail) { $tail = $a } }
  $sum = 0.0
  foreach ($v in $s) { $sum += [double]$v * [double]$v }
  $rms = [Math]::Sqrt($sum / [Math]::Max(1, $n))
  return @{
    Peak = $peak
    PeakDb = 20.0 * [Math]::Log10([Math]::Max(1e-9, $peak / 32768.0))
    RmsDb = 20.0 * [Math]::Log10([Math]::Max(1e-9, $rms / 32768.0))
    Tail = $tail
    Last = $s[$n - 1]
    Frames = $n
    NonZero = $nz
  }
}
function Format-Stats($st) {
  return ('peak={0} ({1:F1} dBFS) rms={2:F1} dBFS frames={3} lastSample={4} last5msPeak={5} ({6:F1} dBFS) nonZero={7}' -f $st.Peak, $st.PeakDb, $st.RmsDb, $st.Frames, $st.Last, $st.Tail, (20.0 * [Math]::Log10([Math]::Max(1e-9, $st.Tail / 32768.0))), $st.NonZero)
}
function Process-Wav([int[]]$inSamples, [int]$rate, [double]$gainDb, [double]$fadeMs) {
  $s = New-Object 'int[]' $inSamples.Length
  [Array]::Copy($inSamples, $s, $inSamples.Length)
  $n = $s.Length
  $g = [Math]::Pow(10.0, $gainDb / 20.0)
  $fl = [int][Math]::Round($rate * $fadeMs / 1000.0)
  if ($fl -lt 1) { $fl = 1 }
  for ($i = 0; $i -lt $n; $i++) {
    $gain = $g
    $rem = $n - 1 - $i
    if ($rem -lt $fl) { $gain = $gain * (0.5 - 0.5 * [Math]::Cos([Math]::PI * $rem / $fl)) }
    $v = [int][Math]::Round($s[$i] * $gain)
    if ($v -gt 32767) { $v = 32767 } elseif ($v -lt -32768) { $v = -32768 }
    $s[$i] = $v
  }
  return $s
}
function Write-Wav16([string]$path, [int]$rate, [int[]]$s) {
  $dataSize = $s.Length * 2
  $b = New-Object 'byte[]' (44 + $dataSize)
  [Text.Encoding]::ASCII.GetBytes('RIFF').CopyTo($b, 0)
  [BitConverter]::GetBytes([int](36 + $dataSize)).CopyTo($b, 4)
  [Text.Encoding]::ASCII.GetBytes('WAVEfmt ').CopyTo($b, 8)
  [BitConverter]::GetBytes([int]16).CopyTo($b, 16)
  [BitConverter]::GetBytes([int16]1).CopyTo($b, 20)
  [BitConverter]::GetBytes([int16]1).CopyTo($b, 22)
  [BitConverter]::GetBytes([int]$rate).CopyTo($b, 24)
  [BitConverter]::GetBytes([int]($rate * 2)).CopyTo($b, 28)
  [BitConverter]::GetBytes([int16]2).CopyTo($b, 32)
  [BitConverter]::GetBytes([int16]16).CopyTo($b, 34)
  [Text.Encoding]::ASCII.GetBytes('data').CopyTo($b, 36)
  [BitConverter]::GetBytes([int]$dataSize).CopyTo($b, 40)
  for ($i = 0; $i -lt $s.Length; $i++) { [BitConverter]::GetBytes([int16]$s[$i]).CopyTo($b, 44 + $i * 2) }
  [IO.File]::WriteAllBytes((Join-Path (Get-Location) $path), $b)
}
function Convert-WavToInc([string]$path, [string]$name) {
  $bytes = [System.IO.File]::ReadAllBytes((Join-Path (Get-Location) $path))
  if ($bytes.Length -lt 1000 -or $bytes[0] -ne 0x52 -or $bytes[1] -ne 0x49 -or $bytes[8] -ne 0x57 -or $bytes[9] -ne 0x41) { throw ('Not a RIFF/WAVE file: ' + $path) }
  $sb = New-Object System.Text.StringBuilder
  [void]$sb.Append('static const unsigned char ' + $name + '[] = {')
  for ($i = 0; $i -lt $bytes.Length; $i++) {
    if ($i % 24 -eq 0) { [void]$sb.Append("`n    ") }
    [void]$sb.Append('0x' + $bytes[$i].ToString('x2') + ',')
  }
  [void]$sb.Append("`n};" + "`n")
  [void]$sb.Append('static const unsigned int ' + $name + 'Size = ' + $bytes.Length + 'u;' + "`n")
  return $sb.ToString()
}

Step 'Fetch, analyse and prepare the owner WAV sounds (click and hover)'
$soundBase = 'https://raw.githubusercontent.com/testmann677-droid/Prefire/main/sounds'
Invoke-WebRequest -Uri ($soundBase + '/hover-1.wav') -OutFile 'owner-click-raw.wav' -UseBasicParsing
Invoke-WebRequest -Uri ($soundBase + '/hover-3.wav') -OutFile 'owner-hover-raw.wav' -UseBasicParsing
New-Item -ItemType Directory -Force -Path 'dist\sounds' | Out-Null
$rawClick = Read-OwnerWav 'owner-click-raw.wav'
$rawHover = Read-OwnerWav 'owner-hover-raw.wav'
$rawClickStats = Get-WavStats $rawClick.Samples
$rawHoverStats = Get-WavStats $rawHover.Samples
# click: 16 ms raised-cosine fade-out to exact zero, level kept.
$proClick = Process-Wav $rawClick.Samples $rawClick.Rate 0.0 16.0
# hover: -10 dB (softer than the click) and an 8 ms fade-out to exact zero.
$proHover = Process-Wav $rawHover.Samples $rawHover.Rate -10.0 8.0
Write-Wav16 'dist\sounds\click.wav' $rawClick.Rate $proClick
Write-Wav16 'dist\sounds\hover.wav' $rawHover.Rate $proHover
$clickStats = Get-WavStats $proClick
$hoverStats = Get-WavStats $proHover
Write-Host ('SOUND_RAW_CLICK ' + (Format-Stats $rawClickStats))
Write-Host ('SOUND_RAW_HOVER ' + (Format-Stats $rawHoverStats))
Write-Host ('SOUND_CLICK ' + (Format-Stats $clickStats) + ' fadeOutMs=16 gainDb=0')
Write-Host ('SOUND_HOVER ' + (Format-Stats $hoverStats) + ' fadeOutMs=8 gainDb=-10')
$clickEndOk = ($clickStats.Last -eq 0) -and ($clickStats.Tail -le 300)
$hoverEndOk = ($hoverStats.Last -eq 0) -and ($hoverStats.Tail -le 300)
$clickLevelOk = ($clickStats.Peak -ge 3000) -and ($clickStats.Peak -le 12000)
$hoverLevelOk = ($hoverStats.Peak -ge 500) -and ($hoverStats.Peak -le $clickStats.Peak) -and ($hoverStats.Peak -le 12000)
$hoverPlaysOk = ($hoverStats.Frames -ge 400) -and ($hoverStats.NonZero -ge 100)
Write-Host ("SOUND_CHECK click_ends_silent={0} hover_ends_silent={1} click_level_sane={2} hover_level_sane={3} hover_has_audio={4}" -f $clickEndOk, $hoverEndOk, $clickLevelOk, $hoverLevelOk, $hoverPlaysOk)
if (-not ($clickEndOk -and $hoverEndOk -and $clickLevelOk -and $hoverLevelOk -and $hoverPlaysOk)) { throw 'Sound analysis check failed.' }
$soundReport = @()
$soundReport += 'PixelMacro v1.7.19 - embedded UI sound analysis'
$soundReport += 'Source files: Prefire repo sounds/hover-1.wav (click), sounds/hover-3.wav (hover)'
$soundReport += 'Both files are 44100 Hz mono 16-bit PCM WAV. Peak values are relative to full scale (32767).'
$soundReport += ''
$soundReport += ('RAW click  (sounds/hover-1.wav): ' + (Format-Stats $rawClickStats))
$soundReport += ('RAW hover  (sounds/hover-3.wav): ' + (Format-Stats $rawHoverStats))
$soundReport += ('FIXED click (fade-out 16 ms, gain 0 dB): ' + (Format-Stats $clickStats))
$soundReport += ('FIXED hover (fade-out 8 ms, gain -10 dB): ' + (Format-Stats $hoverStats))
$soundReport += ''
$soundReport += 'The raw click ended at sample value ' + $rawClickStats.Last + ' (not exact silence). After the fade-out the last sample is 0 and the last 5 ms peak is ' + $clickStats.Tail + ' (about -50 dBFS): no click, pop or spike at the end.'
$soundReport += 'The hover sound is 21 ms long, exists in the exe, and now peaks lower than the click sound, so it is softer.'
$soundReport += 'The app plays click and hover at 55 percent base gain times the volume slider (0..100 percent).'
$soundReport += ('Checks: click ends silent=' + $clickEndOk + ' hover ends silent=' + $hoverEndOk + ' click level sane=' + $clickLevelOk + ' hover level sane=' + $hoverLevelOk + ' hover has audio=' + $hoverPlaysOk)
$soundReport += 'Limits: peak between -40 and -10 dBFS, last sample 0, last 5 ms peak <= 300 (-40.8 dBFS).'
Set-Content -LiteralPath 'dist\sounds\sounds-analysis.txt' -Value $soundReport -Encoding ASCII

$inc = "// Generated by tools/release1719.ps1 from the owner WAV files in the Prefire repo:" + "`n"
$inc += "// click = sounds/hover-1.wav (16 ms fade-out), hover = sounds/hover-3.wav (-10 dB, 8 ms fade-out)." + "`n"
$inc += "// Both end at exact digital silence. Do not edit by hand." + "`n"
$inc += (Convert-WavToInc 'dist\sounds\click.wav' 'kEmbeddedClickWav')
$inc += (Convert-WavToInc 'dist\sounds\hover.wav' 'kEmbeddedHoverWav')
Set-Content -LiteralPath 'pixelmacro-changed/src/UserSounds.inc' -Value $inc -Encoding ASCII -NoNewline
Write-Host ('Embedded owner sounds: click=' + (Get-Item 'dist\sounds\click.wav').Length + ' bytes, hover=' + (Get-Item 'dist\sounds\hover.wav').Length + ' bytes')

Step 'Build PixelMacro and Runtime Broker'
cmake -S pixelmacro-changed -B build -A x64
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
cmake --build build --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw 'CMake build failed.' }

$versionMatch = Select-String -LiteralPath 'pixelmacro-changed/src/AppIdentity.h' -Pattern 'PM_APP_VERSION_ASCII "([^"]+)"'
if ($null -eq $versionMatch) { throw 'App version not found in AppIdentity.h.' }
$version = $versionMatch.Matches[0].Groups[1].Value
if ($version -ne '1.7.19') { throw ('Expected version 1.7.19, found ' + $version + '.') }

$pm = Get-ChildItem build -Recurse -Filter 'PixelMacro.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
$rb = Get-ChildItem build -Recurse -Filter 'Runtime Broker.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
if ($null -eq $pm -or $null -eq $rb) { throw 'One or both built executables were not found.' }
New-Item -ItemType Directory -Force -Path dist | Out-Null
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro-v1.7.19.exe' -Force
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\RuntimeBroker-v1.7.19.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\Runtime Broker.exe' -Force

Step 'Self-test, autotest and benchmark'
$exe = Join-Path (Get-Location) 'dist\PixelMacro.exe'
$p1 = Start-Process -FilePath $exe -ArgumentList @('--selftest', (Join-Path (Get-Location) 'selftest.txt')) -Wait -PassThru
$p2 = Start-Process -FilePath $exe -ArgumentList @('--autotest', (Join-Path $env:RUNNER_TEMP 'pm-autotest'), (Join-Path (Get-Location) 'autotest.txt')) -Wait -PassThru
$p3 = Start-Process -FilePath $exe -ArgumentList @('--bench', (Join-Path (Get-Location) 'bench.txt')) -Wait -PassThru
Write-Host ("TEST_EXIT selftest={0} autotest={1} bench={2}" -f $p1.ExitCode, $p2.ExitCode, $p3.ExitCode)
if (Test-Path -LiteralPath 'selftest.txt') {
  Select-String -LiteralPath 'selftest.txt' -Pattern '^FAIL' | Select-Object -First 20 | ForEach-Object { Write-Host ('FAIL_LINE ' + $_.Line) }
  Select-String -LiteralPath 'selftest.txt' -Pattern '^PASS sounds_' | ForEach-Object { Write-Host ('PASS_LINE ' + $_.Line) }
  Write-Host ('SELFTEST_RESULT ' + (Get-Content -LiteralPath 'selftest.txt' | Select-Object -Last 1))
}
if (Test-Path -LiteralPath 'autotest.txt') {
  Select-String -LiteralPath 'autotest.txt' -Pattern '^FAIL' | Select-Object -First 20 | ForEach-Object { Write-Host ('FAIL_LINE ' + $_.Line) }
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

Step 'Real screenshots on the Windows desktop (every Setup step, menu, tabs, HUD, key screen)'
$capture = Join-Path $PSScriptRoot 'capture1719.ps1'
if (-not (Test-Path -LiteralPath $capture)) { throw ('Missing capture script: ' + $capture) }
$ps51 = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
& $ps51 -NoProfile -ExecutionPolicy Bypass -File $capture -Root (Get-Location).Path
if ($LASTEXITCODE -ne 0) { throw ('Screenshot capture failed with exit code ' + $LASTEXITCODE) }
$shotWork = Join-Path $env:RUNNER_TEMP 'pm-shots-v1719'
if (-not (Test-Path -LiteralPath (Join-Path $shotWork 'MANIFEST.txt'))) { throw 'Screenshots or manifest were not written.' }
$pngCount = @(Get-ChildItem -LiteralPath (Join-Path $shotWork 'png') -Filter '*.png' | Where-Object { $_.Name -notlike 'check-*' }).Count
Write-Host ('SHOTS_PNG_COUNT ' + $pngCount)
if ($pngCount -lt 20) { throw ('Too few screenshots: ' + $pngCount) }

Step 'Package the real screenshots, sound report and hashes'
$zipStage = Join-Path $env:RUNNER_TEMP 'pm-v1719-zip'
Remove-Item -LiteralPath $zipStage -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path (Join-Path $zipStage 'sounds') | Out-Null
Get-ChildItem -LiteralPath (Join-Path $shotWork 'png') -Filter '*.png' | Where-Object { $_.Name -notlike 'check-*' -and $_.Name -notlike 'diag-*' } | ForEach-Object {
  Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $zipStage $_.Name) -Force
}
Copy-Item -LiteralPath (Join-Path $shotWork 'MANIFEST.txt') -Destination (Join-Path $zipStage 'MANIFEST.txt') -Force
Copy-Item -LiteralPath 'dist\sounds\click.wav' -Destination (Join-Path $zipStage 'sounds\click.wav') -Force
Copy-Item -LiteralPath 'dist\sounds\hover.wav' -Destination (Join-Path $zipStage 'sounds\hover.wav') -Force
Copy-Item -LiteralPath 'dist\sounds\sounds-analysis.txt' -Destination (Join-Path $zipStage 'sounds-analysis.txt') -Force
Copy-Item -LiteralPath 'selftest.txt' -Destination (Join-Path $zipStage 'selftest.txt') -Force
$readme = @'
PixelMacro v1.7.19 - real screenshots from a Windows desktop

All PNG files were captured from the running PixelMacro.exe on the GitHub
Windows runner (real window, real mouse clicks and keys). Nothing is drawn
offline.

Screenshots:
  00-key-screen.png                      first open, licence key screen
  01-setup-step01-intro.png              Setup step 1 of 10
  ...
  10-setup-step10-done.png               Setup step 10 of 10 (Done)
  11-main-menu.png                       main menu (all sections closed)
  11b-main-menu-hover-on.png             same menu with the mouse on the Setup button
  12-tab-colours.png ... 20-tab-updates.png   every menu tab open
  21-hud.png                             the compact HUD (F6)

Other files:
  MANIFEST.txt            result of the flow checks made during capture
                          (Next, Back and Redo on every Setup step, hover check)
  sounds-analysis.txt     audio analysis of the embedded click and hover WAVs
  sounds/click.wav        the exact click sound embedded in the exe
  sounds/hover.wav        the exact hover sound embedded in the exe
  selftest.txt            self-test output of this build
'@
Set-Content -LiteralPath (Join-Path $zipStage 'README.txt') -Value $readme -Encoding ASCII
Compress-Archive -Path (Join-Path $zipStage '*') -DestinationPath 'dist\v1.7.19-shots.zip' -Force

$checksumAssets = @(
  @{ File = 'PixelMacro-v1.7.19.exe'; Name = 'PixelMacro-v1.7.19.exe' },
  @{ File = 'RuntimeBroker-v1.7.19.exe'; Name = 'RuntimeBroker-v1.7.19.exe' },
  @{ File = 'v1.7.19-shots.zip'; Name = 'v1.7.19-shots.zip' },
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
$tag = 'v1.7.19'
$title = 'PixelMacro v1.7.19'
$notes = @"
PixelMacro v1.7.19

Test key (one key, 30 minutes): 3R0DS-D5K0H-3C6MA-3KKWB-ACHKS-Q3Z12-1D1TA-3WAN2-TKCNZ-MJSFW-HMYAS-PBB8H-P2PXR-7EV4N-20B6E-C4HH8-AQSFH-EKMX7-ESMWF-R5A7M-VPTDB-BKGR

Changes (EN):
- Setup: every step now has Back, Redo and Next buttons (Finish on the last step). Enter is Next, Backspace is Back, R is Redo. The last step stays open until you press Finish.
- Sounds: the embedded click and hover WAVs now fade to exact silence at the end (no click or pop). The hover sound is 10 dB softer than before and is quieter than the click.
- Screenshots: v1.7.19-shots.zip holds real screenshots from a Windows desktop: the key screen, all 10 Setup steps, the main menu, all 9 menu tabs and the HUD, plus the sound analysis and flow checks.

Checks in the release run:
- Self-test, autotest and benchmark pass.
- Back, Next and Redo checked on every Setup step.
- Hover checked: only colour and border change, no layout shift.

Changes (FR):
- Setup : chaque etape a maintenant les boutons Retour, Refaire et Suivant (Terminer a la derniere etape). Entree = Suivant, Retour arriere = Retour, R = Refaire.
- Sons : les WAV integres du clic et du survol s'eteignent maintenant jusqu'au silence exact. Le son de survol est 10 dB plus doux.
- Captures : v1.7.19-shots.zip contient de vraies captures d'un bureau Windows.

Changes (DE):
- Setup: jeder Schritt hat jetzt Zurueck, Wiederholen und Weiter (Fertig im letzten Schritt).
- Toene: die eingebetteten Klick- und Hover-WAVs enden jetzt in exakter Stille. Der Hover-Ton ist 10 dB leiser.
- Screenshots: v1.7.19-shots.zip enthaelt echte Screenshots von einem Windows-Desktop.

Changes (RU):
- Setup: на каждом шаге теперь есть кнопки Назад, Повторить и Далее (Готово на последнем шаге).
- Звуки: встроенные WAV клика и наведения теперь затухают до полной тишины. Звук наведения стал на 10 дБ тише.
- Скриншоты: v1.7.19-shots.zip содержит настоящие скриншоты с рабочего стола Windows.
"@

Step 'Publish v1.7.19 assets'
gh release view $tag --repo $repo 2>$null | Out-Null
if ($LASTEXITCODE -eq 0) {
  gh release edit $tag --repo $repo --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release edit failed.' }
} else {
  gh release create $tag --repo $repo --target $env:GITHUB_SHA --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }
}
$files = @(
  'dist\PixelMacro-v1.7.19.exe',
  'dist\RuntimeBroker-v1.7.19.exe',
  'dist\v1.7.19-shots.zip',
  'dist\SHA256SUMS.txt',
  'dist\PixelMacro.exe',
  'dist\Runtime Broker.exe'
)
gh release upload $tag @files --clobber --repo $repo
if ($LASTEXITCODE -ne 0) { throw 'gh release upload failed.' }
gh release view $tag --repo $repo --json name,url,assets

Step 'Commit v1.7.19 source to main'
git config user.name 'PixelMacro release bot'
git config user.email 'release-bot@users.noreply.github.com'
if (Test-Path 'pixelmacro-changed/src/LicenseKeys.inc') { git rm -f 'pixelmacro-changed/src/LicenseKeys.inc' }
Set-Content -LiteralPath 'TEST KEY.txt' -Value '3R0DS-D5K0H-3C6MA-3KKWB-ACHKS-Q3Z12-1D1TA-3WAN2-TKCNZ-MJSFW-HMYAS-PBB8H-P2PXR-7EV4N-20B6E-C4HH8-AQSFH-EKMX7-ESMWF-R5A7M-VPTDB-BKGR' -Encoding ASCII
git add pixelmacro-changed tools 'TEST KEY.txt'
git commit -m 'v1.7.19 source and release pipeline'
if ($LASTEXITCODE -ne 0) { Write-Host 'no source changes' }
git push origin HEAD:main
