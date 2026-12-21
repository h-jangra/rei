// Lock screen grid geometry, randomized icon selection, and state machine tests (src/lockgrid.h).
#include "../../src/lockgrid.h"

#include <cmath>
#include <cstdio>

static int g_fail = 0, g_run = 0;
#define CHECK(c) do { g_run++; if (!(c)) { g_fail++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace lockgrid;
using Clock = State::Clock;

static bool near(double a, double b, double eps = 1e-4) {
    return std::abs(a - b) <= eps;
}

static bool sameColor(const Color& a, const Color& b, double eps = 0.01) {
    return near(a.r, b.r, eps) && near(a.g, b.g, eps) && near(a.b, b.b, eps);
}

static void testLayout1080p() {
    const Layout l = computeLayout(1920, 1080);
    CHECK(kTileCount == 9);
    CHECK(kIconCount == 4);
    CHECK(near(l.hexR, 44.0));
    CHECK(near(l.hexW, 88.0));
    CHECK(near(l.gap, 6.0));
    CHECK(near(l.cx, 960.0));
    CHECK(near(l.cy, 540.0));
    CHECK(near(l.tileCenter(kTileOrder[0]).x, 960.0) && near(l.tileCenter(kTileOrder[0]).y, 540.0));
    const auto onLattice = [&](double x, double y) {
        const double q = (x - l.cx) / l.dx, hy = (y - l.cy) / (0.5 * l.dy);
        return near(q, std::round(q)) && near(hy, std::round(hy)) &&
               (static_cast<int>(std::round(q)) + static_cast<int>(std::round(hy))) % 2 == 0;
    };
    CHECK(near(l.sleepBtn.w, l.hexW) && near(l.sleepBtn.h, l.hexH));
    CHECK(near(l.sleepBtn.y, l.powerBtn.y));
    CHECK(onLattice(l.hostHex.x, l.hostHex.y));
    CHECK(onLattice(l.sleepBtn.x + l.sleepBtn.w / 2, l.cy));  // the hexagons are drawn at the rect's x center, l.cy
    CHECK(onLattice(l.powerBtn.x + l.powerBtn.w / 2, l.cy));
    CHECK(near(l.cx - (l.sleepBtn.x + l.sleepBtn.w / 2), (l.powerBtn.x + l.powerBtn.w / 2) - l.cx));
    CHECK(l.sleepBtn.x < 0.2 * l.W && l.powerBtn.x + l.powerBtn.w > 0.8 * l.W);
    CHECK(l.hostHex.y > 0.0 && l.hostHex.y < 0.15 * l.H);

    // 9 hexagons, symmetric about both axes, with the top and bottom tips gone.
    int maxHy = 0, maxQ = 0;
    for (const HexCoord& h : kTileOrder) {
        maxHy = std::max(maxHy, std::abs(h.hy));
        maxQ = std::max(maxQ, std::abs(h.q));
    }
    CHECK(maxHy == 2 && maxQ == 2);
    CHECK(static_cast<int>(kTileOrder.size()) == kTileCount);
    auto has = [](const HexCoord& c) {
        for (const HexCoord& h : kTileOrder) if (h.q == c.q && h.hy == c.hy) return true;
        return false;
    };
    for (const HexCoord& h : kTileOrder) CHECK(has({-h.q, -h.hy}) && has({h.q, -h.hy}));

    // Every inner-ring hexagon (indices 1..6) sits at exact honeycomb pitch dy from center.
    const Point ctr = l.tileCenter(kTileOrder[0]);
    for (int i = 1; i <= 6; i++) {
        const Point p = l.tileCenter(kTileOrder[i]);
        const double dist = std::hypot(p.x - ctr.x, p.y - ctr.y);
        CHECK(near(dist, l.dy, 0.05));
    }
    CHECK(kTileOrder[0].q == 0 && kTileOrder[0].hy == 0);
    CHECK(kTileOrder[1].q == -1 && kTileOrder[1].hy == -1);
    CHECK(kTileOrder[2].q == 1 && kTileOrder[2].hy == -1);
    CHECK(kTileOrder[3].q == 1 && kTileOrder[3].hy == 1);
    CHECK(kTileOrder[4].q == -1 && kTileOrder[4].hy == 1);
}

