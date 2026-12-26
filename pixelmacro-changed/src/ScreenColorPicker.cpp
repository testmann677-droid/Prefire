#include "ScreenColorPicker.h"

#include "AppIdentity.h"

#include "DxgiSnapshot.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>

namespace pm {
namespace {

constexpr wchar_t kBackgroundClass[] = PM_PICKER_BG_CLASS;
constexpr wchar_t kLensClass[] = PM_PICKER_LENS_CLASS;
constexpr int kGridSize = 15; // Odd: the sampled pixel is the centre cell.
constexpr int kGridRadius = kGridSize / 2;
constexpr UINT_PTR kEscapeTimer = 1;
constexpr UINT kFinishedMessage = WM_APP + 1;

// One frozen copy of the virtual desktop. The DIB is top-down 32-bit BGRA,
// which is exactly the byte order the macro samples from DXGI, so picked
// values need no colour-space conversion.
struct FrozenScreen {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ previousBitmap = nullptr;
    std::uint8_t* pixels = nullptr;
    int width = 0;
    int height = 0;
    int originX = 0;
    int originY = 0;

    ~FrozenScreen() { Release(); }

    void Release() {
        if (dc && previousBitmap) SelectObject(dc, previousBitmap);
        previousBitmap = nullptr;
        if (bitmap) {
            DeleteObject(bitmap);
            bitmap = nullptr;
        }
        if (dc) {
            DeleteDC(dc);
            dc = nullptr;
        }
        pixels = nullptr;
        width = 0;
        height = 0;
    }
};

struct PickerState {
    HINSTANCE instance = nullptr;
    FrozenScreen screen;
    HWND background = nullptr;
    HWND lens = nullptr;

    POINT point{};        // Screen coordinates of the sampled pixel.
    POINT cursorClient{}; // The same point relative to the frozen image.
    bool finished = false;
    bool accepted = false;
    bool escapeDown = false;
    TargetColor picked{};

    int dpi = 96;
    int cell = 14;
    int pad = 12;
    int headerHeight = 30;
    int infoHeight = 48;
    int lensWidth = 0;
    int lensHeight = 0;
    int gridTop = 0;
    int infoTop = 0;
    int gridExtent = 0;

    RECT crosshairRect{};
    RECT hintRect{};
    std::wstring title;
    std::wstring hintText;

    HFONT headingFont = nullptr;
    HFONT bodyFont = nullptr;
    HFONT hintFont = nullptr;
    HBRUSH panelBrush = nullptr;
    HBRUSH hintBrush = nullptr;
    HPEN panelPen = nullptr;
    HPEN gridPen = nullptr;
    HPEN whitePen = nullptr;
    HPEN blackPen = nullptr;

    HDC lensBufferDc = nullptr;
    HBITMAP lensBufferBitmap = nullptr;
    HGDIOBJ lensBufferPrevious = nullptr;

    HDC gridDc = nullptr;
    HBITMAP gridBitmap = nullptr;
    HGDIOBJ gridPrevious = nullptr;
    std::uint32_t* gridBits = nullptr;

