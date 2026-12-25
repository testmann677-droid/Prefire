#include "MacroEngine.h"

#include "ColorMatcher.h"
#include "InputSimulator.h"
#include "ScreenCapture.h"

#include <algorithm>
#include <chrono>
#include <timeapi.h>

namespace pm {
namespace {

long long MsNow() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::atomic<FrameSource*> g_testFrameSource{nullptr};

bool ForegroundIsOurProcess() {
    const HWND foreground = GetForegroundWindow();
    if (!foreground) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(foreground, &pid);
    return pid == GetCurrentProcessId();
}

} // namespace

void SetFrameSource(FrameSource* source) { g_testFrameSource.store(source, std::memory_order_release); }

MacroEngine::~MacroEngine() { Stop(); }

void MacroEngine::Start(HWND overlayWindow) {
    if (thread_.joinable()) return;
    overlay_ = overlayWindow;
    stop_.store(false);
    thread_ = std::thread(&MacroEngine::ThreadMain, this);
}

void MacroEngine::Stop() {
    {
        std::lock_guard<std::mutex> lock(idleMutex_);
        stop_.store(true);
    }
    idleCv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void MacroEngine::SetConfig(const AppConfig& config) {
    std::lock_guard<std::mutex> lock(configMutex_);
    config_ = config;
}

void MacroEngine::SetEnabled(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(idleMutex_);
        if (enabled_.load(std::memory_order_relaxed) == enabled) return;
        enabled_.store(enabled, std::memory_order_relaxed);
        autoDisarmed_.store(false, std::memory_order_relaxed);
    }
    idleCv_.notify_all();
}

EngineStatus MacroEngine::Status() const {
    EngineStatus status;
    status.scanning = scanning_.load(std::memory_order_relaxed);
    status.armed = armed_.load(std::memory_order_relaxed);
    status.autoDisarmed = autoDisarmed_.load(std::memory_order_relaxed);
    status.captureOk = captureOk_.load(std::memory_order_relaxed);
    status.waitingForTrigger = waitingForTrigger_.load(std::memory_order_relaxed);
    status.scanHz = scanHz_.load(std::memory_order_relaxed);
    status.lastTriggerKind = static_cast<TriggerOutcome>(lastTriggerKind_.load(std::memory_order_relaxed));
    status.lastOutcome = static_cast<TriggerOutcome>(lastOutcome_.load(std::memory_order_relaxed));

    const long long now = MsNow();
    const long long fired = lastFireMs_.load(std::memory_order_relaxed);
    if (fired >= 0) status.secondsSinceLastTrigger = static_cast<double>(now - fired) / 1000.0;
    const long long event = lastEventMs_.load(std::memory_order_relaxed);
    if (event >= 0) status.secondsSinceLastEvent = static_cast<double>(now - event) / 1000.0;

    std::lock_guard<std::mutex> lock(errorMutex_);
    status.captureError = captureError_;
    status.inputError = inputError_;
    return status;
}

void MacroEngine::ThreadMain() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    // The scanner must never outrank the game for CPU time.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

    ScreenCapture capture;
    FrameSource* const testSource = g_testFrameSource.load(std::memory_order_acquire);
    auto nextAttempt = std::chrono::steady_clock::now();
    auto nextScan = std::chrono::steady_clock::now();
    auto hzWindow = std::chrono::steady_clock::now();
    int tickCount = 0;
    bool haveFrame = false;
    bool lastA = false;
    bool lastB = false;
    bool armed = false;
    int missCount = 0;
    long long pendingFireMs = -1;
    bool idling = false;
    bool waitingForTrigger = false;
    bool timerActive = false;
    std::string lastError;

