use crate::geometry::{Point, Rect, p};
use std::{collections::VecDeque, ffi::CString, sync::Arc};

pub const SELECT: u32 = 0;
pub const ARROW: u32 = 1;
pub const BOX: u32 = 2;
pub const OVAL: u32 = 3;
pub const TEXT: u32 = 4;
pub const PEN: u32 = 5;
pub const MOSAIC: u32 = 6;
pub const BLACK: u32 = 7;

#[derive(Debug, Clone, PartialEq)]
pub struct Mark {
    pub tool: u32,
    pub a: Point,
    pub b: Point,
    pub color: u32,
    pub width: f64,
    pub path: Arc<Vec<Point>>,
    pub text: Arc<CString>,
}
impl Mark {
    pub fn rect(&self) -> Rect {
        Rect::between(self.a, self.b)
    }
    pub fn hit(&self, q: Point) -> bool {
        let limit = self.width + 5.;
        let r = self.rect();
        if !r.expand(limit).contains(q) {
            return false;
        }
        match self.tool {
            ARROW => q.distance_to_segment(self.a, self.b) <= limit,
            PEN => self
                .path
                .windows(2)
                .any(|ab| q.distance_to_segment(ab[0], ab[1]) <= limit),
            BOX => r.w <= 2. * limit || r.h <= 2. * limit || !r.expand(-limit).contains(q),
            OVAL => {
                let v = q - r.center();
                ((v.x / r.w).hypot(v.y / r.h) - 0.5).abs() * r.w.min(r.h) <= limit
            }
            _ => r.contains(q),
        }
    }
    pub fn handle(&self, q: Point) -> Option<usize> {
        match self.tool {
            ARROW => [self.a, self.b]
                .iter()
                .position(|&x| (x - q).length() <= 7.),
            TEXT | PEN => None,
            _ => self.rect().handle(q),
        }
    }
    fn set_rect(&mut self, r: Rect) {
        self.a = r.start();
        self.b = r.end()
    }
    fn translate(&mut self, mut delta: Point, area: Rect) {
        let r = self.rect();
        let min = area.start() - r.start();
        let max = area.end() - r.end();
        delta.x = delta.x.clamp(min.x.min(max.x), min.x.max(max.x));
        delta.y = delta.y.clamp(min.y.min(max.y), min.y.max(max.y));
        self.a = self.a + delta;
        self.b = self.b + delta;
        if self.tool == PEN {
            for v in Arc::make_mut(&mut self.path) {
                *v = *v + delta
            }
        }
    }
    fn bytes(&self) -> usize {
        self.text.as_bytes().len() + self.path.len() * size_of::<Point>()
    }
}

