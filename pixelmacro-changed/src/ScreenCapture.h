#pragma once

#include "Types.h"
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <cstdint>
#include <string>

namespace pm {

struct FrameView {
    const std::uint8_t* pixels = nullptr; // BGRA8
    int width = 0;
    int height = 0;
    int stride = 0;
};

enum class CaptureState { Frame, NoFrame, Lost, Error };

// Desktops are captured with the DXGI Desktop Duplication API only (no GDI).
// Only the scan-box area is copied to a small staging texture each frame.
class ScreenCapture {
public:
    ScreenCapture() = default;
    ~ScreenCapture();

    ScreenCapture(const ScreenCapture&) = delete;
    ScreenCapture& operator=(const ScreenCapture&) = delete;

    CaptureState Acquire(const RECT& box, FrameView& view, std::string& error);
    void EndFrame();
    void Reset();

private:
    bool Initialize(const RECT& box, std::string& error);
    bool EnsureStaging(int width, int height, std::string& error);

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGIOutputDuplication> duplication_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging_;
    RECT outputRect_{};
    int stageWidth_ = 0;
    int stageHeight_ = 0;
    bool mapped_ = false;
};

} // namespace pm