    ~PickerState() {
        if (gridDc) {
            if (gridPrevious) SelectObject(gridDc, gridPrevious);
            if (gridBitmap) DeleteObject(gridBitmap);
            DeleteDC(gridDc);
        }
        if (lensBufferDc) {
            if (lensBufferPrevious) SelectObject(lensBufferDc, lensBufferPrevious);
            if (lensBufferBitmap) DeleteObject(lensBufferBitmap);
            DeleteDC(lensBufferDc);
        }
        DeleteObject(headingFont);
        DeleteObject(bodyFont);
        DeleteObject(hintFont);
        DeleteObject(panelBrush);
        DeleteObject(hintBrush);
        DeleteObject(panelPen);
        DeleteObject(gridPen);
        DeleteObject(whitePen);
        DeleteObject(blackPen);
    }
};

int Scaled(const PickerState& state, int value) { return MulDiv(value, state.dpi, 96); }

HFONT MakeFont(int pixelHeight, int weight) {
    return CreateFontW(-std::max(8, pixelHeight), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

bool CaptureFrozenScreen(FrozenScreen& screen, std::string& error) {
    screen.originX = GetSystemMetrics(SM_XVIRTUALSCREEN);
    screen.originY = GetSystemMetrics(SM_YVIRTUALSCREEN);
    screen.width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    screen.height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (screen.width <= 0 || screen.height <= 0) {
        error = "the virtual desktop has no size";
        return false;
    }

    screen.dc = CreateCompatibleDC(nullptr);
    if (!screen.dc) {
        error = "could not create the frozen-screen drawing surface";
        return false;
    }

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = screen.width;
    info.bmiHeader.biHeight = -screen.height; // Negative height: top-down rows.
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* memory = nullptr;
    screen.bitmap = CreateDIBSection(screen.dc, &info, DIB_RGB_COLORS, &memory, nullptr, 0);
    if (!screen.bitmap || !memory) {
        screen.Release();
        error = "could not allocate the frozen-screen image";
        return false;
    }

    screen.previousBitmap = SelectObject(screen.dc, screen.bitmap);
    screen.pixels = static_cast<std::uint8_t*>(memory);
    std::memset(screen.pixels, 0, static_cast<std::size_t>(screen.width) *
                                       static_cast<std::size_t>(screen.height) * 4u);

    // The capture path is DXGI Desktop Duplication only: this is the same API
    // the scanner uses, so it also works for exclusive-fullscreen games where
    // GDI BitBlt can return a black image.
    if (!CaptureDesktopSnapshot(screen.originX, screen.originY, screen.width, screen.height,
                                screen.pixels, screen.width * 4, error)) {
        screen.Release();
        return false;
    }
    return true;
}

TargetColor SampleAt(const FrozenScreen& screen, int screenX, int screenY) {
    TargetColor color{};
    const int x = screenX - screen.originX;
    const int y = screenY - screen.originY;
    if (x < 0 || y < 0 || x >= screen.width || y >= screen.height || !screen.pixels) return color;

    const std::size_t index =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(screen.width) +
         static_cast<std::size_t>(x)) *
        4u;
    const std::uint8_t* pixel = screen.pixels + index;
    color.b = pixel[0];
    color.g = pixel[1];
    color.r = pixel[2];
    color.set = true;
    return color;
}

void ComputeMetrics(PickerState& state) {
    state.cell = std::max(8, Scaled(state, 14));
    state.pad = Scaled(state, 12);
    state.headerHeight = Scaled(state, 30);
    state.infoHeight = Scaled(state, 48);
    state.gridExtent = kGridSize * state.cell;
    state.lensWidth = state.pad * 2 + state.gridExtent;
    state.gridTop = state.pad + state.headerHeight;
    state.infoTop = state.gridTop + state.gridExtent + Scaled(state, 7);
    state.lensHeight = state.infoTop + state.infoHeight + state.pad;
}

bool CreateBuffer(const FrozenScreen& screen, int width, int height, HDC& dc, HBITMAP& bitmap,
                  HGDIOBJ& previous, std::uint32_t*& bits) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height; // Top-down, like the captured desktop.
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    dc = CreateCompatibleDC(screen.dc);
    if (!dc) return false;

    void* memory = nullptr;
    bitmap = CreateDIBSection(screen.dc, &info, DIB_RGB_COLORS, &memory, nullptr, 0);
    if (!bitmap || !memory) return false;

    previous = SelectObject(dc, bitmap);
    bits = static_cast<std::uint32_t*>(memory);
    return true;
}

bool InitialiseDrawing(PickerState& state) {
    ComputeMetrics(state);

    state.headingFont = MakeFont(Scaled(state, 18), FW_SEMIBOLD);
    state.bodyFont = MakeFont(Scaled(state, 13), FW_NORMAL);
    state.hintFont = MakeFont(Scaled(state, 14), FW_NORMAL);
    state.panelBrush = CreateSolidBrush(RGB(18, 20, 26));
    state.hintBrush = CreateSolidBrush(RGB(14, 16, 22));
    state.panelPen = CreatePen(PS_SOLID, 1, RGB(86, 140, 255));
    state.gridPen = CreatePen(PS_SOLID, 1, RGB(44, 49, 60));
    state.whitePen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
    state.blackPen = CreatePen(PS_SOLID, 1, RGB(0, 0, 0));

    if (!state.headingFont || !state.bodyFont || !state.hintFont || !state.panelBrush ||
        !state.hintBrush || !state.panelPen || !state.gridPen || !state.whitePen || !state.blackPen) {
        return false;
    }

    std::uint32_t* unusedLensBits = nullptr;
    if (!CreateBuffer(state.screen, state.lensWidth, state.lensHeight, state.lensBufferDc,
                      state.lensBufferBitmap, state.lensBufferPrevious, unusedLensBits)) {
        return false;
    }
    if (!CreateBuffer(state.screen, kGridSize, kGridSize, state.gridDc, state.gridBitmap,
                      state.gridPrevious, state.gridBits)) {
        return false;
    }
    return true;
}

void ComputeHint(PickerState& state) {
    state.hintText = state.title +
                     L"   |   Left click: pick   |   Right click / Esc: cancel   |   Arrow keys: nudge 1 px";

    HDC dc = state.screen.dc;
    const HGDIOBJ previousFont = SelectObject(dc, state.hintFont);
    SIZE textSize{};
    GetTextExtentPoint32W(dc, state.hintText.c_str(), static_cast<int>(state.hintText.size()), &textSize);
    SelectObject(dc, previousFont);

    const int padX = Scaled(state, 16);
    const int padY = Scaled(state, 9);
    const int margin = Scaled(state, 8);
    const int available = std::max(Scaled(state, 200), state.screen.width - margin * 2);
    const int width = std::min(static_cast<int>(textSize.cx) + padX * 2, available);
    const int height = static_cast<int>(textSize.cy) + padY * 2;
    const int top = Scaled(state, 18);
    const int left = std::clamp((state.screen.width - width) / 2, margin,
                                std::max(margin, state.screen.width - width - margin));
    state.hintRect = RECT{left, top, left + width, top + height};
}

RECT CrosshairRect(const PickerState& state) {
    const int half = Scaled(state, 9);
    RECT rect{state.cursorClient.x - half, state.cursorClient.y - half, state.cursorClient.x + half + 1,
              state.cursorClient.y + half + 1};
    InflateRect(&rect, 2, 2); // Cover the black outer outline and antialiasing.
    return rect;
}

void DrawHint(const PickerState& state, HDC dc) {
    FillRect(dc, &state.hintRect, state.hintBrush);

    const HGDIOBJ previousPen = SelectObject(dc, state.panelPen);
    const HGDIOBJ previousBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, state.hintRect.left, state.hintRect.top, state.hintRect.right, state.hintRect.bottom);
    SelectObject(dc, previousBrush);
    SelectObject(dc, previousPen);

