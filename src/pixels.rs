use crate::{
    editor::{BLACK, Editor},
    geometry::Rect,
};

pub fn mask(doc: &Editor, crop: Rect, pixels: &mut [u8]) {
    let w = crop.w as usize;
    let h = crop.h as usize;
    if w == 0 || h == 0 || pixels.len() != w * h * 4 {
        return;
    }
    for mark in doc.marks.iter().filter(|m| m.tool == BLACK) {
        let bounds = mark.rect().pixels(doc.scale);
        let x1 = ((bounds.x - crop.x) as usize).min(w);
        let x2 = ((bounds.end().x - crop.x) as usize).min(w);
        let y1 = ((bounds.y - crop.y) as usize).min(h);
        let y2 = ((bounds.end().y - crop.y) as usize).min(h);
        for y in y1..y2 {
            for color in pixels[(y * w + x1) * 4..(y * w + x2) * 4]
                .as_chunks_mut::<4>()
                .0
            {
                color.copy_from_slice(&[0, 0, 0, 255]);
            }
        }
    }
}

pub fn encode(rgba: &[u8], w: u32, h: u32) -> Result<Vec<u8>, png::EncodingError> {
    let mut out = Vec::with_capacity(rgba.len().min(512 * 1024));
    {
        let mut encoder = png::Encoder::new(&mut out, w, h);
        encoder.set_color(png::ColorType::Rgba);
        encoder.set_depth(png::BitDepth::Eight);
        encoder.set_source_srgb(png::SrgbRenderingIntent::Perceptual);
        encoder.set_compression(png::Compression::Fastest);
        let mut writer = encoder.write_header()?;
        writer.write_image_data(rgba)?;
        writer.finish()?;
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::geometry::p;
    #[test]
    fn cropped_mask_is_opaque_and_png_roundtrips() {
        let mut doc = Editor::new(Rect::from_size(50., 50.), p(2., 2.), true);
        doc.switch(BLACK);
        doc.begin(p(12.4, 14.1));
        doc.end(p(20.3, 21.2), false);
        let crop = Rect {
            x: 30.,
            y: 26.,
            w: 20.,
            h: 20.,
        };
        let mut data = vec![255; 1600];
        mask(&doc, crop, &mut data);
        for y in 0..20 {
            for x in 0..20 {
                let i = (y * 20 + x) * 4;
                let expected = if x < 11 && (2..17).contains(&y) {
                    [0, 0, 0, 255]
                } else {
                    [255; 4]
                };
                assert_eq!(data[i..i + 4], expected);
            }
        }
        let bytes = encode(&data, 20, 20).unwrap();
        let mut reader = png::Decoder::new(std::io::Cursor::new(bytes))
            .read_info()
            .unwrap();
        let mut got = vec![0; data.len()];
        reader.next_frame(&mut got).unwrap();
        assert_eq!(got, data);
    }
}
