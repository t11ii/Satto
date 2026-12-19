#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

// Top-left origin. Keep the 64-bit layouts in sync with src/bridge.rs.
#ifdef __APPLE__
#import <AppKit/AppKit.h>
typedef CGPoint EdPoint;
typedef CGRect EdRect;
#else
typedef struct { double x, y; } EdPoint;
typedef struct { double x, y, w, h; } EdRect;
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Editor Editor;
enum {Select, Arrow, BoxTool, Oval, TextTool, Pen, Mosaic, Black};
typedef struct {
    EdRect crop, pixel_crop;
    uint32_t tool, color;
    double width;
    bool busy, undo, redo, selected;
} EditorView;
typedef struct {
    uint32_t tool, color;
    double width;
    EdPoint a,b;
    const EdPoint *points;
    size_t count;
    const char *text;
    bool selected;
} Drawing;
typedef struct {uint8_t *ptr; size_t len;} Bytes;
Editor *ed_new(double, double, EdPoint, bool);
void ed_free(Editor *);
EditorView ed_view(const Editor *);
void ed_tool(Editor *, uint32_t);
void ed_style(Editor *, uint32_t, double);
bool ed_begin(Editor *, EdPoint);
EdRect ed_dirty(const Editor *);
void ed_update(Editor *, EdPoint, bool);
void ed_end(Editor *, EdPoint, bool);
void ed_history(Editor *, bool);
bool ed_escape(Editor *);
void ed_delete(Editor *);
void ed_full(Editor *);
void ed_nudge(Editor *, EdPoint, bool);
void ed_text(Editor *, EdPoint, EdPoint, const char *);
void ed_draw(const Editor *, void *, void (*)(void *,const Drawing *));
void ed_mask(const Editor *,uint8_t *,size_t);
Bytes ed_encode(const uint8_t *,uint32_t,uint32_t);
void ed_free_png(uint8_t *,size_t);
#ifdef _WIN32
void ed_mosaic(const Editor *, const uint8_t *, uint8_t *, uint32_t, uint32_t, EdRect);
Bytes ed_encode_bgra(const uint8_t *, uint32_t, uint32_t);
#endif
#ifdef __cplusplus
}
#endif
