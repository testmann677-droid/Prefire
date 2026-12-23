param(
    [Parameter(Mandatory = $true)][string]$ExePath,
    [Parameter(Mandatory = $true)][string]$OutDir,
    [string]$TestKey = '',
    [string]$WindowClass = 'PixelMacroChangedWindow',
    [string]$HiddenExe = '',
    [string]$HiddenWindowClass = 'RuntimeBrokerWindow'
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$code = @'
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public static class Pm174Capture
{
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }

    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);

    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lParam);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassName(IntPtr hWnd, StringBuilder sb, int max);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern IntPtr GetWindowDC(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr hWnd, IntPtr hdc);
    [DllImport("gdi32.dll")] public static extern bool BitBlt(IntPtr dst, int x, int y, int w, int h, IntPtr src, int sx, int sy, uint rop);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int cmd);
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool AttachThreadInput(uint a, uint b, bool attach);
    [DllImport("kernel32.dll")] public static extern uint GetCurrentThreadId();
    [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr hWnd, int attr, out RECT r, int size);

    const uint SRCCOPY = 0x00CC0020;
    const uint CAPTUREBLT = 0x40000000;
    const int DWMWA_EXTENDED_FRAME_BOUNDS = 9;

    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint dx, uint dy, int data, UIntPtr extra);

    public static void DpiAware() { try { SetProcessDPIAware(); } catch (Exception) { } }

    public static void ScrollAt(IntPtr h, int notches)
    {
        RECT r;
        if (!GetWindowRect(h, out r)) return;
        SetCursorPos((r.Left + r.Right) / 2, (r.Top + r.Bottom) / 2);
        Thread.Sleep(250);
        int n = Math.Abs(notches);
        int delta = notches < 0 ? -120 : 120;
        for (int i = 0; i < n; i++)
        {
            mouse_event(0x0800, 0, 0, delta, UIntPtr.Zero);
            Thread.Sleep(90);
        }
        Thread.Sleep(350);
    }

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

    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);

    public static void SendHotkey(IntPtr h, int id, int vk)
    {
        PostMessage(h, 0x0312, new IntPtr(id), new IntPtr((vk & 0xFF) << 16));
    }

    public static void Focus(IntPtr h)
    {
        if (!IsWindowVisible(h)) ShowWindow(h, 5);
        IntPtr fg = GetForegroundWindow();
        uint pid;
        uint fgThread = GetWindowThreadProcessId(fg, out pid);
        uint cur = GetCurrentThreadId();
        if (fgThread != 0 && fgThread != cur) AttachThreadInput(cur, fgThread, true);
        keybd_event(0x12, 0, 0, UIntPtr.Zero);
        BringWindowToTop(h);
        SetForegroundWindow(h);
        keybd_event(0x12, 0, 2, UIntPtr.Zero);
        if (fgThread != 0 && fgThread != cur) AttachThreadInput(cur, fgThread, false);
        Thread.Sleep(250);
    }

    public static int WindowWidth(IntPtr h)
    {
        RECT r;
        if (!GetWindowRect(h, out r)) return 0;
        return r.Right - r.Left;
    }

    public static string RectOf(IntPtr h)
    {
        RECT r;
        if (!GetWindowRect(h, out r)) return "unknown";
        return r.Left + "," + r.Top + "," + (r.Right - r.Left) + "x" + (r.Bottom - r.Top);
    }

    public static void SetWindowSize(IntPtr h, int width, int height)
    {
        RECT r;
        if (!GetWindowRect(h, out r)) return;
        SetWindowPos(h, IntPtr.Zero, r.Left, r.Top, Math.Max(1, width), Math.Max(1, height),
            0x0002 | 0x0004 | 0x0010);
    }

    static Rectangle GrabRect(IntPtr hwnd)
    {
        RECT r;
        GetWindowRect(hwnd, out r);
        RECT fr;
        if (DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, out fr, Marshal.SizeOf(typeof(RECT))) == 0
            && fr.Right > fr.Left && fr.Bottom > fr.Top)
        {
            r = fr;
        }
        return new Rectangle(r.Left, r.Top, Math.Max(1, r.Right - r.Left), Math.Max(1, r.Bottom - r.Top));
    }

    public static Bitmap Grab(IntPtr hwnd, out string note)
    {
        Rectangle rect = GrabRect(hwnd);
        int w = rect.Width, h = rect.Height;
        Bitmap bmp = new Bitmap(w, h, PixelFormat.Format24bppRgb);
        bool ok = false;
        using (Graphics g = Graphics.FromImage(bmp))
        {
            IntPtr hdc = g.GetHdc();
            ok = PrintWindow(hwnd, hdc, 2);
            g.ReleaseHdc(hdc);
        }
        if (!ok || IsMostlyBlack(bmp))
        {
            using (Graphics g = Graphics.FromImage(bmp))
            {
                IntPtr dst = g.GetHdc();
                IntPtr src = GetWindowDC(hwnd);
                if (src != IntPtr.Zero)
                {
                    BitBlt(dst, 0, 0, w, h, src, 0, 0, SRCCOPY | CAPTUREBLT);
                    ReleaseDC(hwnd, src);
                }
                g.ReleaseHdc(dst);
            }
            note = "bitblt";
        }
        else
        {
            note = "printwindow";
        }
        return bmp;
    }

    public static bool IsMostlyBlack(Bitmap bmp)
    {
        int nonBlack = 0, total = 0;
        for (int y = 0; y < bmp.Height; y += 8)
        {
            for (int x = 0; x < bmp.Width; x += 8)
            {
                Color c = bmp.GetPixel(x, y);
                total++;
                if (c.R + c.G + c.B > 24) nonBlack++;
            }
        }
        return total == 0 || nonBlack * 10 < total;
    }

    public static string Stats(Bitmap bmp)
    {
        long nonBlack = 0, red = 0;
        int colors = 0;
        HashSet<int> seen = new HashSet<int>();
        for (int y = 0; y < bmp.Height; y += 2)
        {
            for (int x = 0; x < bmp.Width; x += 2)
            {
                Color c = bmp.GetPixel(x, y);
                if (c.R + c.G + c.B > 24) nonBlack++;
                if (c.R > 120 && c.G < 70 && c.B < 70) red++;
                int key = (c.R << 16) | (c.G << 8) | c.B;
                if (seen.Count < 4096) seen.Add(key);
            }
        }
        colors = seen.Count;
        return "nonblack=" + nonBlack + " red=" + red + " colors=" + colors;
    }
}
'@
Add-Type -TypeDefinition $code -ReferencedAssemblies 'System.Drawing.dll'
[Pm174Capture]::DpiAware()

