#pragma once

#include "imgui.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace pm {

// Three tutorial pictures are stored as RCDATA in app.rc (IDs 201, 202, 203)
// as baseline JPEG data. They are decoded once with GDI+ into RGBA pixels and
// handed to ImGui as textures. Nothing is written to disk.
enum TutorialPicture : int { kPicStep1 = 0, kPicStep2 = 1, kPicStep3 = 2, kPicCount = 3 };

class TutorialImages {
public:
    // Creates the textures on first use. Safe to call every frame.
    void Ensure();
    // Draws picture `index` fitted inside the given box. Returns the drawn size.
    ImVec2 Draw(ImDrawList* dl, int index, const ImVec2& topLeft, const ImVec2& maxSize, float rounding);
    // True when the picture is ready to draw.
    bool Ready(int index) const {
        return index >= 0 && index < kPicCount && ready_[index];
    }
    int Width(int index) const { return (index >= 0 && index < kPicCount) ? w_[index] : 0; }
    int Height(int index) const { return (index >= 0 && index < kPicCount) ? h_[index] : 0; }

private:
    static bool DecodeJpeg(const void* data, std::size_t size, std::vector<std::uint8_t>& out, int& outW,
                           int& outH);
    ImTextureData* tex_[kPicCount] = {nullptr, nullptr, nullptr};
    int w_[kPicCount] = {0, 0, 0};
    int h_[kPicCount] = {0, 0, 0};
    bool ready_[kPicCount] = {false, false, false};
    bool tried_[kPicCount] = {false, false, false};
};

} // namespace pm
