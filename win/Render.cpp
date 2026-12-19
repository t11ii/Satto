#include "Satto.h"
#include <cstring>

namespace satto {
using gp::Color;
using gp::Graphics;
using gp::PointF;
using gp::RectF;
using gp::SolidBrush;

Surface::Surface(int width, int height) : w(width), h(height) {
    if (!validSize(w, h))
        return;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return;
    void *bits = nullptr;
    handle = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!handle)
        return;
    pixels = static_cast<uint8_t *>(bits);
    old = SelectObject(dc, handle);
}
Surface::~Surface() {
    if (old)
        SelectObject(dc, old);
    if (handle)
        DeleteObject(handle);
    if (dc)
        DeleteDC(dc);
}
Image snapshot(HDC source, RECT bounds) {
    auto image = std::make_unique<Surface>(bounds.right - bounds.left, bounds.bottom - bounds.top);
    if (!source || !image->ok() ||
        !BitBlt(image->dc, 0, 0, image->w, image->h, source, bounds.left, bounds.top, SRCCOPY | CAPTUREBLT))
        return {};
    GdiFlush();
    return image;
}
Color ink(unsigned i) {
    static const Color palette[] = {Color(247, 43, 46), Color(23, 105, 252), Color(10, 181, 110),
                                    Color(255, 168, 3), Color(20, 23, 31),   Color(255, 255, 255)};
    return palette[std::min(i, 5u)];
}
std::wstring wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, nullptr, 0);
    if (!n)
        return {};
    std::wstring text(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, text.data(), n);
    text.pop_back();
    return text;
}
static const wchar_t *face() {
    static const bool japanese = gp::FontFamily(L"Yu Gothic UI").IsAvailable() != FALSE;
    return japanese ? L"Yu Gothic UI" : L"Segoe UI";
}
static void label(Graphics &g, const wchar_t *text, RectF r, float size, Color color, bool bold = true) {
    gp::Font font(face(), size, bold ? gp::FontStyleBold : gp::FontStyleRegular, gp::UnitPixel);
    gp::StringFormat style;
    style.SetAlignment(gp::StringAlignmentCenter);
    style.SetLineAlignment(gp::StringAlignmentCenter);
    style.SetFormatFlags(gp::StringFormatFlagsNoWrap);
    SolidBrush brush(color);
    g.DrawString(text, -1, &font, r, &style, &brush);
}
static void rounded(Graphics &g, RectF r, float radius, Color color) {
    gp::GraphicsPath path;
    float d = 2 * radius;
    path.AddArc(r.X, r.Y, d, d, 180.f, 90.f);
    path.AddArc(r.GetRight() - d, r.Y, d, d, 270.f, 90.f);
    path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0.f, 90.f);
    path.AddArc(r.X, r.GetBottom() - d, d, d, 90.f, 90.f);
    path.CloseFigure();
    SolidBrush brush(color);
    g.FillPath(&brush, &path);
}
static PointF pt(EdPoint p) {
    return {float(p.x), float(p.y)};
}
static RectF rect(EdRect v) {
    return {float(v.x), float(v.y), float(v.w), float(v.h)};
}
static RectF box(const Drawing &d) {
    return {float(std::min(d.a.x, d.b.x)), float(std::min(d.a.y, d.b.y)), float(std::abs(d.a.x - d.b.x)),
            float(std::abs(d.a.y - d.b.y))};
}
EdPoint measure(const std::wstring &s, double width) {
    gp::Bitmap b(1, 1);
    Graphics g(&b);
    gp::Font font(face(), float(12 + 3 * width), gp::FontStyleBold, gp::UnitPixel);
    RectF r;
    g.MeasureString(s.c_str(), -1, &font, PointF(0, 0), gp::StringFormat::GenericTypographic(), &r);
    return {std::ceil(r.Width), std::ceil(r.Height)};
}
Image sample(int w, int h) {
    auto s = std::make_unique<Surface>(w, h);
    if (!s->ok())
        return {};
    Graphics g(s->dc);
    g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(gp::TextRenderingHintAntiAliasGridFit);
    g.Clear(Color(231, 237, 246));
    float k = std::min(w / 960.f, h / 600.f);
    g.TranslateTransform((w - 960 * k) / 2, (h - 600 * k) / 2);
    g.ScaleTransform(k, k);
    rounded(g, {100, 80, 760, 440}, 18, ink(5));
    label(g, L"週間アクセス数", {133, 111, 192, 36}, 23, ink(4));
    label(g, L"サンプル", {715, 113, 116, 32}, 15, Color(93, 107, 130));
    gp::Pen lines(Color(224, 231, 240), 1.f);
    for (int i = 0; i < 5; ++i)
        g.DrawLine(&lines, 153, 185 + i * 62, 807, 185 + i * 62);
    PointF points[] = {{170, 361}, {274, 300}, {378, 336}, {482, 278}, {586, 189}, {690, 252}, {794, 235}};
    gp::Pen line(ink(1), 4.f);
    SolidBrush dot(ink(1));
    g.DrawLines(&line, points, 7);
    int i = 0;
    for (auto p : points) {
        g.FillEllipse(&dot, p.X - 6, p.Y - 6, 12.f, 12.f);
        std::wstring day(1, L"月火水木金土日"[i++]);
        label(g, day.c_str(), {p.X - 18, 448, 36, 30}, 15, Color(70, 86, 110), false);
    }
    return s;
}

