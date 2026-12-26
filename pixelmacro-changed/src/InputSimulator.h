#pragma once

#include "Types.h"
#include <string>

namespace pm {

enum class MacroPattern { None, Combo, Click };

// Reads the physical trigger-key state at trigger time. The Autoshoot + Wall
// trigger (autoWallKey) wins if both are held (or if both use the same key).
MacroPattern DetectTriggerPattern(UINT autoShootKey, UINT autoWallKey);

// Sends one output bind. A keyboard key or mouse button goes through SendInput.
// A controller button goes through the virtual pad (ViGEmBus). When the driver
// is missing the slot's default keyboard/mouse key is sent instead, so the
// macro keeps working, and `error` holds the clear driver message.
bool SendBind(UINT bind, UINT defaultKey, bool down, std::string& error);
bool TapBind(UINT bind, UINT defaultKey, std::string& error);

// Injects the action using the user's in-game binds (keyboard, mouse or
// controller button per slot).
//  Click (Autoshoot): taps the Shoot bind (and then the optional Pumpgun bind).
//  Combo (Autoshoot + Wall): taps Shoot like a click, waits wallDelayMs
//  (0..100), taps the Wall/build bind, then taps the optional Pumpgun bind.
bool FireMacro(MacroPattern pattern, UINT shootBind, UINT wallBind, UINT placeBind, int wallDelayMs, bool pumpAfterKill,
               int pumpDelayMs, UINT pumpBind, std::string& error);

// Generic output helper used by the macro. Handles keyboard keys and mouse
// buttons 1/2/4/5.
bool SendVirtualKey(UINT virtualKey, bool down, std::string& error);
bool TapVirtualKey(UINT virtualKey, std::string& error);

} // namespace pm
