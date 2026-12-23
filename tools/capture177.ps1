param(
    [Parameter(Mandatory = $true)][string]$ExePath,
    [Parameter(Mandatory = $true)][string]$OutDir,
    [string]$TestKey = '',
    [string]$WindowClass = 'PixelMacroChangedWindow',
    [string]$HiddenExe = '',
    [string]$HiddenWindowClass = 'RuntimeBrokerWindow'
)

# v1.7.7 release screenshots: menu at 1280x760, 1024x720, 900x680 and
# maximized, the Auto Pick scan box at the top right, the Auto Pick card with
# Take Pic / Redo / Next binds shown, the Keybinds section with controller
# names and Quick setup presets, Updates/Content and the hidden build menu.

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$code = @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public static class Pm177Capture
{
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
    public delegate IntPtr WndProcDelegate(IntPtr h, uint msg, IntPtr w, IntPtr l);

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
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint dx, uint dy, int data, UIntPtr extra);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int index);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr RegisterClassW(ref WNDCLASS wc);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr CreateWindowExW(uint exStyle, string cls, string title, uint style, int x, int y, int w, int h, IntPtr parent, IntPtr menu, IntPtr inst, IntPtr param);
    [DllImport("user32.dll")] public static extern bool DestroyWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern IntPtr DefWindowProcW(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("gdi32.dll")] public static extern IntPtr CreateSolidBrush(uint color);

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    public struct WNDCLASS
    {
        public uint style; public IntPtr lpfnWndProc; public int cbClsExtra; public int cbWndExtra;
        public IntPtr hInstance; public IntPtr hIcon; public IntPtr hCursor; public IntPtr hbrBackground;
        public string lpszMenuName; public string lpszClassName;
    }

    const uint SRCCOPY = 0x00CC0020;
    const uint CAPTUREBLT = 0x40000000;
    const int DWMWA_EXTENDED_FRAME_BOUNDS = 9;

    public static void DpiAware() { try { SetProcessDPIAware(); } catch (Exception) { } }

    public static IntPtr FindByClass(uint pid, string clsName)
    {
        IntPtr found = IntPtr.Zero;
        EnumWindows(delegate(IntPtr h, IntPtr l)
        {
            uint wp; GetWindowThreadProcessId(h, out wp);
            if (wp != pid) return true;
            StringBuilder sb = new StringBuilder(256); GetClassName(h, sb, sb.Capacity);
            if (string.Equals(sb.ToString(), clsName, StringComparison.Ordinal)) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }

    public static IntPtr FindVisibleByClass(uint pid, string clsName)
    {
        IntPtr found = IntPtr.Zero;
        EnumWindows(delegate(IntPtr h, IntPtr l)
        {
            uint wp; GetWindowThreadProcessId(h, out wp);
            if (wp != pid) return true;
            StringBuilder sb = new StringBuilder(256); GetClassName(h, sb, sb.Capacity);
            if (string.Equals(sb.ToString(), clsName, StringComparison.Ordinal) && IsWindowVisible(h)) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }

    public static void SendHotkey(IntPtr h, int id, int vk)
    {
        PostMessage(h, 0x0312, new IntPtr(id), new IntPtr((vk & 0xFF) << 16));
    }

    public static long Query(IntPtr h, uint msg) { return SendMessage(h, msg, IntPtr.Zero, IntPtr.Zero).ToInt64(); }

    public static void Focus(IntPtr h)
    {
        if (!IsWindowVisible(h)) ShowWindow(h, 5);
        IntPtr fg = GetForegroundWindow();
        uint pid; uint fgThread = GetWindowThreadProcessId(fg, out pid);
        uint cur = GetCurrentThreadId();
        if (fgThread != 0 && fgThread != cur) AttachThreadInput(cur, fgThread, true);
        keybd_event(0x12, 0, 0, UIntPtr.Zero);
        BringWindowToTop(h); SetForegroundWindow(h);
        keybd_event(0x12, 0, 2, UIntPtr.Zero);
        if (fgThread != 0 && fgThread != cur) AttachThreadInput(cur, fgThread, false);
        Thread.Sleep(200);
    }

    public static void MoveResize(IntPtr h, int x, int y, int w, int hgt)
    {
        SetWindowPos(h, IntPtr.Zero, x, y, Math.Max(1, w), Math.Max(1, hgt), 0x0002 | 0x0004 | 0x0010);
        Thread.Sleep(500);
    }

    public static void Maximize(IntPtr h) { ShowWindow(h, 3); Thread.Sleep(800); }

    public static RECT RectStruct(IntPtr h) { RECT r; GetWindowRect(h, out r); return r; }

    public static string RectOf(IntPtr h)
    {
        RECT r; if (!GetWindowRect(h, out r)) return "unknown";
        return r.Left + "," + r.Top + "," + (r.Right - r.Left) + "x" + (r.Bottom - r.Top);
    }

    public static void ClickAt(IntPtr h, int relX, int relY)
    {
        RECT r = RectStruct(h);
        SetCursorPos(r.Left + relX, r.Top + relY);
        Thread.Sleep(160);
        mouse_event(0x0002, 0, 0, 0, UIntPtr.Zero);
        Thread.Sleep(70);
        mouse_event(0x0004, 0, 0, 0, UIntPtr.Zero);
        Thread.Sleep(260);
    }

    public static void WheelAt(IntPtr h, int notches)
    {
        RECT r = RectStruct(h);
        SetCursorPos((r.Left + r.Right) / 2, (r.Top + r.Bottom) / 2);
        Thread.Sleep(200);
        int n = Math.Abs(notches);
        int delta = notches < 0 ? -120 : 120;
        for (int i = 0; i < n; i++) { mouse_event(0x0800, 0, 0, delta, UIntPtr.Zero); Thread.Sleep(45); }
        Thread.Sleep(450);
    }

    static Rectangle GrabRect(IntPtr hwnd)
    {
        RECT r; GetWindowRect(hwnd, out r);
        RECT fr;
        if (DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, out fr, Marshal.SizeOf(typeof(RECT))) == 0
            && fr.Right > fr.Left && fr.Bottom > fr.Top) r = fr;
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
                if (src != IntPtr.Zero) { BitBlt(dst, 0, 0, w, h, src, 0, 0, SRCCOPY | CAPTUREBLT); ReleaseDC(hwnd, src); }
                g.ReleaseHdc(dst);
            }
            note = "bitblt";
        }
        else note = "printwindow";
        return bmp;
    }

    public static Bitmap GrabScreen()
    {
        int w = GetSystemMetrics(0); int h = GetSystemMetrics(1);
        Bitmap bmp = new Bitmap(w, h, PixelFormat.Format24bppRgb);
        using (Graphics g = Graphics.FromImage(bmp)) g.CopyFromScreen(0, 0, 0, 0, new Size(w, h), CopyPixelOperation.SourceCopy);
        return bmp;
    }

    public static bool IsMostlyBlack(Bitmap bmp)
    {
        int nonBlack = 0, total = 0;
        for (int y = 0; y < bmp.Height; y += 8)
            for (int x = 0; x < bmp.Width; x += 8)
            {
                Color c = bmp.GetPixel(x, y); total++;
                if (c.R + c.G + c.B > 24) nonBlack++;
            }
        return total == 0 || nonBlack * 10 < total;
    }

    public static string Stats(Bitmap bmp)
    {
        long red = 0; int colors = 0;
        System.Collections.Generic.HashSet<int> seen = new System.Collections.Generic.HashSet<int>();
        for (int y = 0; y < bmp.Height; y += 2)
            for (int x = 0; x < bmp.Width; x += 2)
            {
                Color c = bmp.GetPixel(x, y);
                if (c.R > 120 && c.G < 70 && c.B < 70) red++;
                int key = (c.R << 16) | (c.G << 8) | c.B;
                if (seen.Count < 4096) seen.Add(key);
            }
        colors = seen.Count;
        return "red=" + red + " colors=" + colors;
    }

    // Right side of the window must not be black (catches a stale frame after resize).
    public static string RightHalf(Bitmap bmp)
    {
        int dark = 0, total = 0;
        for (int y = 4; y < bmp.Height; y += 9)
            for (int x = bmp.Width - 200; x < bmp.Width - 2; x += 5)
            {
                Color c = bmp.GetPixel(x, y); total++;
                if (c.R + c.G + c.B < 20) dark++;
            }
        return (dark * 100 / Math.Max(1, total)).ToString() + "%";
    }

    static IntPtr g_barHwnd = IntPtr.Zero;
    static WNDCLASS g_barClass;
    static bool g_barRegistered = false;
    static WndProcDelegate g_barProc = BarProc;
    static IntPtr BarProc(IntPtr h, uint msg, IntPtr w, IntPtr l) { return DefWindowProcW(h, msg, w, l); }

    public static IntPtr ShowGreenBar(int x, int y, int w, int h)
    {
        if (!g_barRegistered)
        {
            g_barClass = new WNDCLASS();
            g_barClass.lpfnWndProc = Marshal.GetFunctionPointerForDelegate(g_barProc);
            g_barClass.hInstance = Marshal.GetHINSTANCE(typeof(Pm177Capture).Module);
            g_barClass.hbrBackground = CreateSolidBrush(0x003CC828);
            g_barClass.lpszClassName = "Pm177CaptureGreenBar";
            RegisterClassW(ref g_barClass);
            g_barRegistered = true;
        }
        IntPtr hwnd = CreateWindowExW(0x00000008 | 0x00000080 | 0x08000000, "Pm177CaptureGreenBar", "bar",
            0x80000000 | 0x10000000, x, y, w, h, IntPtr.Zero, IntPtr.Zero, g_barClass.hInstance, IntPtr.Zero);
        Thread.Sleep(300);
        return hwnd;
    }

    public static void HideGreenBar(IntPtr hwnd)
    {
        if (hwnd != IntPtr.Zero) DestroyWindow(hwnd);
        Thread.Sleep(200);
    }
}
'@
Add-Type -TypeDefinition $code -ReferencedAssemblies 'System.Drawing.dll'
[Pm177Capture]::DpiAware()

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
TakePicKey=0
RedoKey=0
NextKey=0
[Ui]
DrawBox=0
PanelX=0
PanelY=0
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
    if ([regex]::IsMatch($text, $pattern)) { return [regex]::Replace($text, $pattern, ($key + '=' + $value)) }
    return $text + "`r`n" + $key + '=' + $value
}