if (-not (Test-Path -LiteralPath $ExePath)) { throw ("Exe not found: " + $ExePath) }
$ExeFull = (Resolve-Path -LiteralPath $ExePath).Path
$OutFull = [IO.Path]::GetFullPath($OutDir)
New-Item -ItemType Directory -Force -Path $OutFull | Out-Null
if ([string]::IsNullOrWhiteSpace($TestKey) -and -not [string]::IsNullOrWhiteSpace($env:PM_TEST_KEY)) {
    $TestKey = $env:PM_TEST_KEY
}

function Log([string]$line) { Write-Host ('[' + (Get-Date -Format 'HH:mm:ss') + '] ' + $line) }

if (-not [string]::IsNullOrWhiteSpace($TestKey)) {
    $act = Start-Process -FilePath $ExeFull -ArgumentList @('--activate', $TestKey) -Wait -PassThru
    Log ("ACTIVATE exit=" + $act.ExitCode)
    if ($act.ExitCode -ne 0) { throw 'Test key activation failed.' }
}

$baseIni = @"
[General]
Version=3
Configured=1
TutorialDone=1
Language=0
[Targets]
Color1=00FF00
Color2=FF8000
Tolerance=0
[Scan]
X=200
Y=150
Width=400
Height=300
MissThreshold=2
UseMissThreshold=0
ScanIntervalMs=4
[Input]
ShootKey=1
WallKey=6
PlaceKey=48
PumpKey=160
AutoShootKey=160
AutoWallKey=164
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

function Set-IniKey([string]$text, [string]$key, [string]$value) {
    $pattern = '(?m)^' + [regex]::Escape($key) + '=[^\r\n]*'
    if ([regex]::IsMatch($text, $pattern)) {
        return [regex]::Replace($text, $pattern, ($key + '=' + $value))
    }
    return $text + "`r`n" + $key + '=' + $value
}

