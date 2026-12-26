#pragma once

#include <windows.h>
#include <string>

namespace pm {

// Saved state of the window before Invis hid it. Used by the in-place fallback
// when the relaunch as the svchost.exe copy cannot start.
struct InvisState {
    LONG_PTR exStyleBefore = 0;
    bool wasVisible = false;
    RECT rectBefore{};
    std::wstring titleBefore;
    bool active = false;
};

// Invis (fallback): hides the app in place for screen sharing.
void ApplyInvis(HWND hwnd, InvisState& state);

// Reverses ApplyInvis exactly.
void RemoveInvis(HWND hwnd, InvisState& state);

// Full path of the running executable.
std::wstring CurrentExePath();

// Folder that holds the renamed copy shown while Invis is on:
// %LOCALAPPDATA%\Microsoft\Windows\svchost.exe
std::wstring InvisCopyPath();

// Removes the RT_GROUP_ICON and RT_ICON resources from an executable with
// UpdateResource. The file must not be loaded or running.
bool StripIconResources(const std::wstring& exePath, std::wstring& error);

// Copies the running exe to InvisCopyPath() and strips its icon resources so
// the copy has a blank icon in Task Manager and Explorer. Keeps the version
// metadata (svchost.exe / Host Process for Windows Services) and the manifest.
bool PrepareInvisCopy(const std::wstring& sourceExe, std::wstring& destPath, std::wstring& error);

} // namespace pm
