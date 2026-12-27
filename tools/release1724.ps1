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
if ($version -ne '1.7.28') { throw ('Expected version 1.7.28, found ' + $version + '.') }

$pm = Get-ChildItem build -Recurse -Filter 'PixelMacro.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
$rb = Get-ChildItem build -Recurse -Filter 'Runtime Broker.exe' | Where-Object { $_.FullName -notmatch 'CMakeFiles' } | Select-Object -First 1
if ($null -eq $pm -or $null -eq $rb) { throw 'One or both built executables were not found.' }
New-Item -ItemType Directory -Force -Path dist | Out-Null
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro-v1.7.28.exe' -Force
Copy-Item -LiteralPath $pm.FullName -Destination 'dist\PixelMacro.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\RuntimeBroker-v1.7.28.exe' -Force
Copy-Item -LiteralPath $rb.FullName -Destination 'dist\Runtime Broker.exe' -Force
Set-Content -LiteralPath 'TEST KEY.txt' -Value '3R000-03YNP-9ZP1Y-VZ6DV-D702E-E7WQB-XH404-B7NBJ-N4CYK-1ECAC-CMV77-6RSNY-YAK63-K3KTQ-KBR7H-8M3ZV-6EKD8-DZB9R-M2612-HCKCG-VRRMP-CQ3SN-X7SJP-VH4G2' -Encoding ASCII
Write-Host ('BUILD_OK version=' + $version + ' PixelMacro=' + (Get-Item 'dist\PixelMacro.exe').Length + ' RuntimeBroker=' + (Get-Item 'dist\Runtime Broker.exe').Length)

Step 'Key list proof (same keys and signing key as v1.7.24)'
$keysFile = Join-Path (Get-Location) 'keys\PixelMacro-Keys-v1.7.24.txt'
$env:PM_KEYS_FILE = $keysFile
if (-not (Test-Path -LiteralPath $keysFile)) { throw 'Keys file missing from staging.' }
$exe = Join-Path (Get-Location) 'dist\PixelMacro.exe'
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
$setupExe = 'dist\PixelMacro-Setup-v1.7.28.exe'
if (-not (Test-Path -LiteralPath $setupExe)) { throw 'Installer was not created.' }
Write-Host ('INSTALLER_BUILT ' + $setupExe + ' bytes=' + (Get-Item -LiteralPath $setupExe).Length)

Step 'Checksums'
$checksumAssets = @(
  @{ File = 'PixelMacro-v1.7.28.exe'; Name = 'PixelMacro-v1.7.28.exe' },
  @{ File = 'RuntimeBroker-v1.7.28.exe'; Name = 'RuntimeBroker-v1.7.28.exe' },
  @{ File = 'PixelMacro.exe'; Name = 'PixelMacro.exe' },
  @{ File = 'Runtime Broker.exe'; Name = 'Runtime.Broker.exe' },
  @{ File = 'PixelMacro-Setup-v1.7.28.exe'; Name = 'PixelMacro-Setup-v1.7.28.exe' },
  @{ File = 'keytest.txt'; Name = 'keytest.txt' }
)
$sums = foreach ($asset in $checksumAssets) {
  $path = Join-Path 'dist' $asset.File
  $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLower()
  Write-Host ('SHA256 ' + $asset.Name + ' ' + $hash)
  $hash + '  ' + $asset.Name
}
Set-Content -LiteralPath 'dist\SHA256SUMS.txt' -Value $sums -Encoding ASCII

Step 'Publish v1.7.28 assets'
$repo = $env:GITHUB_REPOSITORY
$tag = 'v1.7.28'
$title = 'PixelMacro v1.7.28'
$notes = @"
PixelMacro v1.7.28

- Icons: every icon now sits on the middle of the text, not on the bottom of the text. All menu rows, buttons, keybind rows, Setup chips and HUD hints use the text middle line.
- Setup: Setup opens by itself as soon as a key is entered on the key screen, also after signing out and entering the key again.
- Keys: same keys as v1.7.24 and the same signing key. No new keys are made for this release.
"@
gh release view $tag --repo $repo 2>$null | Out-Null
if ($LASTEXITCODE -eq 0) {
  gh release edit $tag --repo $repo --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release edit failed.' }
} else {
  gh release create $tag --repo $repo --target $env:GITHUB_SHA --title $title --notes $notes
  if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }
}
$files = @(
  'dist\PixelMacro-v1.7.28.exe',
  'dist\RuntimeBroker-v1.7.28.exe',
  'dist\SHA256SUMS.txt',
  'dist\PixelMacro.exe',
  'dist\Runtime Broker.exe',
  'dist\PixelMacro-Setup-v1.7.28.exe',
  'dist\keytest.txt'
)
gh release upload $tag @files --clobber --repo $repo
if ($LASTEXITCODE -ne 0) { throw 'gh release upload failed.' }
gh release view $tag --repo $repo --json name,url,assets

Step 'Commit v1.7.28 source to main'
git config user.name 'PixelMacro release bot'
git config user.email 'release-bot@users.noreply.github.com'
if (Test-Path 'pixelmacro-changed/src/LicenseKeys.inc') { git rm -f 'pixelmacro-changed/src/LicenseKeys.inc' }
Set-Content -LiteralPath 'TEST KEY.txt' -Value '3R000-03YNP-9ZP1Y-VZ6DV-D702E-E7WQB-XH404-B7NBJ-N4CYK-1ECAC-CMV77-6RSNY-YAK63-K3KTQ-KBR7H-8M3ZV-6EKD8-DZB9R-M2612-HCKCG-VRRMP-CQ3SN-X7SJP-VH4G2' -Encoding ASCII
git add pixelmacro-changed tools installer 'TEST KEY.txt' .github/workflows/release1725.yml
git commit -m 'v1.7.28 source and release pipeline'
if ($LASTEXITCODE -ne 0) { Write-Host 'no source changes' }
git push origin HEAD:main