    RECT textRect = state.hintRect;
    InflateRect(&textRect, -Scaled(state, 16), -Scaled(state, 9));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(238, 242, 250));
    const HGDIOBJ previousFont = SelectObject(dc, state.hintFont);
    DrawTextW(dc, state.hintText.c_str(), -1, &textRect,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, previousFont);
}

void DrawCrosshair(const PickerState& state, HDC dc) {
    const int half = Scaled(state, 9);
    const RECT bracket{state.cursorClient.x - half, state.cursorClient.y - half,
                       state.cursorClient.x + half + 1, state.cursorClient.y + half + 1};

    const HGDIOBJ previousBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    const HGDIOBJ previousPen = SelectObject(dc, state.blackPen);
    Rectangle(dc, bracket.left - 1, bracket.top - 1, bracket.right + 1, bracket.bottom + 1);
    SelectObject(dc, state.whitePen);
    Rectangle(dc, bracket.left, bracket.top, bracket.right, bracket.bottom);
    SelectObject(dc, previousPen);
    SelectObject(dc, previousBrush);
}

void PaintBackground(PickerState& state, HDC dc, const RECT& paintRect) {
    RECT copy = paintRect;
    if (copy.right <= copy.left || copy.bottom <= copy.top) return;

    BitBlt(dc, copy.left, copy.top, copy.right - copy.left, copy.bottom - copy.top, state.screen.dc,
           copy.left, copy.top, SRCCOPY);

    RECT intersection{};
    RECT hint = state.hintRect;
    if (IntersectRect(&intersection, &copy, &hint)) DrawHint(state, dc);

    RECT crosshair = state.crosshairRect;
    if (IntersectRect(&intersection, &copy, &crosshair)) DrawCrosshair(state, dc);
}

