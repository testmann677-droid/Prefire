param(
    [Parameter(Mandatory = $true)][string]$ExePath,
    [Parameter(Mandatory = $true)][string]$HiddenExe,
    [Parameter(Mandatory = $true)][string]$OutDir
)

# v1.7.7 UI audit: everything from v1.7.6 (every menu section, popup and
# window at 1280x760, 1024x720, 900x680 and maximized, Auto Pick flow, hidden
# build) plus the new Keybinds quick setup / controller names at the three
# sizes and the Auto Pick card with Take Pic / Redo / Next binds driven by a
# simulated controller (PM_TEST_PAD=1). Writes PNG files and audit.txt.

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

public static class Pm177Audit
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
            g_barClass.hInstance = Marshal.GetHINSTANCE(typeof(Pm177Audit).Module);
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
}
'@
Add-Type -TypeDefinition $code -ReferencedAssemblies 'System.Drawing.dll'
[Pm177Audit]::DpiAware()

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
    if ([regex]::IsMatch($text, $pattern)) {
        return [regex]::Replace($text, $pattern, ($key + '=' + $value))
    }
    return $text + "`r`n" + $key + '=' + $value
}

$allOpenKeys = @('SecColours','SecDetection','SecScanBox','SecAdvanced','SecHotkeys','SecKeybinds','SecWindow','SecAppearance','SecUpdates','SecContent')
$allOpenIni = $baseIni
foreach ($k in $allOpenKeys) { $allOpenIni = Set-IniKey $allOpenIni $k '1' }

# Controller binds: Shoot=R1/RB(0x1006=4102), Wall=RT/R2(4104), Place=Triangle/Y(4100),
# Pumpgun=Square/X(4099), Auto Pick=L1/LB(4101), Take Pic=Cross/A(4097),
# Redo=Square/X(4099), Next=Triangle/Y(4100).
$padIni = $baseIni
$padIni = Set-IniKey $padIni 'ShootKey' '4102'
$padIni = Set-IniKey $padIni 'WallKey' '4104'
$padIni = Set-IniKey $padIni 'PlaceKey' '4100'
$padIni = Set-IniKey $padIni 'PumpKey' '4099'
$padIni = Set-IniKey $padIni 'AutoPick' '4101'
$padIni = Set-IniKey $padIni 'TakePicKey' '4097'
$padIni = Set-IniKey $padIni 'RedoKey' '4099'
$padIni = Set-IniKey $padIni 'NextKey' '4100'

