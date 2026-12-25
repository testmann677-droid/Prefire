param(
    [Parameter(Mandatory = $true)][string]$ExePath,
    [Parameter(Mandatory = $true)][string]$OutDir,
    [string]$TestKey = '',
    [string]$WindowClass = 'PixelMacroChangedWindow',
    [string]$HiddenExe = '',
    [string]$HiddenWindowClass = 'RuntimeBrokerWindow'
)

# v1.7.8 release screenshots: menu at 1280x760, 1024x720, 900x680 and
# maximized, Keybinds with Stair/Cone/Floor binds and Quick setup presets, the
# new Experimental section, the guided wall capture panel (prompt, analyzing,
# wall detected, step 2, saved, failed), the owner's own settings.ini load, the
# HUD box, the 5 tutorial steps, Updates/Content and the hidden build menu.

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
    [StructLayout(LayoutKind.Sequential)]
    public struct POINT { public int X; public int Y; }
    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
    public delegate IntPtr WndProcDelegate(IntPtr h, uint msg, IntPtr w, IntPtr l);

    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lParam);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassName(IntPtr hWnd, StringBuilder sb, int max);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr hWnd, ref POINT p);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam);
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

    // Real key press (down, short hold, up) so GetAsyncKeyState key edges see it.
    public static void KeyTap(byte vk)
    {
        keybd_event(vk, 0, 0, UIntPtr.Zero);
        Thread.Sleep(70);
        keybd_event(vk, 0, 2, UIntPtr.Zero);
        Thread.Sleep(120);
    }

    public static void MoveResize(IntPtr h, int x, int y, int w, int hgt)
    {
        SetWindowPos(h, IntPtr.Zero, x, y, Math.Max(1, w), Math.Max(1, hgt), 0x0002 | 0x0004 | 0x0010);
        Thread.Sleep(500);
    }

    public static void MoveTo(IntPtr h, int x, int y)
    {
        SetWindowPos(h, IntPtr.Zero, x, y, 0, 0, 0x0001 | 0x0004 | 0x0010);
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

    public static int ClientW(IntPtr h)
    {
        RECT r; if (!GetClientRect(h, out r)) return 0;
        return r.Right - r.Left;
    }

    public static int ClientH(IntPtr h)
    {
        RECT r; if (!GetClientRect(h, out r)) return 0;
        return r.Bottom - r.Top;
    }

    // Clicks at a point given in client-area pixels (window-rect independent).
    public static void ClickClient(IntPtr h, int cx, int cy)
    {
        POINT p; p.X = cx; p.Y = cy;
        if (!ClientToScreen(h, ref p)) return;
        SetCursorPos(p.X, p.Y);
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

    // Test hook (WM_APP+12): wake the app so it renders a fresh frame at the current size.
    public static void Wake(IntPtr hwnd)
    {
        if (hwnd != IntPtr.Zero) PostMessageW(hwnd, 0x800C, IntPtr.Zero, IntPtr.Zero);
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

    // Solid near-black cover window placed over the capture box so an empty
    // scan never depends on what the runner desktop wallpaper looks like.
    static WNDCLASS g_darkClass;
    static bool g_darkRegistered = false;
    public static IntPtr ShowDarkBox(int x, int y, int w, int h)
    {
        if (!g_darkRegistered)
        {
            g_darkClass = new WNDCLASS();
            g_darkClass.lpfnWndProc = Marshal.GetFunctionPointerForDelegate(g_barProc);
            g_darkClass.hInstance = Marshal.GetHINSTANCE(typeof(Pm177Capture).Module);
            g_darkClass.hbrBackground = CreateSolidBrush(0x00101010);
            g_darkClass.lpszClassName = "Pm177CaptureDarkBox";
            RegisterClassW(ref g_darkClass);
            g_darkRegistered = true;
        }
        IntPtr hwnd = CreateWindowExW(0x00000008 | 0x00000080 | 0x08000000, "Pm177CaptureDarkBox", "dark",
            0x80000000 | 0x10000000, x, y, w, h, IntPtr.Zero, IntPtr.Zero, g_darkClass.hInstance, IntPtr.Zero);
        Thread.Sleep(250);
        return hwnd;
    }

    public static void HideDarkBox(IntPtr hwnd)
    {
        if (hwnd != IntPtr.Zero) DestroyWindow(hwnd);
        Thread.Sleep(150);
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
Version=4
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
StairKey=5
ConeKey=69
FloorKey=70
AutoShootKey=160
AutoWallKey=164
ExperimentalBuild=0
WallDelayMs=10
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

function Set-IniKey([string]$text, [string]$key, [string]$value) {
    $pattern = '(?m)^' + [regex]::Escape($key) + '=[^\r\n]*'
    if ([regex]::IsMatch($text, $pattern)) { return [regex]::Replace($text, $pattern, ($key + '=' + $value)) }
    return $text + "`r`n" + $key + '=' + $value
}

# Controller binds for the v1.7.8 shots (0x1000 + button id: Cross 1, Square 3,
# Triangle 4, L1 5, R1 6, LT 7, RT 8, Options 10, L3 11, R3 12).
$padIni = $baseIni
$padIni = Set-IniKey $padIni 'ShootKey' '4102'
$padIni = Set-IniKey $padIni 'WallKey' '4104'
$padIni = Set-IniKey $padIni 'PlaceKey' '4100'
$padIni = Set-IniKey $padIni 'PumpKey' '4099'
$padIni = Set-IniKey $padIni 'StairKey' '4107'
$padIni = Set-IniKey $padIni 'ConeKey' '4108'
$padIni = Set-IniKey $padIni 'FloorKey' '4106'
$padIni = Set-IniKey $padIni 'AutoPick' '4101'

# The owner's own settings.ini exactly as sent with his feedback (Version=3,
# old keybind layout). The app must load every section without errors, keep
# the new keybind defaults, and not show the tutorial again.
$ownerIni = @"
[General]
Version=3
Configured=1
TutorialDone=1
Language=0
[Targets]
Color1=289616
Color2=AE6201
Tolerance=0
[Scan]
X=392
Y=143
Width=1136
Height=795
MissThreshold=2
UseMissThreshold=0
ScanIntervalMs=2
[Input]
TriggerDelayMs=0
PumpAfterKill=1
PumpDelayMs=124
SingleShot=0
ShootKey=1
WallKey=6
PlaceKey=48
PumpKey=160
AutoShootKey=160
AutoWallKey=164
TakePicKey=0
RedoKey=0
NextKey=0
WallDelayMs=10
[Ui]
DrawBox=0
PanelX=1277
PanelY=27
BoxR=255
BoxG=40
BoxB=40
BoxActiveColor=1
BoxActiveR=40
BoxActiveG=255
BoxActiveB=90
BoxThickness=2
BoxRoundness=0
WindowRounding=12
TrackerRounding=0
HudX=1931
HudY=8
SetupX=730
SetupY=390
AnalyzerX=730
AnalyzerY=390
AnalyzerBoxX=3296
AnalyzerBoxY=24
AnalyzerBoxW=520
AnalyzerBoxH=360
HudLocked=1
PanelW=0
PanelH=0
HudW=0
HudH=0
HideToTray=0
HideFromTaskbar=1
SecColours=1
SecDetection=0
SecScanBox=0
SecAdvanced=0
SecHotkeys=0
SecKeybinds=0
SecWindow=0
SecAppearance=0
SecUpdates=1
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

# Tutorial run: fresh user, no colours yet, tutorial not done.
$tutIni = @"
[General]
Version=4
Configured=0
TutorialDone=0
Language=0
[Targets]
Color1=
Color2=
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
StairKey=5
ConeKey=69
FloorKey=70
AutoShootKey=160
AutoWallKey=164
ExperimentalBuild=0
WallDelayMs=10
[Ui]
DrawBox=0
SecColours=1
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
HideToTray=0
HideFromTaskbar=0
WindowRounding=12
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

function Start-App([string]$tag, [string]$iniText, [string]$exe, [string]$mainClass, [string]$uiTest = 'none', [string]$extraArgs = '') {
    $dir = Join-Path $env:TEMP ('pm178-cap-' + $tag)
    if (Test-Path -LiteralPath $dir) { Remove-Item -Recurse -Force -LiteralPath $dir }
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $dest = Join-Path $dir (Split-Path -Leaf $exe)
    Copy-Item -Force -LiteralPath $exe -Destination $dest
    Set-Content -LiteralPath (Join-Path $dir 'settings.ini') -Value $iniText -Encoding ASCII
    $oldTest = $env:PM_UPDATE_UI_TEST
    if (-not [string]::IsNullOrWhiteSpace($uiTest)) { $env:PM_UPDATE_UI_TEST = $uiTest }
    else { Remove-Item Env:PM_UPDATE_UI_TEST -ErrorAction SilentlyContinue }
    $argLine = ''
    if (-not [string]::IsNullOrWhiteSpace($extraArgs)) { $argLine = ' ' + $extraArgs }
    $proc = if ([string]::IsNullOrWhiteSpace($argLine)) { Start-Process -FilePath $dest -WorkingDirectory $dir -PassThru }
            else { Start-Process -FilePath $dest -WorkingDirectory $dir -ArgumentList $extraArgs -PassThru }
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
    [Pm177Capture]::Wake($hwnd)
    Start-Sleep -Milliseconds 220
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

function Save-ScreenShot([string]$name) {
    $screen = [Pm177Capture]::GrabScreen()
    $sp = Join-Path $OutFull ($name + '.png')
    $screen.Save($sp, [System.Drawing.Imaging.ImageFormat]::Png)
    Log ("CAPTURE name={0} png={1}x{2} mode=screen" -f $name, $screen.Width, $screen.Height)
    $screen.Dispose()
}

# Query codes (WM_USER+10): 1 + step*10 + phase.
# 1 prompt1, 2 analyzing1, 3 failed1, 4 detected, 11 prompt2, 12 analyzing2,
# 13 failed2, 14 saved.
function Query-Capture([IntPtr]$h) { return [Pm177Capture]::Query($h, 0x800A) }

# Opens the wall capture panel with the Auto Pick hotkey (F1 = id 9, vk 0x70).
function Open-Capture($app) {
    [Pm177Capture]::Focus($app.Hwnd)
    [Pm177Capture]::SendHotkey($app.Hwnd, 9, 0x70)
    Start-Sleep -Milliseconds 1400
    $st = Query-Capture $app.Hwnd
    Log ("CAPTURE_OPEN state=" + $st)
    if ($st -ne 1) { throw ("Wall capture panel did not open at prompt 1: state=" + $st) }
}

function Get-CaptureBar($app) {
    $ov = [Pm177Capture]::FindVisibleByClass([uint32]$app.Proc.Id, 'PixelMacroScanBoxAnalyzer')
    if ($ov -eq [IntPtr]::Zero) { throw 'Wall capture box overlay not visible.' }
    $or = [Pm177Capture]::RectStruct($ov)
    $bx = $or.Left + [int](($or.Right - $or.Left) * 0.25)
    $by = $or.Top + [int](($or.Bottom - $or.Top) * 0.42)
    Log ("CAPTURE_BOX rect=" + $or.Left + "," + $or.Top + " " + ($or.Right - $or.Left) + "x" + ($or.Bottom - $or.Top))
    return @{ Ov = $ov; X = $bx; Y = $by }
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
            # The window is wider than the runner's 1024x768 screen. Wake the app
            # so it renders a fresh frame at the new size, and nudge the size if
            # the right side is still black.
            $ok = $false
            for ($try = 0; $try -lt 12 -and -not $ok; $try++) {
                [Pm177Capture]::Wake($app.Hwnd)
                Start-Sleep -Milliseconds 300
                [string]$warmNote = ''
                $warm = [Pm177Capture]::Grab($app.Hwnd, [ref]$warmNote)
                $rightNow = [Pm177Capture]::RightHalf($warm)
                $warm.Dispose()
                if ($rightNow -match '^(\d+)%' -and [int]$Matches[1] -le 20) { $ok = $true; break }
                if ($try -ge 2) {
                    [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 1279, 759)
                    Start-Sleep -Milliseconds 200
                    [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 1280, 760)
                }
                [Pm177Capture]::WheelAt($app.Hwnd, 1)
                [Pm177Capture]::WheelAt($app.Hwnd, -1)
                [Pm177Capture]::Focus($app.Hwnd)
                Start-Sleep -Milliseconds 300
            }
            Log ("1280x760 frame ready=" + $ok + " tries=" + ($try + 1))
            if (-not $ok) { throw '1280x760 menu frame never became ready.' }
            [Pm177Capture]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 300
        } else {
            [Pm177Capture]::WheelAt($app.Hwnd, 1)
            [Pm177Capture]::WheelAt($app.Hwnd, -1)
            [Pm177Capture]::WheelAt($app.Hwnd, -4)
            [Pm177Capture]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 900
        }
        Save-Shot $sp.Name $app.Hwnd
    } finally {
        Stop-App $app
    }
}

# 2) Updates and Content.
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

# 3) Keybinds section with controller names and the Quick setup presets at
# 1024x720 and 900x680.
foreach ($sz in @(@{ Tag = '1024x720'; W = 1024; H = 720; Name = '07_keybinds_1024x720' },
                  @{ Tag = '900x680'; W = 900; H = 680; Name = '08_keybinds_900x680' })) {
    $kbIni = Set-IniKey $padIni 'SecKeybinds' '1'
    $app = Start-App ('keybinds-' + $sz.Tag) $kbIni $ExeFull 'PixelMacroChangedWindow' 'none'
    try {
        Start-Sleep -Milliseconds 2600
        [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, $sz.W, $sz.H)
        [Pm177Capture]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 1600
        [Pm177Capture]::WheelAt($app.Hwnd, 1)
        [Pm177Capture]::WheelAt($app.Hwnd, -1)
        [Pm177Capture]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 700
        Save-Shot $sz.Name $app.Hwnd
        if ($sz.Tag -eq '900x680') {
            [Pm177Capture]::WheelAt($app.Hwnd, -4)
            [Pm177Capture]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 700
            Save-Shot '08b_keybinds_900x680_lower' $app.Hwnd
        }
    } finally {
        Stop-App $app
    }
}

# 4) Experimental section (memorized builds): toggle on, Stair/Cone/Floor.
$exIni = Set-IniKey (Set-IniKey $baseIni 'SecExperimental' '1') 'ExperimentalBuild' '1'
$app = Start-App 'experimental' $exIni $ExeFull 'PixelMacroChangedWindow' 'none'
try {
    Start-Sleep -Milliseconds 2600
    [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 1600
    [Pm177Capture]::WheelAt($app.Hwnd, 1)
    [Pm177Capture]::WheelAt($app.Hwnd, -1)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 700
    Save-Shot '09_experimental_1024x720' $app.Hwnd
} finally {
    Stop-App $app
}

# 5) Guided wall capture flow: prompt, analyzing, detected, step 2, saved.
$app = $null
$bar = [IntPtr]::Zero
try {
    $app = Start-App 'capture' $baseIni $ExeFull 'PixelMacroChangedWindow' 'none'
    Start-Sleep -Milliseconds 2600
    [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 1200
    [Pm177Capture]::WheelAt($app.Hwnd, 1)
    [Pm177Capture]::WheelAt($app.Hwnd, -1)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 700
    Open-Capture $app
    # Panel is anchored top-right (460x300) or beside the box; check it is in
    # the upper right half of the screen.
    $wr = [Pm177Capture]::RectStruct($app.Hwnd)
    $sw = [Pm177Capture]::GetSystemMetrics(0); $sh = [Pm177Capture]::GetSystemMetrics(1)
    Log ("PANEL rect=" + $wr.Left + "," + $wr.Top + " " + ($wr.Right - $wr.Left) + "x" + ($wr.Bottom - $wr.Top) + " screen=" + $sw + "x" + $sh)
    if ($wr.Top -gt [int]($sh * 0.30)) { throw ("Wall capture panel is not at the top: top=" + $wr.Top) }
    if (($wr.Bottom - $wr.Top) -lt 250) { throw ("Wall capture panel has the wrong size: h=" + ($wr.Bottom - $wr.Top)) }
    Save-Shot '10_capture_prompt' $app.Hwnd
    Save-ScreenShot '10b_capture_prompt_screen'
    $info = Get-CaptureBar $app
    $bar = [Pm177Capture]::ShowGreenBar($info.X, $info.Y, 200, 18)
    [Pm177Capture]::Focus($app.Hwnd)
    [Pm177Capture]::SendHotkey($app.Hwnd, 9, 0x70)
    Start-Sleep -Milliseconds 300
    $st = Query-Capture $app.Hwnd
    Log ("CAPTURE analyzing state=" + $st)
    if ($st -ne 2) { throw ("Wall capture did not enter Analyzing: state=" + $st) }
    Save-Shot '11_capture_analyzing' $app.Hwnd
    Start-Sleep -Milliseconds 1300
    $st = Query-Capture $app.Hwnd
    Log ("CAPTURE after_scan state=" + $st)
    if ($st -ne 4) { throw ("Wall capture did not detect the wall: state=" + $st) }
    [Pm177Capture]::HideGreenBar($bar); $bar = [IntPtr]::Zero
    Start-Sleep -Milliseconds 300
    Save-Shot '12_capture_detected' $app.Hwnd
    # F2 continues to step 2 (real key event: F2 is read with GetAsyncKeyState).
    [Pm177Capture]::Focus($app.Hwnd)
    [Pm177Capture]::KeyTap(0x71)
    Start-Sleep -Milliseconds 600
    $st = Query-Capture $app.Hwnd
    Log ("CAPTURE step2 state=" + $st)
    if ($st -ne 15) { throw ("F2 did not move to step 2: state=" + $st) }
    Save-Shot '13_capture_step2' $app.Hwnd
    $info = Get-CaptureBar $app
    $bar = [Pm177Capture]::ShowGreenBar($info.X, $info.Y, 200, 18)
    [Pm177Capture]::Focus($app.Hwnd)
    [Pm177Capture]::SendHotkey($app.Hwnd, 9, 0x70)
    Start-Sleep -Milliseconds 2000
    $st = Query-Capture $app.Hwnd
    Log ("CAPTURE saved state=" + $st)
    if ($st -ne 18) { throw ("Wall capture step 2 was not saved: state=" + $st) }
    Save-Shot '14_capture_saved' $app.Hwnd
    Save-ScreenShot '14b_capture_saved_screen'
} finally {
    if ($null -ne $app) { Stop-App $app }
    if ($bar -ne [IntPtr]::Zero) { [Pm177Capture]::HideGreenBar($bar) }
}

# 6) Failed scan (no health bar on screen): F1 retries, no Redo button.
$app = $null
try {
    $app = Start-App 'capture-fail' $baseIni $ExeFull 'PixelMacroChangedWindow' 'none'
    Start-Sleep -Milliseconds 2600
    [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 1200
    [Pm177Capture]::WheelAt($app.Hwnd, 1)
    [Pm177Capture]::WheelAt($app.Hwnd, -1)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 700
    Open-Capture $app
    $dark = [IntPtr]::Zero
    $ov = [Pm177Capture]::FindVisibleByClass([uint32]$app.Proc.Id, 'PixelMacroScanBoxAnalyzer')
    if ($ov -ne [IntPtr]::Zero) {
        $or = [Pm177Capture]::RectStruct($ov)
        $dark = [Pm177Capture]::ShowDarkBox($or.Left - 2, $or.Top - 2, ($or.Right - $or.Left) + 4, ($or.Bottom - $or.Top) + 4)
    }
    [Pm177Capture]::Focus($app.Hwnd)
    [Pm177Capture]::SendHotkey($app.Hwnd, 9, 0x70)
    Start-Sleep -Milliseconds 2000
    $st = Query-Capture $app.Hwnd
    Log ("CAPTURE failed state=" + $st + " dark=" + ($dark -ne [IntPtr]::Zero))
    if ($st -ne 3) {
        Save-ScreenShot '15b_capture_failed_diag'
        $exited = $app.Proc.HasExited
        $code = 0
        if ($exited) { $code = $app.Proc.ExitCode }
        $vis = [Pm177Capture]::FindVisibleByClass([uint32]$app.Proc.Id, 'PixelMacroChangedWindow')
        throw ("Empty scan did not show the failure message: state=" + $st + " exited=" + $exited + " code=" + $code + " visible=" + ($vis -ne [IntPtr]::Zero))
    }
    Save-Shot '15_capture_failed' $app.Hwnd
} finally {
    if ($null -ne $app) { Stop-App $app }
    if ($null -ne $dark) { [Pm177Capture]::HideDarkBox($dark) }
}

# 7) The owner's own settings.ini: loads without errors, both colours set, no
# tutorial, panel and capture box on screen.
$app = $null
try {
    $app = Start-App 'owner' $ownerIni $ExeFull 'PixelMacroChangedWindow' 'none'
    Start-Sleep -Milliseconds 2600
    [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm177Capture]::MoveTo($app.Hwnd, 0, 0)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 1600
    [Pm177Capture]::WheelAt($app.Hwnd, 1)
    [Pm177Capture]::WheelAt($app.Hwnd, -1)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 700
    Save-Shot '16_owner_settings_menu' $app.Hwnd
    Open-Capture $app
    $wr = [Pm177Capture]::RectStruct($app.Hwnd)
    if (($wr.Bottom - $wr.Top) -gt 420) { throw ("Owner config did not open the capture panel: " + ($wr.Bottom - $wr.Top)) }
    Save-ScreenShot '16b_owner_settings_capture_screen'
    Log 'OWNER_CONFIG_SHOT_OK'
} finally {
    if ($null -ne $app) { Stop-App $app }
}

# 8) HUD mode (--hud): no white border line around the HUD box.
$app = $null
try {
    $app = Start-App 'hud' $baseIni $ExeFull 'PixelMacroChangedWindow' 'none' '--hud'
    Start-Sleep -Milliseconds 2600
    [Pm177Capture]::MoveResize($app.Hwnd, 0, 0, 420, 170)
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 1200
    if ([Pm177Capture]::Query($app.Hwnd, 0x8006) -ne 1) { throw 'HUD mode did not start with --hud.' }
    Save-Shot '17_hud_mode' $app.Hwnd
} finally {
    if ($null -ne $app) { Stop-App $app }
}

# 9) Tutorial: 5 steps (intro, language, keybinds, auto detect, result). A green
# health bar window is shown on screen so Auto detect finds the wall colour.
$bar = [IntPtr]::Zero
$app = $null
try {
    $sw = [Pm177Capture]::GetSystemMetrics(0); $sh = [Pm177Capture]::GetSystemMetrics(1)
    $bar = [Pm177Capture]::ShowGreenBar([int]($sw * 0.40), [int]($sh * 0.72), 200, 18)
    $app = Start-App 'tutorial' $tutIni $ExeFull 'PixelMacroChangedWindow' 'none'
    Start-Sleep -Milliseconds 2600
    [Pm177Capture]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 700
    $wr = [Pm177Capture]::RectStruct($app.Hwnd)
    $tw = $wr.Right - $wr.Left; $th = $wr.Bottom - $wr.Top
    # The footer buttons live in the client area (16 px padding, 4 equal buttons
    # with 6 px gaps, 32 px tall, 16 px from the bottom). Click at client
    # coordinates so a native title bar cannot move the click. Fall back to the
    # window rect (minus 31 px for a title bar when the rect is taller than the
    # 520x340 card) if the client rect is not available.
    $cw = [Pm177Capture]::ClientW($app.Hwnd)
    $ch = [Pm177Capture]::ClientH($app.Hwnd)
    $useClient = ($cw -gt 100 -and $ch -gt 100)
    if (-not $useClient) {
        $cw = $tw
        $ch = $th
        if ($th -gt 360) { $ch = $th - 31 }
    }
    Log ("TUTORIAL rect=" + $wr.Left + "," + $wr.Top + " " + $tw + "x" + $th + " client=" + $cw + "x" + $ch)
    $innerW = $cw - 32
    $btnW = ($innerW - 18) / 4.0
    $nextX = [int](16 + 3 * ($btnW + 6) + $btnW / 2.0)
    $btnY = $ch - 35
    Save-Shot '19_tutorial_step1_intro' $app.Hwnd
    [Pm177Capture]::Focus($app.Hwnd)
    if ($useClient) { [Pm177Capture]::ClickClient($app.Hwnd, $nextX, $btnY) } else { [Pm177Capture]::ClickAt($app.Hwnd, $nextX, $btnY) }
    Start-Sleep -Milliseconds 600
    Save-Shot '20_tutorial_step2_language' $app.Hwnd
    [Pm177Capture]::Focus($app.Hwnd)
    if ($useClient) { [Pm177Capture]::ClickClient($app.Hwnd, $nextX, $btnY) } else { [Pm177Capture]::ClickAt($app.Hwnd, $nextX, $btnY) }
    Start-Sleep -Milliseconds 600
    Save-Shot '21_tutorial_step3_keybinds' $app.Hwnd
    [Pm177Capture]::Focus($app.Hwnd)
    if ($useClient) { [Pm177Capture]::ClickClient($app.Hwnd, $nextX, $btnY) } else { [Pm177Capture]::ClickAt($app.Hwnd, $nextX, $btnY) }
    Start-Sleep -Milliseconds 4200
    Save-Shot '22_tutorial_step4_detect' $app.Hwnd
    [Pm177Capture]::Focus($app.Hwnd)
    if ($useClient) { [Pm177Capture]::ClickClient($app.Hwnd, $nextX, $btnY) } else { [Pm177Capture]::ClickAt($app.Hwnd, $nextX, $btnY) }
    Start-Sleep -Milliseconds 700
    Save-Shot '23_tutorial_step5_result' $app.Hwnd
} catch {
    Log ("TUTORIAL_FAIL " + $_.Exception.Message)
} finally {
    if ($null -ne $app) { Stop-App $app }
    if ($bar -ne [IntPtr]::Zero) { [Pm177Capture]::HideGreenBar($bar) }
}

# 10) Hidden build menu (neutral Runtime Broker window).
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
        Save-Shot '18_hidden_menu' $app.Hwnd
    } finally {
        Stop-App $app
    }
} else {
    Write-Host 'HIDDEN_EXE_MISSING 18_hidden_menu.png skipped'
}

$files = Get-ChildItem -LiteralPath $OutFull -Filter '*.png'
Log ("SHOTS count=" + $files.Count + " " + (($files | ForEach-Object { $_.Name }) -join ', '))
if ($files.Count -lt 20) { throw 'Not all screenshots were saved.' }
Write-Host 'CAPTURE_ALL_OK'
