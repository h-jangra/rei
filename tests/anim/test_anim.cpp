#include "../../src/anim.h"
#include "../../src/tabanim.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

static int g_failures = 0;

static void check(bool ok, const char* expr, int line) {
    if (!ok) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

int main() {
    using namespace rei::anim;

    // 1. Frame-rate independence: 30, 60, 144, and 240 Hz match to machine precision.
    auto runAtHz = [](int hz, double total, const SpringSpec& spec, double& peak) {
        double x = 0.0, v = 0.0;
        peak = 0.0;
        const int steps = static_cast<int>(std::lround(total * hz));
        const double dt = total / steps;
        for (int i = 0; i < steps; ++i) {
            stepSpringSpec(x, v, 1.0, dt, spec, 1e-12, 1e-12);
            peak = std::max(peak, x);
        }
        return x;
    };
    double p30 = 0, p60 = 0, p144 = 0, p240 = 0;
    const double x30 = runAtHz(30, 0.2, kSpringBoing, p30);
    const double x60 = runAtHz(60, 0.2, kSpringBoing, p60);
    const double x144 = runAtHz(144, 0.2, kSpringBoing, p144);
    const double x240 = runAtHz(240, 0.2, kSpringBoing, p240);
    CHECK(std::fabs(x30 - x60) < 1e-10);
    CHECK(std::fabs(x60 - x144) < 1e-10);
    CHECK(std::fabs(x144 - x240) < 1e-10);

    // 2. Controlled overshoot for boing & subtle; zero overshoot for smooth.
    double peakBoing = 0, peakSubtle = 0, peakSmooth = 0;
    runAtHz(240, 0.6, kSpringBoing, peakBoing);
    runAtHz(240, 0.6, kSpringSubtle, peakSubtle);
    runAtHz(240, 0.6, kSpringSmooth, peakSmooth);
    CHECK(peakBoing > 1.05 && peakBoing < 1.09);
    CHECK(peakSubtle > 1.02 && peakSubtle < 1.06);
    CHECK(peakSmooth <= 1.0 + 1e-9);

    // 3. Settling: after 0.6s the boing spring settles cleanly to target with zero velocity.
    {
        double x = 0.0, v = 0.0;
        bool moving = true;
        for (int i = 0; i < 60 && moving; ++i)
            moving = stepSpringSpec(x, v, 1.0, 1.0 / 60.0, kSpringBoing);
        CHECK(!moving && x == 1.0 && v == 0.0);
    }

    // 4. Mid-flight reversal preserves velocity and stays smooth without snapping.
    {
        double x = 0.0, v = 0.0;
        stepSpringSpec(x, v, 1.0, 0.08, kSpringBoing);
        const double xMid = x, vMid = v;
        CHECK(xMid > 0.0 && vMid > 0.0);
        double xNext = xMid, vNext = vMid;
        stepSpringSpec(xNext, vNext, 0.0, 1.0 / 144.0, kSpringBoing);
        CHECK(std::fabs(xNext - xMid) < 0.08);
        CHECK(vNext < vMid);
    }

    // 5. Overdamped, critically damped, and underdamped branches all converge.
    for (double zeta : {0.64, 1.0, 1.5}) {
        double x = 0.0, v = 0.0;
        springEval(0.0, 0.0, 1.0, 5.0, 18.0, zeta, x, v);
        CHECK(std::fabs(x - 1.0) < 1e-6 && std::fabs(v) < 1e-5);
    }

    // 6. Frame-rate independence of exponential damping.
    {
        double a = 0.0, b = 0.0;
        for (int i = 0; i < 60; ++i) a = damp(a, 1.0, 14.0, 1.0 / 60.0);
        for (int i = 0; i < 144; ++i) b = damp(b, 1.0, 14.0, 1.0 / 144.0);
        CHECK(std::fabs(a - b) < 1e-12);
    }

    // 7. Overshoot mapping and easing endpoints.
    CHECK(boingBounce(0.0) == 0.0);
    CHECK(boingBounce(1.1) > 0.25 && boingBounce(1.1) < 0.35);
    CHECK(boingBounce(1.3) > 0.33 && boingBounce(1.3) < 0.40);
    CHECK(boingBounce(9.0) <= 0.45);
    CHECK(easeOutBack(1.0, 1.3) == 1.0);
    CHECK(easeOutCubic(0.0) == 0.0 && easeOutCubic(1.0) == 1.0);
    CHECK(easeOutQuart(0.0) == 0.0 && easeOutQuart(1.0) == 1.0);
    CHECK(easeInOutCubic(0.0) == 0.0 && easeInOutCubic(0.5) == 0.5 && easeInOutCubic(1.0) == 1.0);

    // 8. Tooltip spring curve stays controlled (~6.3% overshoot, settles by t=0.70).
    {
        double peak = 0.0, x = 0.0, v = 0.0;
        for (int i = 0; i <= 700; ++i) {
            springEval(0.0, 0.0, 1.0, i / 1000.0, kTau / 0.58, 0.66, x, v);
            peak = std::max(peak, x);
        }
        CHECK(peak > 1.04 && peak < 1.08);
        CHECK(std::fabs(x - 1.0) < 0.005);
    }

    // 9. frameStepMs adapts cleanly to refresh rates (60 Hz, 144 Hz, 240 Hz, unknown).
    CHECK(frameStepMs(0) == 16);
    CHECK(frameStepMs(60) == 16);
    CHECK(frameStepMs(144) == 6);
    CHECK(frameStepMs(240) == 4);

    // 10. Shared config: disabled TabAnim settles immediately with zero pending frames; speed scales cleanly.
    {
        setConfig(true, 100.0);
        TabAnim a, b;
        a.select(2);
        CHECK(a.moving());
        a.step(0.10);
        const double pos100 = a.pos;
        setConfig(true, 200.0);
        b.select(2);
        b.step(0.05);
        CHECK(std::fabs(pos100 - b.pos) < 1e-10);
        // Rapid reversal mid-flight stays continuous and bounded.
        const double prevPos = a.pos;
        a.select(0);
        a.step(1.0 / 144.0);
        CHECK(std::fabs(a.pos - prevPos) < 0.25 && std::isfinite(a.pos));
        // Disable animations mid-flight: settles immediately with moving() == false.
        setConfig(false, 100.0);
        CHECK(!a.moving());
        CHECK(!a.step(0.0));
        CHECK(a.pos == 0.0 && a.vel == 0.0 && !a.fading);
        a.select(3);
        CHECK(!a.moving() && a.pos == 3.0 && a.fadeT == 1.0);
        setConfig(true, 100.0);
    }

    // 11. Config clamping protects against out-of-range speeds.
    {
        setConfig(true, 10.0);
        CHECK(g_config.speed == 0.5);
        setConfig(true, 500.0);
        CHECK(g_config.speed == 2.0);
        setConfig(true, 100.0);
    }

    if (g_failures) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("anim: all checks passed");
    return 0;
}
