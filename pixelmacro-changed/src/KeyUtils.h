#pragma once

#include <windows.h>
#include <string>

namespace pm {

// Keyboard keys plus mouse buttons 1, 2, 4 and 5 can be recorded as triggers.
bool IsTriggerKeyBindable(UINT virtualKey);

// Hotkeys use RegisterHotKey, so they must be keyboard keys.
bool IsHotkeyKey(UINT virtualKey);

// Mouse buttons (Left, Right, Middle, Mouse 4, Mouse 5).
bool IsMouseBind(UINT virtualKey);

bool IsTriggerKeyDown(UINT virtualKey);

// Human-readable key name ("Left Shift", "Left Click", "Mouse 5", "0", ...).
std::string VirtualKeyName(UINT virtualKey);

// Scan code for SendInput/GetKeyNameText, with the 0xE000 prefix for extended
// keys. Returns 0 when the key has no scan code.
UINT VirtualKeyScanCode(UINT virtualKey);

// Captures the next key pressed while the owning window is focused. The state
// of every key is snapshotted when recording starts, so a key that was already
// held (for example the mouse button used to click "Record key") is ignored.
// Escape cancels. In keyboard-only mode mouse buttons are ignored (hotkeys).
class KeyRecorder {
public:
    void Begin(HWND owner, bool keyboardOnly);
    void Cancel();
    bool Active() const { return active_; }
    bool KeyboardOnly() const { return keyboardOnly_; }

    // Feed a key or mouse button from a window message. This captures fast
    // presses that can happen between two UI frames.
    void Push(UINT virtualKey);

    // Poll once per UI frame. Returns the captured virtual key, or 0 if none.
    UINT Poll();

private:
    bool active_ = false;
    bool keyboardOnly_ = false;
    HWND owner_ = nullptr;
    UINT pending_ = 0;
    bool down_[256] = {};
};

} // namespace pm
