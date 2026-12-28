#include "DxgiSnapshot.h"

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace pm {
namespace {

using Microsoft::WRL::ComPtr;

// Keeps the duplication frame acquired until the staged copy has actually been
// mapped, then always releases it (including early-error returns).
struct FrameReleaseGuard {
    IDXGIOutputDuplication* duplication = nullptr;

    ~FrameReleaseGuard() {
        if (duplication) duplication->ReleaseFrame();
    }
};

std::string HResultText(const char* what, HRESULT hr) {
    char buffer[192]{};
    std::snprintf(buffer, sizeof(buffer), "%s (HRESULT 0x%08lX).", what,
                  static_cast<unsigned long>(hr));
    return buffer;
}

bool IsSupportedFormat(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        return true;
    default:
        return false;
    }
}

// Converts a desktop pixel coordinate into the corresponding pixel in the
// duplicated surface. DDA returns the surface unrotated for portrait displays,
// so quarter turns swap the coordinate axes.
void MapSourcePixel(int dx, int dy, int sourceWidth, int sourceHeight, DXGI_MODE_ROTATION rotation,
                    int& sx, int& sy) {
    switch (rotation) {
    case DXGI_MODE_ROTATION_ROTATE90:
        sx = dy;
        sy = sourceHeight - 1 - dx;
        break;
    case DXGI_MODE_ROTATION_ROTATE180:
        sx = sourceWidth - 1 - dx;
        sy = sourceHeight - 1 - dy;
        break;
    case DXGI_MODE_ROTATION_ROTATE270:
        sx = sourceWidth - 1 - dy;
        sy = dx;
        break;
    default:
        sx = dx;
        sy = dy;
        break;
    }
}

std::uint8_t ToByte10(std::uint32_t value) {
    return static_cast<std::uint8_t>((value * 255u + 511u) / 1023u);
}

void StoreBgraPixel(DXGI_FORMAT format, const std::uint8_t* source, std::uint8_t* destination) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        destination[0] = source[2];
        destination[1] = source[1];
        destination[2] = source[0];
        break;
    case DXGI_FORMAT_R10G10B10A2_UNORM: {
        std::uint32_t value = 0;
        std::memcpy(&value, source, sizeof(value));
        destination[0] = ToByte10(value & 0x3FFu);
        destination[1] = ToByte10((value >> 10) & 0x3FFu);
        destination[2] = ToByte10((value >> 20) & 0x3FFu);
        break;
    }
    default:
        destination[0] = source[0];
        destination[1] = source[1];
        destination[2] = source[2];
        break;
    }
    destination[3] = 255;
}

