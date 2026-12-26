#pragma once

#include "Controller.h"

#include <string>

namespace pm {

// Virtual Xbox 360 controller output through the ViGEmBus driver.
//
// The ViGEmClient library (ViGEmClient.dll) is loaded at runtime with
// LoadLibraryW, so the app builds and runs without ViGEmBus installed and
// without the DLL at compile time. The DLL is looked up next to the exe, in
// %LOCALAPPDATA%\PixelMacro, on the search path, and finally it is extracted
// from an embedded resource named "ViGEmClient.dll" (RCDATA, id 101).
//
// When the driver is missing every call returns a clear message and the app
// keeps working on the keyboard and mouse output path.

// True when the client library is loaded, the driver accepted the connection
// and the virtual pad is plugged in.
bool VigemReady();

// True when the client library is loaded and the driver connection succeeded
// (the virtual pad may not be plugged in yet).
bool VigemDriverPresent();

// One of "ready", "dll_missing", "driver_missing", "connect_failed" or
// "plug_failed". The pointer stays valid for the life of the process.
const char* VigemState();

// XInput user slot of our virtual pad while it is plugged in, else -1.
// The controller poll skips this slot so the app never reads its own output
// as an input press.
int VigemUserIndex();

// Load the client library, connect to the driver and plug the virtual Xbox 360
// pad. Safe to call on every frame: it is a cheap no-op while ready and for
// 5 seconds after a failed attempt. Never throws and never blocks when the
// library or the driver is missing.
void VigemEnsurePlugged();

// Press or release one button on the virtual pad. The other buttons keep their
// state. Returns false with a clear message in error when the pad is not ready.
bool VigemSendButton(PadButton button, bool down, std::string& error);

// Release every button and submit one report.
void VigemReleaseAll();

// Number of button updates sent successfully (also counts the PM_TEST_VIGEM
// test hook, so the release tests can check the output path without a driver).
int VigemSendCount();

// Forget the last failed attempt so the next VigemEnsurePlugged tries again.
void VigemResetProbe();

// Unplug the pad, disconnect the client, free it and unload the library.
void VigemShutdown();

} // namespace pm
