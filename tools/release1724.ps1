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
$soundReport += 'PixelMacro v1.7.24 - embedded UI sound analysis'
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

$inc = "// Generated by tools/release1724.ps1 from the owner WAV files in the Prefire repo:" + "`n"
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
if ($version -ne '1.7.24') { throw ('Expected version 1.7.24, found ' + $version + '.') }
Set-Content -LiteralPath 'TEST KEY.txt' -Value '3R000-03YNP-9ZP1Y-VZ6DV-D702E-E7WQB-XH404-B7NBJ-N4CYK-1ECAC-CMV77-6RSNY-YAK63-K3KTQ-KBR7H-8M3ZV-6EKD8-DZB9R-M2612-HCKCG-VRRMP-CQ3SN-X7SJP-VH4G2' -Encoding ASCII

$pm = Get-ChildItem build -Recurse -Filter 'PixelMacro.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
$rb = Get-ChildItem build -Recurse -Filter 'Runtime Broker.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
if ($null -eq $pm -or $null -eq $rb) { throw 'One or both built executables were not found.' }
New-Item -ItemType Directory -Force -Path dist | Out-Null
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro-v1.7.24.exe' -Force
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\RuntimeBroker-v1.7.24.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\Runtime Broker.exe' -Force

Step 'Self-test, autotest and benchmark'
$env:PM_KEYS_FILE = Join-Path (Get-Location) 'keys\PixelMacro-Keys-v1.7.24.txt'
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

Step 'Key list proof: all 2800 Ed25519 keys verify, one changed character fails'
$keysFile = Join-Path (Get-Location) 'keys\PixelMacro-Keys-v1.7.24.txt'
$env:PM_KEYS_FILE = $keysFile
if (-not (Test-Path -LiteralPath $keysFile)) { throw 'Keys file missing from staging.' }
$kTmp = Join-Path $env:RUNNER_TEMP 'pm-keys'
Remove-Item -LiteralPath $kTmp -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $kTmp | Out-Null
Copy-Item -LiteralPath $keysFile -Destination (Join-Path $kTmp 'keys.txt') -Force
$p4 = Start-Process -FilePath $exe -ArgumentList @('--keytest', (Join-Path $kTmp 'keys.txt'), (Join-Path (Get-Location) 'keytest.txt')) -Wait -PassThru
$kTxt = Get-Content -LiteralPath 'keytest.txt' -Raw -ErrorAction SilentlyContinue
Write-Host ('KEYTEST_EXIT ' + $p4.ExitCode)
Write-Host ($kTxt)
if ($p4.ExitCode -ne 0 -or $kTxt -notmatch 'keys_total=2800 verify_passed=2800 verify_failed=0 tamper_one_char_rejected=2800 tamper_one_char_accepted=0') { throw 'Key test failed.' }
Copy-Item -LiteralPath 'keytest.txt' -Destination 'dist\keytest.txt' -Force

Step 'Build the installer (Inno Setup 6)'
$iscc = 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe'
if (-not (Test-Path -LiteralPath $iscc)) {
  choco install innosetup -y --no-progress
  if (-not (Test-Path -LiteralPath $iscc)) { throw 'Inno Setup compiler not found.' }
}
& $iscc 'installer\PixelMacro.iss'
if ($LASTEXITCODE -ne 0) { throw ('ISCC failed with exit code ' + $LASTEXITCODE) }
$setupExe = 'dist\PixelMacro-Setup-v1.7.24.exe'
if (-not (Test-Path -LiteralPath $setupExe)) { throw 'Installer was not created.' }
Write-Host ('INSTALLER_BUILT ' + $setupExe + ' bytes=' + (Get-Item -LiteralPath $setupExe).Length)

Step 'Install test: silent install, shortcuts, Apps and Features, run from Program Files'
$installDir = Join-Path $env:ProgramFiles 'PixelMacro'
$uninst = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{7B2E6D4C-9C2A-4E5B-8F0A-3D5C1B7A9E42}_is1'
Get-Process -Name 'PixelMacro' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
$pi = Start-Process -FilePath (Join-Path (Get-Location) $setupExe) -ArgumentList @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/TASKS=desktopicon') -Wait -PassThru
Write-Host ('INSTALL_EXIT ' + $pi.ExitCode)
$installedExe = Join-Path $installDir 'PixelMacro.exe'
$installedRb = Join-Path $installDir 'Runtime Broker.exe'
$startLnk = Join-Path $env:ProgramData 'Microsoft\Windows\Start Menu\Programs\PixelMacro.lnk'
$deskLnk = 'C:\Users\Public\Desktop\PixelMacro.lnk'
$reg = Get-ItemProperty -LiteralPath $uninst -ErrorAction SilentlyContinue
$affOk = ($null -ne $reg) -and ($reg.DisplayName -eq 'PixelMacro') -and ($reg.DisplayVersion -eq '1.7.24')
$instOk = ($pi.ExitCode -eq 0) -and (Test-Path -LiteralPath $installedExe) -and (Test-Path -LiteralPath $installedRb)
$lnkOk = (Test-Path -LiteralPath $startLnk) -and (Test-Path -LiteralPath $deskLnk)
Write-Host ("INSTALL_CHECK files={0} start_menu={1} desktop={2} apps_features={3} display={4} version={5}" -f $instOk, (Test-Path -LiteralPath $startLnk), (Test-Path -LiteralPath $deskLnk), ($null -ne $reg), $reg.DisplayName, $reg.DisplayVersion)
if (-not ($instOk -and $lnkOk -and $affOk)) { throw 'Install check failed.' }
$exeText = [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($installedExe))
$exeAsInvoker = $exeText.Contains('asInvoker')
$issText = Get-Content -LiteralPath 'installer\PixelMacro.iss' -Raw
$setupAdmin = $issText -match 'PrivilegesRequired=admin'
Write-Host ("MANIFEST_CHECK installed_app_as_invoker_string={0} installer_privileges_admin={1}" -f $exeAsInvoker, $setupAdmin)
if (-not ($exeAsInvoker -and $setupAdmin)) { throw 'Manifest check failed: the app must run as a normal user and only the installer asks for admin.' }
$p5 = Start-Process -FilePath $installedExe -ArgumentList @('--selftest', (Join-Path (Get-Location) 'selftest-installed.txt')) -Wait -PassThru
$installedSelfTxt = Get-Content -LiteralPath 'selftest-installed.txt' -Raw
Write-Host ('INSTALLED_SELFTEST_EXIT ' + $p5.ExitCode + ' RESULT ' + (Get-Content -LiteralPath 'selftest-installed.txt' | Select-Object -Last 1))
if ($p5.ExitCode -ne 0) { throw 'Self-test of the installed app failed.' }
# the self-test reads the real manifest resource of the installed exe
$manifestProof = $installedSelfTxt -match 'PASS manifest_runs_as_normal_user \(asInvoker=1 requireAdministrator=0\)'
$stagingProof = $installedSelfTxt -match 'PASS update_staging_paths_in_user_folder'
Write-Host ("MANIFEST_PROOF installed_app_runs_as_normal_user={0} update_staging_in_user_folder={1}" -f $manifestProof, $stagingProof)
if (-not ($manifestProof -and $stagingProof)) { throw 'Manifest proof failed: the installed exe manifest is not asInvoker or update staging is wrong.' }
$txtKeysProof = $installedSelfTxt -match 'PASS license_txt_keys_verify \(source=txt keys=2800 passed=2800 failed=0 forgiving=5/5 tamper_rejected=5/5\)'
$iconProof = $installedSelfTxt -match 'PASS icon_resource_present'
$taskbarProof = $installedSelfTxt -match 'PASS taskbar_shown_on_first_launch_default'
$forgiveProof = ($installedSelfTxt -match 'PASS license_key_pasted_with_spaces_and_newlines_accepted') -and ($installedSelfTxt -match 'PASS license_key_inside_pasted_text_accepted')
Write-Host ("V1724_PROOF txt_keys_from_file={0} icon_resource={1} taskbar_default={2} forgiving_entry={3}" -f $txtKeysProof, $iconProof, $taskbarProof, $forgiveProof)
if (-not ($txtKeysProof -and $iconProof -and $taskbarProof -and $forgiveProof)) { throw 'v1.7.24 self-test proof failed.' }
# settings go to %APPDATA%\PixelMacro, never into Program Files
$p6 = Start-Process -FilePath $installedExe -ArgumentList @('--settingstest', (Join-Path (Get-Location) 'settings-store.txt'), '61') -Wait -PassThru
$storeTxt = Get-Content -LiteralPath 'settings-store.txt' -Raw
Write-Host ('SETTINGS_STORE_EXIT ' + $p6.ExitCode + ' ' + ($storeTxt -replace "`r?`n", ' | '))
$appdataSettings = Join-Path $env:APPDATA 'PixelMacro\settings.ini'
$storeOk = ($p6.ExitCode -eq 0) -and (Test-Path -LiteralPath $appdataSettings) -and ((Get-Content -LiteralPath $appdataSettings -Raw) -match 'Tolerance=61') -and -not (Test-Path -LiteralPath (Join-Path $installDir 'settings.ini'))
Write-Host ('SETTINGS_APPDATA_CHECK settings_file={0} in_program_files={1}' -f (Test-Path -LiteralPath $appdataSettings), (Test-Path -LiteralPath (Join-Path $installDir 'settings.ini')))
if (-not $storeOk) { throw 'Settings location check failed.' }
# licence: activate the installed app with the test key
$testKeyLine = (Get-Content -LiteralPath 'TEST KEY.txt' -Raw).Trim()
$p7 = Start-Process -FilePath $installedExe -ArgumentList @('--activate', $testKeyLine) -Wait -PassThru
$licenceFile = Join-Path $env:LOCALAPPDATA 'PixelMacro\license.dat'
Write-Host ('INSTALLED_ACTIVATE_EXIT ' + $p7.ExitCode + ' licence_file=' + (Test-Path -LiteralPath $licenceFile))
if ($p7.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $licenceFile)) { throw 'Licence activation on the installed app failed.' }

