#include "ScreenCapture.h"

#include <cstdio>

namespace pm {
namespace {

std::string HResultText(const char* what, HRESULT hr) {
    char buffer[192]{};
    std::snprintf(buffer, sizeof(buffer), "%s (HRESULT 0x%08lX).", what, static_cast<unsigned long>(hr));
    return buffer;
}

} // namespace

ScreenCapture::~ScreenCapture() { Reset(); }

void ScreenCapture::Reset() {
    if (mapped_ && context_ && staging_) {
        context_->Unmap(staging_.Get(), 0);
    }
    mapped_ = false;
    staging_.Reset();
    duplication_.Reset();
    context_.Reset();
    device_.Reset();
    outputRect_ = RECT{0, 0, 0, 0};
    stageWidth_ = 0;
    stageHeight_ = 0;
}

bool ScreenCapture::EnsureStaging(int width, int height, std::string& error) {
    if (staging_ && width == stageWidth_ && height == stageHeight_) return true;

    if (mapped_ && context_ && staging_) {
        context_->Unmap(staging_.Get(), 0);
        mapped_ = false;
    }
    staging_.Reset();

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(width);
    desc.Height = static_cast<UINT>(height);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    const HRESULT hr = device_->CreateTexture2D(&desc, nullptr, staging_.GetAddressOf());
    if (FAILED(hr)) {
        error = HResultText("Cannot create the CPU staging texture", hr);
        return false;
    }
    stageWidth_ = width;
    stageHeight_ = height;
    return true;
}

bool ScreenCapture::Initialize(const RECT& box, std::string& error) {
    error.clear();
    Reset();

    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()));
    if (FAILED(hr)) {
        error = HResultText("CreateDXGIFactory1 failed", hr);
        return false;
    }

    // Pick the output with the largest overlap with the scan box. The device is
    // then created on that output's adapter so DuplicateOutput is valid even on
    // multi-GPU laptops.
    Microsoft::WRL::ComPtr<IDXGIAdapter1> bestAdapter;
    Microsoft::WRL::ComPtr<IDXGIOutput> bestOutput;
    RECT bestRect{};
    long long bestArea = 0;

    for (UINT adapterIndex = 0;; ++adapterIndex) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(adapterIndex, adapter.GetAddressOf()) == DXGI_ERROR_NOT_FOUND) break;

        for (UINT outputIndex = 0;; ++outputIndex) {
            Microsoft::WRL::ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(outputIndex, output.GetAddressOf()) == DXGI_ERROR_NOT_FOUND) break;

            DXGI_OUTPUT_DESC desc{};
            if (FAILED(output->GetDesc(&desc)) || !desc.AttachedToDesktop) continue;

            RECT intersection{};
            if (!IntersectRect(&intersection, &desc.DesktopCoordinates, &box)) continue;

            const long long area = static_cast<long long>(BoxWidth(intersection)) * BoxHeight(intersection);
            if (area > bestArea) {
                bestArea = area;
                bestAdapter = adapter;
                bestOutput = output;
                bestRect = desc.DesktopCoordinates;
            }
        }
    }

    if (!bestAdapter || !bestOutput) {
        error = "The scan box does not intersect any attached display.";
        return false;
    }

    hr = D3D11CreateDevice(bestAdapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                           D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                           device_.GetAddressOf(), nullptr, context_.GetAddressOf());
    if (FAILED(hr)) {
        error = HResultText("D3D11CreateDevice failed", hr);
        Reset();
        return false;
    }

    Microsoft::WRL::ComPtr<IDXGIOutput1> output1;
    hr = bestOutput.As(&output1);
    if (FAILED(hr)) {
        error = HResultText("IDXGIOutput1 is unavailable", hr);
        Reset();
        return false;
    }

    // DuplicateOutput owns the display's frame queue. Access is lost whenever
    // the desktop switches (secure desktop, resolution change); the engine
    // recreates it on demand.
    hr = output1->DuplicateOutput(device_.Get(), duplication_.GetAddressOf());
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_UNSUPPORTED) {
            error = "Desktop Duplication is not supported on this display/driver (DXGI_ERROR_UNSUPPORTED).";
        } else if (hr == E_ACCESSDENIED) {
            error = "Desktop Duplication access denied (secure desktop or protected content).";
        } else {
            error = HResultText("IDXGIOutput1::DuplicateOutput failed", hr);
        }
        Reset();
        return false;
    }

    outputRect_ = bestRect;

    RECT clip{};
    if (!IntersectRect(&clip, &box, &outputRect_)) {
        error = "The scan box does not overlap the selected display.";
        Reset();
        return false;
    }
    return EnsureStaging(BoxWidth(clip), BoxHeight(clip), error);
}

