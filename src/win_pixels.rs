//! Windows surfaces are tightly packed top-down BGRX, in physical pixels.
//! Only the detached, cropped copy is handed to the PNG worker.
use crate::{
    editor::{Editor, MOSAIC},
    geometry::Rect,
};

pub fn rgba(bgra: &[u8]) -> Vec<u8> {
    let mut out = bgra.to_vec();
    for pixel in out.as_chunks_mut::<4>().0 {
        pixel.swap(0, 2);
        pixel[3] = 255;
    }
    out
}

pub fn mosaic(doc: &Editor, src: &[u8], dst: &mut [u8], w: usize, h: usize, dirty: Rect) {
    if w == 0
        || h == 0
        || w.checked_mul(h).and_then(|n| n.checked_mul(4)) != Some(src.len())
        || src.len() != dst.len()
    {
        return;
    }
    let crop = doc.crop.pixels(doc.scale);
    let step = (11. * doc.scale.x).round().max(1.) as usize;
    for mark in doc.marks.iter().filter(|m| m.tool == MOSAIC) {
        let r = mark.rect().pixels(doc.scale);
        let l = crop.x.max(r.x) as usize;
        let t = crop.y.max(r.y) as usize;
        let right = w.min(crop.end().x.min(r.end().x) as usize);
        let bottom = h.min(crop.end().y.min(r.end().y) as usize);
        // Anchor the grid to the cropped mark, never to the invalidation rectangle.
        // A one-pixel repaint must give exactly the same result as a full export.
        for y in (t..bottom).step_by(step) {
            let y2 = bottom.min(y + step);
            let top = y.max(dirty.y as usize);
            let end = y2.min(dirty.end().y as usize);
            if top >= end {
                continue;
            }
            for x in (l..right).step_by(step) {
                let x2 = right.min(x + step);
                let start = x.max(dirty.x as usize);
                let stop = x2.min(dirty.end().x as usize);
                if start >= stop {
                    continue;
                }
                let mut sum = [0u32; 3];
                for row in y..y2 {
                    for [b, g, r, _] in src[4 * (row * w + x)..4 * (row * w + x2)]
                        .as_chunks::<4>()
                        .0
                    {
                        sum[0] += u32::from(*b);
                        sum[1] += u32::from(*g);
                        sum[2] += u32::from(*r);
                    }
                }
                let count = ((y2 - y) * (x2 - x)) as u32;
                let [b, g, r] = sum.map(|n| (n / count) as u8);
                for row in top..end {
                    dst[4 * (row * w + start)..4 * (row * w + stop)]
                        .as_chunks_mut::<4>()
                        .0
                        .fill([b, g, r, 255]);
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{editor::BLACK, geometry::p, pixels};
    #[test]
    fn clipped_mosaic_never_samples_hidden_rows_or_columns() {
        let mut doc = Editor::new(Rect::from_size(30., 20.), p(1., 1.), true);
        doc.switch(MOSAIC);
        doc.begin(p(8., 7.));
        doc.end(p(29., 19.), false);
        doc.crop = Rect::between(p(10., 8.), p(23., 18.));
        let mut src = vec![255; 30 * 20 * 4];
        for y in 8..18 {
            for x in 10..23 {
                let i = 4 * (y * 30 + x);
                src[i..i + 4].copy_from_slice(&[x as u8, y as u8, 50, 0]);
            }
        }
        let mut full = src.clone();
        mosaic(&doc, &src, &mut full, 30, 20, doc.area);
        for y in 0..20 {
            for x in 0..30 {
                let i = 4 * (y * 30 + x);
                let pixel = if (10..23).contains(&x) && (8..18).contains(&y) {
                    [if x < 21 { 15 } else { 21 }, 12, 50, 255]
                } else {
                    [255; 4]
                };
                assert_eq!(full[i..i + 4], pixel);
            }
        }
        let mut partial = src.clone();
        for x in 0..30 {
            mosaic(
                &doc,
                &src,
                &mut partial,
                30,
                20,
                Rect {
                    x: x as f64,
                    y: 0.,
                    w: 1.,
                    h: 20.,
                },
            );
        }
        assert_eq!(partial, full);
    }
    #[test]
    fn scaled_black_mask_and_png_channel_order() {
        let mut doc = Editor::new(Rect::from_size(60., 50.), p(1.5, 1.5), true);
        doc.switch(BLACK);
        doc.begin(p(12.5, 15.5));
        doc.end(p(15., 19.), false);
        let crop = Rect::between(p(17., 22.), p(24., 30.));
        let mut data = [7, 24, 195, 0].repeat(56);
        pixels::mask(&doc, crop, &mut data);
        let png = pixels::encode(&rgba(&data), 7, 8).unwrap();
        let mut decoded = vec![0u8; 7 * 8 * 4];
        png::Decoder::new(std::io::Cursor::new(png))
            .read_info()
            .unwrap()
            .next_frame(&mut decoded)
            .unwrap();
        for (idx, pixel) in decoded.as_chunks::<4>().0.iter().enumerate() {
            let expected = if (1..6).contains(&(idx % 7)) && (1..7).contains(&(idx / 7)) {
                [0, 0, 0, 255]
            } else {
                [195, 24, 7, 255]
            };
            assert_eq!(*pixel, expected);
        }
    }
}
