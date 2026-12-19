#pragma once
#import <AppKit/AppKit.h>
#include <stdbool.h>

// Document points use the flipped (top-left) coordinate system of the canvas.
// On arm64 CGFloat is f64. Keep these records in sync with src/bridge.rs.
typedef struct Editor Editor;
enum {Select, Arrow, BoxTool, Oval, TextTool, Pen, Mosaic, Black};
typedef struct {
    CGRect crop, pixel_crop;
    uint32_t tool, color;
    double width;
    bool busy, undo, redo, selected;
} EditorView;
typedef struct {
    uint32_t tool, color;
    double width;
    CGPoint a,b;
    const CGPoint *points;
    size_t count;
    const char *text;
    bool selected;
} Drawing;
typedef struct {uint8_t *ptr; size_t len;} Bytes;
Editor *ed_new(double, double, CGPoint, bool);
void ed_free(Editor *);
EditorView ed_view(const Editor *);
void ed_tool(Editor *, uint32_t);
void ed_style(Editor *, uint32_t, double);
bool ed_begin(Editor *, CGPoint);
CGRect ed_dirty(const Editor *);
void ed_update(Editor *, CGPoint, bool);
void ed_end(Editor *, CGPoint, bool);
void ed_history(Editor *, bool);
bool ed_escape(Editor *);
void ed_delete(Editor *);
void ed_full(Editor *);
void ed_nudge(Editor *, CGPoint, bool);
void ed_text(Editor *, CGPoint, CGPoint, const char *);
void ed_draw(const Editor *, void *, void (*)(void *,const Drawing *));
void ed_mask(const Editor *,uint8_t *,size_t);
Bytes ed_encode(const uint8_t *,uint32_t,uint32_t);
void ed_free_png(uint8_t *,size_t);
