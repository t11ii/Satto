use std::ops::{Add, Mul, Sub};

#[repr(C)]
#[derive(Default, Copy, Clone, Debug, PartialEq)]
pub struct Point {
    pub x: f64,
    pub y: f64,
}
pub const fn p(x: f64, y: f64) -> Point {
    Point { x, y }
}
impl Add for Point {
    type Output = Self;
    fn add(self, rhs: Self) -> Self {
        p(self.x + rhs.x, self.y + rhs.y)
    }
}
impl Sub for Point {
    type Output = Self;
    fn sub(self, rhs: Self) -> Self {
        p(self.x - rhs.x, self.y - rhs.y)
    }
}
impl Mul<f64> for Point {
    type Output = Self;
    fn mul(self, s: f64) -> Self {
        p(self.x * s, self.y * s)
    }
}
impl Point {
    pub fn length(self) -> f64 {
        self.x.hypot(self.y)
    }
    pub fn snap(self, origin: Self) -> Self {
        let v = self - origin;
        let step = std::f64::consts::FRAC_PI_4;
        let angle = (v.y.atan2(v.x) / step).round() * step;
        origin + p(angle.cos(), angle.sin()) * v.length()
    }
    pub fn distance_to_segment(self, a: Self, b: Self) -> f64 {
        let u = b - a;
        let v = self - a;
        let t = (v.x * u.x + v.y * u.y) / (u.x * u.x + u.y * u.y).max(f64::EPSILON);
        (v - u * t.clamp(0., 1.)).length()
    }
}

#[repr(C)]
#[derive(Default, Copy, Clone, Debug, PartialEq)]
pub struct Rect {
    pub x: f64,
    pub y: f64,
    pub w: f64,
    pub h: f64,
}
impl Rect {
    pub fn between(a: Point, b: Point) -> Self {
        Self {
            x: a.x.min(b.x),
            y: a.y.min(b.y),
            w: (a.x - b.x).abs(),
            h: (a.y - b.y).abs(),
        }
    }
    pub fn from_size(w: f64, h: f64) -> Self {
        Self { x: 0., y: 0., w, h }
    }
    pub fn start(self) -> Point {
        p(self.x, self.y)
    }
    pub fn end(self) -> Point {
        p(self.x + self.w, self.y + self.h)
    }
    pub fn center(self) -> Point {
        p(self.x + self.w / 2., self.y + self.h / 2.)
    }
    pub fn contains(self, q: Point) -> bool {
        self.x <= q.x && self.y <= q.y && q.x <= self.end().x && q.y <= self.end().y
    }
    pub fn clip(self, q: Point) -> Point {
        p(
            q.x.clamp(self.x, self.end().x),
            q.y.clamp(self.y, self.end().y),
        )
    }
    pub fn expand(self, m: f64) -> Self {
        Self {
            x: self.x - m,
            y: self.y - m,
            w: self.w + 2. * m,
            h: self.h + 2. * m,
        }
    }
    pub fn offset(self, d: Point) -> Self {
        Self {
            x: self.x + d.x,
            y: self.y + d.y,
            ..self
        }
    }
    pub fn handles(self) -> [Point; 8] {
        let a = self.start();
        let b = self.end();
        let c = self.center();
        [
            a,
            p(c.x, a.y),
            p(b.x, a.y),
            p(b.x, c.y),
            b,
            p(c.x, b.y),
            p(a.x, b.y),
            p(a.x, c.y),
        ]
    }
    pub fn handle(self, q: Point) -> Option<usize> {
        self.handles().iter().position(|&h| (h - q).length() <= 6.)
    }
    pub fn resize(self, i: usize, q: Point) -> Self {
        let opposite = self.handles()[(i + 4) % 8];
        let r = Self::between(q, opposite);
        match i {
            1 | 5 => Self {
                x: self.x,
                w: self.w,
                ..r
            },
            3 | 7 => Self {
                y: self.y,
                h: self.h,
                ..r
            },
            _ => r,
        }
    }
    // The same half-open integer bounds drive the size badge, export and redaction.
    pub fn pixels(self, s: Point) -> Self {
        let a = self.start();
        let b = self.end();
        Self::between(
            p((a.x * s.x + 1e-8).floor(), (a.y * s.y + 1e-8).floor()),
            p((b.x * s.x - 1e-8).ceil(), (b.y * s.y - 1e-8).ceil()),
        )
    }
    pub fn align(self, s: Point) -> Self {
        let r = self.pixels(s);
        Self {
            x: r.x / s.x,
            y: r.y / s.y,
            w: r.w / s.x,
            h: r.h / s.y,
        }
    }
}

// A tapered shaft and short, flared head. One polygon is shared by the
// Retina preview and the exported bitmap, including very short arrows.
pub fn arrow(a: Point, b: Point, width: f64) -> [Point; 7] {
    let v = b - a;
    let len = v.length().max(f64::EPSILON);
    let u = v * (1. / len);
    let n = p(-u.y, u.x);
    let head = (width * 5.5).min(len / 3.);
    let base = b - u * head;
    let wing = (head * 0.55).min(width * 3.);
    let neck = (width * 0.8).min(wing * 0.55);
    let tail = neck * 0.30;
    [
        a - n * tail,
        base - n * neck,
        base - u * (head * 0.12) - n * wing,
        b,
        base - u * (head * 0.12) + n * wing,
        base + n * neck,
        a + n * tail,
    ]
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn pixel_edges() {
        let r = Rect::between(p(40.1, 24.), p(1.6, 3.2));
        assert_eq!(
            r.pixels(p(2., 2.)),
            Rect {
                x: 3.,
                y: 6.,
                w: 78.,
                h: 42.
            }
        );
        let s = p(1.31, 1.59);
        assert_eq!(r.align(s).pixels(s), r.pixels(s));
    }
    #[test]
    fn resize_keeps_other_edge() {
        let r = Rect::between(p(20., 30.), p(110., 100.));
        assert_eq!(
            r.resize(1, p(100., 5.)),
            Rect {
                x: 20.,
                y: 5.,
                w: 90.,
                h: 95.
            }
        );
        for (i, q) in r.handles().into_iter().enumerate() {
            assert_eq!(r.resize(i, q), r)
        }
    }
    #[test]
    fn arrow_shape() {
        for b in [p(0., 0.), p(1., 0.), p(-55., 12.), p(0., -100.)] {
            let vs = arrow(p(0., 0.), b, 4.);
            assert!(vs.iter().all(|q| q.x.is_finite() && q.y.is_finite()));
            assert_eq!(vs[3], b);
            assert_eq!(vs[0] + vs[6], p(0., 0.));
        }
        assert!(p(10., 2.).snap(p(0., 0.)).y.abs() < 1e-6);
    }
}