# Controller binds for the v1.7.7 shots: 0x1000 + button id (Cross 1, Square 3,
# Triangle 4, L1 5, R1 6, RT 8, Options 10).
$padIni = $baseIni
$padIni = Set-IniKey $padIni 'ShootKey' '4102'
$padIni = Set-IniKey $padIni 'WallKey' '4104'
$padIni = Set-IniKey $padIni 'PlaceKey' '4100'
$padIni = Set-IniKey $padIni 'PumpKey' '4099'
$padIni = Set-IniKey $padIni 'TakePicKey' '4097'
$padIni = Set-IniKey $padIni 'RedoKey' '4099'
$padIni = Set-IniKey $padIni 'NextKey' '4100'
$padIni = Set-IniKey $padIni 'AutoPick' '4101'

function Start-App([string]$tag, [string]$iniText, [string]$exe, [string]$mainClass, [string]$uiTest = 'none') {
    $dir = Join-Path $env:TEMP ('pm177-cap-' + $tag)
    if (Test-Path -LiteralPath $dir) { Remove-Item -Recurse -Force -LiteralPath $dir }
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $dest = Join-Path $dir (Split-Path -Leaf $exe)
    Copy-Item -Force -LiteralPath $exe -Destination $dest
    Set-Content -LiteralPath (Join-Path $dir 'settings.ini') -Value $iniText -Encoding ASCII
    $oldTest = $env:PM_UPDATE_UI_TEST
    if (-not [string]::IsNullOrWhiteSpace($uiTest)) { $env:PM_UPDATE_UI_TEST = $uiTest }
    else { Remove-Item Env:PM_UPDATE_UI_TEST -ErrorAction SilentlyContinue }
    $proc = Start-Process -FilePath $dest -WorkingDirectory $dir -PassThru
    $hwnd = [IntPtr]::Zero
    $deadline = (Get-Date).AddSeconds(20)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 200
        if ($proc.HasExited) { break }
        $hwnd = [Pm177Capture]::FindByClass([uint32]$proc.Id, $mainClass)
        if ($hwnd -ne [IntPtr]::Zero) { break }
    }
    if ($hwnd -eq [IntPtr]::Zero) {
        try { if (-not $proc.HasExited) { $proc.Kill() } } catch { }
        throw ("Window not found for " + $tag)
    }
    return @{ Proc = $proc; Hwnd = $hwnd; OldTest = $oldTest }
}

