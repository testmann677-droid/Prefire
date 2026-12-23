param(
    [Parameter(Mandatory = $true)][string]$NewExe,
    [Parameter(Mandatory = $true)][string]$HiddenExe,
    [Parameter(Mandatory = $true)][string]$OutDir
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$script:lines = New-Object System.Collections.Generic.List[string]
function Log([string]$line) {
    Write-Host $line
    $script:lines.Add($line) | Out-Null
}

$ini = @"
[General]
Version=3
Configured=1
TutorialDone=1
Language=0
[Ui]
DrawBox=0
PanelX=16
PanelY=8
PanelW=0
PanelH=0
HideToTray=0
HideFromTaskbar=0
WindowRounding=12
SecColours=0
SecDetection=0
SecScanBox=0
SecAdvanced=0
SecHotkeys=0
SecKeybinds=0
SecWindow=0
SecAppearance=0
SecUpdates=0
SecContent=0
UpdateChoice=0
InstallHidden=0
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

$cores = [Environment]::ProcessorCount
$mb = 1024.0 * 1024.0

function New-Run([string]$name, [string]$srcExe, [string]$destName) {
    $dir = Join-Path $env:TEMP ('pm174-perf-' + $name)
    if (Test-Path -LiteralPath $dir) { Remove-Item -Recurse -Force -LiteralPath $dir }
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    Copy-Item -Force -LiteralPath $srcExe -Destination (Join-Path $dir $destName)
    Set-Content -LiteralPath (Join-Path $dir 'settings.ini') -Value $ini -Encoding ASCII
    return $dir
}

# Same method as the earlier rounds: warm-up 6 s, then sample every second for
# 14 s with the default menu open. cpu_percent = process CPU time / (wall time
# * cores) * 100.
function Measure-Idle([string]$srcExe, [string]$destName, [string]$tag) {
    $dir = New-Run $tag $srcExe $destName
    $exe = Join-Path $dir $destName
    $p = Start-Process -FilePath $exe -WorkingDirectory $dir -PassThru
    Start-Sleep -Seconds 6
    $p.Refresh()
    if ($p.HasExited) {
        Log ("PERF idle_{0}: exited_early exit_code={1}" -f $tag, $p.ExitCode)
        throw ("Process exited early for " + $tag)
    }
    $ws0 = $p.WorkingSet64
    $t0 = $p.TotalProcessorTime
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $sum = 0.0; $n = 0
    for ($i = 0; $i -lt 14; $i++) {
        Start-Sleep -Seconds 1
        $p.Refresh()
        $sum += $p.WorkingSet64
        $n++
    }
    $sw.Stop()
    $p.Refresh()
    $t1 = $p.TotalProcessorTime
    $ws1 = $p.WorkingSet64
    $priv = $p.PrivateMemorySize64
    $peak = $p.PeakWorkingSet64
    $handles = $p.HandleCount
    $threads = $p.Threads.Count
    $pct = (($t1 - $t0).TotalMilliseconds) / ($sw.Elapsed.TotalMilliseconds * $cores) * 100.0
    $line = "PERF idle_{0}: cpu_percent={1:F2} process_ms={2:F0} wall_ms={3:F0} cores={4} ws_start_mb={5:F2} ws_avg_mb={6:F2} ws_end_mb={7:F2} private_end_mb={8:F2} peak_ws_mb={9:F2} handles={10} threads={11}" -f `
        $tag, $pct, ($t1 - $t0).TotalMilliseconds, $sw.Elapsed.TotalMilliseconds, $cores, ($ws0 / $mb), ((($sum / $n)) / $mb), ($ws1 / $mb), ($priv / $mb), ($peak / $mb), $handles, $threads
    Log $line
    try { if (-not $p.HasExited) { $p.Kill(); $p.WaitForExit(5000) | Out-Null } } catch { }
    Start-Sleep -Milliseconds 500
}

Log ("PERF_START cores=" + $cores)
Log 'NOTE idle: menu open with default settings (hidden build starts hidden); cpu_percent = process CPU time / (wall time * cores) * 100; ws_avg_mb sampled every 1 s over 14 s after a 6 s warm-up (same method as earlier rounds).'
Measure-Idle $NewExe 'PixelMacro.exe' 'pixelmacro_1_7_4'
Measure-Idle $HiddenExe 'Runtime Broker.exe' 'runtime_broker_1_7_4'
Set-Content -LiteralPath (Join-Path $OutDir 'perf.txt') -Value ($script:lines -join "`r`n") -Encoding ASCII
Write-Host 'PERF_ALL_OK'
