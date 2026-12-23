// The bar layout cache (src/parts/02_layout_data.inc): a layout is reused while its inputs are
// equal, and rebuilt when the bar width, a module width or a widget look changes.
#define main rei_application_main
#include "../../src/main.cpp"
#undef main

namespace {
int failures = 0;
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); ++failures; } } while (0)
}

int main() {
    App app;
    app.cfg.layoutLeft = {"clock", "notifications"};
    app.cfg.layoutCenter.clear();
    app.cfg.layoutRight.clear();
    app.clockW = 100;
    Bar bar;
    bar.app = &app;
    bar.width = 800;

    layoutBar(bar);
    CHECK(hasSlot(bar, "clock"));
    CHECK(hasSlot(bar, "notifications"));
    const double notifAt = slotX(bar, "notifications");

    // Nothing changed: the layout is reused as it is.
    bar.slot["sentinel"] = 1;
    layoutBar(bar);
    CHECK(bar.slot.count("sentinel") == 1);

    // A module got narrower: the widget after it moves left.
    app.clockW = 40;
    layoutBar(bar);
    CHECK(bar.slot.count("sentinel") == 0);
    CHECK(slotX(bar, "notifications") < notifAt);

    // The bar got wider: the layout is redone for the new width.
    bar.width = 1200;
    bar.slot["sentinel"] = 1;
    layoutBar(bar);
    CHECK(bar.slot.count("sentinel") == 0);

    // The config changed (applyConfig bumps the revision): the same widths, a new order.
    app.cfg.layoutLeft = {"notifications", "clock"};
    ++g_cfgRevision;
    layoutBar(bar);
    CHECK(slotX(bar, "notifications") < slotX(bar, "clock"));

    // The look cache follows the same revision.
    const std::string look = widgetStyle(app.cfg, "clock");
    app.cfg.barClock = look == "pill" ? "dot" : "pill";
    CHECK(widgetStyle(app.cfg, "clock") == look);  // still cached
    ++g_cfgRevision;
    CHECK(widgetStyle(app.cfg, "clock") != look);

    // Boing popup reveal physics match end4pC defaults and scale cleanly with animSpeed.
    const auto t0 = std::chrono::steady_clock::time_point{};
    auto samplePop = [&](const std::string& style, int speed, int enabled, double seconds) {
        g_animStyle = style;
        g_animSpeed = speed;
        g_animEnabled = enabled;
        PopAnim p;
        p.animStart = t0;
        popStart(p);
        bool moving = false;
        const auto now = t0 + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(seconds));
        popTick(p, now, moving);
        return p;
    };
    CHECK(kPopInSeconds == 0.34);
    CHECK(kPopSwallowSeconds == 0.17);
    CHECK(kPopOvershoot == 1.3);
    CHECK(kPopSettleSeconds == 0.08);
    {
        const PopAnim p100 = samplePop("boing", 100, 1, 0.24);
        const PopAnim p50 = samplePop("boing", 50, 1, 0.48);
        const PopAnim p200 = samplePop("boing", 200, 1, 0.12);
        CHECK(p100.phase == kPopIn && p100.reveal > 1.0);
        CHECK(std::fabs(p100.reveal - p50.reveal) < 1e-6);
        CHECK(std::fabs(p100.reveal - p200.reveal) < 1e-6);
        const PopAnim done = samplePop("boing", 100, 1, 0.34);
        CHECK(done.phase == kPopOpen && done.reveal == 1.0);
        const PopAnim fade = samplePop("fade", 100, 1, 0.24);
        CHECK(fade.reveal <= 1.0);
        const PopAnim off = samplePop("boing", 100, 0, 0.01);
        CHECK(off.phase == kPopOpen && off.reveal == 1.0);
        const auto settle = t0 + std::chrono::milliseconds(80);
        CHECK(popWake(kPopIn, settle, t0) == t0 + std::chrono::milliseconds(16));
        CHECK(popWake(kPopOut, settle, t0) == t0 + std::chrono::milliseconds(16));
        CHECK(popWake(kPopGone, settle, t0) == settle);
        CHECK(popWake(kPopOpen, settle, t0) == std::chrono::steady_clock::time_point::max());
    }
    // Boing retract + reverse + settle lifecycle.
    {
        g_animStyle = "boing";
        g_animSpeed = 100;
        g_animEnabled = 1;
        PopAnim p;
        p.phase = kPopOpen;
        p.reveal = 1.0;
        CHECK(popRetract(p, t0));
        bool moving = false;
        CHECK(!popTick(p, t0 + std::chrono::milliseconds(85), moving));
        CHECK(p.phase == kPopOut && p.reveal > 0.8 && p.reveal < 1.0);
        const double midRev = p.reveal;
        popReverse(p, t0 + std::chrono::milliseconds(85));
        CHECK(p.phase == kPopIn && p.from == midRev);
        CHECK(popRetract(p, t0 + std::chrono::milliseconds(100)));
        CHECK(!popTick(p, t0 + std::chrono::milliseconds(270), moving));
        CHECK(p.phase == kPopGone && p.reveal == 0.0);
        CHECK(popTick(p, t0 + std::chrono::milliseconds(350), moving));
    }
    // Island spring: underdamped for boing, critically damped otherwise, speed-scaled.
    {
        auto runIsland = [&](const std::string& style, int speed, double total) {
            g_animStyle = style;
            g_animSpeed = speed;
            g_animEnabled = 1;
            double x = 0, v = 0, peak = 0;
            const int steps = 40;
            const double dt = total / steps;
            for (int i = 0; i < steps; i++) { islandSpring(x, v, 1.0, dt); peak = std::max(peak, x); }
            return peak;
        };
        CHECK(runIsland("boing", 100, 0.5) > 1.05);
        CHECK(runIsland("fade", 100, 0.5) <= 1.0 + 1e-9);
        CHECK(std::fabs(runIsland("boing", 100, 0.4) - runIsland("boing", 200, 0.2)) < 1e-6);
    }

    if (failures) { std::fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    std::puts("layout: all checks passed");
    return 0;
}