function Stop-App($app) {
    try { if (-not $app.Proc.HasExited) { $app.Proc.Kill(); $app.Proc.WaitForExit(4000) | Out-Null } } catch { }
    if ($null -ne $app.OldTest) { $env:PM_UPDATE_UI_TEST = $app.OldTest } else { Remove-Item Env:PM_UPDATE_UI_TEST -ErrorAction SilentlyContinue }
}

function Save-Shot([string]$name, [IntPtr]$hwnd) {
    [string]$note = ''
    $bmp = [Pm177Capture]::Grab($hwnd, [ref]$note)
    $path = Join-Path $OutFull ($name + '.png')
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $stats = [Pm177Capture]::Stats($bmp)
    $right = [Pm177Capture]::RightHalf($bmp)
    $w = $bmp.Width; $h = $bmp.Height
    $bmp.Dispose()
    Log ("CAPTURE name={0} png={1}x{2} mode={3} rect={4} right_dark={5} {6}" -f $name, $w, $h, $note, [Pm177Capture]::RectOf($hwnd), $right, $stats)
    if ($stats -match 'colors=(\d+)' -and [int]$Matches[1] -lt 6) { throw ("Screenshot too flat: " + $name) }
    if ($name -eq '01_menu_1280x760' -and $right -match '^(\d+)%' -and [int]$Matches[1] -gt 20) {
        throw ("1280x760 screenshot is a stale frame: right side dark " + $right)
    }
}