bool CaptureOutput(IDXGIAdapter1* adapter, IDXGIOutput* output, const DXGI_OUTPUT_DESC& outputDesc,
                   int originX, int originY, int bufferWidth, int bufferHeight, std::uint8_t* pixels,
                   int stride, std::string& error) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    HRESULT hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                   D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                                   device.GetAddressOf(), nullptr, context.GetAddressOf());
    if (FAILED(hr)) {
        error = HResultText("D3D11CreateDevice failed", hr);
        return false;
    }

    ComPtr<IDXGIOutput1> output1;
    hr = output->QueryInterface(IID_PPV_ARGS(output1.GetAddressOf()));
    if (FAILED(hr)) {
        error = HResultText("IDXGIOutput1 is unavailable", hr);
        return false;
    }

    // DuplicateOutput1 asks DXGI for BGRA8 directly, which avoids format
    // conversion on normal SDR desktops. Older drivers get the standard path.
    ComPtr<IDXGIOutputDuplication> duplication;
    ComPtr<IDXGIOutput5> output5;
    hr = output1.As(&output5);
    if (SUCCEEDED(hr)) {
        const DXGI_FORMAT format = DXGI_FORMAT_B8G8R8A8_UNORM;
        hr = output5->DuplicateOutput1(device.Get(), 0, 1, &format, duplication.GetAddressOf());
        if (FAILED(hr)) duplication.Reset();
    }
    if (!duplication) {
        hr = output1->DuplicateOutput(device.Get(), duplication.GetAddressOf());
    }
    if (!duplication) {
        if (hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE) {
            error = "DXGI Desktop Duplication is busy (another capture client is using the display).";
        } else if (hr == E_ACCESSDENIED) {
            error = "DXGI Desktop Duplication access denied (secure desktop or protected content).";
        } else if (hr == DXGI_ERROR_UNSUPPORTED) {
            error = "DXGI Desktop Duplication is not supported on this display/driver.";
        } else {
            error = HResultText("IDXGIOutput1::DuplicateOutput failed", hr);
        }
        return false;
    }

    // A static desktop may not deliver its first frame immediately, so wait
    // briefly instead of treating one timeout as a capture failure.
    ComPtr<ID3D11Texture2D> texture;
    const ULONGLONG deadline = GetTickCount64() + 900;
    for (;;) {
        DXGI_OUTDUPL_FRAME_INFO frameInfo{};
        ComPtr<IDXGIResource> resource;
        hr = duplication->AcquireNextFrame(100, &frameInfo, resource.GetAddressOf());
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
            if (GetTickCount64() >= deadline) {
                error = "Timed out waiting for a DXGI desktop frame.";
                return false;
            }
            continue;
        }
        if (FAILED(hr)) {
            if (hr == DXGI_ERROR_ACCESS_LOST) {
                error = "DXGI Desktop Duplication access was lost during a display change.";
            } else {
                error = HResultText("IDXGIOutputDuplication::AcquireNextFrame failed", hr);
            }
            return false;
        }
        // A pointer-only update has a zero LastPresentTime and can carry a
        // black desktop texture. Waiting for one of these was why a fresh
        // duplication could produce an all-black snapshot.
        if (frameInfo.LastPresentTime.QuadPart == 0 && frameInfo.AccumulatedFrames == 0) {
            duplication->ReleaseFrame();
            if (GetTickCount64() >= deadline) {
                error = "Timed out waiting for a DXGI desktop frame (only pointer updates arrived).";
                return false;
            }
            continue;
        }

        hr = resource.As(&texture);
        if (FAILED(hr)) {
            duplication->ReleaseFrame();
            error = HResultText("The acquired DXGI frame is not a D3D11 texture", hr);
            return false;
        }
        break;
    }

    FrameReleaseGuard frameGuard{duplication.Get()};
    (void)frameGuard;

    D3D11_TEXTURE2D_DESC sourceDesc{};
    texture->GetDesc(&sourceDesc);
    if (!IsSupportedFormat(sourceDesc.Format)) {
        error = "The display uses unsupported DXGI format " +
                std::to_string(static_cast<int>(sourceDesc.Format)) + ".";
        return false;
    }

    D3D11_TEXTURE2D_DESC stagingDesc = sourceDesc;
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags = 0;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    stagingDesc.MiscFlags = 0;

    ComPtr<ID3D11Texture2D> staging;
    hr = device->CreateTexture2D(&stagingDesc, nullptr, staging.GetAddressOf());
    if (FAILED(hr)) {
        error = HResultText("Cannot create the DXGI staging texture", hr);
        return false;
    }

    context->CopyResource(staging.Get(), texture.Get());

    // Map while the frame is still held so the GPU copy is guaranteed to have
    // completed before ReleaseFrame lets DXGI recycle the desktop texture.
    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        error = HResultText("Cannot map the DXGI staging texture", hr);
        return false;
    }

    const RECT desktop = outputDesc.DesktopCoordinates;
    const int desktopWidth = static_cast<int>(desktop.right - desktop.left);
    const int desktopHeight = static_cast<int>(desktop.bottom - desktop.top);
    const int sourceWidth = static_cast<int>(sourceDesc.Width);
    const int sourceHeight = static_cast<int>(sourceDesc.Height);

    // For a portrait display the duplicated surface is normally unrotated, so
    // its dimensions are swapped relative to the desktop rectangle. If the
    // driver already returns a rotated surface, use it directly.
    const bool quarterTurn = outputDesc.Rotation == DXGI_MODE_ROTATION_ROTATE90 ||
                             outputDesc.Rotation == DXGI_MODE_ROTATION_ROTATE270;
    DXGI_MODE_ROTATION rotation = outputDesc.Rotation;
    if (rotation == DXGI_MODE_ROTATION_UNSPECIFIED) rotation = DXGI_MODE_ROTATION_IDENTITY;
    if (quarterTurn && sourceWidth == desktopWidth && sourceHeight == desktopHeight) {
        rotation = DXGI_MODE_ROTATION_IDENTITY;
    }

    const int destinationLeft = static_cast<int>(desktop.left) - originX;
    const int destinationTop = static_cast<int>(desktop.top) - originY;
    const int xBegin = std::max(0, -destinationLeft);
    const int xEnd = std::min(desktopWidth, bufferWidth - destinationLeft);
    const int yBegin = std::max(0, -destinationTop);
    const int yEnd = std::min(desktopHeight, bufferHeight - destinationTop);

    if (xBegin < xEnd && yBegin < yEnd) {
        const auto* sourceBase = static_cast<const std::uint8_t*>(mapped.pData);
        const int sourcePitch = static_cast<int>(mapped.RowPitch);
        // v1.8.8: fast copy for the normal landscape BGRA8 desktop (no
        // rotation). One memcpy per row instead of a per-pixel loop keeps the
        // CPU low while a wall scan runs. The scan reads only the RGB bytes.
        const bool plainBgra = rotation == DXGI_MODE_ROTATION_IDENTITY &&
                               sourceWidth == desktopWidth && sourceHeight == desktopHeight &&
                               (sourceDesc.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
                                sourceDesc.Format == DXGI_FORMAT_B8G8R8X8_UNORM ||
                                sourceDesc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB);
        if (plainBgra) {
            for (int dy = yBegin; dy < yEnd; ++dy) {
                const std::uint8_t* sourceRow = sourceBase + static_cast<std::size_t>(dy) *
                                                               static_cast<std::size_t>(sourcePitch) +
                                                static_cast<std::size_t>(xBegin) * 4u;
                std::uint8_t* destinationRow =
                    pixels + static_cast<std::size_t>(destinationTop + dy) * static_cast<std::size_t>(stride) +
                    static_cast<std::size_t>(destinationLeft + xBegin) * 4u;
                std::memcpy(destinationRow, sourceRow, static_cast<std::size_t>(xEnd - xBegin) * 4u);
            }
            context->Unmap(staging.Get(), 0);
            return true;
        }
        for (int dy = yBegin; dy < yEnd; ++dy) {
            std::uint8_t* destinationRow =
                pixels + static_cast<std::size_t>(destinationTop + dy) * static_cast<std::size_t>(stride);
            for (int dx = xBegin; dx < xEnd; ++dx) {
                int sourceX = 0;
                int sourceY = 0;
                MapSourcePixel(dx, dy, sourceWidth, sourceHeight, rotation, sourceX, sourceY);
                if (sourceX < 0 || sourceY < 0 || sourceX >= sourceWidth || sourceY >= sourceHeight) {
                    continue;
                }
                const std::uint8_t* sourcePixel =
                    sourceBase + static_cast<std::size_t>(sourceY) * static_cast<std::size_t>(sourcePitch) +
                    static_cast<std::size_t>(sourceX) * 4u;
                std::uint8_t* destinationPixel =
                    destinationRow +
                    static_cast<std::size_t>(destinationLeft + dx) * 4u;
                StoreBgraPixel(sourceDesc.Format, sourcePixel, destinationPixel);
            }
        }
    }

    context->Unmap(staging.Get(), 0);
    return true;
}

} // namespace

