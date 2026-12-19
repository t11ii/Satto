#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include "../native/Editor.h"

namespace satto {
namespace gp = Gdiplus;
static_assert(sizeof(EditorView) == 88 && sizeof(Drawing) == 80 && sizeof(EdRect) == 32);
constexpr size_t maxPixels = 100'000'000;
inline bool validSize(int w, int h) {
    return w > 0 && h > 0 && w <= 32767 && h <= 32767 && size_t(w) * h <= maxPixels;
}
inline bool selected(EditorView v) {
    return v.pixel_crop.w > 0 && v.pixel_crop.h > 0;
}

// A DIB is always top down, BGRA, exactly 4*w bytes per row, with no padding.
struct Surface {
    HDC dc{};
    HBITMAP handle{};
    HGDIOBJ old{};
    int w, h;
    uint8_t *pixels{};
    Surface(int width, int height);
    ~Surface();
    Surface(const Surface &) = delete;
    Surface &operator=(const Surface &) = delete;
    bool ok() const { return pixels && old; }
};
using Image = std::unique_ptr<Surface>;
Image snapshot(HDC source, RECT bounds);
Image sample(int w, int h);
Image fromClipboard(HWND owner);
gp::Color ink(unsigned index);
std::wstring wide(const char *s);
EdPoint measure(const std::wstring &text, double width);

struct Picture {
    int w = 0, h = 0;
    std::vector<uint8_t> bgra;
    std::vector<uint8_t> png;
    bool encode();
};
enum Button : int { None = -1, Grip = 10, Ink, Weight, Undo, Redo, Save, Copy, Close };
struct Slot {
    int action;
    gp::RectF area;
    const wchar_t *tip;
};
struct Canvas {
    Image source;
    Surface frame;
    const double scale;
    Editor *const doc;
    bool flipped = false, hidden = false, typing = false, working = false;
    int hover = None;
    explicit Canvas(Image image, double dpiScale, bool full = false);
    ~Canvas() { ed_free(doc); }
    Canvas(const Canvas &) = delete;
    Canvas &operator=(const Canvas &) = delete;
    std::vector<Slot> layout() const;
    int hit(EdPoint point) const;
    void render(RECT pixels, bool controls);
    std::unique_ptr<Picture> compose();
    RECT bounds() const { return {0, 0, frame.w, frame.h}; }
    EdPoint point(int x, int y) const { return {x / scale, y / scale}; }
    RECT dirty() const;
};

bool toClipboard(HWND owner, const Picture &picture);
bool savePNG(HWND owner, const Picture &picture);
bool dragPNG(HWND owner, std::unique_ptr<Picture> picture);
bool checkDrag(std::unique_ptr<Picture> picture);
int smoke(HWND window, bool isolated);
} // namespace satto