# 1) Menu at the three sizes and maximized.
$sizeShots = @(
    @{ Name = '01_menu_1280x760'; W = 1280; H = 760; Max = $false },
    @{ Name = '02_menu_1024x720'; W = 1024; H = 720; Max = $false },
    @{ Name = '03_menu_900x680';  W = 900;  H = 680; Max = $false },
    @{ Name = '04_menu_maximized'; W = 0;   H = 0;   Max = $true }
)
foreach ($sp in $sizeShots) {
    $app = Start-App $sp.Name $baseIni $ExeFull 'PixelMacroChangedWindow' 'none'
    try {
        Start-Sleep -Milliseconds 2600
        if ($sp.Max) { [Pm177Capture]::Maximize($app.Hwnd) }
        else { [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, $sp.W, $sp.H) }
        [Pm177Capture]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 1200
        if ($sp.W -eq 1280) {
            # The first frames after the resize can still be the old 1024-wide
            # picture. Open and close the Detection card and scroll a little,
            # then poll until the right side of the window has real content.
            $ok = $false
            for ($try = 0; $try -lt 10 -and -not $ok; $try++) {
                [string]$warmNote = ''
                $warm = [Pm177Capture]::Grab($app.Hwnd, [ref]$warmNote)
                $rightNow = [Pm177Capture]::RightHalf($warm)
                $warm.Dispose()
                if ($rightNow -match '^(\d+)%' -and [int]$Matches[1] -le 20) { $ok = $true; break }
                [Pm177Capture]::ClickAt($app.Hwnd, 300, 346)
                Start-Sleep -Milliseconds 500
                [Pm177Capture]::ClickAt($app.Hwnd, 300, 346)
                Start-Sleep -Milliseconds 500
                [Pm177Capture]::WheelAt($app.Hwnd, -2)
                [Pm177Capture]::WheelAt($app.Hwnd, 2)
                [Pm177Capture]::Focus($app.Hwnd)
                Start-Sleep -Milliseconds 700
            }
            Log ("1280x760 frame ready=" + $ok + " tries=" + ($try + 1))
            [Pm177Capture]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 700
        } else {
            [Pm177Capture]::WheelAt($app.Hwnd, 1)
            [Pm177Capture]::WheelAt($app.Hwnd, -1)
            [Pm177Capture]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 900
        }
        Save-Shot $sp.Name $app.Hwnd
    } finally {
        Stop-App $app
    }
}