static void grip(Graphics &g, PointF p) {
    gp::Pen edge(ink(1), 1.5f);
    SolidBrush fill(ink(5));
    g.FillRectangle(&fill, p.X - 3.5f, p.Y - 3.5f, 7.f, 7.f);
    g.DrawRectangle(&edge, p.X - 3.5f, p.Y - 3.5f, 7.f, 7.f);
}
static void handles(Graphics &g, RectF r) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            if (i != 1 || j != 1)
                grip(g, {r.X + i * r.Width / 2, r.Y + j * r.Height / 2});
}
struct Scene {
    Graphics &g;
    bool controls;
    float scale;
};
static void drawMark(void *opaque, const Drawing *d) {
    auto &scene = *static_cast<Scene *>(opaque);
    auto &g = scene.g;
    Color color = ink(d->color), edge = ink(d->color == 5 ? 4 : 5);
    auto r = box(*d);
    auto width = float(d->width);
    gp::Pen line(color, width), border(edge, width + 2.5f);
    line.SetLineJoin(gp::LineJoinRound);
    border.SetLineJoin(gp::LineJoinRound);
    SolidBrush fill(color);
    switch (d->tool) {
    case Arrow:
    case Pen: {
        if (d->count < 2)
            break;
        std::vector<PointF> points;
        points.reserve(d->count);
        for (size_t i = 0; i < d->count; ++i)
            points.push_back(pt(d->points[i]));
        if (d->tool == Arrow) {
            border.SetWidth(std::max(2.f, width * .9f));
            g.DrawPolygon(&border, points.data(), int(points.size()));
            g.FillPolygon(&fill, points.data(), int(points.size()));
        } else {
            line.SetLineCap(gp::LineCapRound, gp::LineCapRound, gp::DashCapRound);
            g.DrawLines(&line, points.data(), int(points.size()));
        }
        break;
    }
    case BoxTool:
    case Oval:
        if (r.Width > 0 && r.Height > 0) {
            for (auto p : {&border, &line}) {
                if (d->tool == Oval)
                    g.DrawEllipse(p, r);
                else
                    g.DrawRectangle(p, r);
            }
        }
        break;
    case TextTool: {
        auto s = wide(d->text);
        gp::Font font(face(), 12 + 3 * width, gp::FontStyleBold, gp::UnitPixel);
        const auto *fmt = gp::StringFormat::GenericTypographic();
        auto pos = pt(d->a);
        SolidBrush outline(edge);
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
                if (x || y)
                    g.DrawString(s.c_str(), -1, &font, PointF(pos.X + x, pos.Y + y), fmt, &outline);
        g.DrawString(s.c_str(), -1, &font, pos, fmt, &fill);
        break;
    }
    case Black: {
        // Export is also masked by Rust after every rendering operation.
        auto mode = g.GetSmoothingMode();
        g.SetSmoothingMode(gp::SmoothingModeNone);
        SolidBrush black(Color(0, 0, 0));
        float s = scene.scale;
        float x = std::floor(r.X * s) / s, y = std::floor(r.Y * s) / s;
        g.FillRectangle(&black, x, y, std::ceil(r.GetRight() * s) / s - x,
                        std::ceil(r.GetBottom() * s) / s - y);
        g.SetSmoothingMode(mode);
        break;
    }
    }
    if (scene.controls && d->selected) {
        if (d->tool == Arrow) {
            grip(g, pt(d->a));
            grip(g, pt(d->b));
        } else {
            gp::Pen dash(ink(1), 1.25f);
            dash.SetDashStyle(gp::DashStyleDash);
            RectF outline = r;
            outline.Inflate(3, 3);
            g.DrawRectangle(&dash, outline);
            if (d->tool != Pen && d->tool != TextTool)
                handles(g, r);
        }
    }
}