void PaintLens(PickerState& state, HDC target) {
    HDC dc = state.lensBufferDc;
    if (!dc) return;

    const RECT panel{0, 0, state.lensWidth, state.lensHeight};
    FillRect(dc, &panel, state.panelBrush);

    const TargetColor sample = SampleAt(state.screen, state.point.x, state.point.y);

    const int swatchSize = Scaled(state, 20);
    const int swatchTop = state.pad + (state.headerHeight - swatchSize) / 2;
    const RECT swatch{state.pad, swatchTop, state.pad + swatchSize, swatchTop + swatchSize};
    HBRUSH swatchBrush = CreateSolidBrush(RGB(sample.r, sample.g, sample.b));
    FillRect(dc, &swatch, swatchBrush);
    DeleteObject(swatchBrush);
    FrameRect(dc, &swatch, reinterpret_cast<HBRUSH>(GetStockObject(GRAY_BRUSH)));

    wchar_t hex[16]{};
    swprintf_s(hex, _countof(hex), L"#%02X%02X%02X", static_cast<unsigned>(sample.r),
               static_cast<unsigned>(sample.g), static_cast<unsigned>(sample.b));
    RECT header{swatch.right + Scaled(state, 10), state.pad, state.lensWidth - state.pad,
                state.pad + state.headerHeight};
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(245, 248, 255));
    HGDIOBJ previousFont = SelectObject(dc, state.headingFont);
    DrawTextW(dc, hex, -1, &header, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, previousFont);

    for (int gy = 0; gy < kGridSize; ++gy) {
        for (int gx = 0; gx < kGridSize; ++gx) {
            const TargetColor pixel =
                SampleAt(state.screen, state.point.x - kGridRadius + gx, state.point.y - kGridRadius + gy);
            const std::uint32_t value =
                pixel.set ? (static_cast<std::uint32_t>(pixel.r) << 16) |
                                (static_cast<std::uint32_t>(pixel.g) << 8) |
                                static_cast<std::uint32_t>(pixel.b)
                          : 0x00141619u;
            state.gridBits[gy * kGridSize + gx] = value;
        }
    }

    // GDI caches DIB bits, so flush direct writes before stretching them.
    GdiFlush();
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchBlt(dc, state.pad, state.gridTop, state.gridExtent, state.gridExtent, state.gridDc, 0, 0,
               kGridSize, kGridSize, SRCCOPY);

    const int gridLeft = state.pad;
    const int gridTop = state.gridTop;
    HGDIOBJ previousPen = SelectObject(dc, state.gridPen);
    for (int i = 1; i < kGridSize; ++i) {
        const int offset = i * state.cell;
        MoveToEx(dc, gridLeft + offset, gridTop, nullptr);
        LineTo(dc, gridLeft + offset, gridTop + state.gridExtent);
        MoveToEx(dc, gridLeft, gridTop + offset, nullptr);
        LineTo(dc, gridLeft + state.gridExtent, gridTop + offset);
    }
    SelectObject(dc, previousPen);

    const int center = kGridRadius * state.cell;
    const RECT centerCell{gridLeft + center, gridTop + center, gridLeft + center + state.cell,
                          gridTop + center + state.cell};
    HGDIOBJ previousBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    previousPen = SelectObject(dc, state.blackPen);
    Rectangle(dc, centerCell.left - 1, centerCell.top - 1, centerCell.right + 1, centerCell.bottom + 1);
    SelectObject(dc, state.whitePen);
    Rectangle(dc, centerCell.left, centerCell.top, centerCell.right, centerCell.bottom);
    SelectObject(dc, previousPen);
    SelectObject(dc, previousBrush);

    wchar_t rgbText[64]{};
    wchar_t positionText[64]{};
    swprintf_s(rgbText, _countof(rgbText), L"R %3u    G %3u    B %3u", static_cast<unsigned>(sample.r),
               static_cast<unsigned>(sample.g), static_cast<unsigned>(sample.b));
    swprintf_s(positionText, _countof(positionText), L"X %d    Y %d", state.point.x, state.point.y);

    RECT info{state.pad, state.infoTop, state.lensWidth - state.pad, state.infoTop + Scaled(state, 18)};
    previousFont = SelectObject(dc, state.bodyFont);
    SetTextColor(dc, RGB(238, 242, 250));
    DrawTextW(dc, rgbText, -1, &info, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    info.top += Scaled(state, 20);
    info.bottom = info.top + Scaled(state, 18);
    SetTextColor(dc, RGB(145, 156, 178));
    DrawTextW(dc, positionText, -1, &info, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, previousFont);

    previousPen = SelectObject(dc, state.panelPen);
    previousBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, panel.left, panel.top, panel.right, panel.bottom);
    SelectObject(dc, previousBrush);
    SelectObject(dc, previousPen);

    BitBlt(target, 0, 0, state.lensWidth, state.lensHeight, dc, 0, 0, SRCCOPY);
}