CaptureState ScreenCapture::Acquire(const RECT& box, FrameView& view, std::string& error) {
    view = FrameView{};
    error.clear();

    if (!duplication_) {
        if (!Initialize(box, error)) return CaptureState::Error;
    }

    RECT clip{};
    if (!IntersectRect(&clip, &box, &outputRect_) || BoxWidth(clip) <= 0 || BoxHeight(clip) <= 0) {
        Reset();
        error = "The scan box no longer intersects the captured display.";
        return CaptureState::Error;
    }

    if (!EnsureStaging(BoxWidth(clip), BoxHeight(clip), error)) {
        Reset();
        return CaptureState::Error;
    }

    if (mapped_ && context_ && staging_) {
        context_->Unmap(staging_.Get(), 0);
        mapped_ = false;
    }

    DXGI_OUTDUPL_FRAME_INFO frameInfo{};
    Microsoft::WRL::ComPtr<IDXGIResource> resource;
    HRESULT hr = duplication_->AcquireNextFrame(kAcquireTimeoutMs, &frameInfo, resource.GetAddressOf());
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) return CaptureState::NoFrame;
    if (FAILED(hr)) {
        Reset();
        if (hr == DXGI_ERROR_ACCESS_LOST) {
            error = "Desktop duplication access lost (display change or secure desktop); reconnecting.";
        } else {
            error = HResultText("AcquireNextFrame failed", hr);
        }
        return CaptureState::Lost;
    }

    // Pointer-only updates contain no new desktop pixels. Skipping them avoids
    // copying, mapping and scanning a frame when only the cursor moved.
    if (frameInfo.LastPresentTime.QuadPart == 0 && frameInfo.AccumulatedFrames == 0) {
        duplication_->ReleaseFrame();
        return CaptureState::NoFrame;
    }

    Microsoft::WRL::ComPtr<ID3D11Texture2D> desktopTexture;
    hr = resource.As(&desktopTexture);
    if (FAILED(hr)) {
        duplication_->ReleaseFrame();
        Reset();
        error = HResultText("Acquired frame is not a D3D11 texture", hr);
        return CaptureState::Lost;
    }

    D3D11_BOX sourceBox{};
    sourceBox.left = static_cast<UINT>(clip.left - outputRect_.left);
    sourceBox.top = static_cast<UINT>(clip.top - outputRect_.top);
    sourceBox.front = 0;
    sourceBox.right = sourceBox.left + static_cast<UINT>(BoxWidth(clip));
    sourceBox.bottom = sourceBox.top + static_cast<UINT>(BoxHeight(clip));
    sourceBox.back = 1;

    // Copy only the box region: at 4K the full desktop is ~33 MB per frame,
    // while a 500x380 box is under 1 MB.
    context_->CopySubresourceRegion(staging_.Get(), 0, 0, 0, 0, desktopTexture.Get(), 0, &sourceBox);
    duplication_->ReleaseFrame();

    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        error = HResultText("Map on the staging texture failed", hr);
        return CaptureState::Error;
    }

    mapped_ = true;
    view.pixels = static_cast<const std::uint8_t*>(mapped.pData);
    view.width = BoxWidth(clip);
    view.height = BoxHeight(clip);
    view.stride = static_cast<int>(mapped.RowPitch);
    return CaptureState::Frame;
}

void ScreenCapture::EndFrame() {
    if (mapped_ && context_ && staging_) {
        context_->Unmap(staging_.Get(), 0);
    }
    mapped_ = false;
}

} // namespace pm
