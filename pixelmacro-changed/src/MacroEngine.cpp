#include "MacroEngine.h"

#include "AutoPick.h"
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
    configRev_.fetch_add(1, std::memory_order_release);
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
    // Local settings copy: reloaded only when SetConfig changed the settings.
    AppConfig cfg;
    unsigned cfgRev = 0;

    // Experimental builds: while the combo trigger is held, a press of any
    // build key (Wall, Stair, Cone or Floor) pauses scanning for 320 ms so the
    // build being placed is never scanned and the macro does not fire at a
    // "holding 0" moment. A non-Wall build key cancels the pending shot, taps
    // the pumpgun key at once and resets the scan, so the combo always fires
    // Wall only. Letting go of the trigger returns to the normal flow.
    constexpr long long kBuildPauseMs = 320;
    long long pauseUntilMs = 0;
    bool buildDownLast[4] = {false, false, false, false};
    // Memorized build chosen by the last build-key press while the combo
    // trigger is held (Experimental mode). Default is Wall.
    int rememberedBuildSlot = static_cast<int>(BuildSlot::Wall);
    // Detection fire mode: 0 = Hold (scan while the trigger key is held),
    // 1 = Toggle (press once to scan and shoot, press again to stop).
    int toggleLatch = 0; // 0 off, 1 click (shoot key), 2 combo (wall trigger key)
    bool prevShootDown = true;
    bool prevWallDown = true;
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
                pauseUntilMs = 0;
                toggleLatch = 0;
                prevShootDown = true;
                prevWallDown = true;
                buildDownLast[0] = buildDownLast[1] = buildDownLast[2] = buildDownLast[3] = false;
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

        if (cfgRev != configRev_.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(configMutex_);
            cfg = config_;
            cfgRev = configRev_.load(std::memory_order_relaxed);
        }

        // Effective trigger: Hold reads the keys directly, Toggle uses the
        // latched mode (press once to start, press the same key again to stop).
        MacroPattern triggerPattern = MacroPattern::None;
        if (cfg.fireMode == 1) {
            const bool shootDownNow = cfg.autoShootKey != 0 && IsBindDown(cfg.autoShootKey);
            const bool wallDownNow = cfg.autoWallKey != 0 && IsBindDown(cfg.autoWallKey);
            if (shootDownNow && !prevShootDown) toggleLatch = toggleLatch == 1 ? 0 : 1;
            if (wallDownNow && !prevWallDown) toggleLatch = toggleLatch == 2 ? 0 : 2;
            prevShootDown = shootDownNow;
            prevWallDown = wallDownNow;
            triggerPattern = toggleLatch == 2 ? MacroPattern::Combo
                                               : (toggleLatch == 1 ? MacroPattern::Click : MacroPattern::None);
        } else {
            toggleLatch = 0;
            const bool shootDownNow = cfg.autoShootKey != 0 && IsBindDown(cfg.autoShootKey);
            const bool wallDownNow = cfg.autoWallKey != 0 && IsBindDown(cfg.autoWallKey);
            prevShootDown = shootDownNow;
            prevWallDown = wallDownNow;
            triggerPattern = DetectTriggerPattern(cfg.autoShootKey, cfg.autoWallKey);
        }
        const bool comboDown = triggerPattern == MacroPattern::Combo;

        // Experimental builds (memorized builds): while the combo trigger is
        // held, a press of a build key (Wall, Stair, Cone or Floor) remembers
        // that piece for the next detection and sends the memorized sequence:
        // Pump -> the building key -> the same building key, with the user's
        // 0..200 ms pump delay. Nothing is held (the place key 0 is not sent)
        // while the player is only holding the trigger.
        {
            const bool expOn = comboDown && cfg.experimentalBuilds;
            bool pressedNow[4] = {false, false, false, false};
            for (int slot = 0; slot < static_cast<int>(BuildSlot::Count); ++slot) {
                const UINT bind = BuildBind(cfg, static_cast<BuildSlot>(slot));
                const bool down = expOn && bind != 0 && IsBindDown(bind);
                pressedNow[slot] = down && !buildDownLast[slot];
                buildDownLast[slot] = down;
            }
            if (!expOn) {
                rememberedBuildSlot = static_cast<int>(BuildSlot::Wall);
            } else {
                for (int slot = 0; slot < static_cast<int>(BuildSlot::Count); ++slot) {
                    if (!pressedNow[slot]) continue;
                    rememberedBuildSlot = slot;
                    const BuildSlot chosen = static_cast<BuildSlot>(slot);
                    std::string buildError;
                    if (cfg.pumpAfterKill && cfg.pumpKey != 0) {
                        std::string pumpError;
                        if (!TapBind(cfg.pumpKey, kDefaultPumpKey, pumpError) || !pumpError.empty()) {
                            if (buildError.empty()) buildError = pumpError;
                        }
                    }
                    const int pumpDelay = std::clamp(cfg.pumpBuildDelayMs, 0, 200);
                    if (pumpDelay > 0) Sleep(static_cast<DWORD>(pumpDelay));
                    const UINT buildKey = BuildOutputKey(cfg, chosen);
                    const UINT buildDefault = BuildDefaultKey(chosen);
                    std::string buildError1;
                    if (!TapBind(buildKey, buildDefault, buildError1) || !buildError1.empty()) {
                        if (buildError.empty()) buildError = buildError1;
                    }
                    std::string buildError2;
                    if (!TapBind(buildKey, buildDefault, buildError2) || !buildError2.empty()) {
                        if (buildError.empty()) buildError = buildError2;
                    }
                    if (!buildError.empty()) {
                        std::lock_guard<std::mutex> lock(errorMutex_);
                        inputError_ = buildError;
                    }
                    // Do not scan our own placement: pause briefly, drop the
                    // armed state and continue from a clean scan.
                    pauseUntilMs = MsNow() + kBuildPauseMs;
                    armed = false;
                    missCount = 0;
                    pendingFireMs = -1;
                    haveFrame = false;
                    break; // one action per tick when two keys land together
                }
            }
        }

        // Build pause: skip capture and firing completely while the player is
        // placing a build, then continue scanning from a clean state.
        if (pauseUntilMs != 0) {
            if (MsNow() < pauseUntilMs) {
                armed = false;
                missCount = 0;
                pendingFireMs = -1;
                scanning_.store(false, std::memory_order_relaxed);
                captureOk_.store(false, std::memory_order_relaxed);
                std::unique_lock<std::mutex> lock(idleMutex_);
                idleCv_.wait_for(lock, std::chrono::milliseconds(1), [this] {
                    return stop_.load(std::memory_order_relaxed) || !enabled_.load(std::memory_order_relaxed);
                });
                continue;
            }
            pauseUntilMs = 0;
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
            idleCv_.wait_for(lock, std::chrono::milliseconds(2), [this] {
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
            // v1.8.14: wait for the next scan slot in one sleep instead of
            // waking every millisecond. The wait ends at once on Stop or an
            // F5 change. The trigger keys are read right after the wait and
            // before any scan or fire, so a released trigger is still seen
            // before the macro does anything.
            std::unique_lock<std::mutex> lock(idleMutex_);
            idleCv_.wait_until(lock, nextScan, [this] {
                return stop_.load(std::memory_order_relaxed) || !enabled_.load(std::memory_order_relaxed);
            });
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
                // v1.7.25: detection is the original working rule: the stored
                // wall colours are matched anywhere in the scan box. Auto Pick
                // stores the pixel 3 right and 3 down from the health bar
                // corner, so that offset is already in the saved colour.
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
                // v1.8.14: no extra sleep here. The wait at the top of the
                // loop keeps the scan interval, so the loop does not wake more
                // often than needed while the desktop is static.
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
                        const MacroPattern pattern = triggerPattern;
                        if (pattern == MacroPattern::None) {
                            lastOutcome_.store(static_cast<int>(TriggerOutcome::NoModifier));
                            lastEventMs_.store(nowMs);
                        } else {
                            std::string inputError;
                            // Game output slots send a keyboard/mouse key. A
                            // controller button there keeps the slot's default
                            // key (Windows cannot inject pad buttons). In
                            // Experimental mode the remembered build piece is
                            // used; otherwise the combo build key is Wall.
                            BuildSlot fireSlot = BuildSlot::Wall;
                            if (cfg.experimentalBuilds) {
                                fireSlot = static_cast<BuildSlot>(
                                    std::clamp(rememberedBuildSlot, 0, static_cast<int>(BuildSlot::Count) - 1));
                            }
                            const UINT fireBuild = BuildOutputKey(cfg, fireSlot);
                            const bool fired = FireMacro(pattern, cfg.shootKey, fireBuild, cfg.placeKey,
                                                         cfg.wallDelayMs, cfg.pumpAfterKill, cfg.pumpDelayMs,
                                                         cfg.pumpKey, inputError);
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
        if (elapsed >= 200.0) {
            scanHz_.store(captureOk ? static_cast<float>(tickCount * 1000.0 / elapsed) : 0.0f,
                          std::memory_order_relaxed);
            tickCount = 0;
            hzWindow = after;
        }
    }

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
