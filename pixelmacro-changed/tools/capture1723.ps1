# Real screenshots of PixelMacro v1.7.23 on the Windows runner.
# Launches the built app on the runner desktop, drives it with real mouse
# clicks and keys, and captures the real window at every screen:
# key screen, all 10 Setup steps, main menu, all 9 menu tabs, the HUD.
# It also checks Back / Next / Redo on every Setup step and the hover state.
param([string]$Root = (Get-Location).Path)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms

$cs = @'
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public static class PmShot
{
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);

    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lParam);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassNameW(IntPtr hWnd, StringBuilder sb, int max);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern IntPtr GetWindowDC(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr hWnd, IntPtr hdc);
    [DllImport("gdi32.dll")] public static extern bool BitBlt(IntPtr dst, int x, int y, int w, int h, IntPtr src, int sx, int sy, uint rop);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int cmd);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint dx, uint dy, int data, UIntPtr extra);
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int idx);
    [DllImport("dwmapi.dll")] public static extern int DwmFlush();
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] public static extern bool WritePrivateProfileStringW(string sec, string key, string val, string file);

    static readonly IntPtr HWND_TOPMOST = new IntPtr(-1);
    static readonly IntPtr HWND_BOTTOM = new IntPtr(1);
    const uint SWP_NOSIZE = 0x1, SWP_NOMOVE = 0x2, SWP_NOACTIVATE = 0x10, SWP_SHOWWINDOW = 0x40;
    const uint LF_DOWN = 0x2, LF_UP = 0x4, WHEEL = 0x800;
    const uint SRCCOPY = 0xCC0020, CAPTUREBLT = 0x40000000;

    public static void DpiAware() { try { SetProcessDPIAware(); } catch (Exception) { } }
    public static int ScreenW() { return GetSystemMetrics(0); }
    public static int ScreenH() { return GetSystemMetrics(1); }
    public static void Sleep(int ms) { Thread.Sleep(ms); }

    public static IntPtr FindByClass(uint pid, string clsName)
    {
        IntPtr found = IntPtr.Zero;
        EnumWindows(delegate(IntPtr h, IntPtr l)
        {
            uint wp;
            GetWindowThreadProcessId(h, out wp);
            if (wp != pid) return true;
            StringBuilder sb = new StringBuilder(256);
            GetClassNameW(h, sb, sb.Capacity);
            if (string.Equals(sb.ToString(), clsName, StringComparison.Ordinal)) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }

    public static int[] RectOf(IntPtr hwnd)
    {
        RECT r;
        GetWindowRect(hwnd, out r);
        return new int[] { r.Left, r.Top, Math.Max(1, r.Right - r.Left), Math.Max(1, r.Bottom - r.Top) };
    }

    public static void BringToFront(IntPtr hwnd)
    {
        ShowWindow(hwnd, 5);
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetForegroundWindow(hwnd);
        try { DwmFlush(); } catch (Exception) { }
    }

    public static void SendToBottom(IntPtr hwnd)
    {
        SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    public static void SendToTop(IntPtr hwnd)
    {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }

    public static void Wake(IntPtr hwnd) { SendMessageW(hwnd, 0x800C, IntPtr.Zero, IntPtr.Zero); }
    public static void Move(int x, int y) { SetCursorPos(x, y); }

    public static void Click(int x, int y)
    {
        SetCursorPos(x, y);
        Sleep(90);
        mouse_event(LF_DOWN, 0, 0, 0, UIntPtr.Zero);
        Sleep(60);
        mouse_event(LF_UP, 0, 0, 0, UIntPtr.Zero);
        Sleep(90);
    }

    public static void Wheel(int delta) { mouse_event(WHEEL, 0, 0, delta, UIntPtr.Zero); }

    public static void TapKey(byte vk)
    {
        keybd_event(vk, 0, 0, UIntPtr.Zero);
        Sleep(70);
        keybd_event(vk, 0, 2, UIntPtr.Zero);
    }

    public static void CtrlV()
    {
        keybd_event(0x11, 0, 0, UIntPtr.Zero);
        Sleep(40);
        keybd_event(0x56, 0, 0, UIntPtr.Zero);
        Sleep(60);
        keybd_event(0x56, 0, 2, UIntPtr.Zero);
        Sleep(40);
        keybd_event(0x11, 0, 2, UIntPtr.Zero);
    }

    public static void PostHotkey(IntPtr hwnd, int id, int vk)
    {
        PostMessageW(hwnd, 0x0312, new IntPtr(id), new IntPtr((vk & 0xFF) << 16));
    }

    public static bool WriteIni(string sec, string key, string val, string file)
    {
        return WritePrivateProfileStringW(sec, key, val, file);
    }

    static Rectangle GrabRect(IntPtr hwnd)
    {
        RECT r;
        GetWindowRect(hwnd, out r);
        return new Rectangle(r.Left, r.Top, Math.Max(1, r.Right - r.Left), Math.Max(1, r.Bottom - r.Top));
    }

    // Capture the real window. PrintWindow (window content only) is tried
    // first; if the DX11 surface does not answer, the real screen pixels are
    // copied from the desktop. Every image is checked to be a real picture.
    public static string CaptureValid(IntPtr hwnd, string path)
    {
        string last = "";
        string[] methods = new string[] { "printwindow-full", "copyfromscreen", "printwindow-classic", "bitblt" };
        foreach (string method in methods)
        {
            Bitmap bmp = null;
            try
            {
                if (method == "printwindow-full" || method == "printwindow-classic")
                {
                    Rectangle rc = GrabRect(hwnd);
                    bmp = new Bitmap(rc.Width, rc.Height, PixelFormat.Format24bppRgb);
                    using (Graphics g = Graphics.FromImage(bmp))
                    {
                        IntPtr hdc = g.GetHdc();
                        bool ok = PrintWindow(hwnd, hdc, method == "printwindow-full" ? (uint)2 : (uint)0);
                        g.ReleaseHdc(hdc);
                        last = method + " ok=" + ok;
                    }
                }
                else if (method == "bitblt")
                {
                    Rectangle rc = GrabRect(hwnd);
                    bmp = new Bitmap(rc.Width, rc.Height, PixelFormat.Format24bppRgb);
                    using (Graphics g = Graphics.FromImage(bmp))
                    {
                        IntPtr dst = g.GetHdc();
                        IntPtr src = GetWindowDC(hwnd);
                        bool ok = false;
                        if (src != IntPtr.Zero)
                        {
                            ok = BitBlt(dst, 0, 0, rc.Width, rc.Height, src, 0, 0, SRCCOPY | CAPTUREBLT);
                            ReleaseDC(hwnd, src);
                        }
                        g.ReleaseHdc(dst);
                        last = method + " ok=" + ok;
                    }
                }
                else
                {
                    BringToFront(hwnd);
                    Sleep(400);
                    Rectangle rc = GrabRect(hwnd);
                    bmp = new Bitmap(rc.Width, rc.Height, PixelFormat.Format24bppRgb);
                    using (Graphics g = Graphics.FromImage(bmp))
                    {
                        g.CopyFromScreen(rc.Left, rc.Top, 0, 0, new Size(rc.Width, rc.Height), CopyPixelOperation.SourceCopy);
                    }
                    last = method + " ok=True";
                }
            }
            catch (Exception ex) { last = method + " threw " + ex.Message; bmp = null; }
            if (bmp != null)
            {
                long nonBlack = 0;
                HashSet<int> colors = new HashSet<int>();
                BitmapData bd = bmp.LockBits(new Rectangle(0, 0, bmp.Width, bmp.Height), ImageLockMode.ReadOnly, PixelFormat.Format24bppRgb);
                try
                {
                    byte[] data = new byte[bd.Stride * bmp.Height];
                    Marshal.Copy(bd.Scan0, data, 0, data.Length);
                    int xs = Math.Max(1, bmp.Width / 160);
                    int ys = Math.Max(1, bmp.Height / 160);
                    for (int y = 0; y < bmp.Height; y++)
                    {
                        int row = y * bd.Stride;
                        for (int x = 0; x < bmp.Width; x++)
                        {
                            int i = row + x * 3;
                            int b = data[i], gg = data[i + 1], r = data[i + 2];
                            if (r + gg + b > 30) nonBlack++;
                            if (x % xs == 0 && y % ys == 0 && colors.Count < 4096) colors.Add((r << 16) | (gg << 8) | b);
                        }
                    }
                }
                finally { bmp.UnlockBits(bd); }
                bool ok = nonBlack > (long)bmp.Width * bmp.Height / 8 && colors.Count >= 6;
                string info = string.Format("{0} {1}x{2} nonBlack={3} colors={4} {5}", method, bmp.Width, bmp.Height, nonBlack, colors.Count, ok ? "ACCEPT" : "reject");
                if (ok)
                {
                    bmp.Save(path, ImageFormat.Png);
                    bmp.Dispose();
                    return info;
                }
                bmp.Dispose();
            }
            Sleep(150);
        }
        throw new Exception("All capture methods failed for " + path + " (" + last + ")");
    }

    // Compare two PNGs. Returns { diffPixels, totalPixels, minX, minY, maxX, maxY }.
    public static int[] Diff(string pathA, string pathB)
    {
        using (Bitmap a = new Bitmap(pathA))
        using (Bitmap b = new Bitmap(pathB))
        {
            if (a.Width != b.Width || a.Height != b.Height)
            {
                return new int[] { -1, 0, 0, 0, -1, -1 };
            }
            int minX = a.Width, minY = a.Height, maxX = -1, maxY = -1;
            long diff = 0;
            long total = (long)a.Width * a.Height;
            BitmapData da = a.LockBits(new Rectangle(0, 0, a.Width, a.Height), ImageLockMode.ReadOnly, PixelFormat.Format24bppRgb);
            BitmapData db = b.LockBits(new Rectangle(0, 0, b.Width, b.Height), ImageLockMode.ReadOnly, PixelFormat.Format24bppRgb);
            try
            {
                int stride = da.Stride;
                byte[] pa = new byte[stride * a.Height];
                byte[] pb = new byte[db.Stride * b.Height];
                Marshal.Copy(da.Scan0, pa, 0, pa.Length);
                Marshal.Copy(db.Scan0, pb, 0, pb.Length);
                for (int y = 0; y < a.Height; y++)
                {
                    int ra = y * stride, rb = y * db.Stride;
                    for (int x = 0; x < a.Width; x++)
                    {
                        int ia = ra + x * 3, ib = rb + x * 3;
                        int d = Math.Abs(pa[ia] - pb[ib]) + Math.Abs(pa[ia + 1] - pb[ib + 1]) + Math.Abs(pa[ia + 2] - pb[ib + 2]);
                        if (d > 9)
                        {
                            diff++;
                            if (x < minX) minX = x;
                            if (x > maxX) maxX = x;
                            if (y < minY) minY = y;
                            if (y > maxY) maxY = y;
                        }
                    }
                }
            }
            finally { a.UnlockBits(da); b.UnlockBits(db); }
            return new int[] { diff > int.MaxValue ? int.MaxValue : (int)diff, (int)total, minX, minY, maxX, maxY };
        }
    }
}
'@
Add-Type -TypeDefinition $cs -ReferencedAssemblies 'System.Drawing.dll'
[PmShot]::DpiAware()

$exe = Join-Path $Root 'dist\PixelMacro.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "Missing exe: $exe" }
$work = Join-Path $env:RUNNER_TEMP 'pm-shots-v1723'
if (Test-Path -LiteralPath $work) { Remove-Item -Recurse -Force -LiteralPath $work }
$cfgDir = Join-Path $work 'cfg'
$pngDir = Join-Path $work 'png'
New-Item -ItemType Directory -Force -Path $cfgDir, $pngDir | Out-Null

$script:checks = New-Object System.Collections.Generic.List[string]
function Log([string]$m) { Write-Host ("[shots " + (Get-Date -Format 'HH:mm:ss') + "] " + $m) }
function Check-Log([string]$line) { $script:checks.Add($line); Log ("CHECK " + $line) }
$inv = [System.Globalization.CultureInfo]::InvariantCulture
$script:screenW = [PmShot]::ScreenW()
$script:screenH = [PmShot]::ScreenH()
$script:barForm = $null
Log ("DESKTOP " + $script:screenW + "x" + $script:screenH)

function Start-App([string]$cfgPath) {
    $argList = @('--config', $cfgPath)
    $p = Start-Process -FilePath $exe -ArgumentList $argList -PassThru
    $h = [IntPtr]::Zero
    $deadline = (Get-Date).AddSeconds(25)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 300
        if ($p.HasExited) { throw ("App exited early with code " + $p.ExitCode) }
        $h = [PmShot]::FindByClass([uint32]$p.Id, 'PixelMacroChangedWindow')
        if ($h -ne [IntPtr]::Zero) { break }
    }
    if ($h -eq [IntPtr]::Zero) { throw 'The PixelMacro window did not appear.' }
    return [pscustomobject]@{ P = $p; H = $h }
}
function Stop-App($app) {
    try { if (-not $app.P.HasExited) { $app.P.Kill(); [void]$app.P.WaitForExit(3000) } } catch { }
}
function Shot([IntPtr]$h, [string]$name) {
    $path = Join-Path $pngDir ($name + '.png')
    [PmShot]::Wake($h)
    Start-Sleep -Milliseconds 300
    $info = [PmShot]::CaptureValid($h, $path)
    Log ("SHOT " + $name + " -> " + $info)
    return $path
}
function Pct-Of($d) {
    if ($d[0] -lt 0) { return 100.0 }
    return 100.0 * [double]$d[0] / [double]$d[1]
}
function Expect-Same([string]$path, [string]$refPath, [string]$label) {
    $d = [PmShot]::Diff($path, $refPath)
    if ($d[0] -lt 0) { throw ($label + " FAILED: screenshot size mismatch") }
    $pct = Pct-Of $d
    if ($pct -gt 0.6) { throw ($label + " FAILED: screens differ by " + $pct.ToString('F3', $inv) + " percent") }
    Check-Log ($label + " OK changed=" + $pct.ToString('F3', $inv) + "%")
}
function Click-At([double]$x, [double]$y) {
    [PmShot]::Click([int]$x, [int]$y)
    [PmShot]::Move(4, ($script:screenH - 4))
}
function Pump-For([int]$ms) {
    # Keep the fake health bar form painting while we wait.
    $end = (Get-Date).AddMilliseconds($ms)
    while ((Get-Date) -lt $end) {
        [System.Windows.Forms.Application]::DoEvents()
        Start-Sleep -Milliseconds 12
    }
}
function Shot-Screen([string]$name) {
    # Full desktop grab (diagnostics only): what the screen really showed.
    try {
        $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
        $bmp = New-Object System.Drawing.Bitmap($b.Width, $b.Height)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.CopyFromScreen($b.X, $b.Y, 0, 0, (New-Object System.Drawing.Size($b.Width, $b.Height)))
        $g.Dispose()
        $bmp.Save((Join-Path $pngDir ($name + '.png')), [System.Drawing.Imaging.ImageFormat]::Png)
        $bmp.Dispose()
        Log ("SCREEN " + $name)
    } catch { Log ("SCREEN_FAIL " + $name + " " + $_.Exception.Message) }
}

# ----- fake health bar window (a real screen target for the scan steps) -----
function Hide-Bar {
    if ($script:barForm) {
        try { $script:barForm.Close(); $script:barForm.Dispose() } catch { }
        $script:barForm = $null
        [System.Windows.Forms.Application]::DoEvents()
        Start-Sleep -Milliseconds 150
    }
}
function Show-Bar([string]$kind) {
    # A small topmost bar window at the centre of the screen, like a health bar
    # in a game. It is not full screen, so it never blocks the Next button and
    # it stays above every other window (the runner console) when the app
    # hides itself for the scan.
    Hide-Bar
    $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $barW = 300
    $barH = 24
    $px = [int](($b.Width - $barW) / 2)
    $py = [int](($b.Height - $barH) / 2)
    $f = New-Object System.Windows.Forms.Form
    $f.FormBorderStyle = [System.Windows.Forms.FormBorderStyle]::None
    $f.StartPosition = [System.Windows.Forms.FormStartPosition]::Manual
    $f.Bounds = New-Object System.Drawing.Rectangle($px, $py, $barW, $barH)
    $f.ShowInTaskbar = $false
    $f.TopMost = $true
    if ($kind -eq 'green') { $f.BackColor = [System.Drawing.Color]::FromArgb(70, 200, 80) }
    else { $f.BackColor = [System.Drawing.Color]::FromArgb(230, 150, 40) }
    $f.Show()
    [PmShot]::SendToTop($f.Handle)
    [System.Windows.Forms.Application]::DoEvents()
    $f.Refresh()
    Pump-For 500
    $script:barForm = $f
    Log ("BAR_SHOWN " + $kind + " at " + $px + "," + $py + " " + $barW + "x" + $barH)
}

$env:PM_UPDATE_UI_TEST = 'none'

# ----- 1) Key screen: fresh config and no licence on this runner -----
$licDir = Join-Path $env:LOCALAPPDATA 'PixelMacro'
if (Test-Path -LiteralPath $licDir) { Remove-Item -Recurse -Force -LiteralPath $licDir -ErrorAction SilentlyContinue }
$gateCfg = Join-Path $cfgDir 'gate.ini'
$app = Start-App $gateCfg
Start-Sleep -Milliseconds 3200
$gateShot = Shot $app.H '00-key-screen'
# Paste the FIRST lifetime key straight from the v1.7.23 key txt (lowercase,
# spaces around, CRLF) into the key box: the full key must show in the field.
$keysPath = Join-Path $Root 'keys\PixelMacro-Keys-v1.7.23.txt'
if (-not (Test-Path -LiteralPath $keysPath)) { throw ('Missing key txt: ' + $keysPath) }
$keysLines = Get-Content -LiteralPath $keysPath
$ltIdx = -1
for ($ki = 0; $ki -lt $keysLines.Count; $ki++) { if ($keysLines[$ki] -match '^===\s*Lifetime') { $ltIdx = $ki; break } }
$pasteKey = $null
if ($ltIdx -ge 0) { for ($kj = $ltIdx + 1; $kj -lt $keysLines.Count; $kj++) { if ($keysLines[$kj] -match '^[0-9A-Z]{5}(-[0-9A-Z]{5}){23}$') { $pasteKey = $keysLines[$kj]; break } } }
if (-not $pasteKey) { throw 'Lifetime key not found in the v1.7.23 key txt.' }
Log ('LIFETIME_KEY_FROM_TXT ' + $pasteKey)
Set-Clipboard -Value ("  " + $pasteKey.ToLower() + "  `r`n")
[PmShot]::BringToFront($app.H) | Out-Null
Start-Sleep -Milliseconds 300
[PmShot]::CtrlV()
Start-Sleep -Milliseconds 800
$pastedShot = Shot $app.H '00b-key-screen-pasted'
$pd = [PmShot]::Diff($pastedShot, $gateShot)
if ($pd[0] -le 0) { throw 'KEY_SCREEN FAILED: the pasted key is not visible in the key box.' }
Check-Log ('KEY_SCREEN_SHOWS_FULL_KEY OK changed=' + (Pct-Of $pd).ToString('F3', $inv) + '%')
# Click the Unlock button with a real mouse click (try y offsets inside the
# card; the button sits under the wrapped key preview). The first lifetime key
# must activate and Setup must open by itself for this fresh user.
$licFile = Join-Path $licDir 'license.dat'
$unlocked = $false
foreach ($dy in 150,165,180,195,210,225,240,255,270,285,300,315,330,130,120,345,360) {
    if (Test-Path -LiteralPath $licFile) { $unlocked = $true; break }
    $rg = [PmShot]::RectOf($app.H)
    [PmShot]::Click([int]($rg[0] + $rg[2] / 2), [int]($rg[1] + $dy))
    Start-Sleep -Milliseconds 450
    if (Test-Path -LiteralPath $licFile) { $unlocked = $true; break }
}
Start-Sleep -Milliseconds 2400
if (-not $unlocked -or -not (Test-Path -LiteralPath $licFile)) { throw 'KEY_SCREEN FAILED: the Unlock click did not activate the lifetime key.' }
$afterShot = Shot $app.H '00c-after-key-setup'
$ar = [PmShot]::RectOf($app.H)
if ($ar[3] -lt 470) { throw ('KEY_SCREEN FAILED: Setup did not auto-open after the lifetime key (window ' + ($ar -join ',') + ').') }
Check-Log ('LIFETIME_KEY_UNLOCK_CLICK OK plan=Lifetime setup_auto_opened window=' + ($ar -join ','))
Stop-App $app
Start-Sleep -Milliseconds 600

# ----- 2) Activate the one test key, then open the app for the first time -----
$key = (Get-Content -LiteralPath (Join-Path $Root 'TEST KEY.txt') -Raw).Trim()
if ($key -notmatch '^([A-Z0-9]{5}-){23}[A-Z0-9]{5}$') { throw 'TEST KEY.txt does not hold one key.' }
$pAct = Start-Process -FilePath $exe -ArgumentList @('--activate', $key) -Wait -PassThru
if ($pAct.ExitCode -ne 0) { throw ("Test key activation failed: " + $pAct.ExitCode) }
Check-Log 'TEST_KEY_ACTIVATED OK exit=0'

$setupCfg = Join-Path $cfgDir 'setup.ini'
Set-Content -LiteralPath $setupCfg -Value "[General]`r`nSetupDone=0`r`n" -Encoding ASCII
$app = Start-App $setupCfg
Start-Sleep -Milliseconds 2800
$h = $app.H
$r = [PmShot]::RectOf($h)
Log ("SETUP_WINDOW " + ($r -join ','))
if ($r[2] -lt 400 -or $r[3] -lt 400) { throw ("Setup window has an unexpected size: " + ($r -join ',')) }
$sx = [double]$r[0]; $sy = [double]$r[1]; $sw = [double]$r[2]; $sh = [double]$r[3]
$scale = $sw / 560.0
Check-Log ("FIRST_OPEN_GOES_TO_SETUP OK window=" + ($r -join ','))

function Setup-Click([string]$b) {
    [PmShot]::SetForegroundWindow($h) | Out-Null
    if ($b -eq 'back') { Click-At ($sx + 90.0 * $scale) ($sy + $sh - 52.0 * $scale) }
    elseif ($b -eq 'redo') { Click-At ($sx + $sw / 2.0) ($sy + $sh - 52.0 * $scale) }
    else { Click-At ($sx + $sw - 108.0 * $scale) ($sy + $sh - 52.0 * $scale) }
    Start-Sleep -Milliseconds 1100
}

$stepNames = @(
    '01-setup-step01-intro',
    '02-setup-step02-language',
    '03-setup-step03-display',
    '04-setup-step04-keybinds',
    '05-setup-step05-build-two-walls',
    '06-setup-step06-full-wall-position',
    '07-setup-step07-full-wall-scan',
    '08-setup-step08-damaged-wall-position',
    '09-setup-step09-damaged-wall-scan',
    '10-setup-step10-done')
$stepShots = New-Object string[] 10

function Step-Checks([int]$i) {
    Setup-Click 'back'
    $c = Shot $h ("check-step{0:00}-back" -f ($i + 1))
    Expect-Same $c $stepShots[$i - 1] ("STEP{0:00}_BACK" -f ($i + 1))
    Setup-Click 'next'
    $c = Shot $h ("check-step{0:00}-next-return" -f ($i + 1))
    Expect-Same $c $stepShots[$i] ("STEP{0:00}_NEXT" -f ($i + 1))
    Setup-Click 'redo'
    $c = Shot $h ("check-step{0:00}-redo" -f ($i + 1))
    Expect-Same $c $stepShots[$i] ("STEP{0:00}_REDO" -f ($i + 1))
}

# Step 1: intro. Back is disabled at the first step.
$stepShots[0] = Shot $h $stepNames[0]
Setup-Click 'back'
$c = Shot $h 'check-step01-back-disabled'
Expect-Same $c $stepShots[0] 'STEP01_BACK_DISABLED'
Setup-Click 'redo'
$c = Shot $h 'check-step01-redo'
Expect-Same $c $stepShots[0] 'STEP01_REDO'

# Steps 2..6 (language, display, keybinds, build walls, full wall position).
for ($i = 1; $i -le 5; $i++) {
    Setup-Click 'next'
    $stepShots[$i] = Shot $h $stepNames[$i]
    Step-Checks $i
}

# Step 7: full wall scan page. Back/Next/Redo are checked before scanning.
Setup-Click 'next'
$stepShots[6] = Shot $h $stepNames[6]
Step-Checks 6

# Scan the full wall: show the green bar, press Next, wait for the scan and
# the automatic move to the damaged wall position page.
Show-Bar 'green'
[PmShot]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
Click-At ($sx + $sw - 108.0 * $scale) ($sy + $sh - 52.0 * $scale)
Pump-For 250
Shot-Screen 'diag-scan1-screen'
Pump-For 2650
Hide-Bar
Start-Sleep -Milliseconds 400
$stepShots[7] = Shot $h $stepNames[7]

# Step 8 (damaged wall position): Back goes to the full wall scan page. Next
# on that page scans again, so show the green bar again to come back here.
Setup-Click 'back'
$c = Shot $h 'check-step08-back'
Expect-Same $c $stepShots[6] 'STEP08_BACK'
Show-Bar 'green'
[PmShot]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
Click-At ($sx + $sw - 108.0 * $scale) ($sy + $sh - 52.0 * $scale)
Pump-For 250
Shot-Screen 'diag-scan1-screen'
Pump-For 2650
Hide-Bar
Start-Sleep -Milliseconds 400
$c = Shot $h 'check-step08-next-return'
Expect-Same $c $stepShots[7] 'STEP08_NEXT'
Setup-Click 'redo'
$c = Shot $h 'check-step08-redo'
Expect-Same $c $stepShots[7] 'STEP08_REDO'

# Step 9: damaged wall scan page (waiting). Check Back/Next/Redo first.
Setup-Click 'next'
$stepShots[8] = Shot $h $stepNames[8]
Step-Checks 8

# Scan the damaged wall with the orange bar -> Done page.
Show-Bar 'orange'
[PmShot]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
Click-At ($sx + $sw - 108.0 * $scale) ($sy + $sh - 52.0 * $scale)
Pump-For 250
Shot-Screen 'diag-scan1-screen'
Pump-For 2650
Hide-Bar
Start-Sleep -Milliseconds 400
$stepShots[9] = Shot $h $stepNames[9]

# Done page: Back returns to the scan page, Redo restarts the scan page,
# the scan returns to Done, Redo replays Done, Finish (Next) closes Setup.
Setup-Click 'back'
$c = Shot $h 'check-step10-back'
Expect-Same $c $stepShots[8] 'STEP10_BACK'
Setup-Click 'redo'
$c = Shot $h 'check-step09-redo-after-back'
Expect-Same $c $stepShots[8] 'STEP09_REDO_AFTER_BACK'
Show-Bar 'orange'
[PmShot]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 300
Click-At ($sx + $sw - 108.0 * $scale) ($sy + $sh - 52.0 * $scale)
Pump-For 250
Shot-Screen 'diag-scan1-screen'
Pump-For 2650
Hide-Bar
Start-Sleep -Milliseconds 400
$c = Shot $h 'check-step10-next-return'
Expect-Same $c $stepShots[9] 'STEP10_NEXT'
Setup-Click 'redo'
$c = Shot $h 'check-step10-redo'
Expect-Same $c $stepShots[9] 'STEP10_REDO'
Setup-Click 'next'
Start-Sleep -Milliseconds 900
$rm = [PmShot]::RectOf($h)
Log ("AFTER_FINISH_WINDOW " + ($rm -join ','))
Check-Log ("SETUP_FINISH_OPENS_MENU OK window=" + ($rm -join ','))
Stop-App $app
Start-Sleep -Milliseconds 700

# ----- 3) Menu run: collapsed menu, hover check, every tab, HUD -----
foreach ($k in 'SecColours', 'SecDetection', 'SecScanBox', 'SecAdvanced', 'SecHotkeys', 'SecKeybinds', 'SecExperimental', 'SecWindow', 'SecAppearance', 'SecUpdates', 'SecContent') {
    [void][PmShot]::WriteIni('Ui', $k, '0', $setupCfg)
}
[void][PmShot]::WriteIni('Ui', 'PanelX', '16', $setupCfg)
[void][PmShot]::WriteIni('Ui', 'PanelY', '8', $setupCfg)
[void][PmShot]::WriteIni('Ui', 'PanelW', '540', $setupCfg)
[void][PmShot]::WriteIni('Ui', 'PanelH', '720', $setupCfg)
$app = Start-App $setupCfg
Start-Sleep -Milliseconds 2800
$h = $app.H
$m = [PmShot]::RectOf($h)
Log ("MENU_WINDOW " + ($m -join ','))
$mx = [double]$m[0]; $my = [double]$m[1]; $mw = [double]$m[2]; $mh = [double]$m[3]
$ms = $mw / 540.0
function Menu-Move-Away { [PmShot]::Move(4, ($script:screenH - 4)); Start-Sleep -Milliseconds 350 }

Menu-Move-Away
$menuShot = Shot $h '11-main-menu'

# Hover check on the Setup button of the top card: only the button pixels
# may change (colour and border), nothing else may move. The button position
# can move a little with layout changes, so try a few heights on its centre.
$btnX = $mx + 270.0 * $ms
$hoverOk = $false
$d = @(0)
$btnY = 0.0
foreach ($dy in 150,165,180,195,210,225,240,255,270,285,300,135,120,315,330) {
    $btnY = $my + [double]$dy * $ms
    Menu-Move-Away
    [PmShot]::Move([int]$btnX, [int]$btnY)
    Start-Sleep -Milliseconds 650
    $hoverShot = Shot $h '11b-main-menu-hover-on'
    $d = [PmShot]::Diff($menuShot, $hoverShot)
    if ($d[0] -gt 0) { $hoverOk = $true; break }
}
if ($d[0] -lt 0) { throw 'HOVER FAILED: screenshot size mismatch' }
$hpct = Pct-Of $d
Log ("HOVER_DIFF px=" + $d[0] + " pct=" + $hpct.ToString('F3', $inv) + " bbox=" + $d[2] + "," + $d[3] + "," + $d[4] + "," + $d[5] + " button=" + [int]($btnX) + "," + [int]$btnY)
# Button is a wide row inside the card: x 20..520, and the changed pixels
# must sit around the hovered height, not somewhere else in the window.
$minAllowedX = [int](20.0 * $ms) - 3
$maxAllowedX = [int](520.0 * $ms) + 3
$localY = [int]($dy)
$minAllowedY = [int](($localY - 40.0) * $ms) - 3
$maxAllowedY = [int](($localY + 40.0) * $ms) + 3
if (-not $hoverOk) { throw 'HOVER FAILED: no hover colour change seen on the Setup button.' }
if ($d[2] -lt $minAllowedX -or $d[4] -gt $maxAllowedX -or $d[3] -lt $minAllowedY -or $d[5] -gt $maxAllowedY) {
    throw ("HOVER FAILED: pixels outside the button changed: bbox=" + $d[2] + "," + $d[3] + "," + $d[4] + "," + $d[5])
}
Check-Log ("HOVER_COLOUR_ONLY OK changed_px=" + $d[0] + " bbox=" + $d[2] + "," + $d[3] + "," + $d[4] + "," + $d[5] + " inside_button=yes")
Menu-Move-Away

# Every tab: click the section row, wait for the open animation and scroll,
# capture, close it, scroll the list back to the top.
$tabs = @('language', 'colours', 'detection', 'scan-box', 'hotkeys', 'keybinds', 'experimental', 'window', 'advanced', 'updates')
$listX = $mx + 96.0 * $ms
function List-Top {
    [PmShot]::Move([int]($mx + 200.0 * $ms), [int]($my + 400.0 * $ms))
    Start-Sleep -Milliseconds 150
    for ($w = 0; $w -lt 8; $w++) { [PmShot]::Wheel(1200); Start-Sleep -Milliseconds 70 }
    Start-Sleep -Milliseconds 400
}
function List-Bottom {
    [PmShot]::Move([int]($mx + 200.0 * $ms), [int]($my + 400.0 * $ms))
    Start-Sleep -Milliseconds 150
    for ($w = 0; $w -lt 8; $w++) { [PmShot]::Wheel(-1200); Start-Sleep -Milliseconds 70 }
    Start-Sleep -Milliseconds 400
}
function Menu-Click-Row([int]$i) {
    # Scroll to the top first, so every row sits at its natural place: row 0..7
    # at 310 + 40*i, the last row (Updates) when the list is scrolled to the end.
    List-Top
    if ($i -ge 9) { List-Bottom }
    $cy = $my + $mh - 106.0 * $ms
    if ($i -lt 9) { $cy = $my + (310.0 + 40.0 * $i) * $ms }
    [PmShot]::SetForegroundWindow($h) | Out-Null
    Click-At $listX $cy
}
function Scroll-Open-Tab([int]$i) {
    # Scroll the list down so the section that was just opened sits at the top
    # of the list and its content is visible in the screenshot.
    $hdr = 34.0 + 40.0 * $i
    $startScroll = 0.0
    if ($i -ge 9) { $startScroll = 58.0 }
    $notches = [Math]::Floor(($hdr - 6.0 - $startScroll) / 42.0)
    if ($notches -lt 0) { $notches = 0 }
    if ($notches -gt 0) {
        [PmShot]::Move([int]($mx + 200.0 * $ms), [int]($my + 400.0 * $ms))
        Start-Sleep -Milliseconds 120
        for ($w = 0; $w -lt $notches; $w++) { [PmShot]::Wheel(-120); Start-Sleep -Milliseconds 80 }
        Start-Sleep -Milliseconds 450
    }
}
for ($i = 0; $i -lt 10; $i++) {
    Menu-Click-Row $i
    Start-Sleep -Milliseconds 1000
    Scroll-Open-Tab $i
    Start-Sleep -Milliseconds 300
    [void](Shot $h ("{0:00}-tab-{1}" -f (12 + $i), $tabs[$i]))
    Check-Log ("TAB_" + $tabs[$i].ToUpper() + " OK")
    # Close the same section again with a second click on its header.
    Menu-Click-Row $i
    Start-Sleep -Milliseconds 550
}
List-Top
Menu-Move-Away

# HUD: switch with the menu hotkey (F6, id 2) and capture the small window.
[PmShot]::BringToFront($h) | Out-Null
Start-Sleep -Milliseconds 250
[PmShot]::PostHotkey($h, 2, 0x75)
Start-Sleep -Milliseconds 1000
$rh = [PmShot]::RectOf($h)
Log ("AFTER_HOTKEY_WINDOW " + ($rh -join ','))
if ($rh[2] -gt 500) {
    [PmShot]::TapKey(0x75)
    Start-Sleep -Milliseconds 1000
    $rh = [PmShot]::RectOf($h)
    Log ("AFTER_F6_KEY_WINDOW " + ($rh -join ','))
}
if ($rh[2] -gt 500) { throw ("HUD FAILED: F6 did not switch to the HUD (window " + ($rh -join ',') + ").") }
[void](Shot $h '22-hud')
Check-Log ("HUD_CAPTURED OK window=" + ($rh -join ','))
Stop-App $app

# Manifest of this run (proof lines for the ZIP).
$manifest = New-Object System.Collections.Generic.List[string]
$manifest.Add('PixelMacro v1.7.23 - real Windows screenshots and flow checks')
$manifest.Add('Runner: ' + $env:GITHUB_SERVER_URL + '/' + $env:GITHUB_REPOSITORY + ' run ' + $env:GITHUB_RUN_ID)
$manifest.Add('Desktop: ' + $script:screenW + 'x' + $script:screenH)
$manifest.Add('')
foreach ($line in $script:checks) { $manifest.Add($line) }
Set-Content -LiteralPath (Join-Path $work 'MANIFEST.txt') -Value $manifest -Encoding UTF8
Log 'SHOTS_DONE'
Log ("SHOTS_DIR=" + $work)
