#include "ScanBoxOverlay.h"

#include "AppIdentity.h"
#include "Types.h"

#include <objidl.h>
#include <propidl.h>
#include <gdiplus.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace pm {
namespace {

const wchar_t* kScanBoxClass = PM_SCANBOX_CLASS;
constexpr int kPad = 8; // room for the soft outer glow

void AddRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float radius) {
    radius = std::min(radius, std::min(w, h) / 2.0f);
    if (radius <= 0.01f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    const float d = radius * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

// Draws one pass of the outline: a crisp inner line plus a soft outer halo
// when `glow` is set. Keeps the same geometry as before (stroke sits just
// outside the scan box), only calmer and softer.
void DrawOutline(Gdiplus::Graphics& graphics, float x, float y, float w, float h, float radiusPx,
                 bool circle, const Gdiplus::Color& colour, float width) {
    Gdiplus::Pen pen(colour, width);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    if (circle) {
        graphics.DrawEllipse(&pen, x, y, w, h);
    } else if (radiusPx <= 0.5f) {
        graphics.DrawRectangle(&pen, x, y, w, h);
    } else {
        Gdiplus::GraphicsPath path;
        AddRoundedRect(path, x, y, w, h, radiusPx);
        graphics.DrawPath(&pen, &path);
    }
}

} // namespace

LRESULT CALLBACK ScanBoxOverlay::WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCHITTEST) return HTTRANSPARENT;
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(window, message, wParam, lParam);
}

bool ScanBoxOverlay::Initialize(HINSTANCE instance) {
    if (initialized_) return true;

    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&gdiplusToken_, &input, nullptr) == Gdiplus::Ok) {
        gdiplusReady_ = true;
    }

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &ScanBoxOverlay::WndProc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = kScanBoxClass;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    const DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED;
    window_ = CreateWindowExW(exStyle, kScanBoxClass, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance,
                              nullptr);
    if (!window_) return false;

    initialized_ = true;
    return true;
}

void ScanBoxOverlay::Hide() {
    if (window_) ShowWindow(window_, SW_HIDE);
}

void ScanBoxOverlay::Redraw() {
    if (!initialized_ || !window_ || !gdiplusReady_) return;

    const int bw = std::max(1, static_cast<int>(box_.right - box_.left));
    const int bh = std::max(1, static_cast<int>(box_.bottom - box_.top));
    const int t = std::clamp(thickness_, 1, 16);
    const int pad = t + kPad;
    const int winW = bw + pad * 2;
    const int winH = bh + pad * 2;

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = winW;
    info.bmiHeader.biHeight = -winH; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    HDC screenDc = GetDC(nullptr);
    if (!screenDc) return;
    HDC memDc = CreateCompatibleDC(screenDc);
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(memDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!memDc || !bitmap || !bits) {
        if (bitmap) DeleteObject(bitmap);
        if (memDc) DeleteDC(memDc);
        ReleaseDC(nullptr, screenDc);
        return;
    }
    HGDIOBJ oldBitmap = SelectObject(memDc, bitmap);
    ZeroMemory(bits, static_cast<size_t>(winW) * static_cast<size_t>(winH) * 4u);

    {
        Gdiplus::Bitmap surface(winW, winH, winW * 4, PixelFormat32bppPARGB,
                                static_cast<BYTE*>(bits));
        Gdiplus::Graphics graphics(&surface);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        const BYTE r = GetRValue(colour_);
        const BYTE g = GetGValue(colour_);
        const BYTE b = GetBValue(colour_);

        // Path rectangle: stroke (width t, centred) spans from the box edge
        // outward to t pixels outside the box.
        const float x = static_cast<float>(pad) - t / 2.0f;
        const float y = static_cast<float>(pad) - t / 2.0f;
        const float w = static_cast<float>(bw) + t;
        const float h = static_cast<float>(bh) + t;

        bool circle = false;
        const int radiusPx = CornerRadiusPx(bw, bh, roundness_, circle);
        const float radius = static_cast<float>(radiusPx) + t / 2.0f;

        // Soft outer glow: two wide, low-alpha passes give a calm halo.
        DrawOutline(graphics, x, y, w, h, radius, circle, Gdiplus::Color(34, r, g, b),
                    static_cast<float>(t) + 8.0f);
        DrawOutline(graphics, x, y, w, h, radius, circle, Gdiplus::Color(60, r, g, b),
                    static_cast<float>(t) + 4.0f);
        // Crisp inner line, slightly softened (alpha 235) so it reads subtle.
        DrawOutline(graphics, x, y, w, h, radius, circle, Gdiplus::Color(236, r, g, b),
                    static_cast<float>(t));
    }

    POINT dst{0, 0};
    SIZE size{winW, winH};
    POINT src{0, 0};
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;

    const int screenX = static_cast<int>(box_.left) - pad;
    const int screenY = static_cast<int>(box_.top) - pad;
    dst.x = screenX;
    dst.y = screenY;
    UpdateLayeredWindow(window_, screenDc, &dst, &size, memDc, &src, 0, &blend, ULW_ALPHA);
    ShowWindow(window_, SW_SHOWNOACTIVATE);

    SelectObject(memDc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memDc);
    ReleaseDC(nullptr, screenDc);
}

