#pragma once

#include "Types.h"
#include <string>

namespace pm {

enum class MacroPattern { None, Combo, Click };

// Reads the physical trigger-key state at trigger time. The Autoshoot + Wall
// trigger (autoWallKey) wins if both are held (or if both use the same key).
MacroPattern DetectTriggerPattern(UINT autoShootKey, UINT autoWallKey);

// Injects the action using the user's in-game keybinds.
//  Click (Autoshoot): taps shootKey (and then the optional Pumpgun key).
//  Combo (Autoshoot + Wall): taps shootKey like a click, waits wallDelayMs
//  (0..100), taps wallKey, then taps the optional Pumpgun key.
bool FireMacro(MacroPattern pattern, UINT shootKey, UINT wallKey, int wallDelayMs, bool pumpAfterKill,
               int pumpDelayMs, UINT pumpKey, std::string& error);

// Generic output helper used by the macro. Handles keyboard keys and mouse
// buttons 1/2/4/5.
bool SendVirtualKey(UINT virtualKey, bool down, std::string& error);
bool TapVirtualKey(UINT virtualKey, std::string& error);

} // namespace pm
