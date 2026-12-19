#include "Satto.h"
#include <cstdio>
#include <cstring>

namespace satto {
bool exercise(HWND, bool);
static void drag(Editor *doc, EdPoint a, EdPoint b) {
    ed_begin(doc, a);
    ed_update(doc, {(a.x + b.x) * .5, (a.y + b.y) * .5}, false);
    ed_end(doc, b, false);
}
static bool write(const char *file, const std::vector<uint8_t> &data) {
    FILE *f = nullptr;
    if (fopen_s(&f, file, "wb") != 0 || !f)
        return false;
    auto n = std::fwrite(data.data(), 1, data.size(), f);
    return std::fclose(f) == 0 && n == data.size();
}
static int failure(int line, const char *expr) {
    FILE *f = nullptr;
    if (fopen_s(&f, "SattoCheck/log.txt", "w") == 0 && f) {
        std::fprintf(f, "Failure at line %d: %s\n", line, expr);
        std::fclose(f);
    }
    return line;
}
#define CHECK(x)                                                                                           \
    do {                                                                                                   \
        if (!(x))                                                                                          \
            return failure(__LINE__, #x);                                                                  \
    } while (0)
int smoke(HWND window, bool isolated) {
    CreateDirectoryW(L"SattoCheck", nullptr);
    CHECK(exercise(window, isolated));
    auto fixture = sample(1440, 900);
    CHECK(fixture && fixture->ok());
    // The same device-context copy as a real capture, without reading the desktop.
    auto source = snapshot(fixture->dc, {0, 0, 1440, 900});
    CHECK(source && source->ok());
    Canvas c(std::move(source), 1.5);
    CHECK(c.frame.ok());
    auto d = c.doc;
    drag(d, {860, 520}, {100, 80});
    auto v = ed_view(d);
    CHECK(v.pixel_crop.x == 150 && v.pixel_crop.y == 120 && v.pixel_crop.w == 1140 &&
          v.pixel_crop.h == 660);
    CHECK(c.layout().size() == 16);
    for (auto b : c.layout())
        CHECK(c.hit({b.area.X + 5., b.area.Y + 5.}) == b.action);
    drag(d, {414, 150}, {578, 186});
    c.render(c.bounds(), true);
    GdiFlush();
    Picture preview;
    preview.w = c.frame.w;
    preview.h = c.frame.h;
    preview.bgra.assign(c.frame.pixels, c.frame.pixels + 4 * size_t(c.frame.w) * c.frame.h);
    CHECK(preview.encode() && write("SattoCheck/WindowsPreview.png", preview.png));
    auto pic = c.compose();
    CHECK(pic && pic->w == 1140 && pic->h == 660);
    size_t red = 0, blue = 0;
    for (size_t i = 0; i < pic->bgra.size(); i += 4) {
        auto p = pic->bgra.data() + i;
        CHECK(p[3] == 255);
        red += p[2] > 220 && p[1] < 100 && p[0] < 100;
        blue += p[0] > 220 && p[1] < 160 && p[2] < 80;
    }
    CHECK(red > 250 && blue > 500);
    ed_history(d, false);
    CHECK(ed_view(d).redo);
    ed_history(d, true);
    CHECK(c.compose()->bgra == pic->bgra);
    ed_tool(d, Select);
    drag(d, {496, 168}, {516, 168});
    CHECK(ed_view(d).selected);
    ed_delete(d);
    CHECK(!ed_view(d).selected);
    ed_history(d, false);
    ed_tool(d, Black);
    drag(d, {200, 160}, {249, 199});
    ed_tool(d, Mosaic);
    drag(d, {356, 305}, {421, 369});
    ed_tool(d, BoxTool);
    drag(d, {552, 155}, {621, 222});
    ed_tool(d, Oval);
    drag(d, {140, 330}, {194, 396});
    ed_tool(d, Pen);
    drag(d, {149, 175}, {308, 175});
    ed_text(d, {302, 350}, {90, 28}, u8"金曜日");
    pic = c.compose();
    CHECK(pic && pic->encode() && write("SattoCheck/WindowsOutput.png", pic->png));
    for (int y = 120; y < 179; ++y)
        for (int x = 150; x < 224; ++x)
            CHECK(std::memcmp(&pic->bgra[(y * pic->w + x) * 4], "\0\0\0\xff", 4) == 0);
    if (isolated) {
        CHECK(toClipboard(window, *pic));
        CHECK(IsClipboardFormatAvailable(CF_DIBV5));
        CHECK(OpenClipboard(window));
        HANDLE h = GetClipboardData(CF_DIBV5);
        auto header = static_cast<const BITMAPV5HEADER *>(GlobalLock(h));
        bool valid = header && header->bV5Width == pic->w && header->bV5Height == -pic->h &&
                     header->bV5SizeImage == pic->bgra.size() &&
                     !std::memcmp(header + 1, pic->bgra.data(), pic->bgra.size());
        if (header)
            GlobalUnlock(h);
        CloseClipboard();
        CHECK(valid);
    }
    CHECK(checkDrag(std::move(pic)));
    return 0;
}
} // namespace satto