void ScanBoxOverlay::Update(const RECT& box, COLORREF colour, int thickness, int roundness) {
    if (!initialized_) return;
    thickness = std::clamp(thickness, 1, 16);
    roundness = std::clamp(roundness, 0, 100);
    const bool changed = box.left != box_.left || box.top != box_.top || box.right != box_.right ||
                         box.bottom != box_.bottom || colour != colour_ || thickness != thickness_ ||
                         roundness != roundness_;
    box_ = box;
    colour_ = colour;
    thickness_ = thickness;
    roundness_ = roundness;
    if (visible_ && changed) Redraw();
}

void ScanBoxOverlay::SetVisible(bool visible) {
    if (!initialized_) return;
    if (visible_ == visible) return;
    visible_ = visible;
    if (visible) {
        Redraw();
    } else {
        Hide();
    }
}

void ScanBoxOverlay::Shutdown() {
    if (window_) {
        DestroyWindow(window_);
        window_ = nullptr;
    }
    if (gdiplusReady_) {
        Gdiplus::GdiplusShutdown(gdiplusToken_);
        gdiplusReady_ = false;
    }
    initialized_ = false;
    visible_ = false;
}

// ---------------------------------------------------------------------------
// AnalyzerBoxOverlay: interactive frame with handles for the Wall Color
// Analyzer. The window is only as large as the frame plus handle margin.
// ---------------------------------------------------------------------------

namespace {

constexpr int kAZZoneNone = 0;
constexpr int kAZZoneMove = 1;
constexpr int kAZZoneTL = 2;
constexpr int kAZZoneT = 3;
constexpr int kAZZoneTR = 4;
constexpr int kAZZoneR = 5;
constexpr int kAZZoneBR = 6;
constexpr int kAZZoneB = 7;
constexpr int kAZZoneBL = 8;
constexpr int kAZZoneL = 9;

const wchar_t* AnalyzerClass() {
    static const std::wstring name = std::wstring(PM_SCANBOX_CLASS) + L"Analyzer";
    return name.c_str();
}

void DrawAnalyzerHandles(Gdiplus::Graphics& graphics, const RECT& box, int margin, int hs, const Gdiplus::Color& border,
                         const Gdiplus::Color& fill) {
    const float bx = static_cast<float>(margin);
    const float by = static_cast<float>(margin);
    const float bw = static_cast<float>(box.right - box.left);
    const float bh = static_cast<float>(box.bottom - box.top);
    const float mx = bx + bw * 0.5f;
    const float my = by + bh * 0.5f;
    const Gdiplus::PointF centers[8] = {
        {bx, by}, {mx, by}, {bx + bw, by}, {bx + bw, my},
        {bx + bw, by + bh}, {mx, by + bh}, {bx, by + bh}, {bx, my},
    };
    Gdiplus::Pen pen(border, std::max(1.5f, hs * 0.22f));
    Gdiplus::SolidBrush brush(fill);
    for (const Gdiplus::PointF& c : centers) {
        const float x = c.X - hs * 0.5f;
        const float y = c.Y - hs * 0.5f;
        graphics.FillRectangle(&brush, x, y, static_cast<float>(hs), static_cast<float>(hs));
        graphics.DrawRectangle(&pen, x, y, static_cast<float>(hs), static_cast<float>(hs));
    }
}

} // namespace