static void testBackdropHoneycomb() {
    const Layout l = computeLayout(1920, 1080);
    const std::vector<HexCoord> hexes = backdropHexes(l);
    CHECK(!hexes.empty());
    for (const HexCoord& h : hexes) {
        CHECK(((h.q + h.hy) % 2) == 0);
        for (const HexCoord& t : kTileOrder) CHECK(!(h.q == t.q && h.hy == t.hy));
        const Point p = l.tileCenter(h);
        CHECK(p.x >= -l.hexR && p.x <= l.W + l.hexR && p.y >= -l.hexR && p.y <= l.H + l.hexR);
    }
    // The pattern reaches every corner of the screen.
    for (const Point corner : {Point{0, 0}, Point{double(l.W), 0}, Point{0, double(l.H)}, Point{double(l.W), double(l.H)}}) {
        double nearest = 1e9;
        for (const HexCoord& h : hexes) {
            const Point p = l.tileCenter(h);
            nearest = std::min(nearest, std::hypot(p.x - corner.x, p.y - corner.y));
        }
        CHECK(nearest < l.dy);
    }
}

static void testTypingAndRandomIcons() {
    const ThemePalette pal;
    State s;
    const auto t0 = Clock::now();
    {
        const GridVisual v = s.evaluate(pal, t0);
        CHECK(v.tiles[0].showDot && sameColor(v.tiles[0].dotColor, pal.idleDot) && near(v.tiles[0].dotAlpha, 1.0));
        for (int i = 1; i < kTileCount; i++) CHECK(!v.tiles[i].showDot && !v.tiles[i].showIcon);
    }

    s.onType(t0);
    {
        const GridVisual v = s.evaluate(pal, t0 + std::chrono::milliseconds(20));
        CHECK(v.tiles[0].fillAlpha > 0.40 && v.tiles[0].fillAlpha < 1.0);
        CHECK(v.tiles[0].showDot && v.tiles[0].dotAlpha > 0.0 && v.tiles[0].dotAlpha < 1.0);
    }
    {
        const GridVisual v = s.evaluate(pal, t0 + std::chrono::milliseconds(100));
        CHECK(sameColor(v.tiles[0].fill, pal.activeFill) && near(v.tiles[0].fillAlpha, 1.0));
        CHECK(v.tiles[0].showDot && sameColor(v.tiles[0].dotColor, pal.activeDot));
    }

    {
        const GridVisual v = s.evaluate(pal, t0 + std::chrono::milliseconds(400));
        CHECK(near(v.tiles[0].fillAlpha, 0.40));
        CHECK(v.tiles[0].showDot && sameColor(v.tiles[0].dotColor, pal.idleDot));
    }

    const auto t1 = t0 + std::chrono::milliseconds(500);
    s.onType(t1);
    {
        const GridVisual v = s.evaluate(pal, t1 + std::chrono::milliseconds(100));
        CHECK(sameColor(v.tiles[0].fill, pal.settledFill) && near(v.tiles[0].fillAlpha, 1.0));
        CHECK(v.tiles[0].showIcon && sameColor(v.tiles[0].iconColor, pal.settledIcon));
        CHECK(sameColor(v.tiles[1].fill, pal.activeFill) && near(v.tiles[1].fillAlpha, 1.0));
        CHECK(v.tiles[1].showDot && sameColor(v.tiles[1].dotColor, pal.activeDot));
    }

    // Typing repeatedly produces varied random icons across sessions.
    std::vector<int> firstRun;
    {
        State a;
        for (int i = 0; i < 8; i++) a.onType(t0 + std::chrono::milliseconds(i));
        for (const auto& c : a.chars) firstRun.push_back(static_cast<int>(c.icon));
    }
    bool sawDifference = false;
    for (int trial = 0; trial < 8 && !sawDifference; trial++) {
        State b;
        for (int i = 0; i < 8; i++) b.onType(t0 + std::chrono::milliseconds(i + trial + 1));
        for (int i = 0; i < 8; i++) {
            if (static_cast<int>(b.chars[i].icon) != firstRun[i]) sawDifference = true;
        }
    }
    CHECK(sawDifference);
}