    // The Shoot + Wall combo holds the user's Place building bind for the
    // whole time the trigger key is physically down. The hold is not released
    // after a shot: it ends only when the trigger key is let go (or when the
    // engine stops, so the key cannot stick down).
    UINT wallHeldKey = 0;
    UINT wallHeldDefault = 0;
    UINT wallHoldTriggerKey = 0;
    bool comboHeldLast = false;
    // Memorized builds (Experimental): while the Autoshoot + Wall trigger is
    // held, pressing Wall, Stair, Cone or Floor taps the pumpgun key and makes
    // that build key the one used for the next placements. The scan loop keeps
    // running: nothing is reset. Letting go of the trigger returns to Wall.
    UINT activeBuildSlot = 0; // BuildSlot: 0 wall, 1 stair, 2 cone, 3 floor
    bool buildDownLast[4] = {false, false, false, false};
    const auto tapPump = [&](const AppConfig& c) {
        if (!c.pumpAfterKill || c.pumpKey == 0) return;
        std::string error;
        if (!TapBind(c.pumpKey, kDefaultPumpKey, error) || !error.empty()) {
            std::lock_guard<std::mutex> lock(errorMutex_);
            inputError_ = error;
        }
    };
    const auto releaseWall = [&]() {
        if (wallHeldKey == 0) return;
        const UINT key = wallHeldKey;
        const UINT def = wallHeldDefault;
        wallHeldKey = 0;
        wallHeldDefault = 0;
        wallHoldTriggerKey = 0;
        std::string error;
        if (!SendBind(key, def, false, error) || !error.empty()) {
            std::lock_guard<std::mutex> lock(errorMutex_);
            inputError_ = error;
        }
    };
    const auto holdWall = [&](UINT key, UINT triggerKey) {
        if (wallHeldKey != 0 || key == 0) return;
        const UINT def = static_cast<UINT>('0');
        std::string error;
        if (!SendBind(key, def, true, error)) {
            std::lock_guard<std::mutex> lock(errorMutex_);
            inputError_ = error;
            return;
        }
        wallHeldKey = key;
        wallHeldDefault = def;
        wallHoldTriggerKey = triggerKey;
        if (!error.empty()) {
            std::lock_guard<std::mutex> lock(errorMutex_);
            inputError_ = error;
        }
    };

