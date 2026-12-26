#pragma once

#include <windows.h>

namespace pm {

// One topmost, click-through, per-pixel alpha layered window that draws the
// scan box outline just OUTSIDE the captured area (so the outline can never be
// sampled as a target colour). Supports a live colour, thickness and corner
// roundness (0 = sharp rectangle, 100 = full circle/ellipse).
class ScanBoxOverlay {
public:
    bool Initialize(HINSTANCE instance);
    void Update(const RECT& box, COLORREF colour, int thickness, int roundness);
    void SetVisible(bool visible);
    bool Visible() const { return visible_; }
    void Shutdown();

private:
    static LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void Redraw();
    void Hide();

    HWND window_ = nullptr;
    RECT box_{};
    COLORREF colour_ = RGB(255, 40, 40);
    int thickness_ = 2;
    int roundness_ = 0;
    bool visible_ = false;
    bool initialized_ = false;
    ULONG_PTR gdiplusToken_ = 0;
    bool gdiplusReady_ = false;
};

// The Wall Color Analyzer box: a topmost layered window over the game that
// draws a red frame with 8 obvious white handles (4 corners, 4 edges). The
// user can drag the frame to move it and drag a handle to resize it; clicks
// inside the frame pass through to the game. Only the frame and handles take
// the mouse. The box rectangle is kept in screen pixels.
class AnalyzerBoxOverlay {
public:
    bool Initialize(HINSTANCE instance);
    void Update(const RECT& box, float scale, COLORREF colour, int thickness);
    void SetVisible(bool visible);
    bool Visible() const { return visible_; }
    const RECT& Box() const { return box_; }
    void Shutdown();

private:
    static LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void Redraw();
    void Hide();
    void SyncWindowAndRedraw();
    int HandleSize() const;
    int HitZone(POINT screenPoint) const; // 0 none, 1 move, 2..9 handles (TL,T,TR,R,BR,B,BL,L)
    void SetCursorForZone(int zone, HWND window);

    HWND window_ = nullptr;
    RECT box_{};
    COLORREF colour_ = RGB(255, 40, 40);
    int thickness_ = 3;
    float scale_ = 1.0f;
    bool visible_ = false;
    bool initialized_ = false;
    int margin_ = 16;
    int dragZone_ = 0;
    bool dragging_ = false;
    POINT dragStartCursor_{};
    RECT dragStartBox_{};
    ULONG_PTR gdiplusToken_ = 0;
    bool gdiplusReady_ = false;
};

} // namespace pm