#[derive(Debug)]
enum Gesture {
    Crop(Point),
    Resize(Rect, usize),
    Paint(Point),
    Edit {
        index: usize,
        original: Mark,
        start: Point,
        handle: Option<usize>,
    },
}
#[derive(Debug)]
enum Change {
    Mark {
        index: usize,
        before: Option<Mark>,
        after: Option<Mark>,
    },
    Crop(Rect, Rect),
}
impl Change {
    fn bytes(&self) -> usize {
        size_of::<Self>()
            + match self {
                Self::Mark { before, after, .. } => {
                    before.iter().chain(after).map(Mark::bytes).sum()
                }
                _ => 0,
            }
    }
}
pub struct Editor {
    pub area: Rect,
    pub scale: Point,
    pub crop: Rect,
    pub tool: u32,
    pub color: u32,
    pub width: f64,
    pub marks: Vec<Mark>,
    pub selected: Option<usize>,
    gesture: Option<Gesture>,
    undo: VecDeque<Change>,
    redo: Vec<Change>,
    history_bytes: usize,
}
impl Editor {
    pub fn new(area: Rect, scale: Point, full: bool) -> Self {
        Self {
            area,
            scale,
            crop: if full { area } else { Rect::default() },
            tool: ARROW,
            color: 0,
            width: 4.,
            marks: vec![],
            selected: None,
            gesture: None,
            undo: VecDeque::new(),
            redo: vec![],
            history_bytes: 0,
        }
    }
    pub fn active(&self) -> bool {
        self.crop.w > 0. && self.crop.h > 0.
    }
    pub fn busy(&self) -> bool {
        self.gesture.is_some()
    }
    // Resizing the crop also changes the shade and the size label. For mark
    // drags only redraw the old and new bounds, padded for the head and grips.
    pub fn dirty(&self) -> Rect {
        let m = match &self.gesture {
            Some(Gesture::Paint(_)) => self.marks.last(),
            Some(Gesture::Edit { index, .. }) => self.marks.get(*index),
            _ => None,
        };
        m.map_or(self.area, |m| m.rect().expand(12. + 3. * m.width))
    }
    pub fn can_undo(&self) -> bool {
        !self.undo.is_empty()
    }
    pub fn can_redo(&self) -> bool {
        !self.redo.is_empty()
    }
    fn push(&mut self, change: Change) {
        self.redo.clear();
        self.history_bytes += change.bytes();
        self.undo.push_back(change);
        while self.undo.len() > 100 || self.history_bytes > 8 * 1024 * 1024 {
            let c = self.undo.pop_front().unwrap();
            self.history_bytes -= c.bytes();
        }
    }
    pub fn history(&mut self, forward: bool) {
        if self.busy() {
            self.escape();
            return;
        }
        let change = if forward {
            self.redo.pop()
        } else {
            self.undo.pop_back()
        };
        let Some(c) = change else { return };
        self.selected = None;
        match &c {
            Change::Crop(a, b) => self.crop = if forward { *b } else { *a },
            Change::Mark {
                index,
                before,
                after,
            } => {
                let (from, to) = if forward {
                    (before, after)
                } else {
                    (after, before)
                };
                if from.is_some() {
                    self.marks.remove(*index);
                }
                if let Some(mark) = to {
                    self.marks.insert(*index, mark.clone())
                }
            }
        }
        if forward {
            self.history_bytes += c.bytes();
            self.undo.push_back(c)
        } else {
            self.history_bytes -= c.bytes();
            self.redo.push(c)
        }
    }
    fn changed(&mut self, i: usize, before: Option<Mark>) {
        let after = self.marks.get(i).cloned();
        if after != before {
            self.push(Change::Mark {
                index: i,
                before,
                after,
            })
        }
    }
    pub fn delete(&mut self) {
        if self.busy() {
            return;
        }
        if let Some(i) = self.selected.take() {
            let before = Some(self.marks.remove(i));
            self.push(Change::Mark {
                index: i,
                before,
                after: None,
            });
        }
    }
    pub fn style(&mut self, color: u32, width: f64) {
        if self.busy() {
            return;
        }
        self.color = color.min(5);
        self.width = width.clamp(1., 10.);
        if let Some(i) = self.selected {
            let m = &mut self.marks[i];
            if matches!(m.tool, BLACK | MOSAIC | TEXT) {
                return;
            }
            let old = m.clone();
            m.color = self.color;
            m.width = self.width;
            self.changed(i, Some(old));
        }
    }
    pub fn switch(&mut self, tool: u32) {
        if !self.busy() {
            self.selected = None;
            self.tool = tool.min(BLACK)
        }
    }
    fn make(&self, q: Point) -> Mark {
        Mark {
            a: q,
            b: q,
            color: self.color,
            width: self.width,
            tool: self.tool,
            path: Arc::new(vec![]),
            text: Arc::default(),
        }
    }
    pub fn put_text(&mut self, q: Point, size: Point, text: CString) {
        if !self.active() || text.as_bytes().is_empty() {
            return;
        }
        let mut m = self.make(self.crop.clip(q));
        m.tool = TEXT;
        m.b = m.a + size;
        m.text = Arc::new(text);
        self.marks.push(m);
        self.changed(self.marks.len() - 1, None);
    }
    fn hit(&self, q: Point) -> Option<usize> {
        self.marks
            .iter()
            .rposition(|m| m.tool == BLACK && m.hit(q))
            .or_else(|| {
                self.marks
                    .iter()
                    .rposition(|m| m.tool != MOSAIC && m.hit(q))
            })
            .or_else(|| self.marks.iter().rposition(|m| m.hit(q)))
    }
    // Return true when the caller should open the native text input.
    pub fn begin(&mut self, q: Point) -> bool {
        if self.busy() {
            return false;
        }
        let q = self.area.clip(q);
        if !self.active() {
            self.gesture = Some(Gesture::Crop(q));
            return false;
        }
        if let Some(i) = self.selected
            && let Some(h) = self.marks[i].handle(q)
        {
            self.gesture = Some(Gesture::Edit {
                index: i,
                original: self.marks[i].clone(),
                start: q,
                handle: Some(h),
            });
            return false;
        }
        if let Some(i) = self.crop.handle(q) {
            self.selected = None;
            self.gesture = Some(Gesture::Resize(self.crop, i));
            return false;
        }
        self.selected = None;
        if !self.crop.contains(q) {
            return false;
        }
        match self.tool {
            SELECT => {
                if let Some(i) = self.hit(q) {
                    self.selected = Some(i);
                    self.gesture = Some(Gesture::Edit {
                        index: i,
                        original: self.marks[i].clone(),
                        start: q,
                        handle: None,
                    });
                }
            }
            TEXT => return true,
            _ => {
                let mut m = self.make(q);
                if self.tool == PEN {
                    Arc::make_mut(&mut m.path).push(q)
                }
                self.marks.push(m);
                self.gesture = Some(Gesture::Paint(q));
            }
        }
        false
    }
    pub fn update(&mut self, q: Point, shift: bool) {
        let q = self.area.clip(q);
        match &self.gesture {
            Some(Gesture::Crop(start)) => self.crop = Rect::between(*start, q),
            Some(Gesture::Resize(r, h)) => self.crop = r.resize(*h, q),
            Some(Gesture::Paint(start)) => {
                let m = self.marks.last_mut().unwrap();
                let q = self.crop.clip(q);
                if m.tool == PEN {
                    let points = Arc::make_mut(&mut m.path);
                    if (q - *points.last().unwrap()).length() >= 0.5 {
                        points.push(q);
                        m.a = p(m.a.x.min(q.x), m.a.y.min(q.y));
                        m.b = p(m.b.x.max(q.x), m.b.y.max(q.y));
                    }
                } else {
                    m.b = if shift && m.tool == ARROW {
                        self.crop.clip(q.snap(*start))
                    } else {
                        q
                    };
                }
            }
            Some(Gesture::Edit {
                index,
                original,
                start,
                handle,
            }) => {
                let q = self.crop.clip(q);
                let m = &mut self.marks[*index];
                *m = original.clone();
                match handle {
                    Some(0) if m.tool == ARROW => {
                        m.a = if shift {
                            self.crop.clip(q.snap(m.b))
                        } else {
                            q
                        }
                    }
                    Some(_) if m.tool == ARROW => {
                        m.b = if shift {
                            self.crop.clip(q.snap(m.a))
                        } else {
                            q
                        }
                    }
                    Some(i) => {
                        let r = original.rect().resize(*i, q);
                        if r.w >= 1. && r.h >= 1. {
                            m.set_rect(r)
                        }
                    }
                    None => m.translate(q - *start, self.area),
                }
            }
            None => (),
        }
    }
    pub fn end(&mut self, q: Point, shift: bool) {
        self.update(q, shift);
        match self.gesture.take() {
            Some(Gesture::Crop(_)) => {
                self.crop = if self.active() {
                    self.crop.align(self.scale)
                } else {
                    Rect::default()
                };
            }
            Some(Gesture::Resize(old, _)) => {
                let r = self.crop;
                self.crop = old;
                self.adjust(r)
            }
            Some(Gesture::Paint(_)) => {
                let i = self.marks.len() - 1;
                let m = &self.marks[i];
                let ok = match m.tool {
                    ARROW => (m.b - m.a).length() >= 2.,
                    PEN => m.path.len() > 1,
                    _ => m.rect().w >= 1. && m.rect().h >= 1.,
                };
                if ok {
                    self.changed(i, None)
                } else {
                    self.marks.pop();
                    self.selected = self.hit(q);
                }
            }
            Some(Gesture::Edit {
                index, original, ..
            }) => self.changed(index, Some(original)),
            None => (),
        }
    }
    fn adjust(&mut self, r: Rect) {
        if r.w <= 0. || r.h <= 0. {
            return;
        }
        let next = r.align(self.scale);
        if next != self.crop {
            self.push(Change::Crop(self.crop, next));
            self.crop = next
        }
    }
    pub fn full(&mut self) {
        if self.busy() {
            return;
        }
        if self.active() {
            self.adjust(self.area)
        } else {
            self.crop = self.area
        }
    }
    pub fn nudge(&mut self, d: Point, resize: bool) {
        if !self.active() || self.busy() {
            return;
        }
        let d = p(d.x / self.scale.x, d.y / self.scale.y);
        if let Some(i) = self.selected {
            let old = self.marks[i].clone();
            self.marks[i].translate(d, self.area);
            self.changed(i, Some(old));
        } else if resize {
            let end = self.area.clip(self.crop.end() + d);
            if end.x > self.crop.x && end.y > self.crop.y {
                self.adjust(Rect::between(self.crop.start(), end))
            }
        } else {
            let c = self.crop;
            self.adjust(c.offset(p(
                d.x.clamp(-c.x, (self.area.w - c.end().x).max(0.)),
                d.y.clamp(-c.y, (self.area.h - c.end().y).max(0.)),
            )))
        }
    }
    pub fn escape(&mut self) -> bool {
        match self.gesture.take() {
            Some(Gesture::Crop(_)) => self.crop = Rect::default(),
            Some(Gesture::Resize(r, _)) => self.crop = r,
            Some(Gesture::Paint(_)) => {
                self.marks.pop();
            }
            Some(Gesture::Edit {
                original, index, ..
            }) => self.marks[index] = original,
            None => return self.selected.take().is_some(),
        }
        true
    }
    pub fn ordered(&self) -> impl Iterator<Item = (usize, &Mark)> {
        [0, 1, 2].into_iter().flat_map(|pass| {
            self.marks
                .iter()
                .enumerate()
                .filter(move |(_, m)| match m.tool {
                    MOSAIC => pass == 0,
                    BLACK => pass == 2,
                    _ => pass == 1,
                })
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn fresh() -> Editor {
        Editor::new(Rect::from_size(400., 250.), p(2., 2.), false)
    }
    fn drag(doc: &mut Editor, a: Point, b: Point) {
        assert!(!doc.begin(a));
        doc.update((a + b) * 0.5, false);
        doc.end(b, false);
    }
    fn draw_arrow(doc: &mut Editor) {
        doc.full();
        drag(doc, p(20., 30.), p(120., 130.));
    }
    #[test]
    fn select_then_draw_and_cancel() {
        let mut d = fresh();
        drag(&mut d, p(160., 150.), p(-1., 10.));
        assert_eq!(
            d.crop.pixels(d.scale),
            Rect {
                x: 0.,
                y: 20.,
                w: 320.,
                h: 280.
            }
        );
        assert_eq!(d.tool, ARROW);
        d.begin(p(15., 55.));
        d.update(p(200., 180.), false);
        assert_eq!(d.marks[0].b, p(160., 150.));
        assert!(d.escape());
        assert!(d.marks.is_empty());
        assert!(!d.can_undo());
        assert!(!d.escape());
    }
    #[test]
    fn select_move_resize_delete_undo() {
        let mut d = fresh();
        draw_arrow(&mut d);
        d.switch(SELECT);
        drag(&mut d, p(80., 90.), p(90., 110.));
        assert_eq!(d.marks[0].a, p(30., 50.));
        drag(&mut d, p(130., 150.), p(140., 160.));
        assert_eq!(d.marks[0].b, p(140., 160.));
        d.delete();
        assert!(d.marks.is_empty());
        for _ in 0..3 {
            d.history(false)
        }
        assert_eq!(d.marks[0].b, p(120., 130.));
        for _ in 0..3 {
            d.history(true)
        }
        assert!(d.marks.is_empty());
        d.history(false);
        d.switch(ARROW);
        drag(&mut d, p(200., 100.), p(210., 95.));
        assert!(!d.can_redo());
    }
    #[test]
    fn resize_crop_does_not_move_marks() {
        let mut d = fresh();
        draw_arrow(&mut d);
        let pre = d.marks.clone();
        drag(&mut d, p(0., 0.), p(30., 20.));
        d.nudge(p(1., 1.), false);
        // Bottom and right already touch the screen, moving farther is a no-op.
        assert_eq!(d.crop.start(), p(30., 20.));
        d.nudge(p(-1., -1.), false);
        assert_eq!(d.crop.start(), p(29.5, 19.5));
        d.nudge(p(-1., 0.), true);
        assert_eq!(d.crop.end(), p(399., 249.5));
        assert_eq!(d.marks, pre);
        for _ in 0..3 {
            d.history(false);
        }
        assert_eq!(d.crop, d.area);
    }
    #[test]
    fn order_masks_last() {
        let mut d = fresh();
        d.full();
        for t in [BLACK, PEN, MOSAIC, OVAL, BOX] {
            d.switch(t);
            drag(&mut d, p(30., 31.), p(110., 180.));
        }
        let tools = d.ordered().map(|(_, m)| m.tool).collect::<Vec<_>>();
        assert_eq!(tools, [MOSAIC, PEN, OVAL, BOX, BLACK]);
        d.switch(SELECT);
        drag(&mut d, p(31., 32.), p(31., 32.));
        assert_eq!(d.selected, Some(0));
    }
    #[test]
    fn bounded_history_and_new_branch() {
        let mut d = fresh();
        d.full();
        for _ in 0..105 {
            drag(&mut d, p(20., 30.), p(80., 90.));
        }
        for _ in 0..106 {
            d.history(false)
        }
        assert_eq!(d.marks.len(), 5);
        assert_eq!(d.history_bytes, 0);
        d.switch(PEN);
        drag(&mut d, p(10., 10.), p(150., 10.));
        assert!(!d.can_redo());
        assert!(d.marks.last().unwrap().hit(p(70., 10.)));
    }
    #[test]
    fn drag_change_can_be_reverted_without_changing_history() {
        let mut d = fresh();
        draw_arrow(&mut d);
        let stamp = d.history_bytes;
        d.switch(SELECT);
        d.begin(p(30., 40.));
        d.update(p(88., 75.), false);
        assert!(d.dirty().contains(p(88., 75.)));
        d.escape();
        assert_eq!(d.marks[0].a, p(20., 30.));
        assert_eq!(d.history_bytes, stamp);
    }
}
