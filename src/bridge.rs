//! C ABI shared by the AppKit and Win32 front ends. The canvas owns one Editor on
//! the main thread. Mark views borrow its data for a synchronous callback.
//! PNG encoding on the worker thread only receives a detached bitmap.
use crate::{
    editor::*,
    geometry::{Point, Rect, arrow},
    pixels,
};
use std::{
    ffi::{CStr, c_char, c_void},
    slice,
};

#[repr(C)]
pub struct View {
    crop: Rect,
    pixel_crop: Rect,
    tool: u32,
    color: u32,
    width: f64,
    busy: bool,
    undo: bool,
    redo: bool,
    selected: bool,
}
#[repr(C)]
pub struct Drawing {
    tool: u32,
    color: u32,
    width: f64,
    a: Point,
    b: Point,
    points: *const Point,
    count: usize,
    text: *const c_char,
    selected: bool,
}
#[repr(C)]
pub struct Bytes {
    ptr: *mut u8,
    len: usize,
}

#[unsafe(no_mangle)]
extern "C" fn ed_new(w: f64, h: f64, scale: Point, full: bool) -> *mut Editor {
    Box::into_raw(Box::new(Editor::new(Rect::from_size(w, h), scale, full)))
}
#[unsafe(no_mangle)]
unsafe extern "C" fn ed_free(doc: *mut Editor) {
    if !doc.is_null() {
        drop(unsafe { Box::from_raw(doc) })
    }
}
#[unsafe(no_mangle)]
extern "C" fn ed_view(doc: &Editor) -> View {
    View {
        crop: doc.crop,
        pixel_crop: doc.crop.pixels(doc.scale),
        tool: doc.tool,
        color: doc.color,
        width: doc.width,
        busy: doc.busy(),
        undo: doc.can_undo(),
        redo: doc.can_redo(),
        selected: doc.selected.is_some(),
    }
}
#[unsafe(no_mangle)]
extern "C" fn ed_tool(doc: &mut Editor, tool: u32) {
    doc.switch(tool)
}
#[unsafe(no_mangle)]
extern "C" fn ed_style(doc: &mut Editor, color: u32, width: f64) {
    doc.style(color, width)
}
#[unsafe(no_mangle)]
extern "C" fn ed_begin(doc: &mut Editor, q: Point) -> bool {
    doc.begin(q)
}
#[unsafe(no_mangle)]
extern "C" fn ed_dirty(doc: &Editor) -> Rect {
    doc.dirty()
}
#[unsafe(no_mangle)]
extern "C" fn ed_update(doc: &mut Editor, q: Point, shift: bool) {
    doc.update(q, shift)
}
#[unsafe(no_mangle)]
extern "C" fn ed_end(doc: &mut Editor, q: Point, shift: bool) {
    doc.end(q, shift)
}
#[unsafe(no_mangle)]
extern "C" fn ed_history(doc: &mut Editor, forward: bool) {
    doc.history(forward)
}
#[unsafe(no_mangle)]
extern "C" fn ed_escape(doc: &mut Editor) -> bool {
    doc.escape()
}
#[unsafe(no_mangle)]
extern "C" fn ed_delete(doc: &mut Editor) {
    doc.delete()
}
#[unsafe(no_mangle)]
extern "C" fn ed_full(doc: &mut Editor) {
    doc.full()
}
#[unsafe(no_mangle)]
extern "C" fn ed_nudge(doc: &mut Editor, d: Point, shift: bool) {
    doc.nudge(d, shift)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn ed_text(doc: &mut Editor, origin: Point, size: Point, text: *const c_char) {
    if !text.is_null() {
        doc.put_text(origin, size, unsafe { CStr::from_ptr(text) }.to_owned())
    }
}
#[unsafe(no_mangle)]
extern "C" fn ed_draw(
    doc: &Editor,
    ctx: *mut c_void,
    draw: extern "C" fn(*mut c_void, *const Drawing),
) {
    for (i, m) in doc.ordered() {
        let vertices;
        let points = if m.tool == ARROW {
            vertices = arrow(m.a, m.b, m.width);
            &vertices[..]
        } else {
            m.path.as_slice()
        };
        let record = Drawing {
            tool: m.tool,
            color: m.color,
            width: m.width,
            a: m.a,
            b: m.b,
            points: points.as_ptr(),
            count: points.len(),
            text: m.text.as_ptr(),
            selected: doc.selected == Some(i),
        };
        draw(ctx, &record)
    }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn ed_mask(doc: &Editor, rgba: *mut u8, len: usize) {
    pixels::mask(doc, doc.crop.pixels(doc.scale), unsafe {
        slice::from_raw_parts_mut(rgba, len)
    })
}
#[unsafe(no_mangle)]
unsafe extern "C" fn ed_encode(rgba: *const u8, w: u32, h: u32) -> Bytes {
    let data = unsafe { slice::from_raw_parts(rgba, w as usize * h as usize * 4) };
    match pixels::encode(data, w, h) {
        Ok(buf) => {
            let len = buf.len();
            Bytes {
                ptr: Box::into_raw(buf.into_boxed_slice()).cast(),
                len,
            }
        }
        Err(_) => Bytes {
            ptr: std::ptr::null_mut(),
            len: 0,
        },
    }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn ed_free_png(ptr: *mut u8, len: usize) {
    drop(unsafe { Box::from_raw(std::ptr::slice_from_raw_parts_mut(ptr, len)) })
}

#[cfg(windows)]
#[unsafe(no_mangle)]
unsafe extern "C" fn ed_mosaic(
    doc: &Editor,
    src: *const u8,
    dst: *mut u8,
    w: u32,
    h: u32,
    dirty: Rect,
) {
    // Distinct 32-bpp DIBs, kept alive for the duration of the synchronous render.
    let n = w as usize * h as usize * 4;
    crate::win_pixels::mosaic(
        doc,
        unsafe { slice::from_raw_parts(src, n) },
        unsafe { slice::from_raw_parts_mut(dst, n) },
        w as usize,
        h as usize,
        dirty,
    )
}

#[cfg(windows)]
#[unsafe(no_mangle)]
unsafe extern "C" fn ed_encode_bgra(bgra: *const u8, w: u32, h: u32) -> Bytes {
    let rgba = crate::win_pixels::rgba(unsafe {
        slice::from_raw_parts(bgra, w as usize * h as usize * 4)
    });
    unsafe { ed_encode(rgba.as_ptr(), w, h) }
}