    while (!stop_.load(std::memory_order_relaxed)) {
        // Controller buttons: refresh the pad snapshot in the scan loop itself
        // so a pad trigger is seen as fast as a keyboard trigger. Does nothing
        // when no pad is connected.
        PadEnginePoll();
        // F5 is the on/off switch for the scanner. While it is off this thread
        // blocks, releases the DXGI duplication and never touches the desktop.
        if (!enabled_.load(std::memory_order_relaxed)) {
            if (!idling) {
                idling = true;
                capture.Reset();
                if (testSource) testSource->Reset();
                haveFrame = false;
                lastA = false;
                lastB = false;
                armed = false;
                missCount = 0;
                pendingFireMs = -1;
                lastError.clear();
                waitingForTrigger = false;
                armed_.store(false, std::memory_order_relaxed);
                scanning_.store(false, std::memory_order_relaxed);
                captureOk_.store(false, std::memory_order_relaxed);
                waitingForTrigger_.store(false, std::memory_order_relaxed);
                scanHz_.store(0.0f, std::memory_order_relaxed);
                {
                    std::lock_guard<std::mutex> lock(errorMutex_);
                    captureError_.clear();
                    inputError_.clear();
                }
                if (timerActive) {
                    timeEndPeriod(1);
                    timerActive = false;
                }
            }

            // A disarm (single-shot or F5) must not release the Place bind
            // while the trigger key is still held. Keep it down and check the
            // physical key until it is let go. Stop always releases it.
            if (wallHeldKey != 0) {
                const bool triggerStillDown =
                    wallHoldTriggerKey != 0 && IsTriggerKeyDown(wallHoldTriggerKey);
                if (!triggerStillDown || stop_.load(std::memory_order_relaxed)) {
                    releaseWall();
                    comboHeldLast = false;
                } else {
                    std::unique_lock<std::mutex> lock(idleMutex_);
                    idleCv_.wait_for(lock, std::chrono::milliseconds(2), [this] {
                        return stop_.load(std::memory_order_relaxed) ||
                               enabled_.load(std::memory_order_relaxed);
                    });
                    if (stop_.load(std::memory_order_relaxed)) {
                        releaseWall();
                        comboHeldLast = false;
                    }
                    continue;
                }
            } else {
                comboHeldLast = false;
            }

            std::unique_lock<std::mutex> lock(idleMutex_);
            idleCv_.wait(lock, [this] {
                return stop_.load(std::memory_order_relaxed) || enabled_.load(std::memory_order_relaxed);
            });
            continue;
        }

        if (idling) {
            idling = false;
            const auto resume = std::chrono::steady_clock::now();
            nextAttempt = resume;
            nextScan = resume;
            hzWindow = resume;
            tickCount = 0;
        }

        AppConfig cfg;
        {
            std::lock_guard<std::mutex> lock(configMutex_);
            cfg = config_;
        }

        // A fresh combo press holds the Place building key straight away,
        // before any pixel is detected. The hold lasts for the whole time the
        // combo trigger is down, including after shots, and ends only when
        // the trigger is let go. An unset Place bind falls back to the old '0'.
        const MacroPattern triggerPattern = DetectTriggerPattern(cfg.autoShootKey, cfg.autoWallKey);
        const bool comboDown = triggerPattern == MacroPattern::Combo;
        if (comboDown && !comboHeldLast) {
            holdWall(cfg.placeKey, cfg.autoWallKey);
        } else if (!comboDown) {
            releaseWall();
        }
        comboHeldLast = comboDown;

        // Memorized builds: press edges of the four build keys while the
        // combo trigger is held. A new build key taps the pumpgun key once and
        // becomes the build key for the next placements.
        {
            const bool expOn = comboDown && cfg.experimentalBuilds;
            bool pressedNow[4] = {false, false, false, false};
            for (int slot = 0; slot < static_cast<int>(BuildSlot::Count); ++slot) {
                const UINT bind = BuildBind(cfg, static_cast<BuildSlot>(slot));
                const bool down = expOn && bind != 0 && IsBindDown(bind);
                pressedNow[slot] = down && !buildDownLast[slot];
                buildDownLast[slot] = down;
            }
            if (expOn) {
                for (int slot = 0; slot < static_cast<int>(BuildSlot::Count); ++slot) {
                    if (!pressedNow[slot]) continue;
                    tapPump(cfg);
                    activeBuildSlot = static_cast<UINT>(slot);
                    break; // one switch per tick when two keys land together
                }
            } else {
                activeBuildSlot = 0;
            }
        }

        // The macro cannot fire unless one of its trigger keys is down, so do
        // not capture while both are up. The short wait keeps key-press
        // latency low without spinning.
        if (triggerPattern == MacroPattern::None) {
            if (!waitingForTrigger) {
                waitingForTrigger = true;
                armed = false;
                missCount = 0;
                pendingFireMs = -1;
                haveFrame = false;
                lastA = false;
                lastB = false;
                armed_.store(false, std::memory_order_relaxed);
                scanning_.store(false, std::memory_order_relaxed);
                captureOk_.store(false, std::memory_order_relaxed);
                waitingForTrigger_.store(true, std::memory_order_relaxed);
                scanHz_.store(0.0f, std::memory_order_relaxed);
                hzWindow = std::chrono::steady_clock::now();
                tickCount = 0;
                if (timerActive) {
                    timeEndPeriod(1);
                    timerActive = false;
                }
            }

            std::unique_lock<std::mutex> lock(idleMutex_);
            idleCv_.wait_for(lock, std::chrono::milliseconds(1), [this] {
                return stop_.load(std::memory_order_relaxed) || !enabled_.load(std::memory_order_relaxed);
            });
            continue;
        }

        if (waitingForTrigger) {
            waitingForTrigger = false;
            waitingForTrigger_.store(false, std::memory_order_relaxed);
            const auto resume = std::chrono::steady_clock::now();
            nextAttempt = resume;
            nextScan = resume;
            hzWindow = resume;
            tickCount = 0;
        }

        if (!timerActive) {
            timeBeginPeriod(1);
            timerActive = true;
        }

        const auto now = std::chrono::steady_clock::now();
        if (now < nextScan) {
            Sleep(1);
            continue;
        }

        if (reinit_.exchange(false, std::memory_order_relaxed)) {
            capture.Reset();
            if (testSource) testSource->Reset();
        }

        bool captureOk = false;
        bool evaluated = false;
        bool color1 = false;
        bool color2 = false;

        if (now < nextAttempt) {
            Sleep(4);
        } else {
            FrameView view{};
            std::string error;
            const CaptureState state =
                testSource ? testSource->Acquire(cfg.box, view, error) : capture.Acquire(cfg.box, view, error);

            if (state == CaptureState::Frame) {
                const ColorBounds bounds1 = MakeBounds(cfg.target[0], cfg.tolerance);
                const ColorBounds bounds2 = MakeBounds(cfg.target[1], cfg.tolerance);
                ScanFrame(view.pixels, view.width, view.height, view.stride, bounds1, bounds2, color1, color2);
                if (testSource) {
                    testSource->EndFrame();
                } else {
                    capture.EndFrame();
                }

                lastA = color1;
                lastB = color2;
                haveFrame = true;
                captureOk = true;
                evaluated = true;
            } else if (state == CaptureState::NoFrame) {
                // The desktop is static. DDA only delivers frames on change, so
                // the previous frame's match flags are reused; otherwise a
                // static screen could never reach the miss threshold.
                captureOk = true;
                if (haveFrame) {
                    evaluated = true;
                    color1 = lastA;
                    color2 = lastB;
                }
                Sleep(1);
            } else {
                haveFrame = false;
                missCount = 0;
                armed = false;
                pendingFireMs = -1;
                captureOk = false;
                if (error != lastError) {
                    lastError = error;
                    std::lock_guard<std::mutex> lock(errorMutex_);
                    captureError_ = error;
                    inputError_.clear();
                }
                nextAttempt = now + std::chrono::milliseconds(250);
                Sleep(8);
            }

            if (captureOk && !lastError.empty()) {
                lastError.clear();
                std::lock_guard<std::mutex> lock(errorMutex_);
                captureError_.clear();
            }
        }

        // A scan-rate cap keeps a 240 Hz game from turning into 240 DDA
        // copies/maps/scans per second. Capture latency remains below 16 ms.
        nextScan = now + std::chrono::milliseconds(std::clamp(cfg.scanIntervalMs, kMinScanIntervalMs, kMaxScanIntervalMs));

        const bool enabled = enabled_.load(std::memory_order_relaxed);
        if (!enabled) {
            armed = false;
            missCount = 0;
            pendingFireMs = -1;
        } else if (evaluated) {
            const long long nowMs = MsNow();
            if (color1 || color2) {
                armed = true;
                missCount = 0;
                pendingFireMs = -1; // Colours returned: cancel a pending click.
            } else if (armed) {
                ++missCount;
                const int threshold = cfg.missThresholdEnabled ? std::max(1, cfg.missThreshold) : 1;
                if (pendingFireMs < 0 && missCount >= threshold) {
                    // Both colours have been gone for the required frames. Start
                    // the user's 0-500 ms delay before injecting anything.
                    pendingFireMs = nowMs + std::clamp(cfg.triggerDelayMs, 0, kMaxTriggerDelayMs);
                }
                if (pendingFireMs >= 0 && nowMs >= pendingFireMs) {
                    armed = false;
                    missCount = 0;
                    pendingFireMs = -1;
                    const long long lastFire = lastFireMs_.load(std::memory_order_relaxed);

                    if (lastFire >= 0 && nowMs - lastFire < kCooldownMs) {
                        lastOutcome_.store(static_cast<int>(TriggerOutcome::Cooldown));
                        lastEventMs_.store(nowMs);
                    } else if (ForegroundIsOurProcess()) {
                        lastOutcome_.store(static_cast<int>(TriggerOutcome::ForegroundBlocked));
                        lastEventMs_.store(nowMs);
                    } else {
                        const MacroPattern pattern = DetectTriggerPattern(cfg.autoShootKey, cfg.autoWallKey);
                        if (pattern == MacroPattern::None) {
                            lastOutcome_.store(static_cast<int>(TriggerOutcome::NoModifier));
                            lastEventMs_.store(nowMs);
                        } else {
                            std::string inputError;
                            // Game output slots send a keyboard/mouse key. A
                            // controller button there keeps the slot's default
                            // key (Windows cannot inject pad buttons). The
                            // Combo build key is the remembered build slot
                            // (Wall unless Wall / Stair / Cone / Floor was
                            // pressed while the trigger is held).
                            const BuildSlot fireSlot = (pattern == MacroPattern::Combo && activeBuildSlot < 4)
                                                           ? static_cast<BuildSlot>(activeBuildSlot)
                                                           : BuildSlot::Wall;
                            const UINT fireBuild = BuildBind(cfg, fireSlot);
                            const bool fired = FireMacro(pattern, cfg.shootKey, fireBuild,
                                                         cfg.wallDelayMs, cfg.pumpAfterKill, cfg.pumpDelayMs,
                                                         cfg.pumpKey, inputError);
                            // The Place bind stays held after the shot. It is
                            // released only when the trigger key is let go.
                            const long long afterMs = MsNow();
                            lastEventMs_.store(afterMs);
                            if (fired) {
                                lastFireMs_.store(afterMs);
                                fireCount_.fetch_add(1, std::memory_order_relaxed);
                                const TriggerOutcome kind = pattern == MacroPattern::Combo
                                                                ? TriggerOutcome::FiredCombo
                                                                : TriggerOutcome::FiredClick;
                                lastOutcome_.store(static_cast<int>(kind));
                                lastTriggerKind_.store(static_cast<int>(kind));
                                if (cfg.singleShot) {
                                    // Disarm after the click/Shift sequence.
                                    // SetEnabled clears this flag, so set it afterwards.
                                    SetEnabled(false);
                                    autoDisarmed_.store(true, std::memory_order_relaxed);
                                }
                                std::lock_guard<std::mutex> lock(errorMutex_);
                                // Empty on success. Keeps the ViGEmBus driver
                                // hint when a fallback key was sent.
                                inputError_ = inputError;
                            } else {
                                lastOutcome_.store(static_cast<int>(TriggerOutcome::SendFailed));
                                std::lock_guard<std::mutex> lock(errorMutex_);
                                inputError_ = inputError;
                            }
                        }
                    }
                }
            }
        }

        armed_.store(armed, std::memory_order_relaxed);
        scanning_.store(captureOk, std::memory_order_relaxed);
        captureOk_.store(captureOk, std::memory_order_relaxed);

        ++tickCount;
        const auto after = std::chrono::steady_clock::now();
        const auto elapsed = std::chrono::duration<double, std::milli>(after - hzWindow).count();
        if (elapsed >= 500.0) {
            scanHz_.store(captureOk ? static_cast<float>(tickCount * 1000.0 / elapsed) : 0.0f,
                          std::memory_order_relaxed);
            tickCount = 0;
            hzWindow = after;
        }
    }

    releaseWall();
    armed_.store(false);
    scanning_.store(false);
    captureOk_.store(false);
    waitingForTrigger_.store(false);
    scanHz_.store(0.0f);
    capture.Reset();
    if (testSource) testSource->Reset();

    if (timerActive) timeEndPeriod(1);
    CoUninitialize();
}

} // namespace pm