void RefreshLens(PickerState& state) {
    if (!state.lens) return;

    const int gap = Scaled(state, 22);
    int x = state.cursorClient.x + gap;
    int y = state.cursorClient.y + gap;
    if (x + state.lensWidth > state.screen.width) x = state.cursorClient.x - gap - state.lensWidth;
    if (y + state.lensHeight > state.screen.height) y = state.cursorClient.y - gap - state.lensHeight;
    x = std::clamp(x, 0, std::max(0, state.screen.width - state.lensWidth));
    y = std::clamp(y, 0, std::max(0, state.screen.height - state.lensHeight));

    SetWindowPos(state.lens, HWND_TOPMOST, state.screen.originX + x, state.screen.originY + y,
                 state.lensWidth, state.lensHeight, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(state.lens, nullptr, FALSE);
    UpdateWindow(state.lens);
}

void UpdateSelection(PickerState& state) {
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;

    cursor.x = std::clamp(static_cast<int>(cursor.x), state.screen.originX,
                          state.screen.originX + state.screen.width - 1);
    cursor.y = std::clamp(static_cast<int>(cursor.y), state.screen.originY,
                          state.screen.originY + state.screen.height - 1);

    const RECT previous = state.crosshairRect;
    state.point = cursor;
    state.cursorClient = POINT{cursor.x - state.screen.originX, cursor.y - state.screen.originY};
    state.crosshairRect = CrosshairRect(state);

    RECT dirty{};
    if (previous.right > previous.left && previous.bottom > previous.top) {
        UnionRect(&dirty, &previous, &state.crosshairRect);
    } else {
        dirty = state.crosshairRect;
    }
    InflateRect(&dirty, 2, 2);
    if (state.background) {
        InvalidateRect(state.background, &dirty, FALSE);
    }
    RefreshLens(state);
}

void NudgeCursor(const PickerState& state, int dx, int dy) {
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;
    const int x = std::clamp(static_cast<int>(cursor.x) + dx, state.screen.originX,
                             state.screen.originX + state.screen.width - 1);
    const int y = std::clamp(static_cast<int>(cursor.y) + dy, state.screen.originY,
                             state.screen.originY + state.screen.height - 1);
    SetCursorPos(x, y);
}

void Finish(PickerState& state, bool accept) {
    if (state.finished) return;

    if (accept) {
        const TargetColor color = SampleAt(state.screen, state.point.x, state.point.y);
        if (color.set) {
            state.picked = color;
            state.accepted = true;
        }
    }
    state.finished = true;
    if (state.background) {
        // Wake the modal GetMessage loop so it can clean up.
        PostMessageW(state.background, kFinishedMessage, 0, 0);
    }
}

void ForceForeground(HWND window) {
    const HWND foreground = GetForegroundWindow();
    const DWORD foregroundThread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const DWORD currentThread = GetCurrentThreadId();
    bool attached = false;
    if (foregroundThread && foregroundThread != currentThread) {
        attached = AttachThreadInput(currentThread, foregroundThread, TRUE) != FALSE;
    }

    SetForegroundWindow(window);
    BringWindowToTop(window);
    SetActiveWindow(window);
    SetFocus(window);

    if (attached) AttachThreadInput(currentThread, foregroundThread, FALSE);
}

LRESULT CALLBACK BackgroundProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    (void)lParam;
    PickerState* state = reinterpret_cast<PickerState*>(GetWindowLongPtrW(window, GWLP_USERDATA));

    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_SETCURSOR:
        SetCursor(nullptr);
        return TRUE;
    case WM_MOUSEMOVE:
        if (state && !state->finished) UpdateSelection(*state);
        return 0;
    case WM_LBUTTONDOWN:
        if (state) Finish(*state, true);
        return 0;
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        if (state) Finish(*state, false);
        return 0;
    case WM_KEYDOWN:
        if (!state) return 0;
        switch (static_cast<int>(wParam)) {
        case VK_ESCAPE:
            Finish(*state, false);
            return 0;
        case VK_RETURN:
            Finish(*state, true);
            return 0;
        case VK_LEFT:
            NudgeCursor(*state, -1, 0);
            UpdateSelection(*state);
            return 0;
        case VK_RIGHT:
            NudgeCursor(*state, 1, 0);
            UpdateSelection(*state);
            return 0;
        case VK_UP:
            NudgeCursor(*state, 0, -1);
            UpdateSelection(*state);
            return 0;
        case VK_DOWN:
            NudgeCursor(*state, 0, 1);
            UpdateSelection(*state);
            return 0;
        default:
            return 0;
        }
    case WM_TIMER:
        if (state && wParam == kEscapeTimer) {
            // Poll Esc as well: a foreground game can keep keyboard focus even
            // after the picker is shown, but mouse capture still works.
            const bool down = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
            if (down && !state->escapeDown) Finish(*state, false);
            state->escapeDown = down;
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (state && !state->finished) Finish(*state, false);
        return 0;
    case WM_CLOSE:
        if (state) Finish(*state, false);
        return 0;
    case WM_DESTROY:
        if (state) state->finished = true;
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        if (state) PaintBackground(*state, dc, paint.rcPaint);
        EndPaint(window, &paint);
        return 0;
    }
    case kFinishedMessage:
        return 0;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

LRESULT CALLBACK LensProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    (void)wParam;
    (void)lParam;
    PickerState* state = reinterpret_cast<PickerState*>(GetWindowLongPtrW(window, GWLP_USERDATA));

    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_SETCURSOR:
        SetCursor(nullptr);
        return TRUE;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        if (state) PaintLens(*state, dc);
        EndPaint(window, &paint);
        return 0;
    }
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