Canvas::Canvas(Image image, double dpiScale, bool full)
    : source(std::move(image)), frame(source->w, source->h), scale(dpiScale),
      doc(ed_new(frame.w / scale, frame.h / scale, {scale, scale}, full)) {
}
RECT Canvas::dirty() const {
    auto r = ed_dirty(doc);
    return {LONG(std::floor(r.x * scale)) - 2, LONG(std::floor(r.y * scale)) - 2,
            LONG(std::ceil((r.x + r.w) * scale)) + 2, LONG(std::ceil((r.y + r.h) * scale)) + 2};
}
std::vector<Slot> Canvas::layout() const {
    auto v = ed_view(doc);
    if (!selected(v) || v.busy || hidden || typing || working)
        return {};
    static const struct {
        int action;
        const wchar_t *tip;
    } items[] = {{Grip, L"画像をドラッグ"},
                 {Select, L"選択・移動   V"},
                 {Arrow, L"矢印   A   /   Shift で45°刻み"},
                 {BoxTool, L"四角   R"},
                 {Oval, L"楕円   O"},
                 {TextTool, L"文字   T"},
                 {Pen, L"ペン   P"},
                 {Mosaic, L"モザイク   X"},
                 {Black, L"黒塗り   B"},
                 {Ink, L"色"},
                 {Weight, L"太さ・文字サイズ"},
                 {Undo, L"取り消し   Ctrl+Z"},
                 {Redo, L"やり直し   Ctrl+Shift+Z"},
                 {Save, L"PNGで保存   Ctrl+S"},
                 {Copy, L"コピーして閉じる   Enter"},
                 {Close, L"破棄して閉じる   Esc"}};
    float width = float(frame.w / scale), height = float(frame.h / scale);
    if (width < 240 || height < 105)
        return {};
    auto r = rect(v.crop);
    // Two rows on narrow portrait displays. The same rectangles drive hit testing.
    int columns = width >= 610 ? 16 : 8;
    float cell = std::min(34.f, (width - 30) / (columns + 1));
    float w = (columns + 1) * cell + 12, h = 16 / columns * cell + 12;
    float x = std::clamp(r.X + (r.Width - w) / 2, 6.f, std::max(6.f, width - w - 6));
    float below = r.GetBottom() + 12, above = r.Y - 12 - h;
    bool bottom = below + h + 6 < height, top = above >= 6;
    float y = bottom ? below : top ? above : height - h - 10;
    if (flipped)
        y = bottom && top ? above : top ? height - h - 10 : 10;
    std::vector<Slot> result;
    float pos = x + 6;
    for (int i = 0; i < 16; ++i) {
        if (i == columns) {
            y += cell;
            pos = x + 6;
        }
        float span = items[i].action == Copy ? 2 * cell : cell;
        result.push_back({items[i].action, {pos, y + 6, span, cell}, items[i].tip});
        pos += span;
    }
    return result;
}
int Canvas::hit(EdPoint p) const {
    for (const auto &b : layout())
        if (b.area.Contains(pt(p)))
            return b.action;
    return None;
}
static void icon(Graphics &g, int action, RectF r, Color color, EditorView v) {
    auto state = g.Save();
    g.TranslateTransform(r.X + r.Width / 2, r.Y + r.Height / 2);
    g.ScaleTransform(r.Height / 34.f, r.Height / 34.f);
    gp::Pen line(color, 1.9f);
    line.SetLineCap(gp::LineCapRound, gp::LineCapRound, gp::DashCapRound);
    line.SetLineJoin(gp::LineJoinRound);
    SolidBrush fill(color);
    switch (action) {
    case Grip:
        for (int x : {-3, 3})
            for (int y : {-6, 0, 6})
                g.FillEllipse(&fill, x - 2, y - 2, 4, 4);
        break;
    case Select: {
        PointF p[] = {{-7, -9}, {8, 0}, {2, 2}, {6, 9}, {2, 10}, {-2, 3}, {-6, 7}};
        g.FillPolygon(&fill, p, 7);
        break;
    }
    case Arrow:
        g.DrawLine(&line, -8, 8, 7, -7);
        g.DrawLine(&line, -3, -7, 7, -7);
        g.DrawLine(&line, 7, -7, 7, 3);
        break;
    case BoxTool:
        g.DrawRectangle(&line, -9, -7, 18, 14);
        break;
    case Oval:
        g.DrawEllipse(&line, -9, -7, 18, 14);
        break;
    case TextTool:
        g.DrawLine(&line, -7, -8, 7, -8);
        g.DrawLine(&line, 0, -8, 0, 8);
        g.DrawLine(&line, -4, 8, 4, 8);
        break;
    case Pen:
        g.RotateTransform(42);
        g.DrawRectangle(&line, -3, -9, 6, 13);
        g.DrawLine(&line, -3, 4, 0, 10);
        g.DrawLine(&line, 0, 10, 3, 4);
        break;
    case Mosaic:
        for (int x : {-8, -2, 4})
            for (int y : {-8, -2, 4})
                g.FillRectangle(&fill, x, y, 4, 4);
        break;
    case Black:
        g.FillRectangle(&fill, -9, -6, 18, 12);
        break;
    case Ink: {
        SolidBrush b(ink(v.color));
        g.FillEllipse(&b, -9, -9, 18, 18);
        g.DrawEllipse(&line, -9, -9, 18, 18);
        break;
    }
    case Weight:
        for (int y : {-6, 0, 6}) {
            line.SetWidth(y / 3.f + 3.f);
            g.DrawLine(&line, -7, y, 7, y);
        }
        break;
    case Undo:
    case Redo:
        if (action == Redo)
            g.ScaleTransform(-1, 1);
        g.DrawLine(&line, -8, -4, 2, -4);
        g.DrawLine(&line, -8, -4, -3, -9);
        g.DrawLine(&line, -8, -4, -3, 1);
        g.DrawArc(&line, -4, -4, 12, 12, -90.f, 180.f);
        g.DrawLine(&line, 2, 8, -4, 8);
        break;
    case Save:
        g.DrawLine(&line, 0, -9, 0, 3);
        g.DrawLine(&line, -5, -2, 0, 3);
        g.DrawLine(&line, 5, -2, 0, 3);
        g.DrawLine(&line, -8, 4, -8, 8);
        g.DrawLine(&line, -8, 8, 8, 8);
        g.DrawLine(&line, 8, 8, 8, 4);
        break;
    case Copy:
        label(g, L"コピー", {-32, -14, 64, 28}, 14, color);
        break;
    case Close:
        g.DrawLine(&line, -6, -6, 6, 6);
        g.DrawLine(&line, 6, -6, -6, 6);
        break;
    }
    g.Restore(state);
}
static void toolbar(Graphics &g, const Canvas &c, EditorView v) {
    auto buttons = c.layout();
    if (buttons.empty())
        return;
    auto a = buttons.front().area, b = buttons.back().area;
    RectF bar(a.X - 6, a.Y - 6, b.GetRight() - a.X + 12, b.GetBottom() - a.Y + 12);
    RectF shadow = bar;
    shadow.Offset(0.f, 3.f);
    shadow.Inflate(1.5f, 1.5f);
    rounded(g, shadow, 13, Color(60, 0, 0, 0));
    rounded(g, bar, 12, Color(25, 31, 46));
    for (auto &item : buttons) {
        auto r = item.area;
        r.Inflate(-1.5f, -1.5f);
        int tag = item.action;
        bool chosen = tag == int(v.tool), hover = tag == c.hover,
             disabled = (tag == Undo && !v.undo) || (tag == Redo && !v.redo);
        if (chosen || hover || tag == Copy)
            rounded(g, r, 6, chosen ? ink(5) : tag == Copy ? ink(1) : Color(67, 76, 98));
        icon(g, tag, item.area, chosen ? ink(4) : disabled ? Color(104, 113, 135) : ink(5), v);
        if (hover) {
            float w = std::min(float(c.frame.w / c.scale) - 8, 32 + float(wcslen(item.tip)) * 13);
            float x =
                std::clamp(r.X + (r.Width - w) / 2, 4.f, std::max(4.f, float(c.frame.w / c.scale) - w - 4));
            RectF hint(x, bar.Y > 40 ? bar.Y - 35 : bar.GetBottom() + 7, w, 28);
            rounded(g, hint, 6, Color(240, 25, 31, 46));
            label(g, item.tip, hint, 12, ink(5));
        }
    }
}
void Canvas::render(RECT area, bool controls) {
    auto v = ed_view(doc);
    int w = area.right - area.left, h = area.bottom - area.top;
    if (w <= 0 || h <= 0)
        return;
    BitBlt(frame.dc, area.left, area.top, w, h, source->dc, area.left, area.top, SRCCOPY);
    GdiFlush();
    if (selected(v))
        ed_mosaic(doc, source->pixels, frame.pixels, frame.w, frame.h,
                  {double(area.left), double(area.top), double(w), double(h)});
    Graphics g(frame.dc);
    g.SetPageUnit(gp::UnitPixel);
    g.SetClip(gp::Rect(area.left, area.top, w, h));
    g.ScaleTransform(float(scale), float(scale));
    g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(gp::TextRenderingHintAntiAliasGridFit);
    auto r = rect(v.crop);
    float width = float(frame.w / scale), height = float(frame.h / scale);
    if (controls) {
        auto state = g.Save();
        if (selected(v))
            g.ExcludeClip(r);
        SolidBrush shade(Color(102, 8, 15, 30));
        g.FillRectangle(&shade, 0.f, 0.f, width, height);
        g.Restore(state);
    }
    if (selected(v)) {
        auto state = g.Save();
        g.SetClip(r, gp::CombineModeIntersect);
        Scene scene{g, controls, float(scale)};
        ed_draw(doc, &scene, drawMark);
        g.Restore(state);
        if (!controls)
            return;
        gp::Pen outline(ink(1), 1.5f);
        g.DrawRectangle(&outline, r);
        if (!typing && !working)
            handles(g, r);
        if (!hidden && !typing && width >= 150 && height >= 45) {
            wchar_t size[64];
            swprintf(size, 64, L"%d × %d px", int(v.pixel_crop.w), int(v.pixel_crop.h));
            float x = std::clamp(r.X, 4.f, std::max(4.f, width - 146));
            RectF badge(x, r.Y > 35 ? r.Y - 32 : 5, 142, 25);
            rounded(g, badge, 6, Color(228, 22, 30, 47));
            label(g, working ? L"書き出し中…" : size, badge, 12, ink(5));
        }
        toolbar(g, *this, v);
    } else if (controls && !v.busy) {
        float wHint = std::min(width - 12, 390.f);
        RectF hint((width - wHint) / 2, 20, wHint, 38);
        rounded(g, hint, 10, Color(230, 22, 30, 47));
        label(g, L"ドラッグで範囲を選択     Ctrl+A  全画面     Esc  取消", hint, 13, ink(5));
    }
}
std::unique_ptr<Picture> Canvas::compose() {
    auto v = ed_view(doc);
    if (!selected(v) || v.busy || typing)
        return {};
    auto p = v.pixel_crop;
    int x = int(p.x), y = int(p.y), w = int(p.w), h = int(p.h);
    if (!validSize(w, h) || x < 0 || y < 0 || x + w > frame.w || y + h > frame.h)
        return {};
    // Repaint without the toolbar, overlay or handles, then detach only the crop.
    render({x, y, x + w, y + h}, false);
    GdiFlush();
    auto pic = std::make_unique<Picture>();
    pic->w = w;
    pic->h = h;
    pic->bgra.resize(size_t(w) * h * 4);
    for (int row = 0; row < h; ++row)
        std::memcpy(pic->bgra.data() + size_t(row) * w * 4,
                    frame.pixels + 4 * (size_t(y + row) * frame.w + x), size_t(w) * 4);
    for (size_t i = 3; i < pic->bgra.size(); i += 4)
        pic->bgra[i] = 255;
    ed_mask(doc, pic->bgra.data(), pic->bgra.size());
    return pic;
}
bool Picture::encode() {
    Bytes data = ed_encode_bgra(bgra.data(), w, h);
    if (!data.ptr)
        return false;
    png.assign(data.ptr, data.ptr + data.len);
    ed_free_png(data.ptr, data.len);
    return true;
}
} // namespace satto