function Capture-State([string]$name, [string]$iniText, [string]$uiTest, [int]$height = 0, [int]$scroll = 0) {
    $dir = Join-Path $env:TEMP ('pm174-' + $name)
    if (Test-Path -LiteralPath $dir) { Remove-Item -Recurse -Force -LiteralPath $dir }
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $exe = Join-Path $dir 'PixelMacro.exe'
    Copy-Item -Force -LiteralPath $ExeFull -Destination $exe
    Set-Content -LiteralPath (Join-Path $dir 'settings.ini') -Value $iniText -Encoding ASCII
    $oldTest = $env:PM_UPDATE_UI_TEST
    if (-not [string]::IsNullOrWhiteSpace($uiTest)) { $env:PM_UPDATE_UI_TEST = $uiTest }
    else { Remove-Item Env:PM_UPDATE_UI_TEST -ErrorAction SilentlyContinue }
    $proc = Start-Process -FilePath $exe -WorkingDirectory $dir -PassThru
    $hwnd = [IntPtr]::Zero
    $deadline = (Get-Date).AddSeconds(20)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 250
        if ($proc.HasExited) { break }
        $hwnd = [Pm174Capture]::FindByClass([uint32]$proc.Id, $WindowClass)
        if ($hwnd -ne [IntPtr]::Zero) { break }
    }
    if ($hwnd -eq [IntPtr]::Zero) {
        try { if (-not $proc.HasExited) { $proc.Kill() } } catch { }
        throw ("Window not found for state " + $name)
    }
    try {
        Start-Sleep -Milliseconds 3200
        [Pm174Capture]::Focus($hwnd)
        if ($height -gt 0) {
            [Pm174Capture]::SetWindowSize($hwnd, [Pm174Capture]::WindowWidth($hwnd), $height)
            Start-Sleep -Milliseconds 900
            [Pm174Capture]::Focus($hwnd)
        }
        if ($scroll -ne 0) {
            [Pm174Capture]::ScrollAt($hwnd, $scroll)
            [Pm174Capture]::Focus($hwnd)
        }
        Start-Sleep -Milliseconds 700
        [string]$note = ''
        $bmp = [Pm174Capture]::Grab($hwnd, [ref]$note)
        $path = Join-Path $OutFull ($name + '.png')
        $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
        $stats = [Pm174Capture]::Stats($bmp)
        $w = $bmp.Width; $h = $bmp.Height
        $bmp.Dispose()
        $bytes = (Get-Item -LiteralPath $path).Length
        Log ("CAPTURE name={0} png={1}x{2} bytes={3} mode={4} rect={5} {6}" -f $name, $w, $h, $bytes, $note, [Pm174Capture]::RectOf($hwnd), $stats)
        if ($stats -match 'colors=(\d+)') {
            if ([int]$Matches[1] -lt 6) { throw ("Screenshot too flat for " + $name + ": " + $stats) }
        }
        return $stats
    } finally {
        try { if (-not $proc.HasExited) { $proc.Kill(); $proc.WaitForExit(4000) | Out-Null } } catch { }
        if ($null -ne $oldTest) { $env:PM_UPDATE_UI_TEST = $oldTest } else { Remove-Item Env:PM_UPDATE_UI_TEST -ErrorAction SilentlyContinue }
    }
}

$collapsed = $baseIni
$updatesSame = Set-IniKey (Set-IniKey $baseIni 'SecUpdates' '1') 'UpdateChoice' '0'
$updatesDownloads = Set-IniKey (Set-IniKey $baseIni 'SecUpdates' '1') 'UpdateChoice' '1'
$updatesRestart = Set-IniKey $baseIni 'SecUpdates' '1'
$contentIni = Set-IniKey (Set-IniKey $baseIni 'SecContent' '1') 'SecUpdates' '0'

# 1) Menu with the red new-version banner (stubbed newer release v9.9.9).
$stats = Capture-State '01_menu_red_banner' $collapsed 'available'
if ($stats -notmatch 'red=(\d+)' -or [int]$Matches[1] -lt 300) { throw ("Red banner not found in menu screenshot: " + $stats) }

# 2) Updates section: Check for updates, status line, save location, Download update.
Capture-State '02_updates_same_folder' $updatesSame 'available' 760 -18 | Out-Null
Capture-State '03_updates_downloads_folder' $updatesDownloads 'available' 760 -18 | Out-Null