bool RegisterPickerClasses(HINSTANCE instance) {
    WNDCLASSEXW background{};
    background.cbSize = sizeof(background);
    background.lpfnWndProc = &BackgroundProc;
    background.hInstance = instance;
    background.lpszClassName = kBackgroundClass;
    if (!RegisterClassExW(&background) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    WNDCLASSEXW lens{};
    lens.cbSize = sizeof(lens);
    lens.lpfnWndProc = &LensProc;
    lens.hInstance = instance;
    lens.lpszClassName = kLensClass;
    if (!RegisterClassExW(&lens) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    return true;
}

bool InitialisePicker(PickerState& state, HINSTANCE instance, std::string& error) {
    state.instance = instance;

    if (!RegisterPickerClasses(instance)) {
        error = "could not register the picker window";
        return false;
    }

    state.background =
        CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kBackgroundClass, PM_PICKER_TITLE,
                        WS_POPUP, state.screen.originX, state.screen.originY, state.screen.width,
                        state.screen.height, nullptr, nullptr, instance, nullptr);
    if (!state.background) {
        error = "could not create the picker window";
        return false;
    }
    SetWindowLongPtrW(state.background, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));

    const UINT windowDpi = GetDpiForWindow(state.background);
    state.dpi = std::clamp(static_cast<int>(windowDpi == 0 ? 96 : windowDpi), 72, 288);

    if (!InitialiseDrawing(state)) {
        error = "could not create the picker drawing surfaces";
        return false;
    }
    ComputeHint(state);

    state.lens = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                                 kLensClass, L"", WS_POPUP, 0, 0, state.lensWidth, state.lensHeight,
                                 state.background, nullptr, instance, nullptr);
    if (!state.lens) {
        error = "could not create the magnifier window";
        return false;
    }
    SetWindowLongPtrW(state.lens, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));

    POINT cursor{};
    if (GetCursorPos(&cursor)) {
        cursor.x = std::clamp(static_cast<int>(cursor.x), state.screen.originX,
                              state.screen.originX + state.screen.width - 1);
        cursor.y = std::clamp(static_cast<int>(cursor.y), state.screen.originY,
                              state.screen.originY + state.screen.height - 1);
    } else {
        cursor = POINT{state.screen.originX + state.screen.width / 2,
                       state.screen.originY + state.screen.height / 2};
    }
    state.point = cursor;
    state.cursorClient = POINT{cursor.x - state.screen.originX, cursor.y - state.screen.originY};
    state.crosshairRect = CrosshairRect(state);
    return true;
}

} // namespace