bool CaptureDesktopSnapshot(int originX, int originY, int width, int height, std::uint8_t* pixels,
                            int stride, std::string& error) {
    error.clear();
    if (!pixels || width <= 0 || height <= 0 || stride < width * 4) {
        error = "The desktop snapshot buffer is invalid.";
        return false;
    }

    ComPtr<IDXGIFactory1> factory;
    HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()));
    if (FAILED(hr)) {
        error = HResultText("CreateDXGIFactory1 failed", hr);
        return false;
    }

    const RECT bufferRect{originX, originY, originX + width, originY + height};
    int capturedCount = 0;
    std::string firstError;

    for (UINT adapterIndex = 0;; ++adapterIndex) {
        ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(adapterIndex, adapter.GetAddressOf()) == DXGI_ERROR_NOT_FOUND) break;

        for (UINT outputIndex = 0;; ++outputIndex) {
            ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(outputIndex, output.GetAddressOf()) == DXGI_ERROR_NOT_FOUND) break;

            DXGI_OUTPUT_DESC outputDesc{};
            if (FAILED(output->GetDesc(&outputDesc)) || !outputDesc.AttachedToDesktop) continue;

            const RECT desktop = outputDesc.DesktopCoordinates;
            if (desktop.right <= desktop.left || desktop.bottom <= desktop.top) continue;

            RECT overlap{};
            if (!IntersectRect(&overlap, &desktop, &bufferRect)) continue;

            std::string outputError;
            if (CaptureOutput(adapter.Get(), output.Get(), outputDesc, originX, originY, width, height,
                              pixels, stride, outputError)) {
                ++capturedCount;
            } else if (firstError.empty()) {
                firstError = outputError;
            }
        }
    }

    if (capturedCount == 0) {
        error = firstError.empty() ? "DXGI Desktop Duplication found no display to capture." : firstError;
        return false;
    }
    return true;
}

} // namespace pm