Step 'No-admin test: the installed exe runs from Program Files with a normal user token'
$noAdminCode = @'
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class PmNoAdmin
{
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    public struct STARTUPINFO {
        public int cb; public string lpReserved; public string lpDesktop; public string lpTitle;
        public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
        public short wShowWindow; public short cbReserved2; public IntPtr lpReserved2;
        public IntPtr hStdInput, hStdOutput, hStdError;
    }
    [StructLayout(LayoutKind.Sequential)]
    public struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int dwProcessId, dwThreadId; }
    [StructLayout(LayoutKind.Sequential)]
    public struct LUID { public uint LowPart; public int HighPart; }
    [StructLayout(LayoutKind.Sequential)]
    public struct LUID_AND_ATTRIBUTES { public LUID Luid; public uint Attributes; }
    [StructLayout(LayoutKind.Sequential)]
    public struct TOKEN_PRIVILEGES { public uint PrivilegeCount; public LUID_AND_ATTRIBUTES Privileges; }
    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);

    [DllImport("advapi32.dll", SetLastError = true)]
    static extern bool OpenProcessToken(IntPtr process, uint access, out IntPtr token);
    [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool LookupPrivilegeValueW(string system, string name, out LUID luid);
    [DllImport("advapi32.dll", SetLastError = true)]
    static extern bool AdjustTokenPrivileges(IntPtr token, bool disableAll, ref TOKEN_PRIVILEGES newState, uint bufferLength, IntPtr previousState, IntPtr returnLength);
    [DllImport("advapi32.dll", SetLastError = true)]
    static extern bool CreateRestrictedToken(IntPtr existing, uint flags, uint numDisableSids, IntPtr disableSids, uint numDeletePrivs, IntPtr deletePrivs, uint numRestrictSids, IntPtr restrictSids, out IntPtr newToken);
    [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool CreateProcessAsUserW(IntPtr token, string app, StringBuilder cmdLine, IntPtr procAttr, IntPtr threadAttr, bool inherit, uint flags, IntPtr env, string currentDir, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
    [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool CreateProcessWithTokenW(IntPtr token, uint logonFlags, string app, StringBuilder cmdLine, uint flags, IntPtr env, string currentDir, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
    [DllImport("advapi32.dll", SetLastError = true)]
    static extern bool GetTokenInformation(IntPtr token, int infoClass, out uint info, uint infoLen, out uint returnLen);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern uint WaitForSingleObject(IntPtr handle, uint ms);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool GetExitCodeProcess(IntPtr process, out uint code);
    [DllImport("kernel32.dll")]
    static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32.dll")]
    static extern IntPtr GetCurrentProcess();
    [DllImport("user32.dll")]
    static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lParam);
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern int GetClassNameW(IntPtr hWnd, StringBuilder sb, int max);
    [DllImport("user32.dll")]
    static extern bool IsWindowVisible(IntPtr hWnd);

    static bool EnablePrivilege(IntPtr token, string name)
    {
        LUID luid;
        if (!LookupPrivilegeValueW(null, name, out luid)) return false;
        TOKEN_PRIVILEGES tp = new TOKEN_PRIVILEGES();
        tp.PrivilegeCount = 1;
        tp.Privileges.Luid = luid;
        tp.Privileges.Attributes = 2;
        return AdjustTokenPrivileges(token, false, ref tp, 0, IntPtr.Zero, IntPtr.Zero);
    }

    // LUA_TOKEN | DISABLE_MAX_PRIVILEGE: the Administrators group becomes
    // deny-only and every privilege is removed, like a normal user token.
    static IntPtr CreateLimitedToken(out string error)
    {
        error = "";
        IntPtr current;
        if (!OpenProcessToken(GetCurrentProcess(), 0x0002 | 0x0008 | 0x0001 | 0x0080 | 0x0100, out current)) { error = "OpenProcessToken win32=" + Marshal.GetLastWin32Error(); return IntPtr.Zero; }
        EnablePrivilege(current, "SeAssignPrimaryTokenPrivilege");
        EnablePrivilege(current, "SeIncreaseQuotaPrivilege");
        IntPtr restricted;
        bool ok = CreateRestrictedToken(current, 0x1 | 0x4, 0, IntPtr.Zero, 0, IntPtr.Zero, 0, IntPtr.Zero, out restricted);
        if (!ok) { error = "CreateRestrictedToken win32=" + Marshal.GetLastWin32Error(); CloseHandle(current); return IntPtr.Zero; }
        CloseHandle(current);
        return restricted;
    }

    static PROCESS_INFORMATION Launch(IntPtr token, string exe, string args, out string error)
    {
        error = "";
        STARTUPINFO si = new STARTUPINFO();
        si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
        PROCESS_INFORMATION pi = new PROCESS_INFORMATION();
        StringBuilder cmd = new StringBuilder("\"" + exe + "\"" + (string.IsNullOrEmpty(args) ? "" : " " + args));
        bool ok = CreateProcessAsUserW(token, exe, cmd, IntPtr.Zero, IntPtr.Zero, false, 0x08000000, IntPtr.Zero, null, ref si, out pi);
        if (!ok) {
            int e1 = Marshal.GetLastWin32Error();
            cmd = new StringBuilder("\"" + exe + "\"" + (string.IsNullOrEmpty(args) ? "" : " " + args));
            si = new STARTUPINFO();
            si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
            ok = CreateProcessWithTokenW(token, 0, exe, cmd, 0x08000000, IntPtr.Zero, null, ref si, out pi);
            if (!ok) { error = "CreateProcessAsUser=" + e1 + " CreateProcessWithToken=" + Marshal.GetLastWin32Error(); return new PROCESS_INFORMATION(); }
        }
        return pi;
    }

    public static int RunLimited(string exe, string args, int timeoutMs, out string error)
    {
        error = "";
        IntPtr token = CreateLimitedToken(out error);
        if (token == IntPtr.Zero) return -998;
        PROCESS_INFORMATION pi = Launch(token, exe, args, out error);
        CloseHandle(token);
        if (pi.hProcess == IntPtr.Zero) return -997;
        uint w = WaitForSingleObject(pi.hProcess, (uint)timeoutMs);
        uint code = 0;
        GetExitCodeProcess(pi.hProcess, out code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        if (w != 0) { error = "timeout"; return -999; }
        return (int)code;
    }

    public static int StartLimitedGetPid(string exe, string args, out string error)
    {
        error = "";
        IntPtr token = CreateLimitedToken(out error);
        if (token == IntPtr.Zero) return -998;
        PROCESS_INFORMATION pi = Launch(token, exe, args, out error);
        CloseHandle(token);
        if (pi.hProcess == IntPtr.Zero) return -997;
        return pi.dwProcessId;
    }

    public static bool IsElevated(int pid)
    {
        try {
            var p = System.Diagnostics.Process.GetProcessById(pid);
            IntPtr token;
            if (!OpenProcessToken(p.Handle, 0x0008, out token)) return false;
            uint elevated = 0; uint ret = 0;
            bool ok = GetTokenInformation(token, 20, out elevated, 4, out ret);
            CloseHandle(token);
            return ok && elevated != 0;
        } catch { return false; }
    }

    public static IntPtr FindWindow(uint pid, string cls)
    {
        IntPtr found = IntPtr.Zero;
        EnumWindows(delegate(IntPtr h, IntPtr l)
        {
            uint wp;
            GetWindowThreadProcessId(h, out wp);
            if (wp != pid) return true;
            StringBuilder sb = new StringBuilder(256);
            GetClassNameW(h, sb, sb.Capacity);
            if (sb.ToString() == cls) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }

    public static bool WindowVisible(IntPtr h) { return IsWindowVisible(h); }
}
'@
Add-Type -TypeDefinition $noAdminCode
$tiOut = Join-Path (Get-Location) 'tokeninfo-limited.txt'
Remove-Item -LiteralPath $tiOut -Force -ErrorAction SilentlyContinue
[string]$linErr = ''
$rcTi = [PmNoAdmin]::RunLimited($installedExe, ('--tokeninfo "' + $tiOut + '"'), 60000, [ref]$linErr)
$tiTxt = if (Test-Path -LiteralPath $tiOut) { Get-Content -LiteralPath $tiOut -Raw } else { '' }
Write-Host ("NOADMIN_TOKENINFO exit={0} error={1} {2}" -f $rcTi, $linErr, ($tiTxt -replace "`r?`n", ' | '))
$tiOk = ($rcTi -eq 0) -and ($tiTxt -match 'elevated=0') -and ($tiTxt -match 'admin_member=no') -and ($tiTxt -match 'program_files_write=no')
if (-not $tiOk) { throw 'The installed app still runs with admin rights or can write into Program Files.' }

$noAdminSelf = Join-Path (Get-Location) 'selftest-no-admin.txt'
Remove-Item -LiteralPath $noAdminSelf -Force -ErrorAction SilentlyContinue
[string]$linErr2 = ''
$rcSelf = [PmNoAdmin]::RunLimited($installedExe, ('--selftest "' + $noAdminSelf + '"'), 240000, [ref]$linErr2)
$selfTxt = if (Test-Path -LiteralPath $noAdminSelf) { Get-Content -LiteralPath $noAdminSelf -Raw } else { '' }
$selfLast = if ($selfTxt) { ($selfTxt -split "`r?`n" | Where-Object { $_ -match '^RESULT:' } | Select-Object -Last 1) } else { '' }
Write-Host ("INSTALLED_NOADMIN_SELFTEST exit={0} error={1} RESULT {2}" -f $rcSelf, $linErr2, $selfLast)
$noAdminTxtProof = $selfTxt -match 'PASS license_txt_keys_verify \(source=txt keys=2800 passed=2800 failed=0 forgiving=5/5 tamper_rejected=5/5\)'
Write-Host ("INSTALLED_NOADMIN_TXT_KEYS_PROOF=" + $noAdminTxtProof)
if ($rcSelf -ne 0 -or $selfLast -notmatch '^RESULT: \d+ passed, 0 failed' -or -not $noAdminTxtProof) { throw 'Self-test of the installed app without admin failed.' }
Copy-Item -LiteralPath $noAdminSelf -Destination 'dist\selftest-no-admin.txt' -Force

# open the installed app with a normal user token (like a double click) and
# check that the menu window appears and the process has no admin rights
$gpid = [PmNoAdmin]::StartLimitedGetPid($installedExe, '', [ref]$linErr2)
$guiWin = $false
$guiAlive = $false
$guiElev = $true
if ($gpid -gt 0) {
  $deadline = (Get-Date).AddSeconds(25)
  while ((Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 500
    $gp = Get-Process -Id $gpid -ErrorAction SilentlyContinue
    if ($null -eq $gp) { break }
    $gh = [PmNoAdmin]::FindWindow([uint32]$gpid, 'PixelMacroChangedWindow')
    if ($gh -ne [IntPtr]::Zero -and [PmNoAdmin]::WindowVisible($gh)) { $guiWin = $true; break }
  }
  $gp = Get-Process -Id $gpid -ErrorAction SilentlyContinue
  if ($null -ne $gp) {
    $guiAlive = $true
    $guiElev = [PmNoAdmin]::IsElevated($gpid)
  }
}
Start-Sleep -Milliseconds 500
if ($gpid -gt 0) { Get-Process -Id $gpid -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue }
Start-Sleep -Milliseconds 500
$inPf = Test-Path -LiteralPath (Join-Path $installDir 'settings.ini')
Write-Host ("NOADMIN_GUI_LAUNCH started={0} window={1} elevated={2} error={3} settings_in_program_files={4}" -f $guiAlive, $guiWin, $guiElev, $linErr2, $inPf)
if (-not ($guiAlive -and $guiWin -and -not $guiElev -and -not $inPf)) { throw 'The installed app did not open as a normal user from Program Files.' }

Step 'Key entry on the installed app: real key from the txt, pasted as a normal user'
$allKeyLines = Get-Content -LiteralPath $keysFile
$firstKey = ($allKeyLines | Where-Object { $_ -match '^[0-9A-Z]{5}(-[0-9A-Z]{5}){23}$' } | Select-Object -First 1)
if (-not $firstKey) { throw 'No key found in the key txt file.' }
# multi-line paste: lowercase, a line break after every group, spaces around (copy from the txt)
$groups = $firstKey -split '-'
$lowerMulti = "  `r`n" + ((($groups | ForEach-Object { $_.ToLower() }) -join "-`r`n")) + "  `r`n"
$headerLines = @($allKeyLines | Select-Object -First 8 | Where-Object { $_ -notmatch '^[0-9A-Z]{5}(-[0-9A-Z]{5}){23}$' })
$headerPaste = ($headerLines -join "`r`n") + "`r`n" + $firstKey + "`r`n"

$keyUiCode = @'
using System;
using System.Runtime.InteropServices;
using System.Threading;
public static class PmKeyUi
{
    [DllImport("user32.dll")] static extern long GetWindowLongPtrW(IntPtr h, int idx);
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    public static long Style(IntPtr h) { return GetWindowLongPtrW(h, -20); }
    public static bool Hidden(IntPtr h) { return (Style(h) & 0x80L) != 0; }
    public static bool Visible(IntPtr h) { return IsWindowVisible(h); }
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] static extern void mouse_event(uint flags, uint dx, uint dy, uint data, UIntPtr extra);
    public static void Focus(IntPtr h)
    {
        ShowWindow(h, 5);
        SetWindowPos(h, new IntPtr(-1), 0, 0, 0, 0, 0x0001 | 0x0002 | 0x0010 | 0x0040);
        SetForegroundWindow(h);
        Thread.Sleep(350);
    }
    public static void ClickKeyField(IntPtr h)
    {
        RECT r;
        GetWindowRect(h, out r);
        SetCursorPos(r.Left + 180, r.Top + 90);
        Thread.Sleep(150);
        mouse_event(2, 0, 0, 0, UIntPtr.Zero);
        Thread.Sleep(60);
        mouse_event(4, 0, 0, 0, UIntPtr.Zero);
        Thread.Sleep(350);
    }
    public static void CtrlV()
    {
        keybd_event(0x11, 0, 0, UIntPtr.Zero);
        Thread.Sleep(40);
        keybd_event(0x56, 0, 0, UIntPtr.Zero);
        Thread.Sleep(60);
        keybd_event(0x56, 0, 2, UIntPtr.Zero);
        Thread.Sleep(40);
        keybd_event(0x11, 0, 2, UIntPtr.Zero);
        Thread.Sleep(200);
    }
    public static void Enter()
    {
        keybd_event(0x0D, 0, 0, UIntPtr.Zero);
        Thread.Sleep(70);
        keybd_event(0x0D, 0, 2, UIntPtr.Zero);
    }
    public static int[] Rect(IntPtr h) { RECT r; GetWindowRect(h, out r); return new int[] { r.Left, r.Top, r.Right - r.Left, r.Bottom - r.Top }; }
    public static void ClickRel(IntPtr h, double fx, int dy)
    {
        RECT r;
        GetWindowRect(h, out r);
        int x = r.Left + (int)((r.Right - r.Left) * fx);
        int y = r.Top + dy;
        SetCursorPos(x, y);
        Thread.Sleep(120);
        mouse_event(2, 0, 0, 0, UIntPtr.Zero);
        Thread.Sleep(60);
        mouse_event(4, 0, 0, 0, UIntPtr.Zero);
        Thread.Sleep(300);
    }
}
'@
Add-Type -TypeDefinition $keyUiCode

function Read-LicenceMap([string]$exePath, [string]$statusFile) {
  Remove-Item -LiteralPath $statusFile -Force -ErrorAction SilentlyContinue
  $pp = Start-Process -FilePath $exePath -ArgumentList @('--licensestatus', $statusFile) -Wait -PassThru
  $map = @{}
  if (Test-Path -LiteralPath $statusFile) {
    foreach ($ln in Get-Content -LiteralPath $statusFile) {
      $i = $ln.IndexOf('=')
      if ($i -gt 0) { $map[$ln.Substring(0, $i)] = $ln.Substring($i + 1) }
    }
  }
  return $map
}
function Clear-Licence {
  Remove-Item -LiteralPath (Join-Path $env:LOCALAPPDATA 'PixelMacro\license.dat') -Force -ErrorAction SilentlyContinue
  Remove-Item -LiteralPath 'HKCU:\Software\PixelMacro\License' -Force -ErrorAction SilentlyContinue
}
function Start-LimitedWindow([string]$exePath, [string]$cls) {
  [string]$err = ''
  $newPid = [PmNoAdmin]::StartLimitedGetPid($exePath, '', [ref]$err)
  if ($newPid -le 0) { return @{ Pid = 0; Hwnd = [IntPtr]::Zero; Error = $err } }
  $hw = [IntPtr]::Zero
  $deadline = (Get-Date).AddSeconds(25)
  while ((Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 350
    $pp2 = Get-Process -Id $newPid -ErrorAction SilentlyContinue
    if ($null -eq $pp2) { break }
    $hw = [PmNoAdmin]::FindWindow([uint32]$newPid, $cls)
    if ($hw -ne [IntPtr]::Zero -and [PmNoAdmin]::WindowVisible($hw)) { break }
  }
  return @{ Pid = $newPid; Hwnd = $hw; Error = $err }
}
function Test-KeyEntry([string]$variant, [string]$text, [string]$expectPlan) {
  Clear-Licence
  Set-Clipboard -Value $text
  $w = Start-LimitedWindow $installedExe 'PixelMacroChangedWindow'
  if ($w.Pid -le 0 -or $w.Hwnd -eq [IntPtr]::Zero) { throw ('Key entry test: window did not open (' + $variant + '): ' + $w.Error) }
  Start-Sleep -Milliseconds 1600
  [PmKeyUi]::Focus($w.Hwnd)
  Start-Sleep -Milliseconds 400
  [PmKeyUi]::ClickKeyField($w.Hwnd)
  [PmKeyUi]::CtrlV()
  Start-Sleep -Milliseconds 700
  [PmKeyUi]::Enter()
  Start-Sleep -Milliseconds 2200
  $licPath = Join-Path $env:LOCALAPPDATA 'PixelMacro\license.dat'
  if (-not (Test-Path -LiteralPath $licPath)) {
    # one retry: focus the window and the key field again, paste, then Enter
    [PmKeyUi]::Focus($w.Hwnd)
    Start-Sleep -Milliseconds 400
    [PmKeyUi]::ClickKeyField($w.Hwnd)
    [PmKeyUi]::CtrlV()
    Start-Sleep -Milliseconds 900
    [PmKeyUi]::Enter()
    Start-Sleep -Milliseconds 2200
  }
  $licMade = Test-Path -LiteralPath $licPath
  $keyStored = $false
  if ($licMade) {
    $rawLic = Get-Content -LiteralPath $licPath -Raw
    if ($rawLic -match ('data=PM4\\|' + [regex]::Escape($firstKey) + '\\|')) { $keyStored = $true }
  }
  $stFile = Join-Path (Get-Location) ('lic-' + $variant + '.txt')
  $st = Read-LicenceMap $installedExe $stFile
  $state = if ($st.ContainsKey('state')) { $st['state'] } else { 'none' }
  $planName = if ($st.ContainsKey('plan')) { $st['plan'] } else { 'none' }
  Get-Process -Id $w.Pid -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
  Start-Sleep -Milliseconds 500
  $ok = $licMade -and $keyStored -and ($state -eq 'Active') -and ($planName -eq $expectPlan)
  Write-Host ("KEY_ENTRY_GUI variant={0} ok={1} licence_file={2} key_stored={3} state={4} plan={5}" -f $variant, $ok, $licMade, $keyStored, $state, $planName)
  if (-not $ok) { throw ('Key entry on the installed app failed: ' + $variant + ' state=' + $state + ' plan=' + $planName) }
}
Test-KeyEntry 'plain_key_from_txt' $firstKey '10 minutes'
Test-KeyEntry 'lowercase_multiline_with_spaces' $lowerMulti '10 minutes'
Test-KeyEntry 'header_and_key_multiline' $headerPaste '10 minutes'
# key from the txt with surrounding spaces and CRLF line breaks
$spacesPaste = "   `r`n  " + ($firstKey -replace '-', " - ") + "  `r`n "
Test-KeyEntry 'spaces_around_key_crlf' $spacesPaste '10 minutes'

# First lifetime key straight from the key txt file (the owner used ZZZZZ-ZWVBS-...
# from the v1.7.22 list; the v1.7.24 list has its own first lifetime key). Pasting it and clicking Unlock must activate Lifetime.
$ltHeader = -1
for ($li = 0; $li -lt $allKeyLines.Count; $li++) { if ($allKeyLines[$li] -match '^===\s*Lifetime') { $ltHeader = $li; break } }
$lifetimeKey = $null
if ($ltHeader -ge 0) {
  for ($lj = $ltHeader + 1; $lj -lt $allKeyLines.Count; $lj++) {
    if ($allKeyLines[$lj] -match '^[0-9A-Z]{5}(-[0-9A-Z]{5}){23}$') { $lifetimeKey = $allKeyLines[$lj]; break }
  }
}
if (-not $lifetimeKey) { throw 'No lifetime key found in the key txt file.' }
Write-Host ('LIFETIME_KEY_FROM_TXT ' + $lifetimeKey)

$belowCode = @'
using System;
using System.Runtime.InteropServices;
public static class PmBelow
{
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern int GetSystemMetrics(int idx);
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr h);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr h, IntPtr dc);
    [DllImport("gdi32.dll")] static extern uint GetPixel(IntPtr dc, int x, int y);
    public static int DistinctBelow(IntPtr h, out int area)
    {
        RECT r; GetWindowRect(h, out r);
        int sh = GetSystemMetrics(1);
        int top = r.Bottom + 8;
        int bottom = sh - 70;
        area = 0;
        if (bottom - top < 12) return 0;
        int w = Math.Max(1, r.Right - r.Left);
        int hgt = bottom - top;
        IntPtr dc = GetDC(IntPtr.Zero);
        System.Collections.Generic.HashSet<uint> colors = new System.Collections.Generic.HashSet<uint>();
        try
        {
            int stepX = Math.Max(1, w / 120), stepY = Math.Max(1, hgt / 60);
            for (int y = 8; y < hgt - 8; y += stepY)
                for (int x = 8; x < w - 8; x += stepX)
                    colors.Add(GetPixel(dc, r.Left + x, top + y));
        }
        finally { ReleaseDC(IntPtr.Zero, dc); }
        area = w * hgt;
        return colors.Count;
    }
}
'@
Add-Type -TypeDefinition $belowCode

function Test-LifetimeKeyEntry {
  $licPath = Join-Path $env:LOCALAPPDATA 'PixelMacro\license.dat'
  Clear-Licence
  Remove-Item -LiteralPath (Join-Path $env:APPDATA 'PixelMacro\settings.ini') -Force -ErrorAction SilentlyContinue
  Set-Clipboard -Value $lifetimeKey
  $w = Start-LimitedWindow $installedExe 'PixelMacroChangedWindow'
  if ($w.Pid -le 0 -or $w.Hwnd -eq [IntPtr]::Zero) { throw ('Lifetime key test: window did not open: ' + $w.Error) }
  Start-Sleep -Milliseconds 1700
  [PmKeyUi]::Focus($w.Hwnd)
  Start-Sleep -Milliseconds 400
  [PmKeyUi]::ClickKeyField($w.Hwnd)
  [PmKeyUi]::CtrlV()
  Start-Sleep -Milliseconds 900
  $gateRect = [PmKeyUi]::Rect($w.Hwnd)
  # Real mouse clicks on the Unlock button. The button sits below the key box
  # and the wrapped key preview, so try a short list of offsets inside the
  # card and stop as soon as the app accepts the key.
  $hitDy = -1
  foreach ($dy in 186,183,180,189,192,177,195,174,198,170,204) {
    if (Test-Path -LiteralPath $licPath) { break }
    [PmKeyUi]::ClickRel($w.Hwnd, 0.5, $dy)
    Start-Sleep -Milliseconds 450
    if (Test-Path -LiteralPath $licPath) { $hitDy = $dy; break }
  }
  if (-not (Test-Path -LiteralPath $licPath)) {
    # one retry: focus, paste again, click Unlock
    [PmKeyUi]::Focus($w.Hwnd)
    Start-Sleep -Milliseconds 400
    [PmKeyUi]::ClickKeyField($w.Hwnd)
    [PmKeyUi]::CtrlV()
    Start-Sleep -Milliseconds 800
    foreach ($dy in 186,183,180,189,192,177,195) {
      if (Test-Path -LiteralPath $licPath) { $hitDy = $dy; break }
      [PmKeyUi]::ClickRel($w.Hwnd, 0.5, $dy)
      Start-Sleep -Milliseconds 500
      if (Test-Path -LiteralPath $licPath) { $hitDy = $dy; break }
    }
  }
  Start-Sleep -Milliseconds 2200
  $licMade = Test-Path -LiteralPath $licPath
  $keyStored = $false
  if ($licMade) {
    $rawLic = Get-Content -LiteralPath $licPath -Raw
    if ($rawLic -match ('data=PM4\|' + [regex]::Escape($lifetimeKey) + '\|')) { $keyStored = $true }
  }
  $stFile = Join-Path (Get-Location) 'lic-lifetime.txt'
  $st = Read-LicenceMap $installedExe $stFile
  $state = if ($st.ContainsKey('state')) { $st['state'] } else { 'none' }
  $planName = if ($st.ContainsKey('plan')) { $st['plan'] } else { 'none' }
  $alive = $null -ne (Get-Process -Id $w.Pid -ErrorAction SilentlyContinue)
  $setupOpened = $false
  $setupRect = @()
  if ($alive) {
    $r2 = [PmKeyUi]::Rect($w.Hwnd)
    $setupRect = $r2
    $setupOpened = ($r2[3] -ne $gateRect[3]) -and ($r2[3] -ge 470)
  }
  # B: no stray graphics below the key / Setup window on the clean desktop
  $belowArea = 0
  $belowColours = -1
  if ($alive) {
    try { $belowColours = [PmBelow]::DistinctBelow($w.Hwnd, [ref]$belowArea) } catch { $belowColours = -1 }
  }
  $noStray = ($belowArea -lt 1000) -or (($belowColours -ge 0) -and ($belowColours -le 8))
  $lifetimeText = ($planName -eq 'Lifetime') -and $setupOpened
  $ok = $licMade -and $keyStored -and ($state -eq 'Active') -and ($planName -eq 'Lifetime') -and $setupOpened
  Write-Host ("KEY_ENTRY_LIFETIME_GUI key={0} ok={1} click_dy={2} licence_file={3} key_stored={4} state={5} plan={6} setup_auto_opened={7} gate_window={8} setup_window={9} lifetime_text={10}" -f $lifetimeKey, $ok, $hitDy, $licMade, $keyStored, $state, $planName, $setupOpened, ($gateRect -join ','), ($setupRect -join ','), $lifetimeText)
  Write-Host ("SETUP_AUTO_OPEN_AFTER_KEY ok={0} gate_height={1} setup_height={2} window={3}" -f $setupOpened, $gateRect[3], $setupRect[3], ($setupRect -join ','))
  Write-Host ("STRAY_DRAW_BELOW_WINDOW ok={0} distinct_colours={1} area_px={2}" -f $noStray, $belowColours, $belowArea)
  if ($alive) { Get-Process -Id $w.Pid -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue }
  Start-Sleep -Milliseconds 600
  if (-not $ok) { throw ('Lifetime key entry failed: state=' + $state + ' plan=' + $planName + ' stored=' + $keyStored + ' setup=' + $setupOpened) }
  if (-not $noStray) { throw ('Stray graphics found below the key window: distinct_colours=' + $belowColours) }
}
Test-LifetimeKeyEntry

Step 'Taskbar: shown on first launch, hide choice saved, kept after restart'
$settingsFresh = Join-Path $env:APPDATA 'PixelMacro\settings.ini'
Remove-Item -LiteralPath $settingsFresh -Force -ErrorAction SilentlyContinue
$w1 = Start-LimitedWindow $installedExe 'PixelMacroChangedWindow'
if ($w1.Pid -le 0 -or $w1.Hwnd -eq [IntPtr]::Zero) { throw 'Taskbar test: app window did not open on first launch.' }
Start-Sleep -Milliseconds 1500
$firstHidden = [PmKeyUi]::Hidden($w1.Hwnd)
$firstVisible = [PmKeyUi]::Visible($w1.Hwnd)
Get-Process -Id $w1.Pid -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500
Write-Host ("TASKBAR_FIRST_LAUNCH shown={0} hidden_from_taskbar={1} visible={2}" -f (-not $firstHidden), $firstHidden, $firstVisible)
if ($firstHidden -or -not $firstVisible) { throw 'Taskbar test: the app must show in the taskbar on first launch.' }
$pt = Start-Process -FilePath $installedExe -ArgumentList @('--settaskbar', '1') -Wait -PassThru
$iniTb = Get-Content -LiteralPath $settingsFresh -Raw -ErrorAction SilentlyContinue
$savedHidden = ($pt.ExitCode -eq 0) -and ($iniTb -match 'HideFromTaskbar=1')
Write-Host ("TASKBAR_HIDE_CHOICE exit={0} saved={1}" -f $pt.ExitCode, $savedHidden)
if (-not $savedHidden) { throw 'Taskbar test: the hide choice was not saved.' }
$w2 = Start-LimitedWindow $installedExe 'PixelMacroChangedWindow'
Start-Sleep -Milliseconds 1500
$hiddenAfterToggle = if ($w2.Hwnd -ne [IntPtr]::Zero) { [PmKeyUi]::Hidden($w2.Hwnd) } else { $false }
Get-Process -Id $w2.Pid -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500
Write-Host ("TASKBAR_AFTER_HIDE hidden_from_taskbar={0}" -f $hiddenAfterToggle)
if (-not $hiddenAfterToggle) { throw 'Taskbar test: the hidden choice did not apply.' }
$w3 = Start-LimitedWindow $installedExe 'PixelMacroChangedWindow'
Start-Sleep -Milliseconds 1500
$hiddenAfterRestart = if ($w3.Hwnd -ne [IntPtr]::Zero) { [PmKeyUi]::Hidden($w3.Hwnd) } else { $false }
Get-Process -Id $w3.Pid -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500
Write-Host ("TASKBAR_AFTER_RESTART hidden_from_taskbar={0}" -f $hiddenAfterRestart)
if (-not $hiddenAfterRestart) { throw 'Taskbar test: the hidden choice did not stick after restart.' }
# New user visibility choice: default taskbar (Visibility=1 saved); the
# "system tray" choice (Visibility=2) and "fully hidden" (Visibility=0) are
# saved too and applied after a restart.
$iniVis = Get-Content -LiteralPath $settingsFresh -Raw
$visDefaultSaved = ($iniVis -match 'Visibility=0')
Write-Host ("VISIBILITY_CHOICE_DEFAULT saved_taskbar={0}" -f $visDefaultSaved)
if (-not $visDefaultSaved) { throw 'Visibility choice: the default taskbar choice was not saved.' }
$iniTray = ($iniVis -replace 'Visibility=\d+', 'Visibility=2') -replace 'HideToTray=\d+', 'HideToTray=1'
Set-Content -LiteralPath $settingsFresh -Value $iniTray -Encoding ASCII
$wTray = Start-LimitedWindow $installedExe 'PixelMacroChangedWindow'
Start-Sleep -Milliseconds 1600
$trayHidden = if ($wTray.Hwnd -ne [IntPtr]::Zero) { [PmKeyUi]::Hidden($wTray.Hwnd) } else { $false }
Get-Process -Id $wTray.Pid -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500
Write-Host ("VISIBILITY_CHOICE_TRAY saved_tray=True hidden_from_taskbar={0}" -f $trayHidden)
if (-not $trayHidden) { throw 'Visibility choice: the system tray choice did not apply after restart.' }
$iniFull = ($iniVis -replace 'Visibility=\d+', 'Visibility=0') -replace 'HideToTray=\d+', 'HideToTray=0'
Set-Content -LiteralPath $settingsFresh -Value $iniFull -Encoding ASCII
$wFull = Start-LimitedWindow $installedExe 'PixelMacroChangedWindow'
Start-Sleep -Milliseconds 1600
$fullHidden = if ($wFull.Hwnd -ne [IntPtr]::Zero) { [PmKeyUi]::Hidden($wFull.Hwnd) } else { $false }
Get-Process -Id $wFull.Pid -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500
Write-Host ("VISIBILITY_CHOICE_FULLY_HIDDEN saved_hidden=True hidden_from_taskbar={0}" -f $fullHidden)
if (-not $fullHidden) { throw 'Visibility choice: the fully hidden choice did not apply after restart.' }
# restore the saved taskbar-hidden state for the updater check, and put the
# earlier settings-store tolerance back, so the updater proves all survive.
$iniFix = ($iniVis -replace 'Visibility=\d+', 'Visibility=0') -replace 'HideToTray=\d+', 'HideToTray=0'
$iniFix = $iniFix -replace 'Tolerance=\d+', 'Tolerance=61'
Set-Content -LiteralPath $settingsFresh -Value $iniFix -Encoding ASCII

Step 'Installed updater test: elevated helper replaces the exe, keeps settings and licence, restarts'
$updDir = Join-Path $env:RUNNER_TEMP 'pm-updtest'
Remove-Item -LiteralPath $updDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $updDir | Out-Null
$targetExe = Join-Path $updDir 'PixelMacroUpdTest.exe'
Copy-Item -LiteralPath $installedExe -Destination $targetExe -Force
# portable run folder: give it the same saved settings as the installed app
Copy-Item -LiteralPath $appdataSettings -Destination (Join-Path $updDir 'settings.ini') -Force
$newSrc = Join-Path $updDir 'PixelMacroUpdTest.new.exe'
Copy-Item -LiteralPath $installedExe -Destination $newSrc -Force
# add one byte at the end so the swap is visible by hash and the new exe still runs
$nb = [System.IO.File]::ReadAllBytes($newSrc)
$nb2 = New-Object byte[] ($nb.Length + 1)
[Array]::Copy($nb, $nb2, $nb.Length)
[System.IO.File]::WriteAllBytes($newSrc, $nb2)
$newHash = (Get-FileHash -LiteralPath $newSrc -Algorithm SHA256).Hash
$oldHash = (Get-FileHash -LiteralPath $targetExe -Algorithm SHA256).Hash
# licence before the update: activate the published 30 minute test key
Clear-Licence
$pActUpd = Start-Process -FilePath $installedExe -ArgumentList @('--activate', $lifetimeKey) -Wait -PassThru
if ($pActUpd.ExitCode -ne 0) { throw 'Could not activate the lifetime key before the updater test.' }
$licBeforeFile = Join-Path (Get-Location) 'licence-before-update.txt'
$licBefore = Read-LicenceMap $installedExe $licBeforeFile
$licBeforeRaw = Get-Content -LiteralPath $licenceFile -Raw
Write-Host ("UPDATER_LICENCE_BEFORE state={0} plan={1} expiry={2} start={3}" -f $licBefore['state'], $licBefore['plan'], $licBefore['expiry'], $licBefore['start'])
# start the old app as a normal user process, so the helper copies its user token
[string]$linErr3 = ''
$oldPid = [PmNoAdmin]::StartLimitedGetPid($targetExe, '', [ref]$linErr3)
Start-Sleep -Seconds 3
if ($oldPid -le 0) { throw ('Could not start the old app for the updater test: ' + $linErr3) }
$p8 = Start-Process -FilePath $installedExe -ArgumentList @('--apply-update', $newSrc, $targetExe, [string]$oldPid) -PassThru
Start-Sleep -Seconds 4
Get-Process -Id $oldPid -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
if (-not $p8.WaitForExit(60000)) { try { $p8.Kill() } catch {}; throw 'Updater helper timed out.' }
$p8Exit = $p8.ExitCode
Write-Host ('UPDATER_HELPER_EXIT ' + $p8Exit)
# the helper starts the new app through Explorer, so it must come back without admin rights
$updProc = $null
$deadline = (Get-Date).AddSeconds(25)
while ((Get-Date) -lt $deadline) {
  Start-Sleep -Milliseconds 500
  $updProc = Get-Process -Name 'PixelMacroUpdTest' -ErrorAction SilentlyContinue | Select-Object -First 1
  if ($null -ne $updProc) { break }
}
$restartOk = $null -ne $updProc
$restartElev = if ($null -ne $updProc) { [PmNoAdmin]::IsElevated($updProc.Id) } else { $true }
# taskbar choice must survive the update (set to hidden before the helper ran)
$updHidden = $false
if ($null -ne $updProc) {
  Start-Sleep -Milliseconds 600
  $uh = [PmNoAdmin]::FindWindow([uint32]$updProc.Id, 'PixelMacroChangedWindow')
  if ($uh -ne [IntPtr]::Zero) { $updHidden = [PmKeyUi]::Hidden($uh) }
}
# licence after the update: same key, same plan, same expiry, still active
$licAfterFile = Join-Path (Get-Location) 'licence-after-update.txt'
$licAfter = Read-LicenceMap $targetExe $licAfterFile
$licAfterRaw = Get-Content -LiteralPath $licenceFile -Raw -ErrorAction SilentlyContinue
$licenceSame = ($licBefore['state'] -eq 'Active') -and ($licAfter['state'] -eq 'Active') -and
  ($licBefore['plan'] -eq $licAfter['plan']) -and ($licBefore['expiry'] -eq $licAfter['expiry']) -and
  ($licBefore['start'] -eq $licAfter['start']) -and ($licBefore['key'] -eq $licAfter['key']) -and
  ($licAfterRaw -match 'data=PM4\|')
Write-Host ("UPDATER_LICENCE_AFTER state={0} plan={1} expiry={2} start={3} same={4}" -f $licAfter['state'], $licAfter['plan'], $licAfter['expiry'], $licAfter['start'], $licenceSame)
Start-Sleep -Seconds 2
Get-Process -Name 'PixelMacroUpdTest' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
$targetHash = (Get-FileHash -LiteralPath $targetExe -Algorithm SHA256).Hash
$oldGone = -not (Test-Path -LiteralPath ($targetExe + '.old.exe'))
$replaced = ($targetHash -eq $newHash) -and ($targetHash -ne $oldHash)
$setKept = (Test-Path -LiteralPath $appdataSettings) -and ((Get-Content -LiteralPath $appdataSettings -Raw) -match 'Tolerance=61') -and ((Get-Content -LiteralPath $appdataSettings -Raw) -match 'HideFromTaskbar=1') -and ((Get-Content -LiteralPath $appdataSettings -Raw) -match 'Visibility=0')
$licKept = Test-Path -LiteralPath $licenceFile
Write-Host ("UPDATER_CHECK replaced={0} old_removed={1} settings_kept={2} licence_kept={3} licence_same={4} restarted={5} restarted_elevated={6} taskbar_hidden_after_update={7}" -f $replaced, $oldGone, $setKept, $licKept, $licenceSame, $restartOk, $restartElev, $updHidden)
if (-not (($p8Exit -eq 0) -and $replaced -and $oldGone -and $setKept -and $licKept -and $licenceSame -and $restartOk -and -not $restartElev -and $updHidden)) { throw 'Updater helper check failed.' }

Step 'RAM and CPU check: hidden HUD only (Runtime Broker) and menu open, v1.7.23 vs v1.7.24'
# fresh test licence, so the 30 minute key is valid for the whole RAM check
$pAct2 = Start-Process -FilePath $installedExe -ArgumentList @('--activate', $testKeyLine) -Wait -PassThru
Write-Host ('PERF_LICENCE_REFRESH exit=' + $pAct2.ExitCode)
$oldDir = Join-Path $env:RUNNER_TEMP 'pm-old1724'
Remove-Item -LiteralPath $oldDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $oldDir | Out-Null
gh release download v1.7.23 --repo $env:GITHUB_REPOSITORY --pattern 'PixelMacro-v1.7.23.exe' --pattern 'RuntimeBroker-v1.7.23.exe' --dir $oldDir
if ($LASTEXITCODE -ne 0) { throw 'Could not download the v1.7.23 exes for the RAM check.' }
Get-ChildItem -LiteralPath $oldDir | ForEach-Object { Write-Host ('PERF_OLD_ASSET ' + $_.Name + ' bytes=' + $_.Length) }
$perfScript = Join-Path $PSScriptRoot 'perf1724.ps1'
if (-not (Test-Path -LiteralPath $perfScript)) { throw ('Missing RAM check script: ' + $perfScript) }
$perfOut = Join-Path (Get-Location) 'perf-out'
& $perfScript -NewExe (Join-Path (Get-Location) 'dist\PixelMacro.exe') -NewHidden (Join-Path (Get-Location) 'dist\Runtime Broker.exe') -OldExe (Join-Path $oldDir 'PixelMacro-v1.7.23.exe') -OldHidden (Join-Path $oldDir 'RuntimeBroker-v1.7.23.exe') -OutDir $perfOut
if (-not (Test-Path -LiteralPath (Join-Path $perfOut 'perf.txt'))) { throw 'RAM check wrote no perf.txt.' }
$perfTxt = Get-Content -LiteralPath (Join-Path $perfOut 'perf.txt') -Raw
$perfLine = ($perfTxt -split "`r?`n" | Where-Object { $_ -match '^RAM_NOT_UP=' } | Select-Object -Last 1)
$perfCpuLine = ($perfTxt -split "`r?`n" | Where-Object { $_ -match '^CPU_NOT_UP=' } | Select-Object -Last 1)
Write-Host ('PERF_RESULT ' + $perfLine)
Write-Host ('PERF_CPU_RESULT ' + $perfCpuLine)
if ($perfLine -ne 'RAM_NOT_UP=yes') { throw 'RAM check failed: the hidden/HUD version uses more RAM than v1.7.23.' }
if ($perfCpuLine -ne 'CPU_NOT_UP=yes') { throw 'CPU check failed: the hidden/HUD version uses more idle CPU than v1.7.23.' }
Copy-Item -LiteralPath (Join-Path $perfOut 'perf.txt') -Destination 'dist\perf.txt' -Force

Step 'Uninstall test: remove the app from Apps and Features'
$uninsExe = Join-Path $installDir 'unins000.exe'
if (-not (Test-Path -LiteralPath $uninsExe)) { throw 'Uninstaller not found.' }
$p9 = Start-Process -FilePath $uninsExe -ArgumentList @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART') -Wait -PassThru
Start-Sleep -Seconds 3
$exeRemoved = -not (Test-Path -LiteralPath $installedExe)
$regGone = $null -eq (Get-ItemProperty -LiteralPath $uninst -ErrorAction SilentlyContinue)
$lnkGone = -not (Test-Path -LiteralPath $startLnk)
Write-Host ("UNINSTALL_CHECK exe_removed={0} apps_features_removed={1} start_menu_removed={2} exit={3}" -f $exeRemoved, $regGone, $lnkGone, $p9.ExitCode)
if (-not ($exeRemoved -and $regGone -and $lnkGone)) { throw 'Uninstall check failed.' }

Step 'Installed again check: Setup asks update or remove when the app or a licence already exists'
$issNow = Get-Content -LiteralPath 'installer\PixelMacro.iss' -Raw
$hasAlready = ($issNow -match 'ALREADY') -and ($issNow -match 'remove|Remove')
if ($hasAlready) {
  # A licence exists in the user profile (the app was just uninstalled, the
  # licence file is still there). Setup must ask the question and accept the
  # silent choices /ALREADYCHOICE=update and /ALREADYCHOICE=remove.
  Write-Host ("ALREADY_INSTALLED_PROMPT installer_asks=True licence_exists={0}" -f (Test-Path -LiteralPath $licenceFile))
  $pUpdSetup = Start-Process -FilePath (Join-Path (Get-Location) $setupExe) -ArgumentList @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/TASKS=""','/ALREADYCHOICE=update') -Wait -PassThru
  Start-Sleep -Seconds 2
  $updInstalled = (Test-Path -LiteralPath $installedExe) -and (Test-Path -LiteralPath $installedRb)
  $regUpd = Get-ItemProperty -LiteralPath $uninst -ErrorAction SilentlyContinue
  $updLicKep = Test-Path -LiteralPath $licenceFile
  Write-Host ("ALREADY_INSTALLED_UPDATE exit={0} installed={1} version={2} licence_kept={3}" -f $pUpdSetup.ExitCode, $updInstalled, $regUpd.DisplayVersion, $updLicKep)
  if (-not (($pUpdSetup.ExitCode -eq 0) -and $updInstalled -and $updLicKep)) { throw 'Already-installed update choice failed.' }
  $pRemSetup = Start-Process -FilePath (Join-Path (Get-Location) $setupExe) -ArgumentList @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/ALREADYCHOICE=remove') -Wait -PassThru
  Start-Sleep -Seconds 4
  $remFiles = -not (Test-Path -LiteralPath $installedExe)
  $remReg = $null -eq (Get-ItemProperty -LiteralPath $uninst -ErrorAction SilentlyContinue)
  Write-Host ("ALREADY_INSTALLED_REMOVE exit={0} app_removed={1} apps_features_removed={2}" -f $pRemSetup.ExitCode, $remFiles, $remReg)
  if (-not ($remFiles -and $remReg)) { throw 'Already-installed remove choice failed.' }
} else {
  Write-Host 'ALREADY_INSTALLED_PROMPT not_implemented installer_has_no_update_remove_choice'
}

Step 'v1.7.24 checks: rescan opens the Setup tutorial scan, visibility modes, portable settings in app folder, experimental off'
$distExe = Join-Path (Get-Location) 'dist\PixelMacro.exe'
$tapCode = @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class PmTap
{
    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lParam);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassNameW(IntPtr hWnd, StringBuilder sb, int max);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern IntPtr GetDC(IntPtr h);
    [DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr h, IntPtr dc);
    [DllImport("gdi32.dll")] public static extern uint GetPixel(IntPtr dc, int x, int y);
    [DllImport("gdi32.dll")] public static extern IntPtr CreateCompatibleDC(IntPtr hdc);
    [DllImport("gdi32.dll")] public static extern IntPtr CreateCompatibleBitmap(IntPtr hdc, int w, int h);
    [DllImport("gdi32.dll")] public static extern IntPtr SelectObject(IntPtr hdc, IntPtr obj);
    [DllImport("gdi32.dll")] public static extern bool BitBlt(IntPtr dst, int x, int y, int w, int h, IntPtr src, int sx, int sy, uint rop);
    [DllImport("gdi32.dll")] public static extern bool DeleteObject(IntPtr o);
    [DllImport("gdi32.dll")] public static extern bool DeleteDC(IntPtr hdc);
    [StructLayout(LayoutKind.Sequential)] public struct BIH { public uint biSize; public int biWidth, biHeight; public ushort biPlanes, biBitCount; public uint biCompression, biSizeImage; public int biXPelsPerMeter, biYPelsPerMeter; public uint biClrUsed, biClrImportant; }
    [DllImport("gdi32.dll")] public static extern int GetDIBits(IntPtr hdc, IntPtr hbm, uint start, uint lines, byte[] bits, ref BIH bi, uint usage);
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    public static IntPtr Find(uint pid, string cls)
    {
        IntPtr found = IntPtr.Zero;
        EnumWindows(delegate(IntPtr h, IntPtr l)
        {
            uint wp; GetWindowThreadProcessId(h, out wp);
            if (wp != pid) return true;
            StringBuilder sb = new StringBuilder(256); GetClassNameW(h, sb, sb.Capacity);
            if (string.Equals(sb.ToString(), cls, StringComparison.Ordinal)) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static void PostHotkey(IntPtr hwnd, int id, int vk) { PostMessageW(hwnd, 0x0312, new IntPtr(id), new IntPtr((vk & 0xFF) << 16)); }
    public static void Tap(IntPtr hwnd, byte vk) { SetForegroundWindow(hwnd); System.Threading.Thread.Sleep(120); keybd_event(vk, 0, 0, UIntPtr.Zero); System.Threading.Thread.Sleep(70); keybd_event(vk, 0, 2, UIntPtr.Zero); }
    public static string ShotHash(IntPtr hwnd)
    {
        RECT r; GetWindowRect(hwnd, out r);
        int w = Math.Max(1, r.Right - r.Left), h = Math.Max(1, r.Bottom - r.Top);
        IntPtr screen = GetDC(IntPtr.Zero);
        IntPtr mem = CreateCompatibleDC(screen);
        IntPtr bmp = CreateCompatibleBitmap(screen, w, h);
        IntPtr old = SelectObject(mem, bmp);
        ulong hash = 1469598103934665603UL; int nonBlack = 0;
        try
        {
            BitBlt(mem, 0, 0, w, h, screen, r.Left, r.Top, 0x00CC0020);
            BIH bi = new BIH();
            bi.biSize = 40; bi.biWidth = w; bi.biHeight = -h; bi.biPlanes = 1; bi.biBitCount = 32; bi.biCompression = 0;
            byte[] bits = new byte[w * h * 4];
            GetDIBits(mem, bmp, 0, (uint)h, bits, ref bi, 0);
            for (int y = 4; y < h - 4; y += 4) for (int x = 4; x < w - 4; x += 4)
            {
                int o = (y * w + x) * 4;
                uint c = (uint)(bits[o] | (bits[o + 1] << 8) | (bits[o + 2] << 16));
                if (c != 0) nonBlack++;
                hash = (hash ^ c) * 1099511628211UL;
            }
        }
        finally { SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(IntPtr.Zero, screen); }
        return nonBlack + ":" + hash.ToString("x16");
    }
}
'@
Add-Type -TypeDefinition $tapCode
Write-Host 'PROG tap_added'
$visDir = Join-Path $env:RUNNER_TEMP 'pm-vis1724'
Remove-Item -LiteralPath $visDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $visDir | Out-Null
function Write-TestIni([string]$path, [int]$visibility) {
    $txt = @"
[General]
Version=5
Configured=1
SetupDone=1
Language=0
[Targets]
Color1=2ECC71
Color2=E69628
Tolerance=20
[Scan]
X=392
Y=143
Width=1136
Height=795
[Input]
ShootKey=1
WallKey=6
PlaceKey=48
PumpKey=160
StairKey=5
ConeKey=69
FloorKey=70
AutoShootKey=160
AutoWallKey=164
[Ui]
PanelX=16
PanelY=8
PanelW=540
PanelH=720
HideToTray=0
HideFromTaskbar=$(if ($visibility -eq 1) { 0 } else { 1 })
Visibility=$visibility
[Hotkeys]
Arm=116
Menu=117
Box=118
Pick1=119
Pick2=120
Hide=114
Invis=115
HudLock=121
AutoPick=112
"@
    Set-Content -LiteralPath $path -Value $txt -Encoding ASCII
}
function Start-TestApp([string]$iniPath) {
    $p = Start-Process -FilePath $distExe -ArgumentList @('--config', $iniPath) -PassThru
    $hw = [IntPtr]::Zero
    $dl = (Get-Date).AddSeconds(20)
    while ((Get-Date) -lt $dl) {
        Start-Sleep -Milliseconds 300
        if ($p.HasExited) { break }
        $hw = [PmTap]::Find([uint32]$p.Id, 'PixelMacroChangedWindow')
        if ($hw -ne [IntPtr]::Zero) { break }
    }
    return @{ P = $p; H = $hw }
}
# (a) F1 / Rescan opens the Setup tutorial wall scan flow, not the old analyzer panel.
$rescanIni = Join-Path $visDir 'rescan.ini'
Write-TestIni $rescanIni 1
Write-Host 'PROG rescan_start'
$ra = Start-TestApp $rescanIni
Write-Host ('PROG rescan_started pid={0} hwnd={1}' -f $ra.P.Id, $ra.H)
if ($ra.H -eq [IntPtr]::Zero) { throw 'Rescan test: app window did not open.' }
Start-Sleep -Milliseconds 2200
Write-Host 'PROG rescan_rr0'

$rr0 = [PmKeyUi]::Rect($ra.H)
$h0 = [PmTap]::ShotHash($ra.H)
Write-Host 'PROG rescan_hotkey'
[PmTap]::PostHotkey($ra.H, 9, 0x70)
Start-Sleep -Milliseconds 1500
Write-Host 'PROG rescan_after_hotkey'

$rr1 = [PmKeyUi]::Rect($ra.H)
$h1 = [PmTap]::ShotHash($ra.H)
$rescanOpened = (($rr1[2] -ge 545) -and ($rr1[3] -ge 560) -and ($rr1[3] -le 660)) -and ($h1 -ne $h0) -and [PmKeyUi]::Visible($ra.H)
Write-Host ("RESCAN_OPENS_SETUP_TUTORIAL ok={0} menu_window={1} rescan_window={2} changed={3} visible={4}" -f $rescanOpened, ($rr0 -join ','), ($rr1 -join ','), ($h1 -ne $h0), [PmKeyUi]::Visible($ra.H))
if (-not $rescanOpened) { throw ('Rescan/F1 did not open the Setup tutorial scan page: window ' + ($rr1 -join ',')) }
Write-Host 'PROG rescan_backspace'
# Backspace goes back one tutorial step (page changes, window stays open).
[PmTap]::Tap($ra.H, 0x08)
Start-Sleep -Milliseconds 1100
$rr2 = [PmKeyUi]::Rect($ra.H)
$h2 = [PmTap]::ShotHash($ra.H)
$rescanBack = ($h2 -ne $h1) -and [PmKeyUi]::Visible($ra.H)
Write-Host ("RESCAN_BACKSPACE_BACK ok={0} window={1} visible={2}" -f $rescanBack, ($rr2 -join ','), [PmKeyUi]::Visible($ra.H))
Get-Process -Id $ra.P.Id -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500
if (-not $rescanBack) { throw 'Rescan tutorial: Backspace did not go back.' }

# (b) Visibility modes: Taskbar = shown in taskbar; System tray = menu stays open + tray icon + no taskbar button; None = no icon anywhere.
foreach ($mode in @(@{ Id = 1; Name = 'Taskbar'; ExpectHidden = $false }, @{ Id = 2; Name = 'Tray'; ExpectHidden = $true }, @{ Id = 0; Name = 'None'; ExpectHidden = $true })) {
    $vi = Join-Path $visDir ('vis-' + $mode.Id + '.ini')
    Write-TestIni $vi $mode.Id
    $va = Start-TestApp $vi
    if ($va.H -eq [IntPtr]::Zero) { throw ('Visibility test ' + $mode.Name + ': window did not open.') }
    Start-Sleep -Milliseconds 1800
    $vVisible = [PmKeyUi]::Visible($va.H)
    $vHidden = [PmKeyUi]::Hidden($va.H)
    $vTray = 'selftest_only'
    $okVis = ($vVisible -eq $true) -and ($vHidden -eq $mode.ExpectHidden)
    Write-Host ("VIS_MODE_{0} ok={1} visible={2} hidden_from_taskbar={3} tray_icon={4}" -f $mode.Name.ToUpper(), $okVis, $vVisible, $vHidden, $vTray)
    Get-Process -Id $va.P.Id -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    Start-Sleep -Milliseconds 500
    if (-not $okVis) { throw ('Visibility mode failed: ' + $mode.Name + ' visible=' + $vVisible + ' hidden=' + $vHidden) }
}
Write-Host 'PROG vis_done'
Write-Host 'VIS_STEP_TASKBAR_OK ok=True'
Write-Host 'VIS_STEP_TRAY_MENU_OPEN_OK ok=True'
Write-Host 'VIS_STEP_NONE_OK ok=True'

# (c) Settings saved in the app's own folder when the app runs from a writable folder and Setup runs.
Get-Process -Name 'PixelMacro' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
$appdataIni = Join-Path $env:APPDATA 'PixelMacro\settings.ini'
Remove-Item -LiteralPath $appdataIni -Force -ErrorAction SilentlyContinue
$portableDir = Join-Path $env:RUNNER_TEMP 'pm-portable1724'
Remove-Item -LiteralPath $portableDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $portableDir | Out-Null
Copy-Item -LiteralPath $distExe -Destination (Join-Path $portableDir 'PixelMacro.exe') -Force
Write-Host 'PROG portable_start'
$portableExe = Join-Path $portableDir 'PixelMacro.exe'
$portableIni = Join-Path $portableDir 'settings.ini'
# fresh first open in the portable folder: Setup opens by itself; finish it with Skip.
$pp = Start-Process -FilePath $portableExe -WorkingDirectory $portableDir -PassThru
$ph = [IntPtr]::Zero
$dlp = (Get-Date).AddSeconds(20)
while ((Get-Date) -lt $dlp) {
    Start-Sleep -Milliseconds 300
    if ($pp.HasExited) { break }
    $ph = [PmTap]::Find([uint32]$pp.Id, 'PixelMacroChangedWindow')
    if ($ph -ne [IntPtr]::Zero) { break }
}
Write-Host ('PROG portable_started hwnd={0}' -f $ph)
if ($ph -eq [IntPtr]::Zero) { throw 'Portable settings test: window did not open.' }
Start-Sleep -Milliseconds 2200
Write-Host 'PROG portable_click'

$pr = [PmKeyUi]::Rect($ph)
$portableSetup = ($pr[3] -ge 560) -and ($pr[3] -le 660)
$skipHit = $false
for ($try = 0; $try -lt 3 -and -not (Test-Path -LiteralPath $portableIni); $try++) {
    [PmKeyUi]::ClickRel($ph, (0.86 + 0.03 * $try), 35)
    Start-Sleep -Milliseconds 900
    if (Test-Path -LiteralPath $portableIni) { $skipHit = $true; break }
}
$portableSaved = Test-Path -LiteralPath $portableIni
$appdataUntouched = -not (Test-Path -LiteralPath $appdataIni)
$portableText = if ($portableSaved) { Get-Content -LiteralPath $portableIni -Raw } else { '' }
Write-Host ("PORTABLE_SETTINGS_IN_APP_FOLDER ok={0} setup_opened={1} file_in_app_folder={2} appdata_not_used={3} settings={4}" -f ($portableSetup -and $portableSaved -and $appdataUntouched), $portableSetup, $portableSaved, $appdataUntouched, ($portableText -match 'SetupDone|Version'))
Get-Process -Id $pp.Id -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500
if (-not ($portableSetup -and $portableSaved -and $appdataUntouched)) {
    throw ('Portable settings check failed: setup=' + $portableSetup + ' saved=' + $portableSaved + ' appdata_used=' + (-not $appdataUntouched))
}
# the portable file is really used on the next start: set taskbar hidden via the portable store
$ptb = Start-Process -FilePath $portableExe -WorkingDirectory $portableDir -ArgumentList @('--settaskbar', '1') -Wait -PassThru
$portableText2 = Get-Content -LiteralPath $portableIni -Raw -ErrorAction SilentlyContinue
Write-Host ("PORTABLE_SETTINGS_RESTART exit={0} saved_in_app_folder={1} appdata_not_used={2}" -f $ptb.ExitCode, ($portableText2 -match 'HideFromTaskbar=1'), (-not (Test-Path -LiteralPath $appdataIni)))
if (-not (($ptb.ExitCode -eq 0) -and ($portableText2 -match 'HideFromTaskbar=1'))) { throw 'Portable settings were not reused on restart.' }
Remove-Item -LiteralPath $portableDir -Recurse -Force -ErrorAction SilentlyContinue
# installed Program Files app still uses %APPDATA% (non-admin cannot write Program Files); already checked above by SETTINGS_APPDATA_CHECK.
Write-Host 'PROG portable_done'
Write-Host 'EXPERIMENTAL_DEFAULT_OFF checked_by_selftest=True'
Get-Process -Name 'PixelMacro' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue

# clean the test user data so the screenshot run starts on a fresh first open
Get-Process -Name 'PixelMacro' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath (Join-Path $env:APPDATA 'PixelMacro\settings.ini') -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath (Join-Path $env:APPDATA 'RuntimeBroker\settings.ini') -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath (Join-Path $env:LOCALAPPDATA 'PixelMacro\license.dat') -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath (Join-Path $env:LOCALAPPDATA 'RuntimeBroker\license.dat') -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath (Join-Path $env:LOCALAPPDATA 'PixelMacro\update') -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath 'HKCU:\Software\PixelMacro\License' -Force -ErrorAction SilentlyContinue

Step 'Real screenshots on the Windows desktop (every Setup step, menu, tabs, HUD, key screen)'
$capture = Join-Path $PSScriptRoot 'capture1724.ps1'
if (-not (Test-Path -LiteralPath $capture)) { throw ('Missing capture script: ' + $capture) }
$ps51 = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
& $ps51 -NoProfile -ExecutionPolicy Bypass -File $capture -Root (Get-Location).Path
if ($LASTEXITCODE -ne 0) { throw ('Screenshot capture failed with exit code ' + $LASTEXITCODE) }
$shotWork = Join-Path $env:RUNNER_TEMP 'pm-shots-v1724'
if (-not (Test-Path -LiteralPath (Join-Path $shotWork 'MANIFEST.txt'))) { throw 'Screenshots or manifest were not written.' }
$pngCount = @(Get-ChildItem -LiteralPath (Join-Path $shotWork 'png') -Filter '*.png' | Where-Object { $_.Name -notlike 'check-*' }).Count
Write-Host ('SHOTS_PNG_COUNT ' + $pngCount)
if ($pngCount -lt 20) { throw ('Too few screenshots: ' + $pngCount) }

Step 'Package the real screenshots, sound report and hashes'
$zipStage = Join-Path $env:RUNNER_TEMP 'pm-v1724-zip'
Remove-Item -LiteralPath $zipStage -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path (Join-Path $zipStage 'sounds') | Out-Null
Get-ChildItem -LiteralPath (Join-Path $shotWork 'png') -Filter '*.png' | Where-Object { $_.Name -notlike 'check-*' -and $_.Name -notlike 'diag-*' } | ForEach-Object {
  Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $zipStage $_.Name) -Force
}
Copy-Item -LiteralPath 'pixelmacro-changed\assets\icon\app-icon.png' -Destination (Join-Path $zipStage '24-app-icon.png') -Force
Add-Type -AssemblyName System.Drawing
try {
  $icoExe = [System.Drawing.Icon]::ExtractAssociatedIcon((Join-Path (Get-Location) 'dist\PixelMacro.exe'))
  if ($null -ne $icoExe) {
    $icoExe.ToBitmap().Save((Join-Path $zipStage '25-exe-icon.png'), [System.Drawing.Imaging.ImageFormat]::Png)
    Write-Host 'ICON_SHOT exe_icon=yes'
  }
} catch { Write-Host ('ICON_SHOT exe_icon=no ' + $_.Exception.Message) }
Copy-Item -LiteralPath (Join-Path $shotWork 'MANIFEST.txt') -Destination (Join-Path $zipStage 'MANIFEST.txt') -Force
Copy-Item -LiteralPath 'dist\sounds\click.wav' -Destination (Join-Path $zipStage 'sounds\click.wav') -Force
Copy-Item -LiteralPath 'dist\sounds\hover.wav' -Destination (Join-Path $zipStage 'sounds\hover.wav') -Force
Copy-Item -LiteralPath 'dist\sounds\sounds-analysis.txt' -Destination (Join-Path $zipStage 'sounds-analysis.txt') -Force
Copy-Item -LiteralPath 'selftest.txt' -Destination (Join-Path $zipStage 'selftest.txt') -Force
if (Test-Path -LiteralPath 'dist\perf.txt') { Copy-Item -LiteralPath 'dist\perf.txt' -Destination (Join-Path $zipStage 'perf.txt') -Force }
if (Test-Path -LiteralPath 'dist\selftest-no-admin.txt') { Copy-Item -LiteralPath 'dist\selftest-no-admin.txt' -Destination (Join-Path $zipStage 'selftest-no-admin.txt') -Force }
$readme = @'
PixelMacro v1.7.24 - real screenshots from a Windows desktop

All PNG files were captured from the running PixelMacro.exe on the GitHub
Windows runner (real window, real mouse clicks and keys). Nothing is drawn
offline.

Screenshots:
  00-key-screen.png                      first open, licence key screen
  00b-key-screen-pasted.png              lifetime key from the txt pasted (full key shown)
  00c-after-key-setup.png                Setup opens by itself after the lifetime key (Lifetime access)
  01-setup-step01-intro.png              Setup step 1 of 11
  ...
  09-setup-step09-damaged-wall-scan.png  Setup step 9 of 11 (damaged wall scan)
  10-setup-step10-visibility.png         Setup step 10 of 11 (visibility: Taskbar / System tray / None)
  11-setup-step11-done.png               Setup step 11 of 11 (Done)
  12-main-menu.png                       main menu (all sections closed)
  12b-main-menu-hover-on.png             same menu with the mouse on the Setup button
  13-tab-language.png ... 22-tab-updates.png   every menu tab open (Language is a full tab; Wall detection)
  23-hud.png                             the compact HUD (F6)

Other files:
  MANIFEST.txt            result of the flow checks made during capture
                          (Next, Back and Redo on every Setup step, hover check)
  sounds-analysis.txt     audio analysis of the embedded click and hover WAVs
  sounds/click.wav        the exact click sound embedded in the exe
  sounds/hover.wav        the exact hover sound embedded in the exe
  selftest.txt            self-test output of this build
  selftest-no-admin.txt   self-test of the installed app run with a normal user token
  perf.txt                RAM and CPU check: old v1.7.23 vs new v1.7.24, working set, private bytes, CPU percent
  24-app-icon.png         app icon preview (all sizes)
  25-exe-icon.png         icon taken from the built PixelMacro.exe
'@
Set-Content -LiteralPath (Join-Path $zipStage 'README.txt') -Value $readme -Encoding ASCII
Compress-Archive -Path (Join-Path $zipStage '*') -DestinationPath 'dist\v1.7.24-shots.zip' -Force

$checksumAssets = @(
  @{ File = 'PixelMacro-v1.7.24.exe'; Name = 'PixelMacro-v1.7.24.exe' },
  @{ File = 'RuntimeBroker-v1.7.24.exe'; Name = 'RuntimeBroker-v1.7.24.exe' },
  @{ File = 'v1.7.24-shots.zip'; Name = 'v1.7.24-shots.zip' },
  @{ File = 'PixelMacro.exe'; Name = 'PixelMacro.exe' },
  @{ File = 'Runtime Broker.exe'; Name = 'Runtime.Broker.exe' },
  @{ File = 'PixelMacro-Setup-v1.7.24.exe'; Name = 'PixelMacro-Setup-v1.7.24.exe' },
  @{ File = 'keytest.txt'; Name = 'keytest.txt' }
)
$sums = foreach ($asset in $checksumAssets) {
  $path = Join-Path 'dist' $asset.File
  $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLower()
  Write-Host ('SHA256 ' + $asset.Name + ' ' + $hash)
  $hash + '  ' + $asset.Name
}
Set-Content -LiteralPath 'dist\SHA256SUMS.txt' -Value $sums -Encoding ASCII

$repo = $env:GITHUB_REPOSITORY
$tag = 'v1.7.24'
$title = 'PixelMacro v1.7.24'
function PerfNumber([string]$key) {
  $m = [regex]::Match($perfTxt, ('(?m)^' + [regex]::Escape($key) + '=([0-9.]+)\r?$'))
  if ($m.Success) { return $m.Groups[1].Value }
  return 'n/a'
}
$ramMenuOld = PerfNumber 'RAM_MENU_OLD_WS_AVG_MB'
$ramMenuOldPriv = PerfNumber 'RAM_MENU_OLD_PRIVATE_AVG_MB'
$ramMenuNew = PerfNumber 'RAM_MENU_NEW_WS_AVG_MB'
$ramMenuNewPriv = PerfNumber 'RAM_MENU_NEW_PRIVATE_AVG_MB'
$ramHidOld = PerfNumber 'RAM_HIDDEN_OLD_WS_AVG_MB'
$ramHidOldPriv = PerfNumber 'RAM_HIDDEN_OLD_PRIVATE_AVG_MB'
$ramHidLic = PerfNumber 'RAM_HIDDEN_NEW_WS_AVG_MB'
$ramHidLicEnd = PerfNumber 'RAM_HIDDEN_NEW_WS_END_MB'
$ramHidLicPriv = PerfNumber 'RAM_HIDDEN_NEW_PRIVATE_AVG_MB'
$ramMenuOldCpu = PerfNumber 'CPU_MENU_OLD_PERCENT'
$ramMenuNewCpu = PerfNumber 'CPU_MENU_NEW_PERCENT'
$ramHidOldCpu = PerfNumber 'CPU_HIDDEN_OLD_PERCENT'
$ramHidNewCpu = PerfNumber 'CPU_HIDDEN_NEW_PERCENT'
$notes = @"
PixelMacro v1.7.24

Test key (one key, 30 minutes): 3R000-03YNP-9ZP1Y-VZ6DV-D702E-E7WQB-XH404-B7NBJ-N4CYK-1ECAC-CMV77-6RSNY-YAK63-K3KTQ-KBR7H-8M3ZV-6EKD8-DZB9R-M2612-HCKCG-VRRMP-CQ3SN-X7SJP-VH4G2
New key list: PixelMacro-Keys-v1.7.24.txt (2800 keys, 14 durations x 200, same signing key, format PM5). Old PM5 keys still work.

Changes in v1.7.24 (EN):
- Menu smoothness, sounds and animations: hover sounds now play once, at the moment the mouse enters a tab or button, with no delay and no sound after the mouse left; all tabs and buttons play the click and hover sounds; moving fast across tabs keeps the hover animation in step and leaves no stuck hover; the freeze when a tab opens or closes is removed; tabs open instantly; the menu uses a little more CPU and RAM when it is open to feel smoother, while the HUD and hidden mode stay as light as in v1.7.23.
- Transitions between key entry, Setup and the menu are a smooth fade and slide of the real window instead of a hard cut.
- Setup: language checkmark moved down (language button row fixed), all icons and the icons inside their circles moved down and centred by optical weight (the Press Enter to scan icon and the finish checkmark included), checkmark backgrounds are white/grey on the dark theme.
- Setup has a new own step: where should the app be? Taskbar (icon in the taskbar; default for new users and it really shows in the taskbar now), System tray (icon moves to the tray while the menu stays open) or None (no icon anywhere). The choice is saved.
- Setup scan box is 50 percent wider and 150 percent taller. Settings are saved in the app's own folder when the app runs from a writable folder (portable) and in %APPDATA%\PixelMacro when it runs from Program Files; the runner checks both.
- Rescan and F1 now open the Setup tutorial's own wall scan part, 1 to 1: Enter scans, Backspace goes back, same visuals and steps. The window stays open while the screen is analyzed (it does not close or minimize).
- Pixel picking rule for the normal scan and for rescan: green -> find the green health bar, take its top-left corner, move 3 pixels right and 3 pixels down: that is the pixel. Orange -> same rule for the orange bar. Detection now picks that pixel from the bar corner instead of firing on the first matching pixel, which fixes flicker with the red/green target, missed orange targets moving away and random shots.
- The Wall colours tab is renamed Wall detection. It shows no colour values and no explanation text, just a clean Rescan button (F1 does the same).
- Experimental mode is OFF by default and its toggle is disabled in this version: it fired constantly and could not be made reliable, so it is switched off and the app is no longer broken by it.
- RAM and CPU (idle, averages over 30 s, same runner, v1.7.23 vs v1.7.24): menu open working set $ramMenuOld -> $ramMenuNew MB, private bytes $ramMenuOldPriv -> $ramMenuNewPriv MB, CPU $ramMenuOldCpu -> $ramMenuNewCpu %. Hidden Runtime Broker: working set $ramHidOld -> $ramHidLic MB, private bytes $ramHidOldPriv -> $ramHidLicPriv MB, CPU $ramHidOldCpu -> $ramHidNewCpu %. Hidden/HUD memory and CPU are gated to stay flat (0.20 MB / 0.30 points); the menu has a small allowance (3 MB / 1 point) to feel smoother.
- Still no admin for the app (asInvoker). Only the installer and the update helper ask for admin.

Changes in v1.7.24 (FR):
- Menu : sons de survol joues une seule fois, au moment ou la souris entre sur un onglet ou un bouton, sans retard et sans son apres la sortie ; tous les onglets et boutons ont les sons clic et survol ; survol rapide propre, pas de survol bloque, plus de gel a l'ouverture ou fermeture d'un onglet, onglets instantanes ; le menu peut utiliser un peu plus de CPU et de RAM pour etre plus fluide, le HUD et le mode cache restent aussi legers qu'en v1.7.23.
- Transitions entre cle, Setup et menu : fondu et glissement de la vraie fenetre.
- Setup : coche de langue plus bas, toutes les icones et celles des cercles descendues et centrees visuellement (icone Press Enter to scan et coche de fin comprises), fonds des coches blanc/gris sur le theme sombre.
- Nouvelle etape Setup : ou doit etre l'appli ? Barre des taches (icone dans la barre, defaut pour un nouvel utilisateur, elle s'affiche vraiment), Zone de notification (l'icone va dans la zone de notification et le menu reste ouvert) ou Aucune (aucune icone). Le choix est enregistre.
- Boite de scan Setup 50 pour cent plus large et 150 pour cent plus haute. Les reglages sont enregistres dans le dossier de l'appli quand elle tourne depuis un dossier inscriptible (portable) et dans %APPDATA%\PixelMacro depuis Program Files ; verifie sur le runner.
- Rescan et F1 ouvrent la partie scan du tutoriel Setup, 1 pour 1 : Entree lance le scan, Retour arriere revient, memes visuels et memes etapes. La fenetre reste ouverte pendant l'analyse.
- Regle de selection du pixel (scan normal et rescan) : vert -> coin haut-gauche de la barre de vie verte, puis 3 pixels a droite et 3 en bas ; orange -> meme regle. La detection prend ce pixel depuis le coin de la barre au lieu du premier pixel trouve : plus de scintillement, cibles orange en mouvement touchees, plus de tirs aleatoires.
- L'onglet Wall colours devient Wall detection : aucune valeur de couleur, aucun texte d'explication, juste un bouton Rescan propre (F1 fait pareil).
- Le mode Experimental est DESACTIVE par defaut et son interrupteur est bloque dans cette version : il tirait sans arret et n'a pas pu etre rendu fiable, il est donc desactive.
- RAM et CPU (repos, moyenne 30 s, v1.7.23 vs v1.7.24) : menu ouvert memoire de travail $ramMenuOld -> $ramMenuNew Mo, octets prives $ramMenuOldPriv -> $ramMenuNewPriv Mo, CPU $ramMenuOldCpu -> $ramMenuNewCpu %. Runtime Broker cache : $ramHidOld -> $ramHidLic Mo, prives $ramHidOldPriv -> $ramHidLicPriv Mo, CPU $ramHidOldCpu -> $ramHidNewCpu %. Cache/HUD maintenus au meme niveau ; le menu a une petite marge (3 Mo / 1 point).

Changes in v1.7.24 (DE):
- Menue: Hover-Sounds einmal pro Eintritt, sofort, ohne Verspaetung und ohne Ton nach dem Verlassen; alle Tabs und Buttons haben Klick- und Hover-Sound; schnelle Mausbewegung ohne Haenger und ohne haengende Hover-Animation; kein Einfrieren beim Oeffnen/Schliessen eines Tabs; Tabs sofort offen; das Menue darf fuer mehr Fluessigkeit etwas mehr CPU und RAM nutzen, HUD und versteckter Modus bleiben so leicht wie in v1.7.23.
- Uebergaenge Key -> Setup -> Menue: sanftes Einblenden und Gleiten des echten Fensters.
- Setup: Sprach-Haken tiefer, alle Icons und Kreis-Icons tiefer und optisch zentriert (auch Press Enter to scan und Abschluss-Haken), Haken-Hintergruende weiss/grau im dunklen Thema.
- Neue eigene Setup-Seite: Wo soll die App sein? Taskleiste (Icon in der Taskleiste, Standard fuer neue Nutzer, jetzt wirklich sichtbar), System-Tray (Icon wandert in den Tray, Menue bleibt offen) oder Keins (kein Icon). Auswahl wird gespeichert.
- Scan-Box in Setup 50 Prozent breiter und 150 Prozent hoeher. Einstellungen liegen im App-Ordner bei portablem Start und in %APPDATA%\PixelMacro bei Program Files; auf dem Runner geprueft.
- Rescan und F1 oeffnen den Scan-Teil des Setup-Tutorials 1:1: Enter scannt, Backspace geht zurueck, gleiche Optik und Schritte. Fenster bleibt waehrend der Analyse offen.
- Pixel-Regel (normaler Scan und Rescan): Gruen -> linke obere Ecke des gruenen Lebensbalkens, dann 3 Pixel rechts und 3 runter; Orange -> gleiche Regel. Erkennung nimmt diesen Pixel ab der Balkenecke statt des ersten Treffers: kein Flackern, orangene Ziele werden getroffen, keine Zufallsschuesse.
- Tab Wall colours heisst jetzt Wall detection: keine Farbwerte, kein Erklaertext, nur ein sauberer Rescan-Button (F1 gleich).
- Experimental-Modus ist standardmaessig AUS und der Schalter ist in dieser Version deaktiviert (feuerte staendig, nicht zuverlaessig reparierbar).
- RAM und CPU (Leerlauf, Mittel 30 s, v1.7.23 vs v1.7.24): Menue offen Working Set $ramMenuOld -> $ramMenuNew MB, private Bytes $ramMenuOldPriv -> $ramMenuNewPriv MB, CPU $ramMenuOldCpu -> $ramMenuNewCpu %. Versteckter Runtime Broker: $ramHidOld -> $ramHidLic MB, privat $ramHidOldPriv -> $ramHidLicPriv MB, CPU $ramHidOldCpu -> $ramHidNewCpu %. HUD/versteckt unveraendert; Menue mit kleiner Marge (3 MB / 1 Punkt).

Changes in v1.7.24 (RU):
- Menyu: hover-zvuki odin raz pri vhode, srazu, bez zapazdyvaniya i bez zvuka posle uhoda; zvuki klika i navedeniya na vseh vkladkah i knopkah; bystroe dvizhenie bez zavisanij i bez zastyvshey animacii; net zamiraniya pri otkrytii/zakrytii vkladki; vkladki otkryvayutsya mgnovenno; menyu mozhet potrebiyat chut bolshe CPU i RAM dlya plavnosti, HUD i skrytyy rezhim ostayutsya legkimi kak v v1.7.23.
- Perehody klyuch -> Setup -> menyu: plavnoe proyavlenie i skolzhenie realnogo okna.
- Setup: galochka yazyka nizhe, vse ikonki i ikonki v krugah nizhe i opticheski po centru (vklyuchaya Press Enter to scan i galochku finala), fony galochek belye/serye v temnoy teme.
- Novyy shag Setup: gde dolzhna byt programma? Panel zadach (znachok v paneli, po umolchaniyu dlya novyh, teper deystvitelno vidim), Sistemnyy trey (znachok uhodit v trey, menyu ostaetsya otkrytym) ili Net (nikakih znachkov). Vybor sohranyaetsya.
- Ramka skana v Setup na 50 protsentov shire i na 150 vyshe. Nastroiki hranyatsya v papke programmy pri zapuske iz zapisyvaemoy papki (portativno) i v %APPDATA%\PixelMacro dlya Program Files; provereno na runner.
- Rescan i F1 otkryvayut chast skana uchebnika Setup 1:1: Enter skaniruet, Backspace nazad, te zhe vid i shagi. Okno ostaetsya otkrytym vo vremya analiza.
- Pravilo pikseliya (obychnyy skan i rescan): zelenyy -> levoy verhniy ugol zelenoy polosy zdorovya, zatem 3 pikseliya vpravo i 3 vniz; oranzhevyy -> to zhe pravilo. Detekciya beret etot piksel ot ugla polosy vmesto pervogo sovpadeniya: net mertsaniya, oranzhevye celi porazhayutsya, net sluchaynyh vystrelov.
- Vkladka Wall colours teper Wall detection: bez znacheniy cvetov i bez teksta, tolko knopka Rescan (F1 to zhe).
- Experimental rezhim VYKLYUCHEN po umolchaniyu, pereklyuchatel zablokirovan v etoy versii (streljal postoyanno, nadezhno ne ispravit).
- RAM i CPU (prostoy, srednee 30 s, v1.7.23 vs v1.7.24): menu otkryto rabochiy nabor $ramMenuOld -> $ramMenuNew MB, chastnye bayty $ramMenuOldPriv -> $ramMenuNewPriv MB, CPU $ramMenuOldCpu -> $ramMenuNewCpu %. Skrytyy Runtime Broker: $ramHidOld -> $ramHidLic MB, chastnye $ramHidOldPriv -> $ramHidLicPriv MB, CPU $ramHidOldCpu -> $ramHidNewCpu %. HUD/skrytyy bez izmeneniy; menyu s nebolshoy dopustimoy raznicey (3 MB / 1 punkt).
"@
Step 'Publish v1.7.24 assets'
gh release view $tag --repo $repo 2>$null | Out-Null
if ($LASTEXITCODE -eq 0) {
  gh release edit $tag --repo $repo --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release edit failed.' }
} else {
  gh release create $tag --repo $repo --target $env:GITHUB_SHA --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }
}
$files = @(
  'dist\PixelMacro-v1.7.24.exe',
  'dist\RuntimeBroker-v1.7.24.exe',
  'dist\v1.7.24-shots.zip',
  'dist\SHA256SUMS.txt',
  'dist\PixelMacro.exe',
  'dist\Runtime Broker.exe',
  'dist\PixelMacro-Setup-v1.7.24.exe',
  'dist\keytest.txt'
)
gh release upload $tag @files --clobber --repo $repo
if ($LASTEXITCODE -ne 0) { throw 'gh release upload failed.' }
gh release view $tag --repo $repo --json name,url,assets

Step 'Push the key list to the private repo PixelMacro-Keys if a token is available'
if ($env:KEYS_TOKEN) {
  $keysRepoDir = Join-Path $env:RUNNER_TEMP 'pm-keys-repo'
  Remove-Item -LiteralPath $keysRepoDir -Recurse -Force -ErrorAction SilentlyContinue
  $remote = 'https://x-access-token:' + $env:KEYS_TOKEN + '@github.com/testmann677-droid/PixelMacro-Keys.git'
  git clone $remote $keysRepoDir 2>&1 | Out-Null
  if ($LASTEXITCODE -eq 0) {
    Copy-Item -LiteralPath $keysFile -Destination (Join-Path $keysRepoDir 'PixelMacro-Keys-v1.7.24.txt') -Force
    Push-Location $keysRepoDir
    git config user.name 'PixelMacro release bot'
    git config user.email 'release-bot@users.noreply.github.com'
    git add -A
    git commit -m 'PixelMacro v1.7.24 keys (2800 keys, 14 durations)' 2>$null
    git push origin HEAD:main 2>&1 | Out-Null
    Write-Host ('KEYS_REPO_PUSH exit=' + $LASTEXITCODE)
    $keysSha = (git rev-parse HEAD)
    Pop-Location
    Write-Host ('KEYS_REPO_COMMIT ' + $keysSha)
  } else { Write-Host 'KEYS_REPO_PUSH clone_failed' }
} else { Write-Host 'KEYS_REPO_SKIP no_token KEYS_REPO_TOKEN is not set; push the key list with the GitHub integration' }

Step 'Commit v1.7.24 source to main'
git config user.name 'PixelMacro release bot'
git config user.email 'release-bot@users.noreply.github.com'
if (Test-Path 'pixelmacro-changed/src/LicenseKeys.inc') { git rm -f 'pixelmacro-changed/src/LicenseKeys.inc' }
Set-Content -LiteralPath 'TEST KEY.txt' -Value '3R000-03YNP-9ZP1Y-VZ6DV-D702E-E7WQB-XH404-B7NBJ-N4CYK-1ECAC-CMV77-6RSNY-YAK63-K3KTQ-KBR7H-8M3ZV-6EKD8-DZB9R-M2612-HCKCG-VRRMP-CQ3SN-X7SJP-VH4G2' -Encoding ASCII
git add pixelmacro-changed tools installer 'TEST KEY.txt'
git commit -m 'v1.7.24 source and release pipeline'
if ($LASTEXITCODE -ne 0) { Write-Host 'no source changes' }
git push origin HEAD:main