bool PickScreenColor(HINSTANCE instance, int targetSlot, TargetColor& picked, std::string& error) {
    PickerState state;
    state.title = L"Target Color " + std::to_wstring(targetSlot + 1);
    error.clear();

    if (!CaptureFrozenScreen(state.screen, error)) return false;
    if (!InitialisePicker(state, instance, error)) {
        if (state.lens) DestroyWindow(state.lens);
        if (state.background) DestroyWindow(state.background);
        UnregisterClassW(kLensClass, instance);
        UnregisterClassW(kBackgroundClass, instance);
        return false;
    }

    ShowWindow(state.background, SW_SHOW);
    ForceForeground(state.background);
    SetCapture(state.background);
    SetFocus(state.background);
    ShowCursor(FALSE);
    SetCursor(nullptr);
    SetTimer(state.background, kEscapeTimer, 25, nullptr);

    UpdateSelection(state);
    UpdateWindow(state.background);

    bool quitAfter = false;
    MSG message{};
    for (;;) {
        const BOOL fetched = GetMessageW(&message, nullptr, 0, 0);
        if (fetched == 0) {
            quitAfter = true;
            break;
        }
        if (fetched == -1) {
            error = "the picker message loop failed";
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
        if (state.finished) break;
    }

    state.finished = true;
    if (state.background) KillTimer(state.background, kEscapeTimer);
    if (state.background && GetCapture() == state.background) ReleaseCapture();
    ShowCursor(TRUE);
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));

    if (state.lens) {
        DestroyWindow(state.lens);
        state.lens = nullptr;
    }
    if (state.background) {
        DestroyWindow(state.background);
        state.background = nullptr;
    }
    UnregisterClassW(kLensClass, instance);
    UnregisterClassW(kBackgroundClass, instance);

    if (quitAfter) PostQuitMessage(static_cast<int>(message.wParam));

    if (state.accepted) {
        picked = state.picked;
        return true;
    }
    return false;
}

} // namespace pm