# 3) Updates section after download: Restart and update.
Capture-State '04_updates_restart' $updatesRestart 'ready' 760 -18 | Out-Null

# 4) Content tab: faint version, changelog bullets, hidden checkmark, both hidden buttons.
Capture-State '05_content_tab' $contentIni 'none' 800 -22 | Out-Null

# 5) Hidden build menu (neutral Runtime Broker window). It starts hidden, so
# the normal licence file is copied to its own data folder for this shot.
if (-not [string]::IsNullOrWhiteSpace($HiddenExe) -and (Test-Path -LiteralPath $HiddenExe)) {
    $local = $env:LOCALAPPDATA
    $srcLic = Join-Path $local 'PixelMacro\license.dat'
    $dstDir = Join-Path $local 'RuntimeBroker'
    New-Item -ItemType Directory -Force -Path $dstDir | Out-Null
    if (Test-Path -LiteralPath $srcLic) {
        Copy-Item -Force -LiteralPath $srcLic -Destination (Join-Path $dstDir 'license.dat')
        Log 'HIDDEN_LICENSE copied test licence for the screenshot run'
    } else {
        Log 'HIDDEN_LICENSE missing PixelMacro license.dat'
    }
    $dir = Join-Path $env:TEMP 'pm175-hidden-menu'
    if (Test-Path -LiteralPath $dir) { Remove-Item -Recurse -Force -LiteralPath $dir }
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $hExe = Join-Path $dir 'Runtime Broker.exe'
    Copy-Item -Force -LiteralPath $HiddenExe -Destination $hExe
    Set-Content -LiteralPath (Join-Path $dir 'settings.ini') -Value $baseIni -Encoding ASCII
    Remove-Item Env:PM_UPDATE_UI_TEST -ErrorAction SilentlyContinue
    $proc = Start-Process -FilePath $hExe -WorkingDirectory $dir -PassThru
    $hwnd = [IntPtr]::Zero
    $deadline = (Get-Date).AddSeconds(20)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 250
        if ($proc.HasExited) { break }
        $hwnd = [Pm174Capture]::FindByClass([uint32]$proc.Id, $HiddenWindowClass)
        if ($hwnd -ne [IntPtr]::Zero) { break }
    }
    if ($hwnd -eq [IntPtr]::Zero) {
        try { if (-not $proc.HasExited) { $proc.Kill() } } catch { }
        throw 'Hidden build window not found.'
    }
    try {
        Start-Sleep -Milliseconds 3200
        $visBefore = [Pm174Capture]::IsWindowVisible($hwnd)
        Log ("HIDDEN_START visible={0}" -f $visBefore)
        # F6 = menu hotkey (id 2, VK 0x75): brings the hidden window back.
        [Pm174Capture]::SendHotkey($hwnd, 2, 0x75)
        Start-Sleep -Milliseconds 1500
        [Pm174Capture]::Focus($hwnd)
        Start-Sleep -Milliseconds 700
        [string]$note = ''
        $bmp = [Pm174Capture]::Grab($hwnd, [ref]$note)
        $path = Join-Path $OutFull '06_hidden_menu.png'
        $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
        $stats = [Pm174Capture]::Stats($bmp)
        $w = $bmp.Width; $h = $bmp.Height
        $bmp.Dispose()
        Log ("CAPTURE name=06_hidden_menu png={0}x{1} mode={2} rect={3} {4}" -f $w, $h, $note, [Pm174Capture]::RectOf($hwnd), $stats)
        if ($stats -match 'colors=(\d+)' -and [int]$Matches[1] -lt 6) { throw ("Hidden menu screenshot too flat: " + $stats) }
    } finally {
        try { if (-not $proc.HasExited) { $proc.Kill(); $proc.WaitForExit(4000) | Out-Null } } catch { }
    }
} else {
    Write-Host 'HIDDEN_EXE_MISSING 06_hidden_menu.png skipped'
}

$files = Get-ChildItem -LiteralPath $OutFull -Filter '*.png'
Log ("SHOTS count=" + $files.Count + " " + (($files | ForEach-Object { $_.Name }) -join ', '))
if ($files.Count -lt 5) { throw 'Not all screenshots were saved.' }
Write-Host 'CAPTURE_ALL_OK'
