#include "ViGEmOut.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shlobj.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <mutex>
#include <string>

namespace pm {
namespace {

// ---------------------------------------------------------------------------
// ViGEmClient C API (declared here on purpose: the project never links the
// library and never includes a ViGEm header).
// ---------------------------------------------------------------------------

constexpr int kVigemOk = 0x20000000; // VIGEM_ERROR_NONE

struct XusbReport {
    unsigned short wButtons = 0;
    unsigned char bLeftTrigger = 0;
    unsigned char bRightTrigger = 0;
    short sThumbLX = 0;
    short sThumbLY = 0;
    short sThumbRX = 0;
    short sThumbRY = 0;
};

using VigemAllocFn = void* (__cdecl*)(void);
using VigemFreeFn = void (__cdecl*)(void*);
using VigemConnectFn = int (__cdecl*)(void*);
using VigemDisconnectFn = void (__cdecl*)(void*);
using VigemTargetAllocFn = void* (__cdecl*)(void);
using VigemTargetFreeFn = void (__cdecl*)(void*);
using VigemTargetAddFn = int (__cdecl*)(void*, void*);
using VigemTargetRemoveFn = int (__cdecl*)(void*, void*);
using VigemX360UpdateFn = int (__cdecl*)(void*, void*, XusbReport);
using VigemX360UserIndexFn = int (__cdecl*)(void*, void*, unsigned long*);

enum class State : int {
    Unloaded = 0,
    DllMissing,
    DriverMissing,
    ConnectFailed,
    PlugFailed,
    Ready,
};

std::mutex g_mutex;
HMODULE g_module = nullptr;
std::atomic<State> g_state{State::Unloaded};
VigemAllocFn g_alloc = nullptr;
VigemFreeFn g_free = nullptr;
VigemConnectFn g_connect = nullptr;
VigemDisconnectFn g_disconnect = nullptr;
VigemTargetAllocFn g_targetAlloc = nullptr;
VigemTargetFreeFn g_targetFree = nullptr;
VigemTargetAddFn g_targetAdd = nullptr;
VigemTargetRemoveFn g_targetRemove = nullptr;
VigemX360UpdateFn g_x360Update = nullptr;
VigemX360UserIndexFn g_x360UserIndex = nullptr;
void* g_client = nullptr;
void* g_target = nullptr;
XusbReport g_report{};
std::atomic<int> g_userIndex{-1};
std::atomic<int> g_sendCount{0};
std::atomic<unsigned long long> g_lastAttemptMs{0};

bool TestMode() {
    static const bool enabled = [] {
        char buffer[8]{};
        const DWORD length =
            GetEnvironmentVariableA("PM_TEST_VIGEM", buffer, static_cast<DWORD>(sizeof(buffer)));
        return length > 0 && buffer[0] == '1';
    }();
    return enabled;
}

unsigned long long NowMs() { return GetTickCount64(); }

std::wstring ExeDir() {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD copied =
            GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (copied == 0) return L".";
        if (copied < buffer.size()) {
            buffer.resize(copied);
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
    const size_t slash = buffer.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L".";
    return buffer.substr(0, slash);
}

std::wstring LocalDataDir() {
    wchar_t base[MAX_PATH]{};
    const DWORD length =
        GetEnvironmentVariableW(L"LOCALAPPDATA", base, static_cast<DWORD>(std::size(base)));
    std::wstring root = (length > 0 && length < std::size(base)) ? std::wstring(base) : ExeDir();
    return root + L"\\PixelMacro";
}

bool FileExistsW(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

unsigned long long FileSizeW(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
    return (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

void EnsureFolder(const std::wstring& folder) {
    SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
}

// Extract the embedded ViGEmClient.dll resource to the local data folder when
// the file there is missing or has a different size. Returns true when the
// file exists afterwards.
bool ExtractEmbedded(const std::wstring& destination) {
    HMODULE self = GetModuleHandleW(nullptr);
    HRSRC resource = FindResourceW(self, L"ViGEmClient.dll", RT_RCDATA);
    if (!resource) resource = FindResourceW(self, MAKEINTRESOURCEW(101), RT_RCDATA);
    if (!resource) return false;
    const DWORD size = SizeofResource(self, resource);
    if (size == 0) return false;
    if (FileExistsW(destination) && FileSizeW(destination) == size) return true;
    HGLOBAL loaded = LoadResource(self, resource);
    if (!loaded) return false;
    const void* data = LockResource(loaded);
    if (!data) return false;

    EnsureFolder(LocalDataDir());
    const std::wstring temp = destination + L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return FileExistsW(destination);
    DWORD written = 0;
    const BOOL ok = WriteFile(file, data, size, &written, nullptr);
    CloseHandle(file);
    if (!ok || written != size) {
        DeleteFileW(temp.c_str());
        return FileExistsW(destination);
    }
    if (!MoveFileExW(temp.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temp.c_str());
        return FileExistsW(destination);
    }
    return true;
}

template <typename Fn>
bool LoadProc(HMODULE module, const char* name, Fn& out) {
    FARPROC proc = GetProcAddress(module, name);
    out = reinterpret_cast<Fn>(reinterpret_cast<void*>(proc));
    return proc != nullptr;
}

bool ResolveExports(HMODULE module) {
    const bool ok = LoadProc(module, "vigem_alloc", g_alloc) &&
                    LoadProc(module, "vigem_free", g_free) &&
                    LoadProc(module, "vigem_connect", g_connect) &&
                    LoadProc(module, "vigem_disconnect", g_disconnect) &&
                    LoadProc(module, "vigem_target_x360_alloc", g_targetAlloc) &&
                    LoadProc(module, "vigem_target_free", g_targetFree) &&
                    LoadProc(module, "vigem_target_add", g_targetAdd) &&
                    LoadProc(module, "vigem_target_remove", g_targetRemove) &&
                    LoadProc(module, "vigem_target_x360_update", g_x360Update) &&
                    LoadProc(module, "vigem_target_x360_get_user_index", g_x360UserIndex);
    return ok;
}

// Load ViGEmClient.dll in the documented order. Returns the module or null.
HMODULE LoadClient() {
    if (g_module) return g_module;
    const std::wstring exeDll = ExeDir() + L"\\ViGEmClient.dll";
    if (FileExistsW(exeDll)) {
        g_module = LoadLibraryW(exeDll.c_str());
        if (g_module) return g_module;
    }
    const std::wstring localDll = LocalDataDir() + L"\\ViGEmClient.dll";
    if (!FileExistsW(localDll)) ExtractEmbedded(localDll);
    if (FileExistsW(localDll)) {
        g_module = LoadLibraryW(localDll.c_str());
        if (g_module) return g_module;
    }
    if (!FileExistsW(exeDll)) {
        // The search path may still have the DLL (for example System32).
        g_module = LoadLibraryW(L"ViGEmClient.dll");
    }
    return g_module;
}

void ReleaseHandles() {
    if (g_target) {
        if (g_client && g_targetRemove) g_targetRemove(g_client, g_target);
        if (g_targetFree) g_targetFree(g_target);
        g_target = nullptr;
    }
    if (g_client) {
        if (g_disconnect) g_disconnect(g_client);
        if (g_free) g_free(g_client);
        g_client = nullptr;
    }
    if (g_module) {
        FreeLibrary(g_module);
        g_module = nullptr;
    }
    g_alloc = nullptr;
    g_free = nullptr;
    g_connect = nullptr;
    g_disconnect = nullptr;
    g_targetAlloc = nullptr;
    g_targetFree = nullptr;
    g_targetAdd = nullptr;
    g_targetRemove = nullptr;
    g_x360Update = nullptr;
    g_x360UserIndex = nullptr;
    g_report = XusbReport{};
    g_userIndex.store(-1, std::memory_order_relaxed);
}

// One plug attempt. Called with g_mutex held.
void SetState(State state) { g_state.store(state, std::memory_order_relaxed); }

void TryPlug() {
    g_lastAttemptMs.store(NowMs(), std::memory_order_relaxed);
    if (TestMode()) {
        SetState(State::Ready);
        return;
    }
    if (!LoadClient()) {
        SetState(State::DllMissing);
        return;
    }
    if (!ResolveExports(g_module)) {
        ReleaseHandles();
        SetState(State::DllMissing);
        return;
    }
    g_client = g_alloc();
    if (!g_client) {
        ReleaseHandles();
        SetState(State::ConnectFailed);
        return;
    }
    if (g_connect(g_client) != kVigemOk) {
        // The library is fine; the driver is missing or not reachable.
        g_free(g_client);
        g_client = nullptr;
        ReleaseHandles();
        SetState(State::DriverMissing);
        return;
    }
    g_target = g_targetAlloc();
    if (!g_target) {
        ReleaseHandles();
        SetState(State::ConnectFailed);
        return;
    }
    if (g_targetAdd(g_client, g_target) != kVigemOk) {
        ReleaseHandles();
        SetState(State::PlugFailed);
        return;
    }
    unsigned long index = 0;
    if (g_x360UserIndex(g_client, g_target, &index) == kVigemOk) {
        g_userIndex.store(static_cast<int>(index), std::memory_order_relaxed);
    }
    g_report = XusbReport{};
    SetState(State::Ready);
}

unsigned short ButtonBits(PadButton button) {
    switch (button) {
    case PadButton::Cross: return 0x1000;    // XUSB_GAMEPAD_A
    case PadButton::Circle: return 0x2000;   // XUSB_GAMEPAD_B
    case PadButton::Square: return 0x4000;   // XUSB_GAMEPAD_X
    case PadButton::Triangle: return 0x8000; // XUSB_GAMEPAD_Y
    case PadButton::L1: return 0x0100;       // LEFT_SHOULDER
    case PadButton::R1: return 0x0200;       // RIGHT_SHOULDER
    case PadButton::Share: return 0x0020;    // BACK
    case PadButton::Options: return 0x0010;  // START
    case PadButton::L3: return 0x0040;       // LEFT_THUMB
    case PadButton::R3: return 0x0080;       // RIGHT_THUMB
    case PadButton::DpadUp: return 0x0001;
    case PadButton::DpadDown: return 0x0002;
    case PadButton::DpadLeft: return 0x0004;
    case PadButton::DpadRight: return 0x0008;
    default: return 0;
    }
}

const char* StateText(State state) {
    switch (state) {
    case State::Ready: return "ready";
    case State::DriverMissing: return "driver_missing";
    case State::ConnectFailed: return "connect_failed";
    case State::PlugFailed: return "plug_failed";
    case State::DllMissing:
    case State::Unloaded:
    default: return "dll_missing";
    }
}

} // namespace

bool VigemReady() {
    if (TestMode()) return true;
    return g_state.load(std::memory_order_relaxed) == State::Ready;
}

bool VigemDriverPresent() {
    if (TestMode()) return true;
    const State state = g_state.load(std::memory_order_relaxed);
    return state == State::Ready || state == State::PlugFailed;
}

const char* VigemState() { return StateText(g_state.load(std::memory_order_relaxed)); }

int VigemUserIndex() { return g_userIndex.load(std::memory_order_relaxed); }

void VigemEnsurePlugged() {
    if (TestMode()) {
        SetState(State::Ready);
        return;
    }
    if (g_state.load(std::memory_order_relaxed) == State::Ready) return;
    const unsigned long long last = g_lastAttemptMs.load(std::memory_order_relaxed);
    if (last != 0 && NowMs() - last < 5000) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_state.load(std::memory_order_relaxed) == State::Ready) return;
    const unsigned long long lastLocked = g_lastAttemptMs.load(std::memory_order_relaxed);
    if (lastLocked != 0 && NowMs() - lastLocked < 5000) return;
    TryPlug();
}

bool VigemSendButton(PadButton button, bool down, std::string& error) {
    error.clear();
    if (button == PadButton::None || button == PadButton::Count) {
        error = "No controller button is set for this output.";
        return false;
    }
    if (TestMode()) {
        // Test hook: count every press and release so the tests can check the
        // virtual pad output path without ViGEmBus.
        g_sendCount.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_state.load(std::memory_order_relaxed) != State::Ready) {
        if (g_state.load(std::memory_order_relaxed) == State::DriverMissing) {
            error = "The ViGEmBus driver is not installed. Install ViGEmBus from "
                    "https://github.com/nefarius/ViGEmBus/releases to send controller buttons to the game.";
        } else {
            error = "The virtual controller is not ready (ViGEmClient.dll or the ViGEmBus driver is missing).";
        }
        return false;
    }
    XusbReport next = g_report;
    if (button == PadButton::LT) {
        next.bLeftTrigger = down ? 255 : 0;
    } else if (button == PadButton::RT) {
        next.bRightTrigger = down ? 255 : 0;
    } else {
        const unsigned short bits = ButtonBits(button);
        if (bits == 0) {
            error = "No controller button is set for this output.";
            return false;
        }
        if (down) next.wButtons = static_cast<unsigned short>(next.wButtons | bits);
        else next.wButtons = static_cast<unsigned short>(next.wButtons & ~bits);
    }
    const int result = g_x360Update(g_client, g_target, next);
    if (result != kVigemOk) {
        char buffer[96]{};
        std::snprintf(buffer, sizeof(buffer), "The virtual controller rejected the input (error 0x%08X).",
                      static_cast<unsigned>(result));
        error = buffer;
        return false;
    }
    g_report = next;
    g_sendCount.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void VigemReleaseAll() {
    if (TestMode()) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_state.load(std::memory_order_relaxed) != State::Ready) return;
    g_report = XusbReport{};
    g_x360Update(g_client, g_target, g_report);
}

int VigemSendCount() { return g_sendCount.load(std::memory_order_relaxed); }

void VigemResetProbe() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_state.load(std::memory_order_relaxed) != State::Ready) {
        if (g_lastAttemptMs.load(std::memory_order_relaxed) != 0) {
            ReleaseHandles();
            SetState(State::Unloaded);
            g_lastAttemptMs.store(0, std::memory_order_relaxed);
        }
    }
}

void VigemShutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_state.load(std::memory_order_relaxed) == State::Ready && !TestMode() && g_client && g_target &&
        g_x360Update) {
        g_report = XusbReport{};
        g_x360Update(g_client, g_target, g_report);
    }
    ReleaseHandles();
    SetState(State::Unloaded);
    g_lastAttemptMs.store(0, std::memory_order_relaxed);
}

} // namespace pm
