param(
    [Parameter(Mandatory = $true)][string]$ExePath,
    [Parameter(Mandatory = $true)][string]$HiddenExe,
    [Parameter(Mandatory = $true)][string]$OutDir
)

# v1.7.9 UI audit: everything from v1.7.6 (every menu section, popup and
# window at 1280x760, 1024x720, 900x680 and maximized, Auto Pick flow, hidden
# build) plus the new Keybinds quick setup / controller names at the three
# sizes, the Keybinds section with Stair / Cone / Floor binds, the new
# Experimental section, the guided wall capture flow (F1 analyzing / detected /
# F2 step 2 / saved / failed) and the 5 tutorial steps. Writes PNG files and
# audit.txt.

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

public static class Pm178Audit
{
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }

    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);

    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lParam);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassName(IntPtr hWnd, StringBuilder sb, int max);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowText(IntPtr hWnd, StringBuilder sb, int max);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll")] public static extern IntPtr GetWindowDC(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr hWnd, IntPtr hdc);
    [DllImport("gdi32.dll")] public static extern bool BitBlt(IntPtr dst, int x, int y, int w, int h, IntPtr src, int sx, int sy, uint rop);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int cmd);
    [DllImport("user32.dll")] public static extern bool IsZoomed(IntPtr hWnd);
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
        public uint style;
        public IntPtr lpfnWndProc;
        public int cbClsExtra;
        public int cbWndExtra;
        public IntPtr hInstance;
        public IntPtr hIcon;
        public IntPtr hCursor;
        public IntPtr hbrBackground;
        public string lpszMenuName;
        public string lpszClassName;
    }

    const uint SRCCOPY = 0x00CC0020;
    const uint CAPTUREBLT = 0x40000000;
    const int DWMWA_EXTENDED_FRAME_BOUNDS = 9;

    public static void DpiAware() { try { SetProcessDPIAware(); } catch (Exception) { } }

    public static string ClassOf(IntPtr h)
    {
        StringBuilder sb = new StringBuilder(256);
        GetClassName(h, sb, sb.Capacity);
        return sb.ToString();
    }

    public static string TitleOf(IntPtr h)
    {
        StringBuilder sb = new StringBuilder(256);
        GetWindowText(h, sb, sb.Capacity);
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

    public static IntPtr FindVisibleByClass(uint pid, string clsName)
    {
        IntPtr found = IntPtr.Zero;
        EnumWindows(delegate(IntPtr h, IntPtr l)
        {
            uint wp;
            GetWindowThreadProcessId(h, out wp);
            if (wp != pid) return true;
            if (string.Equals(ClassOf(h), clsName, StringComparison.Ordinal) && IsWindowVisible(h)) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }

    public static void SendHotkey(IntPtr h, int id, int vk)
    {
        PostMessage(h, 0x0312, new IntPtr(id), new IntPtr((vk & 0xFF) << 16));
    }

    public static void SendKey(IntPtr h, int vk)
    {
        PostMessage(h, 0x0100, new IntPtr(vk), new IntPtr(1));
        Thread.Sleep(40);
        PostMessage(h, 0x0101, new IntPtr(vk), new IntPtr(unchecked((int)0xC0000001)));
    }

    public static long Query(IntPtr h, uint msg) { return SendMessage(h, msg, IntPtr.Zero, IntPtr.Zero).ToInt64(); }

    // Test pad hook (WM_APP+11 = 0x800B): button id, 1 press / 0 release.
    public static void PadButton(IntPtr h, int button, bool down)
    {
        SendMessage(h, 0x800B, new IntPtr(button), new IntPtr(down ? 1 : 0));
        Thread.Sleep(70);
    }

    public static void PadTap(IntPtr h, int button)
    {
        PadButton(h, button, true);
        PadButton(h, button, false);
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
        Thread.Sleep(450);
    }

    public static void Maximize(IntPtr h)
    {
        ShowWindow(h, 3);
        Thread.Sleep(700);
    }

    public static string RectOf(IntPtr h)
    {
        RECT r;
        if (!GetWindowRect(h, out r)) return "unknown";
        return r.Left + "," + r.Top + "," + (r.Right - r.Left) + "x" + (r.Bottom - r.Top) + (IsZoomed(h) ? ",max" : "");
    }

    public static RECT RectStruct(IntPtr h)
    {
        RECT r;
        GetWindowRect(h, out r);
        return r;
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
        for (int i = 0; i < n; i++)
        {
            mouse_event(0x0800, 0, 0, delta, UIntPtr.Zero);
            Thread.Sleep(45);
        }
        Thread.Sleep(420);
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

    public static Bitmap GrabScreen()
    {
        int w = GetSystemMetrics(0);
        int h = GetSystemMetrics(1);
        Bitmap bmp = new Bitmap(w, h, PixelFormat.Format24bppRgb);
        using (Graphics g = Graphics.FromImage(bmp))
        {
            g.CopyFromScreen(0, 0, 0, 0, new Size(w, h), CopyPixelOperation.SourceCopy);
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

    public static string Signature(Bitmap bmp)
    {
        long sum = 0;
        int n = 0;
        for (int y = 0; y < bmp.Height; y += 7)
        {
            for (int x = 0; x < bmp.Width; x += 7)
            {
                Color c = bmp.GetPixel(x, y);
                sum = (sum * 131 + c.R * 3 + c.G * 5 + c.B * 7) & 0x7FFFFFFF;
                n++;
            }
        }
        return sum.ToString("X8") + "_" + n.ToString();
    }

    // Green test bar window (topmost, borderless) used so Auto Pick and Setup
    // find a health bar in a controlled place on the runner desktop.
    static IntPtr g_barHwnd = IntPtr.Zero;
    static WNDCLASS g_barClass;
    static bool g_barRegistered = false;
    static WndProcDelegate g_barProc = BarProc;

    public delegate IntPtr WndProcDelegate(IntPtr h, uint msg, IntPtr w, IntPtr l);

    static IntPtr BarProc(IntPtr h, uint msg, IntPtr w, IntPtr l)
    {
        return DefWindowProcW(h, msg, w, l);
    }

    public static IntPtr ShowGreenBar(int x, int y, int w, int h)
    {
        if (!g_barRegistered)
        {
            g_barClass = new WNDCLASS();
            g_barClass.style = 0;
            g_barClass.lpfnWndProc = Marshal.GetFunctionPointerForDelegate(g_barProc);
            g_barClass.hInstance = Marshal.GetHINSTANCE(typeof(Pm178Audit).Module);
            g_barClass.hbrBackground = CreateSolidBrush(0x003CC828); // RGB(40, 200, 60) in COLORREF BGR
            g_barClass.lpszClassName = "Pm177GreenBar";
            RegisterClassW(ref g_barClass);
            g_barRegistered = true;
        }
        IntPtr hwnd = CreateWindowExW(0x00000008 | 0x00000080 | 0x08000000, "Pm177GreenBar", "bar",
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
            g_darkClass.hInstance = Marshal.GetHINSTANCE(typeof(Pm178Audit).Module);
            g_darkClass.hbrBackground = CreateSolidBrush(0x00101010);
            g_darkClass.lpszClassName = "Pm178DarkBox";
            RegisterClassW(ref g_darkClass);
            g_darkRegistered = true;
        }
        IntPtr hwnd = CreateWindowExW(0x00000008 | 0x00000080 | 0x08000000, "Pm178DarkBox", "dark",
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
[Pm178Audit]::DpiAware()

if (-not (Test-Path -LiteralPath $ExePath)) { throw ("Exe not found: " + $ExePath) }
$ExeFull = (Resolve-Path -LiteralPath $ExePath).Path
$HiddenFull = ''
if (-not [string]::IsNullOrWhiteSpace($HiddenExe) -and (Test-Path -LiteralPath $HiddenExe)) {
    $HiddenFull = (Resolve-Path -LiteralPath $HiddenExe).Path
}
$OutFull = [IO.Path]::GetFullPath($OutDir)
New-Item -ItemType Directory -Force -Path $OutFull | Out-Null
$TestKey = $env:PM_TEST_KEY
if (-not [string]::IsNullOrWhiteSpace($TestKey)) {
    $act = Start-Process -FilePath $ExeFull -ArgumentList @('--activate', $TestKey) -Wait -PassThru
    if ($act.ExitCode -ne 0) { throw 'Test key activation failed.' }
}

$script:lines = New-Object System.Collections.Generic.List[string]
function Log([string]$line) {
    Write-Host ('[' + (Get-Date -Format 'HH:mm:ss') + '] ' + $line)
    $script:lines.Add($line) | Out-Null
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
    if ([regex]::IsMatch($text, $pattern)) {
        return [regex]::Replace($text, $pattern, ($key + '=' + $value))
    }
    return $text + "`r`n" + $key + '=' + $value
}

$allOpenKeys = @('SecColours','SecDetection','SecScanBox','SecAdvanced','SecHotkeys','SecKeybinds','SecExperimental','SecWindow','SecAppearance','SecUpdates','SecContent')
$allOpenIni = $baseIni
foreach ($k in $allOpenKeys) { $allOpenIni = Set-IniKey $allOpenIni $k '1' }

# Controller binds: Shoot=R1/RB(4102), Wall=RT/R2(4104), Place=Triangle/Y(4100),
# Pumpgun=Square/X(4099), Stair=L3(4107), Cone=R3(4108), Floor=Options/Start(4106),
# Auto Pick=L1/LB(4101).
$padIni = $baseIni
$padIni = Set-IniKey $padIni 'ShootKey' '4102'
$padIni = Set-IniKey $padIni 'WallKey' '4104'
$padIni = Set-IniKey $padIni 'PlaceKey' '4100'
$padIni = Set-IniKey $padIni 'PumpKey' '4099'
$padIni = Set-IniKey $padIni 'StairKey' '4107'
$padIni = Set-IniKey $padIni 'ConeKey' '4108'
$padIni = Set-IniKey $padIni 'FloorKey' '4106'
$padIni = Set-IniKey $padIni 'AutoPick' '4101'

function Start-App([string]$tag, [string]$iniText, [string]$exe, [string]$mainClass, [string]$uiTest = 'none', [bool]$testPad = $false, [string]$extraArgs = '') {
    $dir = Join-Path $env:TEMP ('pm178-audit-' + $tag)
    if (Test-Path -LiteralPath $dir) { Remove-Item -Recurse -Force -LiteralPath $dir }
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $dest = Join-Path $dir (Split-Path -Leaf $exe)
    Copy-Item -Force -LiteralPath $exe -Destination $dest
    Set-Content -LiteralPath (Join-Path $dir 'settings.ini') -Value $iniText -Encoding ASCII
    $oldTest = $env:PM_UPDATE_UI_TEST
    if (-not [string]::IsNullOrWhiteSpace($uiTest)) { $env:PM_UPDATE_UI_TEST = $uiTest }
    else { Remove-Item Env:PM_UPDATE_UI_TEST -ErrorAction SilentlyContinue }
    $oldPad = $env:PM_TEST_PAD
    if ($testPad) { $env:PM_TEST_PAD = '1' } else { Remove-Item Env:PM_TEST_PAD -ErrorAction SilentlyContinue }
    if ([string]::IsNullOrWhiteSpace($extraArgs)) {
        $proc = Start-Process -FilePath $dest -WorkingDirectory $dir -PassThru
    } else {
        $proc = Start-Process -FilePath $dest -WorkingDirectory $dir -ArgumentList $extraArgs -PassThru
    }
    $hwnd = [IntPtr]::Zero
    $deadline = (Get-Date).AddSeconds(20)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 200
        if ($proc.HasExited) { break }
        $hwnd = [Pm178Audit]::FindByClass([uint32]$proc.Id, $mainClass)
        if ($hwnd -ne [IntPtr]::Zero) { break }
    }
    if ($hwnd -eq [IntPtr]::Zero) {
        try { if (-not $proc.HasExited) { $proc.Kill() } } catch { }
        throw ("Window not found for " + $tag)
    }
    return @{ Proc = $proc; Hwnd = $hwnd; OldTest = $oldTest; OldPad = $oldPad }
}

function Stop-App($app) {
    try { if (-not $app.Proc.HasExited) { $app.Proc.Kill(); $app.Proc.WaitForExit(4000) | Out-Null } } catch { }
    if ($null -ne $app.OldTest) { $env:PM_UPDATE_UI_TEST = $app.OldTest } else { Remove-Item Env:PM_UPDATE_UI_TEST -ErrorAction SilentlyContinue }
    if ($null -ne $app.OldPad -and $app.OldPad -ne '') { $env:PM_TEST_PAD = $app.OldPad } else { Remove-Item Env:PM_TEST_PAD -ErrorAction SilentlyContinue }
}

function Save-Shot([string]$name, [IntPtr]$hwnd, [string]$tag, [string]$prevSig = '') {
    # Park the pointer in the bottom-right screen corner first so no row is
    # left in a hover state and no tooltip floats over the menu.
    [void][Pm178Audit]::SetCursorPos(1900, 1076)
    Start-Sleep -Milliseconds 150
    [Pm178Audit]::Wake($hwnd)
    Start-Sleep -Milliseconds 220
    [string]$note = ''
    $bmp = [Pm178Audit]::Grab($hwnd, [ref]$note)
    $path = Join-Path $OutFull ($name + '.png')
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $stats = [Pm178Audit]::Stats($bmp)
    $sig = [Pm178Audit]::Signature($bmp)
    $w = $bmp.Width; $h = $bmp.Height
    $bmp.Dispose()
    Log ("SHOT name={0} tag={1} png={2}x{3} mode={4} rect={5} {6}" -f $name, $tag, $w, $h, $note, [Pm178Audit]::RectOf($hwnd), $stats)
    if ($stats -match 'colors=(\d+)' -and [int]$Matches[1] -lt 6) { throw ("Screenshot too flat: " + $name) }
    if ($prevSig -ne '' -and $sig -eq $prevSig) {
        Remove-Item -LiteralPath $path -Force
        Log ("SHOT_DUP skipped={0} same_as_previous=true" -f $name)
    }
    return $sig
}

# ---------------------------------------------------------------- menu audit
$sizeSpecs = @(
    @{ Key = '1280x760'; W = 1280; H = 760; Max = $false },
    @{ Key = '1024x720'; W = 1024; H = 720; Max = $false },
    @{ Key = '900x680';  W = 900;  H = 680; Max = $false },
    @{ Key = 'maximized'; W = 0;   H = 0;   Max = $true }
)

function Audit-Menu([string]$prefix, [string]$exe, [string]$mainClass, [string]$sizeKey, [int]$w, [int]$h, [bool]$maximize, [string]$iniText, [string]$uiTest, [bool]$full) {
    $app = Start-App ($prefix + '-' + $sizeKey + $(if ($full) { '-full' } else { '-collapsed' })) $iniText $exe $mainClass $uiTest
    try {
        Start-Sleep -Milliseconds 2600
        if ($maximize) { [Pm178Audit]::Maximize($app.Hwnd) }
        else { [Pm178Audit]::MoveResize($app.Hwnd, 0, 0, $w, $h) }
        [Pm178Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 1200
        # Nudge the app with a zero-net scroll so it presents a fresh frame at
        # the new size (locked screen redraws on input).
        [Pm178Audit]::WheelAt($app.Hwnd, 1)
        [Pm178Audit]::WheelAt($app.Hwnd, -1)
        [Pm178Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 700
        if (-not $full) {
            [Pm178Audit]::WheelAt($app.Hwnd, -6)
            [Pm178Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 500
            Save-Shot ($prefix + '_' + $sizeKey + '_menu_collapsed') $app.Hwnd $sizeKey | Out-Null
            return
        }
        $page = 0
        $lastSig = ''
        while ($page -lt 45) {
            $sig = Save-Shot ($prefix + '_' + $sizeKey + ('_menu_all_{0:d2}' -f $page)) $app.Hwnd $sizeKey $lastSig
            if ($page -gt 0 -and $sig -eq $lastSig) { break }
            $lastSig = $sig
            [Pm178Audit]::WheelAt($app.Hwnd, -3)
            [Pm178Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 350
            $page++
        }
        # Reset confirmation popup: click the Reset link at the bottom of the window.
        $r = [Pm178Audit]::RectStruct($app.Hwnd)
        $rw = $r.Right - $r.Left; $rh = $r.Bottom - $r.Top
        [Pm178Audit]::ClickAt($app.Hwnd, [int]($rw / 2) - 10, $rh - 22)
        Start-Sleep -Milliseconds 700
        Save-Shot ($prefix + '_' + $sizeKey + '_popup_reset') $app.Hwnd $sizeKey | Out-Null
        # Close the Reset dialog with its Cancel button, scroll back up and
        # open the language list.
        [Pm178Audit]::ClickAt($app.Hwnd, [int]($rw / 2) + 85, [int]($rh / 2) + 39)
        Start-Sleep -Milliseconds 500
        [Pm178Audit]::WheelAt($app.Hwnd, 40)
        [Pm178Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 400
        [Pm178Audit]::ClickAt($app.Hwnd, 170, 245)
        Start-Sleep -Milliseconds 700
        Save-Shot ($prefix + '_' + $sizeKey + '_popup_language') $app.Hwnd $sizeKey | Out-Null
    } finally {
        Stop-App $app
    }
}

foreach ($sp in $sizeSpecs) {
    Audit-Menu 'menu' $ExeFull 'PixelMacroChangedWindow' $sp.Key $sp.W $sp.H $sp.Max $allOpenIni 'none' $true
    Audit-Menu 'menu' $ExeFull 'PixelMacroChangedWindow' $sp.Key $sp.W $sp.H $sp.Max $baseIni 'none' $false
}

# Long updater states at the two narrowest sizes (saved path wraps in the card).
$savedIni = Set-IniKey (Set-IniKey $baseIni 'SecUpdates' '1') 'UpdateChoice' '2'
$savedIni = Set-IniKey $savedIni 'SecContent' '1'
foreach ($sp in @(@{ Key = '900x680'; W = 900; H = 680; Max = $false }, @{ Key = '1024x720'; W = 1024; H = 720; Max = $false })) {
    $app = Start-App ('update-' + $sp.Key) $savedIni $ExeFull 'PixelMacroChangedWindow' 'saved'
    try {
        Start-Sleep -Milliseconds 2600
        [Pm178Audit]::MoveResize($app.Hwnd, 0, 0, $sp.W, $sp.H)
        [Pm178Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 700
        $lastSig = ''
        for ($page = 0; $page -lt 22; $page++) {
            $sig = Save-Shot ('update_saved_' + $sp.Key + '_' + ('{0:d2}' -f $page)) $app.Hwnd $sp.Key $lastSig
            if ($page -gt 0 -and $sig -eq $lastSig) { break }
            $lastSig = $sig
            [Pm178Audit]::WheelAt($app.Hwnd, -3)
            [Pm178Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 350
        }
    } finally {
        Stop-App $app
    }
}

# German and Russian at the smallest size (longest words).
foreach ($lang in @(@{ Id = '1'; Name = 'fr' }, @{ Id = '2'; Name = 'de' }, @{ Id = '3'; Name = 'ru' })) {
    $langIni = Set-IniKey $allOpenIni 'Language' $lang.Id
    $app = Start-App ('lang-' + $lang.Name) $langIni $ExeFull 'PixelMacroChangedWindow' 'none'
    try {
        Start-Sleep -Milliseconds 2600
        [Pm178Audit]::MoveResize($app.Hwnd, 0, 0, 900, 680)
        [Pm178Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 700
        $lastSig = ''
        for ($page = 0; $page -lt 45; $page++) {
            $sig = Save-Shot ('lang_' + $lang.Name + '_900x680_all_' + ('{0:d2}' -f $page)) $app.Hwnd 'lang' $lastSig
            if ($page -gt 0 -and $sig -eq $lastSig) { break }
            $lastSig = $sig
            [Pm178Audit]::WheelAt($app.Hwnd, -3)
            [Pm178Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 350
        }
    } finally {
        Stop-App $app
    }
}

# HUD (F6 compact window) at 1024x720.
$app = Start-App 'hud' $baseIni $ExeFull 'PixelMacroChangedWindow' 'none'
try {
    Start-Sleep -Milliseconds 2600
    [Pm178Audit]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm178Audit]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 500
    [Pm178Audit]::SendHotkey($app.Hwnd, 2, 0x75)
    Start-Sleep -Milliseconds 1200
    Save-Shot 'hud_1024x720' $app.Hwnd 'hud' | Out-Null
} finally {
    Stop-App $app
}

# HUD mode launched directly with --hud at 1024x720.
$app = $null
try {
    $app = Start-App 'hud-launch' $baseIni $ExeFull 'PixelMacroChangedWindow' 'none' $false '--hud'
    Start-Sleep -Milliseconds 2600
    [Pm178Audit]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 900
    Save-Shot 'hud_launch' $app.Hwnd 'hud' | Out-Null
    Log 'HUD_LAUNCH_OK'
} catch {
    Log ('HUD_LAUNCH_WARN ' + $_.Exception.Message)
} finally {
    if ($null -ne $app) { Stop-App $app }
}

# Tutorial (5 steps: intro, language, keybinds, auto detect, result) with a
# green bar on screen so Auto detect finds the wall colours.
$setupIni = Set-IniKey (Set-IniKey $baseIni 'TutorialDone' '0') 'Configured' '0'
$setupIni = Set-IniKey $setupIni 'SecColours' '1'
$setupIni = [regex]::Replace($setupIni, '(?m)^Color1=[^\r\n]*', 'Color1=')
$setupIni = [regex]::Replace($setupIni, '(?m)^Color2=[^\r\n]*', 'Color2=')
$bar = [IntPtr]::Zero
$app = $null
try {
    $sw = [Pm178Audit]::GetSystemMetrics(0); $sh = [Pm178Audit]::GetSystemMetrics(1)
    $bar = [Pm178Audit]::ShowGreenBar([int]($sw * 0.40), [int]($sh * 0.72), 200, 18)
    $app = Start-App 'tutorial' $setupIni $ExeFull 'PixelMacroChangedWindow' 'none'
    Start-Sleep -Milliseconds 2600
    [Pm178Audit]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 500
    $wr = [Pm178Audit]::RectStruct($app.Hwnd)
    $tw = $wr.Right - $wr.Left; $th = $wr.Bottom - $wr.Top
    Log ("TUTORIAL rect=" + $tw + "x" + $th)
    $innerW = $tw - 32
    $btnW = ($innerW - 18) / 4.0
    $nextX = [int](16 + 3 * ($btnW + 6) + $btnW / 2.0)
    $btnY = $th - 35
    # If the window has a native title bar the rect is taller than the 340 px
    # client area; move the click up into the client area.
    if ($th -gt 360) { $btnY = $th - 35 - 31 }
    Save-Shot 'tutorial_1024x720_step1_intro' $app.Hwnd 'tutorial' | Out-Null
    [Pm178Audit]::Focus($app.Hwnd)
    [Pm178Audit]::ClickAt($app.Hwnd, $nextX, $btnY)
    Start-Sleep -Milliseconds 500
    Save-Shot 'tutorial_1024x720_step2_language' $app.Hwnd 'tutorial' | Out-Null
    [Pm178Audit]::Focus($app.Hwnd)
    [Pm178Audit]::ClickAt($app.Hwnd, $nextX, $btnY)
    Start-Sleep -Milliseconds 500
    Save-Shot 'tutorial_1024x720_step3_keybinds' $app.Hwnd 'tutorial' | Out-Null
    [Pm178Audit]::Focus($app.Hwnd)
    [Pm178Audit]::ClickAt($app.Hwnd, $nextX, $btnY)
    Start-Sleep -Milliseconds 4200
    Save-Shot 'tutorial_1024x720_step4_detect' $app.Hwnd 'tutorial' | Out-Null
    [Pm178Audit]::Focus($app.Hwnd)
    [Pm178Audit]::ClickAt($app.Hwnd, $nextX, $btnY)
    Start-Sleep -Milliseconds 600
    Save-Shot 'tutorial_1024x720_step5_result' $app.Hwnd 'tutorial' | Out-Null
    Log 'TUTORIAL_OK'
} catch {
    Log ("TUTORIAL_FAIL " + $_.Exception.Message)
} finally {
    if ($null -ne $app) { Stop-App $app }
    [Pm178Audit]::HideGreenBar($bar)
}

# Guided wall capture flow at 1280x760, 1024x720 and 900x680: prompt, top-right
# capture box, F1 -> Analyzing -> Wall detected, F2 -> step 2, F1 -> Saved.
$captureSizes = @(
    @{ Key = '1280x760'; W = 1280; H = 760 },
    @{ Key = '1024x720'; W = 1024; H = 720 },
    @{ Key = '900x680';  W = 900;  H = 680 }
)
function Log-CrashEvents {
    # Application Error events (id 1000) from the last minutes show whether an
    # app process died and which module faulted.
    try {
        $ev = Get-WinEvent -FilterHashtable @{LogName='Application'; Id=1000; StartTime=(Get-Date).AddMinutes(-4)} -MaxEvents 3 -ErrorAction SilentlyContinue
        foreach ($e in $ev) { Log ("CRASH_EVENT " + (($e.Message -replace "\r?\n", " | "))) }
    } catch { }
}

foreach ($sp in $captureSizes) {
    $flowOk = $false
    $attempt = 0
    while (-not $flowOk -and $attempt -lt 3) {
        $attempt++
        $app = $null
        $bar = [IntPtr]::Zero
        try {
            $app = Start-App ('capture-' + $sp.Key) $baseIni $ExeFull 'PixelMacroChangedWindow' 'none'
            Start-Sleep -Milliseconds 2600
            [Pm178Audit]::MoveResize($app.Hwnd, 0, 0, $sp.W, $sp.H)
            [Pm178Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 800
            [Pm178Audit]::WheelAt($app.Hwnd, 1)
            [Pm178Audit]::WheelAt($app.Hwnd, -1)
            [Pm178Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 500
            [Pm178Audit]::SendHotkey($app.Hwnd, 9, 0x70) # Auto Pick key = F1 opens the panel
            Start-Sleep -Milliseconds 1400
            $st = [Pm178Audit]::Query($app.Hwnd, 0x800A)
            $pr = [Pm178Audit]::RectStruct($app.Hwnd)
            Log ("CAPTURE open size=" + $sp.Key + " state=" + $st + " rect=" + $pr.Left + "," + $pr.Top + " " + ($pr.Right - $pr.Left) + "x" + ($pr.Bottom - $pr.Top))
            if ($st -ne 1) { throw ("Capture panel did not open at prompt 1: size=" + $sp.Key + " state=" + $st) }
            if (($pr.Bottom - $pr.Top) -ne 300) { throw ("Capture panel height is wrong: size=" + $sp.Key + " h=" + ($pr.Bottom - $pr.Top)) }
            if ($pr.Top -gt [int]($sp.H * 0.30)) { throw ("Capture panel is not at the top: size=" + $sp.Key + " top=" + $pr.Top) }
            Save-Shot ('capture_' + $sp.Key + '_prompt') $app.Hwnd $sp.Key | Out-Null
            $ov = [Pm178Audit]::FindVisibleByClass([uint32]$app.Proc.Id, 'PixelMacroScanBoxAnalyzer')
            if ($ov -eq [IntPtr]::Zero) { throw ("Capture box overlay not visible: size=" + $sp.Key) }
            $or = [Pm178Audit]::RectStruct($ov)
            $bx = $or.Left + [int](($or.Right - $or.Left) * 0.25)
            $by = $or.Top + [int](($or.Bottom - $or.Top) * 0.42)
            $bar = [Pm178Audit]::ShowGreenBar($bx, $by, 180, 18)
            [Pm178Audit]::Focus($app.Hwnd)
            [Pm178Audit]::SendHotkey($app.Hwnd, 9, 0x70)
            Start-Sleep -Milliseconds 250
            $st = [Pm178Audit]::Query($app.Hwnd, 0x800A)
            if ($st -ne 2) {
                $exited = $app.Proc.HasExited
                $code = 0
                if ($exited) { $code = $app.Proc.ExitCode }
                Log ("CAPTURE_ANALYZE_RETRY size=" + $sp.Key + " attempt=" + $attempt + " state=" + $st + " exited=" + $exited + " code=" + $code)
                if ($exited) { Log-CrashEvents }
                throw 'capture-retry'
            }
            Save-Shot ('capture_' + $sp.Key + '_analyzing') $app.Hwnd $sp.Key | Out-Null
            Start-Sleep -Milliseconds 1300
            $st = [Pm178Audit]::Query($app.Hwnd, 0x800A)
            Log ("CAPTURE detected size=" + $sp.Key + " state=" + $st)
            if ($st -ne 4) { throw ("Capture did not detect the wall: size=" + $sp.Key + " state=" + $st) }
            [Pm178Audit]::HideGreenBar($bar); $bar = [IntPtr]::Zero
            Save-Shot ('capture_' + $sp.Key + '_detected') $app.Hwnd $sp.Key | Out-Null
            [Pm178Audit]::Focus($app.Hwnd)
            [Pm178Audit]::KeyTap(0x71) # F2 continues
            Start-Sleep -Milliseconds 500
            $st = [Pm178Audit]::Query($app.Hwnd, 0x800A)
            if ($st -ne 15) { throw ("F2 did not move to step 2: size=" + $sp.Key + " state=" + $st) }
            Save-Shot ('capture_' + $sp.Key + '_step2') $app.Hwnd $sp.Key | Out-Null
            $bar = [Pm178Audit]::ShowGreenBar($bx, $by, 180, 18)
            [Pm178Audit]::Focus($app.Hwnd)
            [Pm178Audit]::SendHotkey($app.Hwnd, 9, 0x70)
            Start-Sleep -Milliseconds 1400
            $st = [Pm178Audit]::Query($app.Hwnd, 0x800A)
            Log ("CAPTURE saved size=" + $sp.Key + " state=" + $st)
            if ($st -ne 18) { throw ("Capture step 2 was not saved: size=" + $sp.Key + " state=" + $st) }
            Save-Shot ('capture_' + $sp.Key + '_saved') $app.Hwnd $sp.Key | Out-Null
            $flowOk = $true
            Log ("CAPTURE_FLOW_OK size=" + $sp.Key)
        } catch {
            if ($_.Exception.Message -eq 'capture-retry' -and $attempt -lt 3) {
                Log ("CAPTURE_RETRY size=" + $sp.Key + " next_attempt=" + ($attempt + 1))
            } else {
                throw
            }
        } finally {
            if ($null -ne $app) { Stop-App $app }
            [Pm178Audit]::HideGreenBar($bar)
        }
    }
    if (-not $flowOk) { throw ("Capture flow did not pass: size=" + $sp.Key) }
}

# Failed scan (no health bar): F1 -> Analyzing -> failure message, F1 retries.
# There is no Redo button and no Take Pic key any more.
$failOk = $false
$attempt = 0
while (-not $failOk -and $attempt -lt 3) {
    $attempt++
    $app = $null
    $dark = [IntPtr]::Zero
    try {
        $app = Start-App 'capture-fail' $baseIni $ExeFull 'PixelMacroChangedWindow' 'none'
        Start-Sleep -Milliseconds 2600
        [Pm178Audit]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
        [Pm178Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 700
        [Pm178Audit]::SendHotkey($app.Hwnd, 9, 0x70)
        Start-Sleep -Milliseconds 1400
        if ([Pm178Audit]::Query($app.Hwnd, 0x800A) -ne 1) { throw 'Capture panel did not open for the failure check.' }
        $ov = [Pm178Audit]::FindVisibleByClass([uint32]$app.Proc.Id, 'PixelMacroScanBoxAnalyzer')
        if ($ov -ne [IntPtr]::Zero) {
            $or = [Pm178Audit]::RectStruct($ov)
            $dark = [Pm178Audit]::ShowDarkBox($or.Left - 2, $or.Top - 2, ($or.Right - $or.Left) + 4, ($or.Bottom - $or.Top) + 4)
        }
        [Pm178Audit]::Focus($app.Hwnd)
        [Pm178Audit]::SendHotkey($app.Hwnd, 9, 0x70)
        Start-Sleep -Milliseconds 2000
        $st = [Pm178Audit]::Query($app.Hwnd, 0x800A)
        Log ("CAPTURE failed attempt=" + $attempt + " state=" + $st + " dark=" + ($dark -ne [IntPtr]::Zero) + " exited=" + $app.Proc.HasExited)
        if ($st -ne 3) {
            if ($app.Proc.HasExited) { Log-CrashEvents }
            throw 'capture-retry'
        }
        Save-Shot 'capture_failed_1024x720' $app.Hwnd '1024x720' | Out-Null
        # F1 again retries the same step.
        [Pm178Audit]::Focus($app.Hwnd)
        [Pm178Audit]::SendHotkey($app.Hwnd, 9, 0x70)
        Start-Sleep -Milliseconds 250
        $st = [Pm178Audit]::Query($app.Hwnd, 0x800A)
        if ($st -ne 2) { throw ("F1 did not retry after the failure message: state=" + $st) }
        Start-Sleep -Milliseconds 1300
        $st = [Pm178Audit]::Query($app.Hwnd, 0x800A)
        if ($st -ne 3) { throw ("Retry did not return to the failure message: state=" + $st) }
        $failOk = $true
        Log 'CAPTURE_FAIL_OK'
    } catch {
        if ($_.Exception.Message -eq 'capture-retry' -and $attempt -lt 3) {
            Log ("CAPTURE_FAIL_RETRY next_attempt=" + ($attempt + 1))
        } else {
            throw
        }
    } finally {
        if ($null -ne $app) { Stop-App $app }
        if ($null -ne $dark) { [Pm178Audit]::HideDarkBox($dark) }
    }
}
if (-not $failOk) { throw 'Capture failed-scan check did not pass.' }

# ---------------------------------------------- v1.7.9 Keybinds + Experimental
# 1) Keybinds section (Quick setup buttons, controller names, Shoot / Wall /
#    Place / Pumpgun / Stair / Cone / Floor rows, warning line) at 1280x760,
#    1024x720 and 900x680.
$keysIni = Set-IniKey $padIni 'SecKeybinds' '1'
foreach ($sp in @(
    @{ Key = '1280x760'; W = 1280; H = 760 },
    @{ Key = '1024x720'; W = 1024; H = 720 },
    @{ Key = '900x680';  W = 900;  H = 680 })) {
    $app = Start-App ('keys-' + $sp.Key) $keysIni $ExeFull 'PixelMacroChangedWindow' 'none'
    try {
        Start-Sleep -Milliseconds 2600
        [Pm178Audit]::MoveResize($app.Hwnd, 0, 0, $sp.W, $sp.H)
        [Pm178Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 1200
        [Pm178Audit]::WheelAt($app.Hwnd, 1)
        [Pm178Audit]::WheelAt($app.Hwnd, -1)
        [Pm178Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 700
        $lastSig = ''
        for ($page = 0; $page -lt 12; $page++) {
            $sig = Save-Shot ('keys_' + $sp.Key + '_p' + ('{0:d2}' -f $page)) $app.Hwnd $sp.Key $lastSig
            if ($page -gt 0 -and $sig -eq $lastSig) { break }
            $lastSig = $sig
            [Pm178Audit]::WheelAt($app.Hwnd, -3)
            [Pm178Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 350
        }
        Log ("KEYBINDS_SIZE size=" + $sp.Key + " shots=" + ($page + 1))
    } finally {
        Stop-App $app
    }
}

# 2) Experimental section (Memorized builds toggle + Stair / Cone / Floor) at
#    the three sizes.
$expIni = Set-IniKey (Set-IniKey $padIni 'SecExperimental' '1') 'ExperimentalBuild' '1'
foreach ($sp in @(
    @{ Key = '1280x760'; W = 1280; H = 760 },
    @{ Key = '1024x720'; W = 1024; H = 720 },
    @{ Key = '900x680';  W = 900;  H = 680 })) {
    $app = Start-App ('exp-' + $sp.Key) $expIni $ExeFull 'PixelMacroChangedWindow' 'none'
    try {
        Start-Sleep -Milliseconds 2600
        [Pm178Audit]::MoveResize($app.Hwnd, 0, 0, $sp.W, $sp.H)
        [Pm178Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 1000
        [Pm178Audit]::WheelAt($app.Hwnd, 1)
        [Pm178Audit]::WheelAt($app.Hwnd, -1)
        [Pm178Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 600
        $lastSig = ''
        for ($page = 0; $page -lt 8; $page++) {
            $sig = Save-Shot ('exp_' + $sp.Key + '_p' + ('{0:d2}' -f $page)) $app.Hwnd $sp.Key $lastSig
            if ($page -gt 0 -and $sig -eq $lastSig) { break }
            $lastSig = $sig
            [Pm178Audit]::WheelAt($app.Hwnd, -3)
            [Pm178Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 350
        }
        Log ("EXPERIMENTAL_SIZE size=" + $sp.Key + " shots=" + ($page + 1))
    } finally {
        Stop-App $app
    }
}

# 3) Bind recording probe (no clicks: saved pages show the Keybinds rows so the
#    owner can see the Record buttons and add exact click coordinates later).
#    A click is NOT guessed here because a wrong click could change a bind.
$app = Start-App 'recprobe' $keysIni $ExeFull 'PixelMacroChangedWindow' 'none' $true
try {
    Start-Sleep -Milliseconds 2600
    [Pm178Audit]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm178Audit]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 1000
    [Pm178Audit]::WheelAt($app.Hwnd, 1)
    [Pm178Audit]::WheelAt($app.Hwnd, -1)
    [Pm178Audit]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 600
    for ($page = 0; $page -lt 3; $page++) {
        Save-Shot ('keys_rec_probe_' + ('{0:d2}' -f $page)) $app.Hwnd '1024x720' | Out-Null
        [Pm178Audit]::WheelAt($app.Hwnd, -3)
        [Pm178Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 350
    }
    Log 'RECORD_PROBE_SHOTS keys_rec_probe_00..02 saved (no click guessed)'
} finally {
    Stop-App $app
}

# Controller (test pad) capture flow at 1024x720: L1/LB (Auto Pick) opens the
# guided panel, L1/LB scans the green bar: prompt -> Analyzing -> Wall detected.
$app = $null
$bar = [IntPtr]::Zero
try {
    $app = Start-App 'pad-flow' $padIni $ExeFull 'PixelMacroChangedWindow' 'none' $true
    Start-Sleep -Milliseconds 2600
    [Pm178Audit]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm178Audit]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 800
    [Pm178Audit]::PadTap($app.Hwnd, 5) # L1 / LB = Auto Pick (4101)
    Start-Sleep -Milliseconds 1400
    $st = [Pm178Audit]::Query($app.Hwnd, 0x800A)
    Log ("PAD_FLOW open state=" + $st)
    if ($st -ne 1) { throw ("Pad L1 did not open the capture panel: state=" + $st) }
    Save-Shot 'pad_1024x720_prompt' $app.Hwnd '1024x720' | Out-Null
    $ov = [Pm178Audit]::FindVisibleByClass([uint32]$app.Proc.Id, 'PixelMacroScanBoxAnalyzer')
    if ($ov -eq [IntPtr]::Zero) { throw 'Pad flow capture box overlay not visible.' }
    $or = [Pm178Audit]::RectStruct($ov)
    $bx = $or.Left + [int](($or.Right - $or.Left) * 0.25)
    $by = $or.Top + [int](($or.Bottom - $or.Top) * 0.42)
    $bar = [Pm178Audit]::ShowGreenBar($bx, $by, 180, 18)
    [Pm178Audit]::Focus($app.Hwnd)
    [Pm178Audit]::PadTap($app.Hwnd, 5)
    Start-Sleep -Milliseconds 250
    $st = [Pm178Audit]::Query($app.Hwnd, 0x800A)
    if ($st -ne 2) { throw ("Pad L1 did not enter Analyzing: state=" + $st) }
    Start-Sleep -Milliseconds 1300
    $st = [Pm178Audit]::Query($app.Hwnd, 0x800A)
    Log ("PAD_FLOW detected state=" + $st)
    if ($st -ne 4) { throw ("Pad scan did not detect the wall: state=" + $st) }
    [Pm178Audit]::HideGreenBar($bar); $bar = [IntPtr]::Zero
    Save-Shot 'pad_1024x720_detected' $app.Hwnd '1024x720' | Out-Null
    Log 'PAD_FLOW_OK size=1024x720'
} catch {
    Log ('PAD_FLOW_WARN ' + $_.Exception.Message)
} finally {
    if ($null -ne $app) { Stop-App $app }
    [Pm178Audit]::HideGreenBar($bar)
}

# Hidden build menu at 900x680 and maximized, plus collapsed at 1024x720.
$hiddenShots = 0
if (-not [string]::IsNullOrWhiteSpace($HiddenFull)) {
    $local = $env:LOCALAPPDATA
    $srcLic = Join-Path $local 'PixelMacro\license.dat'
    $dstDir = Join-Path $local 'RuntimeBroker'
    New-Item -ItemType Directory -Force -Path $dstDir | Out-Null
    if (Test-Path -LiteralPath $srcLic) { Copy-Item -Force -LiteralPath $srcLic -Destination (Join-Path $dstDir 'license.dat') }
    foreach ($cfg in @(@{ Key = '900x680'; W = 900; H = 680; Max = $false }, @{ Key = 'maximized'; W = 0; H = 0; Max = $true })) {
        $app = Start-App ('hidden-' + $cfg.Key) $allOpenIni $HiddenFull 'RuntimeBrokerWindow' 'none'
        try {
            Start-Sleep -Milliseconds 2600
            [Pm178Audit]::SendHotkey($app.Hwnd, 2, 0x75) # F6 opens the hidden menu
            Start-Sleep -Milliseconds 1300
            if ($cfg.Max) { [Pm178Audit]::Maximize($app.Hwnd) }
            else { [Pm178Audit]::MoveResize($app.Hwnd, 0, 0, $cfg.W, $cfg.H) }
            [Pm178Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 600
            $lastSig = ''
            for ($page = 0; $page -lt 45; $page++) {
                $sig = Save-Shot ('hidden_' + $cfg.Key + '_all_' + ('{0:d2}' -f $page)) $app.Hwnd $cfg.Key $lastSig
                $hiddenShots++
                if ($page -gt 0 -and $sig -eq $lastSig) { break }
                $lastSig = $sig
                [Pm178Audit]::WheelAt($app.Hwnd, -3)
                [Pm178Audit]::Focus($app.Hwnd)
                Start-Sleep -Milliseconds 350
            }
        } finally {
            Stop-App $app
        }
    }
} else {
    Log 'HIDDEN_EXE_MISSING hidden menu skipped'
}
if (-not [string]::IsNullOrWhiteSpace($HiddenFull)) {
    if ($hiddenShots -lt 2) { throw ("Hidden build audit did not capture menu pages: " + $hiddenShots) }
    Log ("HIDDEN_SECTIONS_OK hidden_shots=" + $hiddenShots)
}

$files = Get-ChildItem -LiteralPath $OutFull -Filter '*.png'
Log ("AUDIT_SHOTS count=" + $files.Count)
Set-Content -LiteralPath (Join-Path $OutFull 'audit.txt') -Value ($script:lines -join "`r`n") -Encoding UTF8
Write-Host 'AUDIT_ALL_OK'
