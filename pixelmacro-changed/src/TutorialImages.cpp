#include "TutorialImages.h"

#include "imgui_internal.h"

#include <algorithm>
#include <cstring>
#include <objbase.h>
#include <windows.h>
#include <gdiplus.h>

namespace pm {
namespace {

constexpr int kPicResId[kPicCount] = {201, 202, 203};

bool LoadResource(int id, std::vector<std::uint8_t>& out) {
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (res == nullptr) return false;
    HGLOBAL handle = LoadResource(nullptr, res);
    if (handle == nullptr) return false;
    void* data = LockResource(handle);
    const DWORD size = SizeofResource(nullptr, res);
    if (data == nullptr || size == 0) return false;
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    out.assign(bytes, bytes + size);
    return true;
}

} // namespace

bool TutorialImages::DecodeJpeg(const void* data, std::size_t size, std::vector<std::uint8_t>& out, int& outW,
                                int& outH) {
    if (data == nullptr || size < 4) return false;
    // A JPEG stream needs bit 0 of the stream size cleared to be read from a
    // memory buffer.
    const ULONG streamSize = static_cast<ULONG>(size) & ~1UL;
    if (streamSize == 0) return false;

    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return false;

    bool ok = false;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, streamSize);
    if (mem != nullptr) {
        void* dst = GlobalLock(mem);
        if (dst != nullptr) {
            std::memcpy(dst, data, streamSize);
            GlobalUnlock(mem);
            IStream* stream = nullptr;
            if (SUCCEEDED(CreateStreamOnHGlobal(mem, FALSE, &stream)) && stream != nullptr) {
                Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromStream(stream, FALSE);
                if (bmp != nullptr && bmp->GetLastStatus() == Gdiplus::Ok) {
                    const int w = static_cast<int>(bmp->GetWidth());
                    const int h = static_cast<int>(bmp->GetHeight());
                    if (w > 0 && h > 0 && w <= 4096 && h <= 4096) {
                        Gdiplus::Bitmap* rgb = new Gdiplus::Bitmap(w, h, PixelFormat32bppARGB);
                        if (rgb != nullptr && rgb->GetLastStatus() == Gdiplus::Ok) {
                            Gdiplus::Graphics g(rgb);
                            g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
                            g.DrawImage(bmp, 0, 0, w, h);
                        }
                        if (rgb != nullptr && rgb->GetLastStatus() == Gdiplus::Ok) {
                            Gdiplus::Rect rect(0, 0, w, h);
                            Gdiplus::BitmapData bits{};
                            if (rgb->LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB,
                                              &bits) == Gdiplus::Ok) {
                                out.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
                                for (int y = 0; y < h; ++y) {
                                    const auto* row = static_cast<const std::uint8_t*>(bits.Scan0) +
                                                      static_cast<std::ptrdiff_t>(y) * bits.Stride;
                                    std::uint8_t* dst = out.data() + static_cast<std::size_t>(y) * w * 4;
                                    for (int x = 0; x < w; ++x) {
                                        // GDI+ gives BGRA; ImGui textures need RGBA.
                                        dst[x * 4 + 0] = row[x * 4 + 2];
                                        dst[x * 4 + 1] = row[x * 4 + 1];
                                        dst[x * 4 + 2] = row[x * 4 + 0];
                                        dst[x * 4 + 3] = 255;
                                    }
                                }
                                rgb->UnlockBits(&bits);
                                outW = w;
                                outH = h;
                                ok = true;
                            }
                        }
                        delete rgb;
                    }
                }
                delete bmp;
                stream->Release();
            }
        }
        GlobalFree(mem);
    }
    Gdiplus::GdiplusShutdown(token);
    return ok;
}

void TutorialImages::Ensure() {
    if (ImGui::GetCurrentContext() == nullptr) return;
    for (int i = 0; i < kPicCount; ++i) {
        if (ready_[i] || tried_[i]) continue;
        tried_[i] = true;
        std::vector<std::uint8_t> file;
        if (!LoadResource(kPicResId[i], file)) continue;
        std::vector<std::uint8_t> pixels;
        int w = 0;
        int h = 0;
        if (!DecodeJpeg(file.data(), file.size(), pixels, w, h)) continue;
        ImTextureData* data = new ImTextureData();
        data->Create(ImTextureFormat_RGBA32, w, h);
        if (data->Pixels == nullptr) {
            delete data;
            continue;
        }
        std::memcpy(data->Pixels, pixels.data(), pixels.size());
        data->UsedRect = ImTextureRect{0, 0, static_cast<unsigned short>(w), static_cast<unsigned short>(h)};
        data->SetStatus(ImTextureStatus_WantCreate);
        ImGui::RegisterUserTexture(data);
        tex_[i] = data;
        w_[i] = w;
        h_[i] = h;
        ready_[i] = true;
    }
}

ImVec2 TutorialImages::Draw(ImDrawList* dl, int index, const ImVec2& topLeft, const ImVec2& maxSize,
                            float rounding) {
    if (!Ready(index) || dl == nullptr) return ImVec2(0.0f, 0.0f);
    const float srcW = static_cast<float>(w_[index]);
    const float srcH = static_cast<float>(h_[index]);
    if (srcW <= 0.0f || srcH <= 0.0f) return ImVec2(0.0f, 0.0f);
    float w = maxSize.x;
    float h = w * (srcH / srcW);
    if (h > maxSize.y) {
        h = maxSize.y;
        w = h * (srcW / srcH);
    }
    if (w <= 1.0f || h <= 1.0f) return ImVec2(0.0f, 0.0f);
    const ImVec2 a = topLeft;
    const ImVec2 b = ImVec2(topLeft.x + w, topLeft.y + h);
    dl->AddImageRounded(tex_[index]->GetTexRef(), a, b, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                        IM_COL32(255, 255, 255, 255), rounding);
    return ImVec2(w, h);
}

} // namespace pm
