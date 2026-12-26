#pragma once

#include "Types.h"
#include <windows.h>
#include <string>

namespace pm {

// Full-screen frozen-screen eyedropper used by F8.
//
// The desktop is captured once with DXGI Desktop Duplication into a DIB (the
// same API as the macro's detection path, so exclusive-fullscreen games can be
// sampled). The snapshot becomes a topmost full-screen window, and a magnifier
// lens follows the mouse showing a 15x15 pixel grid plus the exact #RRGGBB and
// RGB values.
//
// Left click picks the pixel under the centre of the crosshair, right click or
// Esc cancels, and the arrow keys nudge the cursor by exactly one pixel.
//
// Returns true when a colour was picked. When it returns false, `error` is
// empty for a user cancellation and contains a message if the desktop could not
// be captured.
bool PickScreenColor(HINSTANCE instance, int targetSlot, TargetColor& picked, std::string& error);

} // namespace pm
