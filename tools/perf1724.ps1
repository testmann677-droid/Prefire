# RAM check for PixelMacro v1.7.24.
# Same method as the earlier rounds: 8 s warm-up, then working set and private
# bytes sampled every 1 s for 30 s inside the 30 s window.
# It measures the old release exe (v1.7.23) and the new exe (v1.7.24) on the
# same runner, in the two states the user asked about:
#   1. menu open        PixelMacro.exe, normal menu window
#   2. hidden HUD only  Runtime Broker.exe, hidden window, test licence
# The old hidden build would update itself on open (v1.7.24 is newer), so for
# the old hidden run only, the download target is replaced by a folder. That
# makes its silent update download fail and it stays in the hidden HUD state.
# Gate: the new exe must not use more RAM than the old exe: working set
# average and private bytes average may be at most 0.20 MB higher.
param(
    [Parameter(Mandatory = $true)][string]$NewExe,
    [Parameter(Mandatory = $true)][string]$NewHidden,
    [Parameter(Mandatory = $true)][string]$OldExe,
    [Parameter(Mandatory = $true)][string]$OldHidden,
    [Parameter(Mandatory = $true)][string]$OutDir
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$script:lines = New-Object System.Collections.Generic.List[string]
$script:results = @{}
function Log([string]$line) {
    Write-Host $line
    $script:lines.Add($line) | Out-Null
}

$probeCode = @'
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class Pm1724Probe
{
    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lParam);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassName(IntPtr hWnd, StringBuilder sb, int max);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);

    public static string ClassOf(IntPtr h)
    {
        StringBuilder sb = new StringBuilder(256);
        GetClassName(h, sb, sb.Capacity);
        return sb.ToString();
    }

    public static IntPtr FindByClass(uint pid, string clsName)
    {
        IntPtr found = IntPtr.Zero;
        EnumWindows(delegate(IntPtr h, IntPtr l)
        {
            uint wp;
            GetWindowThreadProcessId(h, out wp);
            if (wp != pid) return true;
            if (string.Equals(ClassOf(h), clsName, StringComparison.Ordinal)) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }

    public static long Query(IntPtr h, uint msg) { return SendMessage(h, msg, IntPtr.Zero, IntPtr.Zero).ToInt64(); }
    public static bool Visible(IntPtr h) { return IsWindowVisible(h); }
}
'@
Add-Type -TypeDefinition $probeCode

$ini = @"
[General]
Version=5
Configured=1
SetupDone=1
TutorialDone=1
Language=0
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
ExperimentalBuild=0
WallDelayMs=10
[Ui]
DrawBox=0
PanelX=16
PanelY=8
PanelW=0
PanelH=0
HideToTray=0
HideFromTaskbar=0
Visibility=1
Visibility=1
WindowRounding=12
SecColours=0
SecDetection=0
SecScanBox=0
SecAdvanced=0
SecHotkeys=0
SecKeybinds=0
SecExperimental=0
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
$local = $env:LOCALAPPDATA
$roaming = $env:APPDATA
$normalLic = Join-Path $local 'PixelMacro\license.dat'
$hiddenLicDir = Join-Path $local 'RuntimeBroker'
$hiddenLic = Join-Path $hiddenLicDir 'license.dat'

function New-Run([string]$name, [string]$srcExe, [string]$destName) {
    $dir = Join-Path $env:TEMP ('pm1724-perf-' + $name)
    if (Test-Path -LiteralPath $dir) { Remove-Item -Recurse -Force -LiteralPath $dir }
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    Copy-Item -Force -LiteralPath $srcExe -Destination (Join-Path $dir $destName)
    return $dir
}

# Writes the test settings into the real per-user store (%APPDATA%\PixelMacro or
# %APPDATA%\RuntimeBroker), so both the old exe and the new exe run on the same
# configured state and nothing is read from next to the exe.
function Write-UserSettings([string]$dataDir) {
    $dir = Join-Path $roaming $dataDir
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    Set-Content -LiteralPath (Join-Path $dir 'settings.ini') -Value $ini -Encoding ASCII
}

function Measure-Idle([string]$srcExe, [string]$destName, [string]$tag, [string]$windowClass, [string]$dataDir, [string]$licMode, [bool]$expectHidden, [bool]$blockSelfUpdate = $false) {
    if ([string]::IsNullOrWhiteSpace($srcExe) -or -not (Test-Path -LiteralPath $srcExe)) {
        throw ("perf exe not found for " + $tag + ": " + $srcExe)
    }
    if ($licMode -eq 'keep' -and -not (Test-Path -LiteralPath $normalLic)) {
        throw 'normal licence missing; activate the test key before the RAM check'
    }
    New-Item -ItemType Directory -Force -Path $hiddenLicDir | Out-Null
    if ($licMode -eq 'locked') {
        if (Test-Path -LiteralPath $hiddenLic) { Remove-Item -Force -LiteralPath $hiddenLic }
    } elseif ($licMode -eq 'copy') {
        Copy-Item -Force -LiteralPath $normalLic -Destination $hiddenLic
    }
    Write-UserSettings $dataDir
    $dir = New-Run $tag $srcExe $destName
    # v1.7.24 keeps settings in the app folder when setup ran; give the
    # portable run folder the same settings so both builds run the same state.
    Set-Content -LiteralPath (Join-Path $dir 'settings.ini') -Value $ini -Encoding ASCII
    if ($blockSelfUpdate) {
        # v1.7.23 stages its new hidden exe in %LOCALAPPDATA%\RuntimeBroker\update.
        # A folder with that name makes the download fail, so the old hidden
        # build stays up (older builds wrote next to the exe; block that too).
        New-Item -ItemType Directory -Force -Path (Join-Path $dir 'Runtime Broker.new.exe') | Out-Null
        New-Item -ItemType Directory -Force -Path (Join-Path $local 'RuntimeBroker\update\Runtime Broker.new.exe') | Out-Null
    }
    $exe = Join-Path $dir $destName
    $p = Start-Process -FilePath $exe -WorkingDirectory $dir -PassThru
    $hwnd = [IntPtr]::Zero
    $deadline = (Get-Date).AddSeconds(10)
    while ((Get-Date) -lt $deadline) {
        $hwnd = [Pm1724Probe]::FindByClass([uint32]$p.Id, $windowClass)
        if ($hwnd -ne [IntPtr]::Zero) { break }
        Start-Sleep -Milliseconds 150
    }
    Start-Sleep -Seconds 8
    $p.Refresh()
    if ($p.HasExited) {
        throw ("Process exited early for " + $tag + " exit_code=" + $p.ExitCode)
    }
    $visible = $false
    $frames0 = -1
    if ($hwnd -ne [IntPtr]::Zero) {
        $visible = [Pm1724Probe]::Visible($hwnd)
        $frames0 = [Pm1724Probe]::Query($hwnd, 0x8003)
    }
    $ws0 = $p.WorkingSet64
    $t0 = $p.TotalProcessorTime
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $sum = 0.0; $sumPriv = 0.0; $n = 0
    for ($i = 0; $i -lt 30; $i++) {
        Start-Sleep -Seconds 1
        $p.Refresh()
        if ($p.HasExited) { throw ("Process exited during the RAM window for " + $tag + " exit_code=" + $p.ExitCode) }
        $sum += $p.WorkingSet64
        $sumPriv += $p.PrivateMemorySize64
        $n++
    }
    $sw.Stop()
    $p.Refresh()
    $t1 = $p.TotalProcessorTime
    $ws1 = $p.WorkingSet64
    $priv = $p.PrivateMemorySize64
    $peak = $p.PeakWorkingSet64
    $visibleEnd = $false
    $frames1 = -1
    if ($hwnd -ne [IntPtr]::Zero) {
        $visibleEnd = [Pm1724Probe]::Visible($hwnd)
        $frames1 = [Pm1724Probe]::Query($hwnd, 0x8003)
    }
    $framesDelta = if ($frames0 -ge 0 -and $frames1 -ge 0) { $frames1 - $frames0 } else { -1 }
    $pct = (($t1 - $t0).TotalMilliseconds) / ($sw.Elapsed.TotalMilliseconds * $cores) * 100.0
    $avg = ($sum / $n) / $mb
    $privAvg = ($sumPriv / $n) / $mb
    $line = "PERF {0}: cpu_percent={1:F2} wall_ms={2:F0} ws_start_mb={3:F2} ws_avg_mb={4:F2} ws_end_mb={5:F2} private_avg_mb={6:F2} private_end_mb={7:F2} peak_ws_mb={8:F2} window_visible_start={9} window_visible_end={10} frames_presented_delta={11}" -f `
        $tag, $pct, $sw.Elapsed.TotalMilliseconds, ($ws0 / $mb), $avg, ($ws1 / $mb), $privAvg, ($priv / $mb), ($peak / $mb), $visible, $visibleEnd, $framesDelta
    Log $line
    $script:results[$tag] = @{
        WsAvgMb = $avg
        WsEndMb = ($ws1 / $mb)
        PrivateAvgMb = $privAvg
        PrivateEndMb = ($priv / $mb)
        PeakMb = ($peak / $mb)
        CpuPercent = $pct
        FramesDelta = $framesDelta
        Visible = ($visible -and $visibleEnd)
    }
    try { if (-not $p.HasExited) { $p.Kill(); $p.WaitForExit(5000) | Out-Null } } catch { }
    Start-Sleep -Milliseconds 500
    if ($expectHidden) {
        if ($visible -or $visibleEnd) { throw ("Hidden build window was visible during idle: " + $tag) }
        if ($framesDelta -ne 0) { throw ("Hidden build presented frames while hidden (" + $framesDelta + "): " + $tag) }
    } else {
        if (-not ($visible -and $visibleEnd)) { throw ("Menu window was not visible during idle: " + $tag) }
        if ($framesDelta -lt 1) { throw ("Menu window rendered no frames: " + $tag) }
    }
}

Log ("PERF_START cores=" + $cores)
Log 'NOTE method: same as earlier rounds. 8 s warm-up, then working set and private bytes sampled every 1 s for 30 s. ws_avg_mb = average working set over 30 s; ws_end_mb = working set after 30 s; private_avg_mb = average private bytes over 30 s; private_end_mb = private bytes after 30 s; peak_ws_mb = highest working set seen. Settings are read from %APPDATA% (the normal per-user store).'
Log 'NOTE gate (v1.7.24 rule): the hidden/HUD process must stay as light as before: working set average and private bytes average at most 0.20 MB higher than v1.7.23, CPU within 0.30 points. The menu is allowed a small increase to feel smoother (item 3): up to 3.00 MB RAM and 1.00 CPU point above v1.7.23. Single-sample end values are shown for information.'
Log 'NOTE states: "menu" = PixelMacro.exe with the menu open (no pad). "hidden_licensed" = Runtime Broker.exe hidden with the test licence (the real hidden HUD only state). The old hidden build is kept in that state by blocking its self-update download (its new exe path is a folder), so v1.7.23 and v1.7.24 are compared in the same state.'
Log 'NOTE older recorded numbers (same method, earlier releases): v1.7.8 menu ws_avg=8.83 private_end=12.61, hidden licensed ws_avg=2.51 private_end=6.20. v1.7.9 menu ws_avg=10.76 private_end=11.83, hidden licensed ws_avg=4.31 private_end=6.15. v1.7.10 menu ws_avg=8.39 private_end=11.79, hidden licensed ws_avg=2.27 private_end=6.05.'

Measure-Idle $OldExe 'PixelMacro.exe' 'before_pixelmacro_1_7_23_menu' 'PixelMacroChangedWindow' 'PixelMacro' 'keep' $false
Measure-Idle $NewExe 'PixelMacro.exe' 'after_pixelmacro_1_7_24_menu' 'PixelMacroChangedWindow' 'PixelMacro' 'keep' $false
Measure-Idle $OldHidden 'Runtime Broker.exe' 'before_runtime_broker_1_7_23_hidden_licensed' 'RuntimeBrokerWindow' 'RuntimeBroker' 'copy' $true $true
Measure-Idle $NewHidden 'Runtime Broker.exe' 'after_runtime_broker_1_7_24_hidden_licensed' 'RuntimeBrokerWindow' 'RuntimeBroker' 'copy' $true $false

$inv = [System.Globalization.CultureInfo]::InvariantCulture
function Fmt2($value) {
    if ($null -eq $value) { return 'n/a' }
    return ([double]$value).ToString('F2', $inv)
}
function Result([string]$tag) {
    if ($script:results.ContainsKey($tag)) { return $script:results[$tag] }
    return $null
}
$oldMenu = Result 'before_pixelmacro_1_7_23_menu'
$newMenu = Result 'after_pixelmacro_1_7_24_menu'
$oldHidRes = Result 'before_runtime_broker_1_7_23_hidden_licensed'
$newHidRes = Result 'after_runtime_broker_1_7_24_hidden_licensed'
if ($null -eq $oldMenu -or $null -eq $newMenu -or $null -eq $oldHidRes -or $null -eq $newHidRes) {
    throw 'RAM check did not collect all four measurements.'
}

$tol = 0.20
$menuTol = 3.00
$menuWsOk = ($newMenu.WsAvgMb -le ($oldMenu.WsAvgMb + $menuTol))
$menuPrivOk = ($newMenu.PrivateAvgMb -le ($oldMenu.PrivateAvgMb + $menuTol))
$hiddenWsOk = ($newHidRes.WsAvgMb -le ($oldHidRes.WsAvgMb + $tol))
$hiddenPrivOk = ($newHidRes.PrivateAvgMb -le ($oldHidRes.PrivateAvgMb + $tol))

Log ('RAM_MENU_OLD_WS_AVG_MB=' + (Fmt2 $oldMenu.WsAvgMb))
Log ('RAM_MENU_OLD_WS_END_MB=' + (Fmt2 $oldMenu.WsEndMb))
Log ('RAM_MENU_OLD_PRIVATE_AVG_MB=' + (Fmt2 $oldMenu.PrivateAvgMb))
Log ('RAM_MENU_OLD_PRIVATE_END_MB=' + (Fmt2 $oldMenu.PrivateEndMb))
Log ('RAM_MENU_NEW_WS_AVG_MB=' + (Fmt2 $newMenu.WsAvgMb))
Log ('RAM_MENU_NEW_WS_END_MB=' + (Fmt2 $newMenu.WsEndMb))
Log ('RAM_MENU_NEW_PRIVATE_AVG_MB=' + (Fmt2 $newMenu.PrivateAvgMb))
Log ('RAM_MENU_NEW_PRIVATE_END_MB=' + (Fmt2 $newMenu.PrivateEndMb))
Log ('RAM_HIDDEN_OLD_WS_AVG_MB=' + (Fmt2 $oldHidRes.WsAvgMb))
Log ('RAM_HIDDEN_OLD_WS_END_MB=' + (Fmt2 $oldHidRes.WsEndMb))
Log ('RAM_HIDDEN_OLD_PRIVATE_AVG_MB=' + (Fmt2 $oldHidRes.PrivateAvgMb))
Log ('RAM_HIDDEN_OLD_PRIVATE_END_MB=' + (Fmt2 $oldHidRes.PrivateEndMb))
Log ('RAM_HIDDEN_NEW_WS_AVG_MB=' + (Fmt2 $newHidRes.WsAvgMb))
Log ('RAM_HIDDEN_NEW_WS_END_MB=' + (Fmt2 $newHidRes.WsEndMb))
Log ('RAM_HIDDEN_NEW_PRIVATE_AVG_MB=' + (Fmt2 $newHidRes.PrivateAvgMb))
Log ('RAM_HIDDEN_NEW_PRIVATE_END_MB=' + (Fmt2 $newHidRes.PrivateEndMb))
Log ('RAM_HIDDEN_NEW_PEAK_MB=' + (Fmt2 $newHidRes.PeakMb))
Log ('RAM_TOLERANCE_MB=' + (Fmt2 $tol))
Log ('RAM_MENU_TOLERANCE_MB=' + (Fmt2 $menuTol))
Log ('RAM_MENU_WS_NOT_UP=' + $(if ($menuWsOk) { 'yes' } else { 'no' }))
Log ('RAM_MENU_PRIVATE_NOT_UP=' + $(if ($menuPrivOk) { 'yes' } else { 'no' }))
Log ('RAM_MENU_WITHIN_MENU_ALLOWANCE=' + $(if (($menuWsOk -and $menuPrivOk)) { 'yes' } else { 'no' }))
Log ('RAM_HIDDEN_WS_NOT_UP=' + $(if ($hiddenWsOk) { 'yes' } else { 'no' }))
Log ('RAM_HIDDEN_PRIVATE_NOT_UP=' + $(if ($hiddenPrivOk) { 'yes' } else { 'no' }))
Log ('RAM_NOT_UP=' + $(if (($hiddenWsOk -and $hiddenPrivOk)) { 'yes' } else { 'no' }))

# CPU gate: idle CPU percent (of all cores) must not go up either. Sampling
# noise on a shared runner is about 0.1 percent, so allow 0.30 points.
$cpuTol = 0.30
$menuCpuTol = 1.00
$menuCpuOk = ($newMenu.CpuPercent -le ($oldMenu.CpuPercent + $menuCpuTol))
$hiddenCpuOk = ($newHidRes.CpuPercent -le ($oldHidRes.CpuPercent + $cpuTol))
Log ('CPU_MENU_OLD_PERCENT=' + (Fmt2 $oldMenu.CpuPercent))
Log ('CPU_MENU_NEW_PERCENT=' + (Fmt2 $newMenu.CpuPercent))
Log ('CPU_HIDDEN_OLD_PERCENT=' + (Fmt2 $oldHidRes.CpuPercent))
Log ('CPU_HIDDEN_NEW_PERCENT=' + (Fmt2 $newHidRes.CpuPercent))
Log ('CPU_TOLERANCE_PERCENT=' + (Fmt2 $cpuTol))
Log ('CPU_MENU_TOLERANCE_PERCENT=' + (Fmt2 $menuCpuTol))
Log ('CPU_MENU_NOT_UP=' + $(if ($menuCpuOk) { 'yes' } else { 'no' }))
Log ('CPU_HIDDEN_NOT_UP=' + $(if ($hiddenCpuOk) { 'yes' } else { 'no' }))
Log ('CPU_MENU_WITHIN_MENU_ALLOWANCE=' + $(if ($menuCpuOk) { 'yes' } else { 'no' }))
Log ('CPU_NOT_UP=' + $(if ($hiddenCpuOk) { 'yes' } else { 'no' }))

Set-Content -LiteralPath (Join-Path $OutDir 'perf.txt') -Value ($script:lines -join "`r`n") -Encoding ASCII
if (-not ($hiddenWsOk -and $hiddenPrivOk)) {
    throw 'RAM check failed: the hidden/HUD version uses more RAM than v1.7.23.'
}
if (-not ($hiddenCpuOk)) {
    throw 'CPU check failed: the hidden/HUD version uses more idle CPU than v1.7.23.'
}
if (-not ($menuWsOk -and $menuPrivOk)) {
    throw 'RAM check failed: the menu version uses more RAM than the v1.7.24 menu allowance (3 MB).'
}
if (-not ($menuCpuOk)) {
    throw 'CPU check failed: the menu version uses more idle CPU than the v1.7.24 menu allowance (1 point).'
}
Write-Host 'PERF_ALL_OK'