LRESULT CALLBACK AnalyzerBoxOverlay::WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    AnalyzerBoxOverlay* self =
        reinterpret_cast<AnalyzerBoxOverlay*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (self) return self->HandleMessage(window, message, wParam, lParam);
    return DefWindowProcW(window, message, wParam, lParam);
}

bool AnalyzerBoxOverlay::Initialize(HINSTANCE instance) {
    if (initialized_) return true;

    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&gdiplusToken_, &input, nullptr) == Gdiplus::Ok) {
        gdiplusReady_ = true;
    }

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &AnalyzerBoxOverlay::WndProc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = AnalyzerClass();
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    const DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED;
    window_ = CreateWindowExW(exStyle, AnalyzerClass(), L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance,
                              nullptr);
    if (!window_) return false;
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    initialized_ = true;
    return true;
}

int AnalyzerBoxOverlay::HandleSize() const {
    return std::max(9, static_cast<int>(std::lround(11.0f * scale_)));
}

void AnalyzerBoxOverlay::Hide() {
    if (window_) ShowWindow(window_, SW_HIDE);
}

void AnalyzerBoxOverlay::Redraw() {
    if (!initialized_ || !window_ || !gdiplusReady_) return;

    const int bw = std::max(1, static_cast<int>(box_.right - box_.left));
    const int bh = std::max(1, static_cast<int>(box_.bottom - box_.top));
    const int t = std::clamp(thickness_, 1, 16);
    const int hs = HandleSize();
    margin_ = hs + 8;
    const int winW = bw + margin_ * 2;
    const int winH = bh + margin_ * 2;

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = winW;
    info.bmiHeader.biHeight = -winH; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    HDC screenDc = GetDC(nullptr);
    if (!screenDc) return;
    HDC memDc = CreateCompatibleDC(screenDc);
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(memDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!memDc || !bitmap || !bits) {
        if (bitmap) DeleteObject(bitmap);
        if (memDc) DeleteDC(memDc);
        ReleaseDC(nullptr, screenDc);
        return;
    }
    HGDIOBJ oldBitmap = SelectObject(memDc, bitmap);
    ZeroMemory(bits, static_cast<size_t>(winW) * static_cast<size_t>(winH) * 4u);

    {
        Gdiplus::Bitmap surface(winW, winH, winW * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
        Gdiplus::Graphics graphics(&surface);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

        const BYTE r = GetRValue(colour_);
        const BYTE g = GetGValue(colour_);
        const BYTE b = GetBValue(colour_);

        // Faint fill so the chosen area is easy to see without hiding the game.
        Gdiplus::SolidBrush fillBrush(Gdiplus::Color(14, r, g, b));
        graphics.FillRectangle(&fillBrush, static_cast<float>(margin_), static_cast<float>(margin_),
                               static_cast<float>(bw), static_cast<float>(bh));

        // Outline stroke sits centred on the box edge, with a soft halo.
        const float x = static_cast<float>(margin_) - t / 2.0f;
        const float y = static_cast<float>(margin_) - t / 2.0f;
        const float w = static_cast<float>(bw) + t;
        const float h = static_cast<float>(bh) + t;
        DrawOutline(graphics, x, y, w, h, 0.0f, false, Gdiplus::Color(40, r, g, b), static_cast<float>(t) + 8.0f);
        DrawOutline(graphics, x, y, w, h, 0.0f, false, Gdiplus::Color(70, r, g, b), static_cast<float>(t) + 4.0f);
        DrawOutline(graphics, x, y, w, h, 0.0f, false, Gdiplus::Color(240, r, g, b), static_cast<float>(t));

        // Obvious white handles with a dark red border.
        DrawAnalyzerHandles(graphics, box_, margin_, hs, Gdiplus::Color(250, r, g, b),
                            Gdiplus::Color(250, 250, 250));
    }

    POINT dst{static_cast<int>(box_.left) - margin_, static_cast<int>(box_.top) - margin_};
    SIZE size{winW, winH};
    POINT src{0, 0};
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(window_, screenDc, &dst, &size, memDc, &src, 0, &blend, ULW_ALPHA);
    ShowWindow(window_, SW_SHOWNOACTIVATE);

    SelectObject(memDc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memDc);
    ReleaseDC(nullptr, screenDc);
}

void AnalyzerBoxOverlay::Update(const RECT& box, float scale, COLORREF colour, int thickness) {
    if (!initialized_) return;
    scale = std::clamp(scale, 1.0f, 2.0f);
    thickness = std::clamp(thickness, 1, 16);
    if (dragging_) {
        // The user is moving or resizing the box: config updates must not
        // pull it back to the old rectangle mid-drag.
        colour_ = colour;
        thickness_ = thickness;
        scale_ = scale;
        return;
    }
    const bool changed = box.left != box_.left || box.top != box_.top || box.right != box_.right ||
                         box.bottom != box_.bottom || colour != colour_ || thickness != thickness_ ||
                         std::fabs(scale - scale_) > 0.001f;
    box_ = box;
    colour_ = colour;
    thickness_ = thickness;
    scale_ = scale;
    if (visible_ && changed && !dragging_) Redraw();
}

void AnalyzerBoxOverlay::SetVisible(bool visible) {
    if (!initialized_) return;
    if (visible_ == visible) return;
    visible_ = visible;
    if (visible) {
        dragging_ = false;
        dragZone_ = kAZZoneNone;
        Redraw();
    } else {
        Hide();
    }
}

void AnalyzerBoxOverlay::Shutdown() {
    if (window_) {
        DestroyWindow(window_);
        window_ = nullptr;
    }
    if (gdiplusReady_) {
        Gdiplus::GdiplusShutdown(gdiplusToken_);
        gdiplusReady_ = false;
    }
    initialized_ = false;
    visible_ = false;
    dragging_ = false;
}

int AnalyzerBoxOverlay::HitZone(POINT p) const {
    if (!visible_) return kAZZoneNone;
    const int hs = HandleSize();
    const int half = hs / 2 + 3;
    const int edge = std::max(7, static_cast<int>(std::lround(8.0f * scale_)));
    const int cx[8] = {static_cast<int>(box_.left), static_cast<int>((box_.left + box_.right) / 2),
                       static_cast<int>(box_.right), static_cast<int>(box_.right),
                       static_cast<int>(box_.right), static_cast<int>((box_.left + box_.right) / 2),
                       static_cast<int>(box_.left), static_cast<int>(box_.left)};
    const int cy[8] = {static_cast<int>(box_.top), static_cast<int>(box_.top),
                       static_cast<int>(box_.top), static_cast<int>((box_.top + box_.bottom) / 2),
                       static_cast<int>(box_.bottom), static_cast<int>(box_.bottom),
                       static_cast<int>(box_.bottom), static_cast<int>((box_.top + box_.bottom) / 2)};
    for (int i = 0; i < 8; ++i) {
        if (std::abs(p.x - cx[i]) <= half && std::abs(p.y - cy[i]) <= half) return kAZZoneTL + i;
    }
    const bool nearLeft = std::abs(p.x - static_cast<int>(box_.left)) <= edge;
    const bool nearRight = std::abs(p.x - static_cast<int>(box_.right)) <= edge;
    const bool nearTop = std::abs(p.y - static_cast<int>(box_.top)) <= edge;
    const bool nearBottom = std::abs(p.y - static_cast<int>(box_.bottom)) <= edge;
    const bool withinX = p.x >= box_.left - edge && p.x <= box_.right + edge;
    const bool withinY = p.y >= box_.top - edge && p.y <= box_.bottom + edge;
    if (((nearLeft || nearRight) && withinY) || ((nearTop || nearBottom) && withinX)) return kAZZoneMove;
    return kAZZoneNone;
}

void AnalyzerBoxOverlay::SetCursorForZone(int zone, HWND window) {
    LPWSTR id = IDC_ARROW;
    switch (zone) {
    case kAZZoneMove: id = IDC_SIZEALL; break;
    case kAZZoneTL:
    case kAZZoneBR: id = IDC_SIZENWSE; break;
    case kAZZoneTR:
    case kAZZoneBL: id = IDC_SIZENESW; break;
    case kAZZoneT:
    case kAZZoneB: id = IDC_SIZENS; break;
    case kAZZoneL:
    case kAZZoneR: id = IDC_SIZEWE; break;
    default: break;
    }
    SetCursor(LoadCursorW(nullptr, id));
    (void)window;
}

LRESULT AnalyzerBoxOverlay::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        return HitZone(p) == kAZZoneNone ? HTTRANSPARENT : HTCLIENT;
    }
    case WM_SETCURSOR: {
        if (LOWORD(lParam) == HTCLIENT) {
            POINT p{};
            GetCursorPos(&p);
            SetCursorForZone(HitZone(p), window);
            return TRUE;
        }
        break;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_LBUTTONDOWN: {
        POINT p{};
        GetCursorPos(&p);
        const int zone = HitZone(p);
        if (zone != kAZZoneNone) {
            dragZone_ = zone;
            dragging_ = true;
            dragStartCursor_ = p;
            dragStartBox_ = box_;
            SetCapture(window);
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!dragging_) break;
        POINT p{};
        if (!GetCursorPos(&p)) break;
        const int dx = p.x - dragStartCursor_.x;
        const int dy = p.y - dragStartCursor_.y;
        const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int vw = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
        const int vh = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));
        int minSize = std::max(48, static_cast<int>(std::lround(56.0f * scale_)));
        minSize = std::min(minSize, std::min(vw, vh));
        RECT r = dragStartBox_;
        if (dragZone_ == kAZZoneMove) {
            const int w = static_cast<int>(r.right - r.left);
            const int h = static_cast<int>(r.bottom - r.top);
            const int nx = std::clamp(static_cast<int>(r.left) + dx, vx, vx + vw - w);
            const int ny = std::clamp(static_cast<int>(r.top) + dy, vy, vy + vh - h);
            r = RECT{nx, ny, nx + w, ny + h};
        } else {
            const bool left = dragZone_ == kAZZoneTL || dragZone_ == kAZZoneBL || dragZone_ == kAZZoneL;
            const bool right = dragZone_ == kAZZoneTR || dragZone_ == kAZZoneBR || dragZone_ == kAZZoneR;
            const bool top = dragZone_ == kAZZoneTL || dragZone_ == kAZZoneTR || dragZone_ == kAZZoneT;
            const bool bottom = dragZone_ == kAZZoneBL || dragZone_ == kAZZoneBR || dragZone_ == kAZZoneB;
            if (left) r.left = std::clamp(static_cast<int>(r.left) + dx, vx, static_cast<int>(r.right) - minSize);
            if (right) r.right = std::clamp(static_cast<int>(r.right) + dx, static_cast<int>(r.left) + minSize, vx + vw);
            if (top) r.top = std::clamp(static_cast<int>(r.top) + dy, vy, static_cast<int>(r.bottom) - minSize);
            if (bottom) r.bottom = std::clamp(static_cast<int>(r.bottom) + dy, static_cast<int>(r.top) + minSize, vy + vh);
        }
        if (r.left != box_.left || r.top != box_.top || r.right != box_.right || r.bottom != box_.bottom) {
            box_ = r;
            Redraw();
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (dragging_) {
            dragging_ = false;
            dragZone_ = kAZZoneNone;
            if (GetCapture() == window) ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        dragging_ = false;
        dragZone_ = kAZZoneNone;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

} // namespace pm