static void testBackspaceClearWrongAndUnlock() {
    const ThemePalette pal;
    State s;
    const auto t0 = Clock::now();
    s.onType(t0);
    s.onType(t0 + std::chrono::milliseconds(50));
    s.onType(t0 + std::chrono::milliseconds(100));
    CHECK(s.chars.size() == 3);

    const auto tb = t0 + std::chrono::milliseconds(200);
    s.onBackspace(tb);
    CHECK(s.chars.size() == 2);
    {
        const GridVisual v = s.evaluate(pal, tb + std::chrono::milliseconds(30));
        CHECK(sameColor(v.tiles[1].fill, pal.errorFill) && near(v.tiles[1].fillAlpha, 1.0));
        CHECK(v.tiles[1].showIcon && sameColor(v.tiles[1].iconColor, pal.errorIcon));
        CHECK(v.tiles[2].showDot && v.tiles[2].dotAlpha > 0.0);
    }

    const auto tc = t0 + std::chrono::milliseconds(400);
    s.onClear(tc);
    CHECK(s.chars.empty());
    {
        const GridVisual v = s.evaluate(pal, tc + std::chrono::milliseconds(250));
        CHECK(v.tiles[0].showDot && sameColor(v.tiles[0].dotColor, pal.idleDot));
        for (int i = 1; i < kTileCount; i++) CHECK(!v.tiles[i].showDot && near(v.tiles[i].fillAlpha, 0.40));
    }

    const auto tw = t0 + std::chrono::seconds(1);
    s.onType(tw);
    s.onType(tw + std::chrono::milliseconds(20));
    s.onWrong(tw + std::chrono::milliseconds(40));
    CHECK(s.chars.empty());
    {
        const GridVisual v = s.evaluate(pal, tw + std::chrono::milliseconds(80));
        CHECK(sameColor(v.tiles[0].fill, pal.errorFill) && sameColor(v.tiles[1].fill, pal.errorFill));
    }
    {
        const GridVisual v = s.evaluate(pal, tw + std::chrono::milliseconds(600));
        CHECK(v.tiles[0].showDot && sameColor(v.tiles[0].dotColor, pal.idleDot));
        CHECK(near(v.tiles[1].fillAlpha, 0.40));
    }

    State longS;
    for (int i = 0; i < 20; i++) longS.onType(t0 + std::chrono::milliseconds(i * 10));
    CHECK(longS.chars.size() == 20);
    const GridVisual lv = longS.evaluate(pal, t0 + std::chrono::milliseconds(300));
    for (int i = 0; i < kTileCount; i++) {
        CHECK(lv.tiles[i].fillAlpha > 0.45 || lv.tiles[i].showDot);
    }

    State us;
    for (int i = 0; i < 5; i++) us.onType(t0);
    us.onUnlock(t0 + std::chrono::milliseconds(100));
    CHECK(!us.unlockCascadeDone(t0 + std::chrono::milliseconds(150)));
    CHECK(us.unlockCascadeDone(t0 + std::chrono::milliseconds(600)));
    const GridVisual uv = us.evaluate(pal, t0 + std::chrono::milliseconds(600));
    for (int i = 0; i < 5; i++) CHECK(sameColor(uv.tiles[i].fill, pal.unlockFill) && near(uv.tiles[i].fillAlpha, 1.0));
    CHECK(sameColor(uv.borderColor, pal.unlockFill));
}

int main() {
    testLayout1080p();
    testBackdropHoneycomb();
    testTypingAndRandomIcons();
    testBackspaceClearWrongAndUnlock();
    std::printf("%d/%d checks passed\n", g_run - g_fail, g_run);
    return g_fail ? 1 : 0;
}