function Start-App([string]$tag, [string]$iniText, [string]$exe, [string]$mainClass, [string]$uiTest = 'none', [bool]$testPad = $false) {
    $dir = Join-Path $env:TEMP ('pm177-audit-' + $tag)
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
    $proc = Start-Process -FilePath $dest -WorkingDirectory $dir -PassThru
    $hwnd = [IntPtr]::Zero
    $deadline = (Get-Date).AddSeconds(20)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 200
        if ($proc.HasExited) { break }
        $hwnd = [Pm177Audit]::FindByClass([uint32]$proc.Id, $mainClass)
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

function Save-Shot([string]$name, [IntPtr]$hwnd, [string]$tag) {
    [string]$note = ''
    $bmp = [Pm177Audit]::Grab($hwnd, [ref]$note)
    $path = Join-Path $OutFull ($name + '.png')
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $stats = [Pm177Audit]::Stats($bmp)
    $sig = [Pm177Audit]::Signature($bmp)
    $w = $bmp.Width; $h = $bmp.Height
    $bmp.Dispose()
    Log ("SHOT name={0} tag={1} png={2}x{3} mode={4} rect={5} {6}" -f $name, $tag, $w, $h, $note, [Pm177Audit]::RectOf($hwnd), $stats)
    if ($stats -match 'colors=(\d+)' -and [int]$Matches[1] -lt 6) { throw ("Screenshot too flat: " + $name) }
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
        if ($maximize) { [Pm177Audit]::Maximize($app.Hwnd) }
        else { [Pm177Audit]::MoveResize($app.Hwnd, 0, 0, $w, $h) }
        [Pm177Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 1200
        # Nudge the app with a zero-net scroll so it presents a fresh frame at
        # the new size (locked screen redraws on input).
        [Pm177Audit]::WheelAt($app.Hwnd, 1)
        [Pm177Audit]::WheelAt($app.Hwnd, -1)
        [Pm177Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 700
        if (-not $full) {
            Save-Shot ($prefix + '_' + $sizeKey + '_menu_collapsed') $app.Hwnd $sizeKey | Out-Null
            return
        }
        $page = 0
        $lastSig = ''
        while ($page -lt 45) {
            $sig = Save-Shot ($prefix + '_' + $sizeKey + ('_menu_all_{0:d2}' -f $page)) $app.Hwnd $sizeKey
            if ($page -gt 0 -and $sig -eq $lastSig) { break }
            $lastSig = $sig
            [Pm177Audit]::WheelAt($app.Hwnd, -3)
            [Pm177Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 350
            $page++
        }
        # Reset confirmation popup: click the Reset link at the bottom of the window.
        $r = [Pm177Audit]::RectStruct($app.Hwnd)
        $rw = $r.Right - $r.Left; $rh = $r.Bottom - $r.Top
        [Pm177Audit]::ClickAt($app.Hwnd, [int]($rw / 2) - 10, $rh - 22)
        Start-Sleep -Milliseconds 700
        Save-Shot ($prefix + '_' + $sizeKey + '_popup_reset') $app.Hwnd $sizeKey | Out-Null
        # Close the Reset dialog with its Cancel button, scroll back up and
        # open the language list.
        [Pm177Audit]::ClickAt($app.Hwnd, [int]($rw / 2) + 85, [int]($rh / 2) + 35)
        Start-Sleep -Milliseconds 500
        [Pm177Audit]::WheelAt($app.Hwnd, 40)
        [Pm177Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 400
        [Pm177Audit]::ClickAt($app.Hwnd, 170, 279)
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
        [Pm177Audit]::MoveResize($app.Hwnd, 0, 0, $sp.W, $sp.H)
        [Pm177Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 700
        $lastSig = ''
        for ($page = 0; $page -lt 22; $page++) {
            $sig = Save-Shot ('update_saved_' + $sp.Key + '_' + ('{0:d2}' -f $page)) $app.Hwnd $sp.Key
            if ($page -gt 0 -and $sig -eq $lastSig) { break }
            $lastSig = $sig
            [Pm177Audit]::WheelAt($app.Hwnd, -3)
            [Pm177Audit]::Focus($app.Hwnd)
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
        [Pm177Audit]::MoveResize($app.Hwnd, 0, 0, 900, 680)
        [Pm177Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 700
        $lastSig = ''
        for ($page = 0; $page -lt 45; $page++) {
            $sig = Save-Shot ('lang_' + $lang.Name + '_900x680_all_' + ('{0:d2}' -f $page)) $app.Hwnd 'lang'
            if ($page -gt 0 -and $sig -eq $lastSig) { break }
            $lastSig = $sig
            [Pm177Audit]::WheelAt($app.Hwnd, -3)
            [Pm177Audit]::Focus($app.Hwnd)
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
    [Pm177Audit]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm177Audit]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 500
    [Pm177Audit]::SendHotkey($app.Hwnd, 2, 0x75)
    Start-Sleep -Milliseconds 1200
    Save-Shot 'hud_1024x720' $app.Hwnd 'hud' | Out-Null
} finally {
    Stop-App $app
}

# Setup wizard card (fresh install with a green bar on screen so it finds one).
$setupIni = Set-IniKey (Set-IniKey $baseIni 'TutorialDone' '0') 'Configured' '0'
$setupIni = [regex]::Replace($setupIni, '(?m)^Color1=[^\r\n]*', 'Color1=')
$setupIni = [regex]::Replace($setupIni, '(?m)^Color2=[^\r\n]*', 'Color2=')
$bar = [IntPtr]::Zero
$app = $null
try {
    $sw = [Pm177Audit]::GetSystemMetrics(0); $sh = [Pm177Audit]::GetSystemMetrics(1)
    $bar = [Pm177Audit]::ShowGreenBar([int]($sw * 0.40), [int]($sh * 0.75), 200, 18)
    $app = Start-App 'setup' $setupIni $ExeFull 'PixelMacroChangedWindow' 'none'
    Start-Sleep -Milliseconds 500
    Save-Shot 'setup_analyzing' $app.Hwnd 'setup' | Out-Null
    Start-Sleep -Milliseconds 2600
    Save-Shot 'setup_applied' $app.Hwnd 'setup' | Out-Null
} finally {
    if ($null -ne $app) { Stop-App $app }
    [Pm177Audit]::HideGreenBar($bar)
}

# Auto Pick flow: prompt, top-right scan box, scan with green bar, redo on the
# same step, explicit Next, redo on step 2, Next finishes.
$app = $null
$bar = [IntPtr]::Zero
try {
    $app = Start-App 'autopick' $baseIni $ExeFull 'PixelMacroChangedWindow' 'none'
    Start-Sleep -Milliseconds 2600
    [Pm177Audit]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm177Audit]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 500
    [Pm177Audit]::SendHotkey($app.Hwnd, 9, 0x70) # Auto Pick key = F1
    Start-Sleep -Milliseconds 1400
    $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
    Log ("AUTOPICK open state=" + $st)
    if ($st -ne 1) { throw ("Auto Pick did not open at step 1 prompt: state=" + $st) }
    Save-Shot 'autopick_prompt' $app.Hwnd 'autopick' | Out-Null
    $shot = [Pm177Audit]::GrabScreen()
    $sp = Join-Path $OutFull 'autopick_scanbox_top_right.png'
    $shot.Save($sp, [System.Drawing.Imaging.ImageFormat]::Png)
    $shot.Dispose()
    $ov = [Pm177Audit]::FindVisibleByClass([uint32]$app.Proc.Id, 'PixelMacroScanBoxAnalyzer')
    if ($ov -eq [IntPtr]::Zero) { throw 'Auto Pick scan box overlay window not visible.' }
    $or = [Pm177Audit]::RectStruct($ov)
    Log ("AUTOPICK box_overlay rect=" + $or.Left + "," + $or.Top + "," + ($or.Right - $or.Left) + "x" + ($or.Bottom - $or.Top) + " screen=" + [Pm177Audit]::GetSystemMetrics(0) + "x" + [Pm177Audit]::GetSystemMetrics(1))
    # Overlay window = box + 19 px handle margin on each side.
    $bx = $or.Left + 19; $by = $or.Top + 19; $bw = ($or.Right - $or.Left) - 38; $bh = ($or.Bottom - $or.Top) - 38
    $sw = [Pm177Audit]::GetSystemMetrics(0); $sh = [Pm177Audit]::GetSystemMetrics(1)
    if ($bw -lt 48 -or $or.Left -lt [int]($sw * 0.45) -or $or.Top -gt [int]($sh * 0.25)) {
        throw ("Auto Pick scan box is not at the top right: box=" + $bx + "," + $by + " " + $bw + "x" + $bh)
    }
    Log ("AUTOPICK box=" + $bx + "," + $by + " " + $bw + "x" + $bh + " right_gap=" + ($sw - ($bx + $bw)) + " top_gap=" + $by)
    $bar = [Pm177Audit]::ShowGreenBar($bx + 30, $by + [int]($bh / 2) - 9, 180, 18)
    [Pm177Audit]::Focus($app.Hwnd)
    [Pm177Audit]::SendHotkey($app.Hwnd, 9, 0x70)
    Start-Sleep -Milliseconds 1700
    $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
    Log ("AUTOPICK after_scan state=" + $st)
    if ($st -ne 4) { throw ("Auto Pick did not stay on step 1 after capture: state=" + $st) }
    Save-Shot 'autopick_captured_step1' $app.Hwnd 'autopick' | Out-Null
    # Redo on the same step: snapshots/behaviour test; the state must stay step 1.
    [Pm177Audit]::Focus($app.Hwnd)
    [Pm177Audit]::SendHotkey($app.Hwnd, 9, 0x70)
    Start-Sleep -Milliseconds 1700
    $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
    Log ("AUTOPICK after_redo state=" + $st)
    if ($st -ne 4) { throw ("Auto Pick redo moved off step 1: state=" + $st) }
    Save-Shot 'autopick_redo_step1' $app.Hwnd 'autopick' | Out-Null
    # Explicit Next button in the Auto Pick window.
    $wr = [Pm177Audit]::RectStruct($app.Hwnd)
    [Pm177Audit]::ClickAt($app.Hwnd, 284, 214)
    Start-Sleep -Milliseconds 700
    $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
    Log ("AUTOPICK after_next state=" + $st)
    if ($st -ne 11) { throw ("Auto Pick Next did not open step 2: state=" + $st) }
    Save-Shot 'autopick_step2_prompt' $app.Hwnd 'autopick' | Out-Null
    [Pm177Audit]::Focus($app.Hwnd)
    [Pm177Audit]::SendHotkey($app.Hwnd, 9, 0x70)
    Start-Sleep -Milliseconds 1700
    $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
    Log ("AUTOPICK step2_captured state=" + $st)
    if ($st -ne 14) { throw ("Auto Pick step 2 capture failed: state=" + $st) }
    Save-Shot 'autopick_captured_step2' $app.Hwnd 'autopick' | Out-Null
    [Pm177Audit]::Focus($app.Hwnd)
    [Pm177Audit]::SendHotkey($app.Hwnd, 9, 0x70)
    Start-Sleep -Milliseconds 1700
    $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
    Log ("AUTOPICK step2_redo state=" + $st)
    if ($st -ne 14) { throw ("Auto Pick step 2 redo moved off step 2: state=" + $st) }
    [Pm177Audit]::ClickAt($app.Hwnd, 284, 214)
    Start-Sleep -Milliseconds 700
    $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
    Log ("AUTOPICK after_next_finish state=" + $st)
    if ($st -ne 0) { throw ("Auto Pick Next did not finish: state=" + $st) }
    Log 'AUTOPICK_FLOW_OK'
} finally {
    if ($null -ne $app) { Stop-App $app }
    [Pm177Audit]::HideGreenBar($bar)
}

# ---------------------------------------------- v1.7.7 Keybinds + card audit
# 1) Keybinds section (Quick setup buttons, controller names, card action rows,
#    warning line) at 1280x760, 1024x720 and 900x680.
$keysIni = Set-IniKey $padIni 'SecKeybinds' '1'
foreach ($sp in @(
    @{ Key = '1280x760'; W = 1280; H = 760 },
    @{ Key = '1024x720'; W = 1024; H = 720 },
    @{ Key = '900x680';  W = 900;  H = 680 })) {
    $app = Start-App ('keys-' + $sp.Key) $keysIni $ExeFull 'PixelMacroChangedWindow' 'none'
    try {
        Start-Sleep -Milliseconds 2600
        [Pm177Audit]::MoveResize($app.Hwnd, 0, 0, $sp.W, $sp.H)
        [Pm177Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 1200
        [Pm177Audit]::WheelAt($app.Hwnd, 1)
        [Pm177Audit]::WheelAt($app.Hwnd, -1)
        [Pm177Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 700
        $lastSig = ''
        for ($page = 0; $page -lt 12; $page++) {
            $sig = Save-Shot ('keys_' + $sp.Key + '_p' + ('{0:d2}' -f $page)) $app.Hwnd $sp.Key
            if ($page -gt 0 -and $sig -eq $lastSig) { break }
            $lastSig = $sig
            [Pm177Audit]::WheelAt($app.Hwnd, -3)
            [Pm177Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 350
        }
        Log ("KEYBINDS_SIZE size=" + $sp.Key + " shots=" + ($page + 1))
    } finally {
        Stop-App $app
    }
}

# 2) Auto Pick card with binds, driven only by simulated pad buttons
#    (PM_TEST_PAD=1): L1 opens, Cross scans, Square redoes, Triangle moves on.
foreach ($sp in @(
    @{ Key = '1280x760'; W = 1280; H = 760 },
    @{ Key = '1024x720'; W = 1024; H = 720 },
    @{ Key = '900x680';  W = 900;  H = 680 })) {
    $app = $null
    $bar = [IntPtr]::Zero
    try {
        $app = Start-App ('card-' + $sp.Key) $padIni $ExeFull 'PixelMacroChangedWindow' 'none' $true
        Start-Sleep -Milliseconds 2600
        [Pm177Audit]::MoveResize($app.Hwnd, 0, 0, $sp.W, $sp.H)
        [Pm177Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 800
        [Pm177Audit]::WheelAt($app.Hwnd, 1)
        [Pm177Audit]::WheelAt($app.Hwnd, -1)
        [Pm177Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 500
        # L1 / LB opens the Auto Pick card at step 1 prompt.
        [Pm177Audit]::PadTap($app.Hwnd, 5)
        Start-Sleep -Milliseconds 1400
        $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
        Log ("CARD_PAD open size=" + $sp.Key + " state=" + $st)
        if ($st -ne 1) { throw ("Pad Auto Pick did not open step 1: size=" + $sp.Key + " state=" + $st) }
        Save-Shot ('card_binds_' + $sp.Key + '_prompt') $app.Hwnd $sp.Key | Out-Null
        # Green bar inside the on-screen Auto Pick box so the scan finds a colour.
        $ov = [Pm177Audit]::FindVisibleByClass([uint32]$app.Proc.Id, 'PixelMacroScanBoxAnalyzer')
        if ($ov -eq [IntPtr]::Zero) { throw ("Auto Pick scan box overlay not visible: size=" + $sp.Key) }
        $or = [Pm177Audit]::RectStruct($ov)
        $bx = $or.Left + 19; $by = $or.Top + 19; $bw = ($or.Right - $or.Left) - 38; $bh = ($or.Bottom - $or.Top) - 38
        $bar = [Pm177Audit]::ShowGreenBar($bx + 30, $by + [int]($bh / 2) - 9, 180, 18)
        # Cross / A = Take Pic: scan step 1.
        [Pm177Audit]::PadTap($app.Hwnd, 1)
        Start-Sleep -Milliseconds 1800
        $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
        Log ("CARD_PAD scan size=" + $sp.Key + " state=" + $st)
        if ($st -ne 4) { throw ("Pad Take Pic did not capture step 1: size=" + $sp.Key + " state=" + $st) }
        Save-Shot ('card_binds_' + $sp.Key + '_captured') $app.Hwnd $sp.Key | Out-Null
        # Square / X = Redo: same step, scanned again.
        [Pm177Audit]::PadTap($app.Hwnd, 3)
        Start-Sleep -Milliseconds 1800
        $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
        Log ("CARD_PAD redo size=" + $sp.Key + " state=" + $st)
        if ($st -ne 4) { throw ("Pad Redo left step 1: size=" + $sp.Key + " state=" + $st) }
        # Triangle / Y = Next: explicit move to step 2 prompt.
        [Pm177Audit]::PadTap($app.Hwnd, 4)
        Start-Sleep -Milliseconds 500
        $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
        Log ("CARD_PAD next size=" + $sp.Key + " state=" + $st)
        if ($st -ne 11) { throw ("Pad Next did not open step 2: size=" + $sp.Key + " state=" + $st) }
        # Cross scans step 2, Triangle Next finishes and closes the card.
        [Pm177Audit]::PadTap($app.Hwnd, 1)
        Start-Sleep -Milliseconds 1800
        $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
        Log ("CARD_PAD step2_captured size=" + $sp.Key + " state=" + $st)
        if ($st -ne 14) { throw ("Pad Take Pic did not capture step 2: size=" + $sp.Key + " state=" + $st) }
        [Pm177Audit]::PadTap($app.Hwnd, 4)
        Start-Sleep -Milliseconds 500
        $st = [Pm177Audit]::Query($app.Hwnd, 0x800A)
        Log ("CARD_PAD finish size=" + $sp.Key + " state=" + $st)
        if ($st -ne 0) { throw ("Pad Next did not finish: size=" + $sp.Key + " state=" + $st) }
        Log ("PAD_FLOW_OK size=" + $sp.Key)
    } finally {
        if ($null -ne $app) { Stop-App $app }
        [Pm177Audit]::HideGreenBar($bar)
    }
}

# 3) Bind recording probe (no clicks: saved pages show the Keybinds rows so the
#    owner can see the Record buttons and add exact click coordinates later).
#    A click is NOT guessed here because a wrong click could change a bind.
$app = Start-App 'recprobe' $keysIni $ExeFull 'PixelMacroChangedWindow' 'none' $true
try {
    Start-Sleep -Milliseconds 2600
    [Pm177Audit]::MoveResize($app.Hwnd, 0, 0, 1024, 720)
    [Pm177Audit]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 1000
    [Pm177Audit]::WheelAt($app.Hwnd, 1)
    [Pm177Audit]::WheelAt($app.Hwnd, -1)
    [Pm177Audit]::Focus($app.Hwnd)
    Start-Sleep -Milliseconds 600
    for ($page = 0; $page -lt 3; $page++) {
        Save-Shot ('keys_rec_probe_' + ('{0:d2}' -f $page)) $app.Hwnd '1024x720' | Out-Null
        [Pm177Audit]::WheelAt($app.Hwnd, -3)
        [Pm177Audit]::Focus($app.Hwnd)
        Start-Sleep -Milliseconds 350
    }
    Log 'RECORD_PROBE_SHOTS keys_rec_probe_00..02 saved (no click guessed)'
} finally {
    Stop-App $app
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
            [Pm177Audit]::SendHotkey($app.Hwnd, 2, 0x75) # F6 opens the hidden menu
            Start-Sleep -Milliseconds 1300
            if ($cfg.Max) { [Pm177Audit]::Maximize($app.Hwnd) }
            else { [Pm177Audit]::MoveResize($app.Hwnd, 0, 0, $cfg.W, $cfg.H) }
            [Pm177Audit]::Focus($app.Hwnd)
            Start-Sleep -Milliseconds 600
            $lastSig = ''
            for ($page = 0; $page -lt 45; $page++) {
                $sig = Save-Shot ('hidden_' + $cfg.Key + '_all_' + ('{0:d2}' -f $page)) $app.Hwnd $cfg.Key
                $hiddenShots++
                if ($page -gt 0 -and $sig -eq $lastSig) { break }
                $lastSig = $sig
                [Pm177Audit]::WheelAt($app.Hwnd, -3)
                [Pm177Audit]::Focus($app.Hwnd)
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
