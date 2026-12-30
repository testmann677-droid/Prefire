#pragma once

#include "ScreenCapture.h"
#include "Types.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <windows.h>

namespace pm {

// Test-only frame source (used by --bench). When set, the engine takes frames
// from this source instead of DXGI Desktop Duplication. The engine loop, the
// state machine and the click injection stay exactly the same.
class FrameSource {
public:
    virtual ~FrameSource() = default;
    virtual CaptureState Acquire(const RECT& box, FrameView& view, std::string& error) = 0;
    virtual void EndFrame() = 0;
    virtual void Reset() = 0;
};

// Pass nullptr to return to the real desktop capture. Call before Start().
void SetFrameSource(FrameSource* source);

// Owns the dedicated capture/scan thread and the armed/miss state machine.
class MacroEngine {
public:
    MacroEngine() = default;
    ~MacroEngine();

    MacroEngine(const MacroEngine&) = delete;
    MacroEngine& operator=(const MacroEngine&) = delete;

    void Start(HWND overlayWindow);
    void Stop();

    void SetConfig(const AppConfig& config);
    void SetEnabled(bool enabled);
    bool Enabled() const { return enabled_.load(std::memory_order_relaxed); }
    void RequestReinit() { reinit_.store(true, std::memory_order_relaxed); }

    EngineStatus Status() const;

    // Number of successful macro fires (read-only counter for the build/test
    // runner; it never changes engine behaviour).
    int FireCount() const { return fireCount_.load(std::memory_order_relaxed); }
    void ClearAutoDisarmed() { autoDisarmed_.store(false, std::memory_order_relaxed); }

private:
    void ThreadMain();

    HWND overlay_ = nullptr;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> enabled_{false};
    std::atomic<bool> reinit_{false};

    mutable std::mutex configMutex_;
    AppConfig config_{};
    // Bumped on every SetConfig. The scan thread keeps its own copy and only
    // locks and copies again when this changes, so the scan loop does not copy
    // all settings on every iteration.
    std::atomic<unsigned> configRev_{1};

    std::mutex idleMutex_;
    std::condition_variable idleCv_;

    std::atomic<bool> armed_{false};
    std::atomic<bool> autoDisarmed_{false};
    std::atomic<bool> scanning_{false};
    std::atomic<bool> captureOk_{false};
    std::atomic<bool> waitingForTrigger_{false};
    std::atomic<float> scanHz_{0.0f};
    std::atomic<int> fireCount_{0};
    std::atomic<long long> lastFireMs_{-1};
    std::atomic<int> lastTriggerKind_{0};
    std::atomic<long long> lastEventMs_{-1};
    std::atomic<int> lastOutcome_{0};

    mutable std::mutex errorMutex_;
    std::string captureError_;
    std::string inputError_;
};

} // namespace pm
