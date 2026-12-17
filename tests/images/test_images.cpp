// Tests of the model of Images (src/images/model.h): the turn and mirror of a picture, undo and redo of marks.
#include <cstdio>
#include <cstdlib>

#include "../../src/images/model.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)
static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

int main() {
    const double w = 200, h = 100;
    // every orientation maps the picture onto its turned rectangle, and back
    for (int rot = 0; rot < 4; rot++)
        for (int flip = 0; flip < 2; flip++) {
            const im::Aff m = im::orientation(w, h, rot, flip);
            const im::Pt size = im::displaySize(w, h, rot);
            for (im::Pt corner : {im::Pt{0, 0}, {w, 0}, {0, h}, {w, h}, {37, 61}}) {
                const im::Pt q = m.apply(corner);
                CHECK(q.x > -1e-9 && q.x < size.x + 1e-9 && q.y > -1e-9 && q.y < size.y + 1e-9);
                im::Aff inv;
                CHECK(m.invert(inv));
                const im::Pt back = inv.apply(q);
                CHECK(near(back.x, corner.x) && near(back.y, corner.y));
            }
        }
    // a quarter turn clockwise sends the top-left corner to the top-right
    {
        const im::Pt p = im::orientation(w, h, 1, false).apply({0, 0});
        CHECK(near(p.x, h) && near(p.y, 0));
        const im::Pt q = im::orientation(w, h, 0, true).apply({0, 10});
        CHECK(near(q.x, w) && near(q.y, 10));
    }
    // four quarter turns are the identity; mirroring twice too
    {
        im::Edits e;
        for (int i = 0; i < 4; i++) e.turn(1);
        CHECK(e.rot == 0 && !e.dirty());
        e.turn(-1);
        CHECK(e.rot == 3 && e.dirty());
        e.clear();
        e.mirror(); e.mirror();
        CHECK(!e.dirty());
    }
    // undo and redo
    {
        im::Edits e;
        im::Mark m;
        m.pts = {{1, 1}, {5, 5}};
        e.add(m); e.add(m);
        CHECK(e.marks.size() == 2 && e.dirty());
        CHECK(e.undo() && e.marks.size() == 1 && e.undone.size() == 1);
        CHECK(e.redo() && e.marks.size() == 2);
        CHECK(e.undo());
        e.add(m);  // a new mark ends the redo history
        CHECK(e.undone.empty() && !e.redo());
        e.undo(); e.undo();
        CHECK(!e.undo() && !e.dirty());
    }
    // crop: the kept part fills the shown picture after every turn and mirror, and back
    {
        const double cw = 60, ch = 40;
        const im::Box crop{20, 10, cw, ch};
        for (int rot = 0; rot < 4; rot++)
            for (int flip = 0; flip < 2; flip++) {
                const im::Pt size = im::croppedSize(w, h, crop, rot);
                const im::Pt want = im::displaySize(cw, ch, rot);
                CHECK(near(size.x, want.x) && near(size.y, want.y));
                const im::Aff m = im::pictureMatrix(w, h, crop, rot, flip);
                im::Aff inv;
                CHECK(m.invert(inv));
                for (im::Pt corner : {im::Pt{20, 10}, {80, 10}, {20, 50}, {80, 50}}) {
                    const im::Pt q = m.apply(corner);
                    CHECK(q.x > -1e-9 && q.x < size.x + 1e-9 && q.y > -1e-9 && q.y < size.y + 1e-9);
                    const im::Pt back = inv.apply(q);
                    CHECK(near(back.x, corner.x) && near(back.y, corner.y));
                }
                const im::Box all = im::selectionCrop(w, h, crop, rot, flip, {0, 0, size.x, size.y});
                CHECK(near(all.x, 20) && near(all.y, 10) && near(all.w, cw) && near(all.h, ch));
            }
    }
    // a selection in the shown picture maps back to picture pixels (turned and mirrored)
    {
        const im::Box turned = im::selectionCrop(200, 100, {}, 1, false, {10, 20, 30, 40});
        CHECK(near(turned.x, 20) && near(turned.y, 60) && near(turned.w, 40) && near(turned.h, 30));
        const im::Box mirrored = im::selectionCrop(200, 100, {}, 0, true, {10, 20, 30, 40});
        CHECK(near(mirrored.x, 160) && near(mirrored.y, 20) && near(mirrored.w, 30) && near(mirrored.h, 40));
        const im::Box nested = im::selectionCrop(200, 100, {20, 10, 60, 40}, 0, false, {5, 8, 17, 21});
        CHECK(near(nested.x, 25) && near(nested.y, 18) && near(nested.w, 17) && near(nested.h, 21));
    }
    // crop is part of the edit: dirty, clears with the edits, and does not touch marks' undo
    {
        im::Edits e;
        CHECK(!e.dirty());
        e.crop = {20, 10, 60, 40};
        CHECK(e.dirty());
        const im::Box b = e.bounds(w, h);
        CHECK(near(b.x, 20) && near(b.y, 10) && near(b.w, 60) && near(b.h, 40));
        e.clear();
        CHECK(!e.dirty());
        const im::Box full = e.bounds(w, h);
        CHECK(near(full.x, 0) && near(full.y, 0) && near(full.w, w) && near(full.h, h));
    }
    // the strokes keep their look on pictures of every size
    CHECK(im::strokeWidth(1, 100, 80) == 2.0);
    CHECK(im::strokeWidth(3, 8000, 6000) > im::strokeWidth(1, 8000, 6000) * 3.9);
    if (failures == 0) std::puts("images model: all ok");
    return failures ? 1 : 0;
}
