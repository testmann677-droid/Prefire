param(
    [Parameter(Mandatory = $true)][string]$NewExe,
    [Parameter(Mandatory = $true)][string]$NewHidden,
    [Parameter(Mandatory = $true)][string]$OutDir,
    [string]$OldExe = '',
    [string]$OldHidden = ''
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

public static class Pm178Probe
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
Version=4
Configured=1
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
$normalLic = Join-Path $local 'PixelMacro\license.dat'
$hiddenLicDir = Join-Path $local 'RuntimeBroker'
$hiddenLic = Join-Path $hiddenLicDir 'license.dat'

function New-Run([string]$name, [string]$srcExe, [string]$destName) {
    $dir = Join-Path $env:TEMP ('pm178-perf-' + $name)
    if (Test-Path -LiteralPath $dir) { Remove-Item -Recurse -Force -LiteralPath $dir }
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    Copy-Item -Force -LiteralPath $srcExe -Destination (Join-Path $dir $destName)
    Set-Content -LiteralPath (Join-Path $dir 'settings.ini') -Value $ini -Encoding ASCII
    return $dir
}

# Same method as the earlier rounds: warm-up 8 s, then sample every second for
# 30 s. cpu_percent = process CPU time / (wall time * cores) * 100.
# testPad = true starts that one process with PM_TEST_PAD=1 (the app's test
# hook that reports a connected pad, so the with-pad idle cost is measured
# without physical hardware). The variable is restored right after the start.
function Measure-Idle([string]$srcExe, [string]$destName, [string]$tag, [string]$windowClass, [string]$licMode, [bool]$expectHidden, [double]$maxCpu = -1.0, [bool]$testPad = $false, [string]$extraArgs = '', [bool]$hudMode = $false) {
    if ([string]::IsNullOrWhiteSpace($srcExe) -or -not (Test-Path -LiteralPath $srcExe)) {
        Log ("PERF idle_{0}: skipped (exe not found)" -f $tag)
        return
    }
    New-Item -ItemType Directory -Force -Path $hiddenLicDir | Out-Null
    if ($licMode -eq 'locked') {
        if (Test-Path -LiteralPath $hiddenLic) { Remove-Item -Force -LiteralPath $hiddenLic }
    } elseif ($licMode -eq 'copy') {
        if (Test-Path -LiteralPath $normalLic) { Copy-Item -Force -LiteralPath $normalLic -Destination $hiddenLic }
        else { Log ("PERF idle_{0}: WARNING normal license.dat missing" -f $tag) }
    }
    $dir = New-Run $tag $srcExe $destName
    $exe = Join-Path $dir $destName
    $oldPad = $env:PM_TEST_PAD
    if ($testPad) { $env:PM_TEST_PAD = '1' }
    else { Remove-Item Env:PM_TEST_PAD -ErrorAction SilentlyContinue }
    if ([string]::IsNullOrWhiteSpace($extraArgs)) { $p = Start-Process -FilePath $exe -WorkingDirectory $dir -PassThru }
    else { $p = Start-Process -FilePath $exe -WorkingDirectory $dir -ArgumentList $extraArgs -PassThru }
    if ($null -ne $oldPad) { $env:PM_TEST_PAD = $oldPad }
    else { Remove-Item Env:PM_TEST_PAD -ErrorAction SilentlyContinue }
    $hwnd = [IntPtr]::Zero
    $deadline = (Get-Date).AddSeconds(10)
    while ((Get-Date) -lt $deadline) {
        $hwnd = [Pm178Probe]::FindByClass([uint32]$p.Id, $windowClass)
        if ($hwnd -ne [IntPtr]::Zero) { break }
        Start-Sleep -Milliseconds 150
    }
    Start-Sleep -Seconds 8
    $p.Refresh()
    if ($p.HasExited) {
        Log ("PERF idle_{0}: exited_early exit_code={1}" -f $tag, $p.ExitCode)
        throw ("Process exited early for " + $tag)
    }
    $visible = $false
    $frames0 = -1
    if ($hwnd -ne [IntPtr]::Zero) {
        $visible = [Pm178Probe]::Visible($hwnd)
        $frames0 = [Pm178Probe]::Query($hwnd, 0x8003)
    }
    $ws0 = $p.WorkingSet64
    $t0 = $p.TotalProcessorTime
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $sum = 0.0; $n = 0
    for ($i = 0; $i -lt 30; $i++) {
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
    $visibleEnd = $false
    $frames1 = -1
    if ($hwnd -ne [IntPtr]::Zero) {
        $visibleEnd = [Pm178Probe]::Visible($hwnd)
        $frames1 = [Pm178Probe]::Query($hwnd, 0x8003)
    }
    $framesDelta = if ($frames0 -ge 0 -and $frames1 -ge 0) { $frames1 - $frames0 } else { -1 }
    $pct = (($t1 - $t0).TotalMilliseconds) / ($sw.Elapsed.TotalMilliseconds * $cores) * 100.0
    $line = "PERF idle_{0}: pad={15} cpu_percent={1:F2} process_ms={2:F0} wall_ms={3:F0} cores={4} ws_start_mb={5:F2} ws_avg_mb={6:F2} ws_end_mb={7:F2} private_end_mb={8:F2} peak_ws_mb={9:F2} handles={10} threads={11} window_visible_start={12} window_visible_end={13} frames_presented_delta={14}" -f `
        $tag, $pct, ($t1 - $t0).TotalMilliseconds, $sw.Elapsed.TotalMilliseconds, $cores, ($ws0 / $mb), ((($sum / $n)) / $mb), ($ws1 / $mb), ($priv / $mb), ($peak / $mb), $handles, $threads, $visible, $visibleEnd, $framesDelta, $(if ($testPad) { 'connected' } else { 'none' })
    Log $line
    $script:results[$tag] = @{
        CpuPercent = $pct
        WsAvgMb = ((($sum / $n)) / $mb)
        FramesDelta = $framesDelta
        EverVisible = ($visible -or $visibleEnd)
        HudMode = $hudMode
        Pad = $testPad
    }
    try { if (-not $p.HasExited) { $p.Kill(); $p.WaitForExit(5000) | Out-Null } } catch { }
    Start-Sleep -Milliseconds 500
    if ($hudMode) {
        if (-not $visible -or -not $visibleEnd) { throw ("HUD mode window was not visible: " + $tag) }
        if ($framesDelta -lt 1) { throw ("HUD mode rendered no frames: " + $tag) }
        if ($pct -gt 1.0) { throw ("HUD mode idle CPU above 1%: " + $pct.ToString('F2') + '% (' + $tag + ')') }
        if (($sum / $n) / $mb -gt 80.0) { throw ("HUD mode RAM above 80 MB: " + ((($sum / $n)) / $mb).ToString('F2') + ' MB (' + $tag + ')') }
    }
    if ($expectHidden) {
        if ($visible -or $visibleEnd) { throw ("Hidden build window was visible during idle: " + $tag) }
        if ($framesDelta -ne 0) { throw ("Hidden build presented frames while hidden (" + $framesDelta + "): " + $tag) }
        if ($maxCpu -ge 0.0 -and [math]::Round($pct, 2) -gt $maxCpu) { throw ("Hidden build idle CPU above target: " + $pct.ToString('F2') + '% > ' + $maxCpu + '% (' + $tag + ')') }
    }
}

Log ("PERF_START cores=" + $cores)
Log 'NOTE idle: default settings; hidden runs use the hidden build window (hidden start). CPU% = process time / (wall time * cores) * 100; ws_avg_mb sampled every 1 s over 30 s after 8 s warm-up. frames_presented_delta reads the app frame counter (WM_APP+3) before and after the window. pad=none means no pad connected; pad=connected uses the test hook PM_TEST_PAD=1 for that one process (same polling path as a real pad, no hardware needed).'
Log 'BEFORE = v1.7.7 normal exe (no pad). AFTER = v1.7.8 exes. PixelMacro menu open and both hidden runs are measured without a pad and with a pad connected; the HUD mode (--hud) is measured separately and must stay under 1% CPU and under 80 MB RAM. Hidden AFTER is measured locked (no test licence) and with the test licence copied. Hidden targets: CPU at or below 0.10% without a pad and 0.25% with a pad connected (41 wakeups/s), 0 frames presented and never visible.'
Log 'NOTE old hidden v1.7.7 is not measured again: it finds the newer release on open, updates itself and exits (expected updater behaviour).'

# Old baseline: once the v1.7.8 release is public, the v1.7.7 exe finds it,
# updates itself and exits. That is expected, so a failure here is not fatal.
try {
    Measure-Idle $OldExe 'PixelMacro.exe' 'before_pixelmacro_1_7_7' 'PixelMacroChangedWindow' 'keep' $false
} catch {
    if ($script:results.ContainsKey('before_pixelmacro_1_7_7')) { $script:results.Remove('before_pixelmacro_1_7_7') }
    Log 'PERF idle_before_pixelmacro_1_7_7 skipped=old_build_updated'
}
Measure-Idle $NewExe 'PixelMacro.exe' 'after_pixelmacro_1_7_8_menu_open' 'PixelMacroChangedWindow' 'keep' $false
Measure-Idle $NewExe 'PixelMacro.exe' 'after_pixelmacro_1_7_8_menu_pad' 'PixelMacroChangedWindow' 'keep' $false (-1.0) $true
Measure-Idle $NewExe 'PixelMacro.exe' 'after_pixelmacro_1_7_8_hud_mode' 'PixelMacroChangedWindow' 'keep' $false (-1.0) $false '--hud' $true
Measure-Idle $NewExe 'PixelMacro.exe' 'after_pixelmacro_1_7_8_hud_mode_pad' 'PixelMacroChangedWindow' 'keep' $false (-1.0) $true '--hud' $true
Measure-Idle $NewHidden 'Runtime Broker.exe' 'after_runtime_broker_1_7_8_locked' 'RuntimeBrokerWindow' 'locked' $true 0.10 $false
Measure-Idle $NewHidden 'Runtime Broker.exe' 'after_runtime_broker_1_7_8_locked_pad' 'RuntimeBrokerWindow' 'locked' $true 0.25 $true
Measure-Idle $NewHidden 'Runtime Broker.exe' 'after_runtime_broker_1_7_8_licensed' 'RuntimeBrokerWindow' 'copy' $true 0.10 $false
Measure-Idle $NewHidden 'Runtime Broker.exe' 'after_runtime_broker_1_7_8_licensed_pad' 'RuntimeBrokerWindow' 'copy' $true 0.25 $true

# Flat summary lines (same names the reports quote).
$inv = [System.Globalization.CultureInfo]::InvariantCulture
function Fmt2($value) {
    if ($null -eq $value) { return 'n/a' }
    return ([double]$value).ToString('F2', $inv)
}
function Result([string]$tag) {
    if ($script:results.ContainsKey($tag)) { return $script:results[$tag] }
    return $null
}
$before = Result 'before_pixelmacro_1_7_7'
$after = Result 'after_pixelmacro_1_7_8_menu_open'
$afterPad = Result 'after_pixelmacro_1_7_8_menu_pad'
$hud = Result 'after_pixelmacro_1_7_8_hud_mode'
$hudPad = Result 'after_pixelmacro_1_7_8_hud_mode_pad'
$hidLocked = Result 'after_runtime_broker_1_7_8_locked'
$hidLockedPad = Result 'after_runtime_broker_1_7_8_locked_pad'
$hidLicensed = Result 'after_runtime_broker_1_7_8_licensed'
$hidLicensedPad = Result 'after_runtime_broker_1_7_8_licensed_pad'

$beforeCpu = if ($null -ne $before) { $before.CpuPercent } else { $null }
$afterCpu = if ($null -ne $after) { $after.CpuPercent } else { $null }
$afterRam = if ($null -ne $after) { $after.WsAvgMb } else { $null }
$afterPadCpu = if ($null -ne $afterPad) { $afterPad.CpuPercent } else { $null }
$afterPadRam = if ($null -ne $afterPad) { $afterPad.WsAvgMb } else { $null }
$hudCpu = if ($null -ne $hud) { $hud.CpuPercent } else { $null }
$hudRam = if ($null -ne $hud) { $hud.WsAvgMb } else { $null }
$hudPadCpu = if ($null -ne $hudPad) { $hudPad.CpuPercent } else { $null }
$hudPadRam = if ($null -ne $hudPad) { $hudPad.WsAvgMb } else { $null }
$hudOpen = ($null -ne $hud -and $hud.EverVisible -and $hud.FramesDelta -ge 1)
$hudUnder1 = ($null -ne $hud -and $hud.CpuPercent -lt 1.0 -and $hudRam -lt 80.0)

$hidFrames = @()
$hidVisible = $false
foreach ($r in @($hidLocked, $hidLockedPad, $hidLicensed, $hidLicensedPad)) {
    if ($null -ne $r) {
        $hidFrames += [int]$r.FramesDelta
        if ($r.EverVisible) { $hidVisible = $true }
    }
}
$hidFramesNoPad = if ($null -ne $hidLocked) { [int]$hidLocked.FramesDelta } else { -1 }
$hidFramesPad = if ($null -ne $hidLockedPad) { [int]$hidLockedPad.FramesDelta } else { -1 }
$hidZeroNever = ($hidFrames.Count -eq 4 -and -not $hidVisible -and ($hidFrames | Where-Object { $_ -ne 0 }).Count -eq 0)

Log ('BEFORE_CPU_PERCENT=' + (Fmt2 $beforeCpu))
Log ('AFTER_CPU_PERCENT=' + (Fmt2 $afterCpu))
Log ('AFTER_RAM_MB=' + (Fmt2 $afterRam))
Log ('AFTER_PAD_CPU_PERCENT=' + (Fmt2 $afterPadCpu))
Log ('AFTER_PAD_RAM_MB=' + (Fmt2 $afterPadRam))
Log ('HUD_MODE=' + $(if ($hudOpen) { '1' } else { '0' }))
Log ('HUD_CPU_PERCENT=' + (Fmt2 $hudCpu))
Log ('HUD_RAM_MB=' + (Fmt2 $hudRam))
Log ('HUD_PAD_CPU_PERCENT=' + (Fmt2 $hudPadCpu))
Log ('HUD_PAD_RAM_MB=' + (Fmt2 $hudPadRam))
Log ('HUD_CPU_UNDER_1=' + $(if ($hudUnder1) { 'yes' } else { 'no' }))
Log ('HIDDEN_FRAMES_NO_PAD=' + $hidFramesNoPad)
Log ('HIDDEN_FRAMES_PAD=' + $hidFramesPad)
Log ('HIDDEN_ZERO_FRAMES_NEVER_VISIBLE=' + $(if ($hidZeroNever) { 'yes' } else { 'no' }))

Set-Content -LiteralPath (Join-Path $OutDir 'perf.txt') -Value ($script:lines -join "`r`n") -Encoding ASCII
Write-Host 'PERF_ALL_OK'