# 2) Updates and Content (long saved path wraps inside the Updates card).
$updIni = Set-IniKey (Set-IniKey $baseIni 'SecUpdates' '1') 'SecContent' '1'
$app = Start-App 'updates' $updIni $ExeFull 'PixelMacroChangedWindow' 'saved'
try {
    Start-Sleep -Milliseconds 2600
    [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 1600
    [Pm177Capture]::WheelAt($app.Hwnd, -6)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 500
    Save-Shot '05_updates_saved' $app.Hwnd
    [Pm177Capture]::WheelAt($app.Hwnd, -8)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 500
    Save-Shot '06_content_tab' $app.Hwnd
} finally {
    Stop-App $app
}

# 3) Auto Pick: scan box at the top right (F1, keyboard default).
$app = $null
$bar = [IntPtr]::Zero
try {
    $app = Start-App 'autopick' $baseIni $ExeFull 'PixelMacroChangedWindow' 'none'
    Start-Sleep -Milliseconds 2600
    [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 1200
    [Pm177Capture]::WheelAt($app.Hwnd, 1)
    [Pm177Capture]::WheelAt($app.Hwnd, -1)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 700
    [Pm177Capture]::SendHotkey($app.Hwnd, 9, 0x70) # Auto Pick key = F1
    Start-Sleep -Milliseconds 1400
    if ([Pm177Capture]::Query($app.Hwnd, 0x800A) -ne 1) { throw 'Auto Pick did not open at step 1 prompt.' }
    $screen = [Pm177Capture]::GrabScreen()
    $sp = Join-Path $OutFull '07_autopick_scanbox_top_right.png'
    $screen.Save($sp, [System.Drawing.Imaging.ImageFormat]::Png)
    Log ("CAPTURE name=07_autopick_scanbox_top_right png={0}x{1}" -f $screen.Width, $screen.Height)
    $screen.Dispose()
    $ov = [Pm177Capture]::FindVisibleByClass([uint32]$app.Proc.Id, 'PixelMacroScanBoxAnalyzer')
    if ($ov -eq [IntPtr]::Zero) { throw 'Auto Pick scan box overlay not visible.' }
    $or = [Pm177Capture]::RectStruct($ov)
    $bx = $or.Left + 19; $by = $or.Top + 19; $bw = ($or.Right - $or.Left) - 38; $bh = ($or.Bottom - $or.Top) - 38
    $sw = [Pm177Capture]::GetSystemMetrics(0); $sh = [Pm177Capture]::GetSystemMetrics(1)
    Log ("AUTOPICK box=" + $bx + "," + $by + " " + $bw + "x" + $bh + " right_gap=" + ($sw - ($bx + $bw)) + " top_gap=" + $by)
    if ($or.Left -lt [int]($sw * 0.45) -or $or.Top -gt [int]($sh * 0.25)) { throw 'Auto Pick scan box is not at the top right.' }
    $bar = [Pm177Capture]::ShowGreenBar($bx + 30, $by + [int]($bh / 2) - 9, 180, 18)
    [Pm177Capture]::Focus($app.Hwnd)
    [Pm177Capture]::SendHotkey($app.Hwnd, 9, 0x70)
    Start-Sleep -Milliseconds 1700
    $st = [Pm177Capture]::Query($app.Hwnd, 0x800A)
    Log ("AUTOPICK after_scan state=" + $st)
    if ($st -ne 4) { throw ("Auto Pick did not stay on step 1 after capture: state=" + $st) }
    Save-Shot '08_autopick_captured_step1' $app.Hwnd
} finally {
    if ($null -ne $app) { Stop-App $app }
    [Pm177Capture]::HideGreenBar($bar)
}

# 4) Auto Pick card with controller binds: Take Pic Cross / A, Redo Square / X,
# Next Triangle / Y, Auto Pick L1 / LB.
$app = $null
$bar = [IntPtr]::Zero
try {
    $app = Start-App 'autopick-pad' $padIni $ExeFull 'PixelMacroChangedWindow' 'none'
    Start-Sleep -Milliseconds 2600
    [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 1200
    [Pm177Capture]::WheelAt($app.Hwnd, 1)
    [Pm177Capture]::WheelAt($app.Hwnd, -1)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 700
    # WM_HOTKEY id 9 reaches the Auto Pick handler even when its key is a pad button.
    [Pm177Capture]::SendHotkey($app.Hwnd, 9, 0x70)
    Start-Sleep -Milliseconds 1400
    if ([Pm177Capture]::Query($app.Hwnd, 0x800A) -ne 1) { throw 'Auto Pick did not open at step 1 prompt (pad binds).' }
    $ov = [Pm177Capture]::FindVisibleByClass([uint32]$app.Proc.Id, 'PixelMacroScanBoxAnalyzer')
    if ($ov -eq [IntPtr]::Zero) { throw 'Auto Pick scan box overlay not visible (pad binds).' }
    $or = [Pm177Capture]::RectStruct($ov)
    $bx = $or.Left + 19; $by = $or.Top + 19; $bw = ($or.Right - $or.Left) - 38; $bh = ($or.Bottom - $or.Top) - 38
    $bar = [Pm177Capture]::ShowGreenBar($bx + 30, $by + [int]($bh / 2) - 9, 180, 18)
    [Pm177Capture]::Focus($app.Hwnd)
    [Pm177Capture]::SendHotkey($app.Hwnd, 9, 0x70)
    Start-Sleep -Milliseconds 1700
    $st = [Pm177Capture]::Query($app.Hwnd, 0x800A)
    Log ("AUTOPICK_PAD after_scan state=" + $st)
    if ($st -ne 4) { throw ("Auto Pick card (pad binds) did not capture step 1: state=" + $st) }
    Save-Shot '08_autopick_card_binds' $app.Hwnd
} finally {
    if ($null -ne $app) { Stop-App $app }
    [Pm177Capture]::HideGreenBar($bar)
}

# 5) Keybinds section with controller names and the Quick setup presets, at
# 1024x720. Three scroll positions are saved so the best one can be picked.
$kbIni = Set-IniKey $padIni 'SecKeybinds' '1'
$app = Start-App 'keybinds' $kbIni $ExeFull 'PixelMacroChangedWindow' 'none'
try {
    Start-Sleep -Milliseconds 2600
    [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 1600
    [Pm177Capture]::WheelAt($app.Hwnd, 1)
    [Pm177Capture]::WheelAt($app.Hwnd, -1)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 700
    Save-Shot '09_keybinds_a' $app.Hwnd
    [Pm177Capture]::WheelAt($app.Hwnd, -3)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 700
    Save-Shot '09_keybinds_b' $app.Hwnd
    [Pm177Capture]::WheelAt($app.Hwnd, 2)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 700
    Save-Shot '09_keybinds_c' $app.Hwnd
} finally {
    Stop-App $app
}

# 6) Hidden build menu (neutral Runtime Broker window).
if (-not [string]::IsNullOrWhiteSpace($HiddenExe) -and (Test-Path -LiteralPath $HiddenExe)) {
    $local = $env:LOCALAPPDATA
    $srcLic = Join-Path $local 'PixelMacro\license.dat'
    $dstDir = Join-Path $local 'RuntimeBroker'
    New-Item -ItemType Directory -Force -Path $dstDir | Out-Null
    if (Test-Path -LiteralPath $srcLic) { Copy-Item -Force -LiteralPath $srcLic -Destination (Join-Path $dstDir 'license.dat') }
    $hFull = (Resolve-Path -LiteralPath $HiddenExe).Path
    $app = Start-App 'hidden-menu' $baseIni $hFull $HiddenWindowClass 'none'
    try {
        Start-Sleep -Milliseconds 2600
        [Pm177Capture]::SendHotkey($app.Hwnd, 2, 0x75) # F6 opens the hidden menu
        Start-Sleep -Milliseconds 1300
        [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
        [Pm177Capture]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 1600
        Save-Shot '10_hidden_menu' $app.Hwnd
    } finally {
        Stop-App $app
    }
} else {
    Write-Host 'HIDDEN_EXE_MISSING 10_hidden_menu.png skipped'
}

$files = Get-ChildItem -LiteralPath $OutFull -Filter '*.png'
Log ("SHOTS count=" + $files.Count + " " + (($files | ForEach-Object { $_.Name }) -join ', '))
if ($files.Count -lt 10) { throw 'Not all screenshots were saved.' }
Write-Host 'CAPTURE_ALL_OK'
