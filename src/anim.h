#pragma once

#include <algorithm>
#include <cmath>

namespace rei::anim {

// Semantic motion tokens (durations in seconds; adapted from CUI's motion model).
inline constexpr double kDurHighlight = 0.10;
inline constexpr double kDurHover = 0.14;
inline constexpr double kDurState = 0.18;
inline constexpr double kDurPopEnter = 0.34;
inline constexpr double kDurPopExit = 0.17;
inline constexpr double kDurPopSettle = 0.08;
inline constexpr double kTau = 6.28318530717958647692;

// Lightweight shared animation config (no shell-global coupling for companion apps).
struct Config {
    bool enabled = true;
    double speed = 1.0;  // 1.0 = 100%, clamped to [0.5, 2.0].
};
inline Config g_config{};
inline void setConfig(bool enabled, double speedPercent) {
    g_config.enabled = enabled;
    g_config.speed = std::clamp(speedPercent / 100.0, 0.5, 2.0);
}
inline int frameStepMs(int refreshHz) {
    return refreshHz > 16 ? std::max(1, 1000 / refreshHz) : 16;
}

struct SpringSpec {
    double duration;  // Approximate perceptual settle time (seconds).
    double bounce;    // 0 = critically damped (no overshoot), 0.36 ~= 7.3% boing overshoot.
};

inline constexpr SpringSpec kSpringSmooth{0.40, 0.0};
inline constexpr SpringSpec kSpringSnappy{0.26, 0.12};
inline constexpr SpringSpec kSpringMorph{0.38, 0.16};
inline constexpr SpringSpec kSpringSubtle{0.30, 0.28};
inline constexpr SpringSpec kSpringBoing{0.30, 0.36};

inline double clamp01(double t) { return std::clamp(t, 0.0, 1.0); }
inline double easeOutQuad(double t) { t = clamp01(t); const double u = 1.0 - t; return 1.0 - u * u; }
inline double easeOutCubic(double t) { t = clamp01(t); const double u = 1.0 - t; return 1.0 - u * u * u; }
inline double easeInCubic(double t) { t = clamp01(t); return t * t * t; }
inline double easeOutQuart(double t) { t = clamp01(t); const double u = 1.0 - t; return 1.0 - u * u * u * u; }
inline double easeInOutCubic(double t) {
    t = clamp01(t);
    if (t < 0.5) return 4.0 * t * t * t;
    const double u = -2.0 * t + 2.0;
    return 1.0 - u * u * u * 0.5;
}
inline double easeOutBack(double t, double overshoot = 1.3) {
    t = clamp01(t);
    const double u = t - 1.0;
    return u * u * ((overshoot + 1.0) * u + overshoot) + 1.0;
}
inline double smoothstep(double a, double b, double x) {
    const double t = clamp01((x - a) / (b - a));
    return t * t * (3.0 - 2.0 * t);
}

// Frame-rate independent exponential smoothing factor.
inline double dampFactor(double rate, double dt) {
    if (dt <= 0.0 || rate <= 0.0) return 0.0;
    return 1.0 - std::exp(-rate * dt);
}
inline double damp(double current, double target, double rate, double dt) {
    return current + (target - current) * dampFactor(rate, dt);
}
// CUI-style tween: settles to ~99% within duration (exp(-4.6) ~= 0.01).
inline double tweenFactor(double duration, double dt) {
    if (duration <= 0.0) return 1.0;
    return dampFactor(4.6 / duration, dt);
}

// Map Rei's legacy overshoot parameter (0 = none, 1.1 = subtle, 1.3 = default boing) to damping bounce.
inline double boingBounce(double overshoot) {
    if (overshoot <= 0.0) return 0.0;
    return std::clamp(overshoot * 0.28, 0.0, 0.45);
}

// Exact analytical damped harmonic oscillator response at elapsed time t >= 0.
// Frame-rate independent to machine precision with zero substep loops or heap allocation.
inline void springEval(double x0, double v0, double target, double t, double omega, double zeta, double& outX, double& outV) {
    if (t <= 0.0 || omega <= 0.0) { outX = x0; outV = v0; return; }
    const double a = x0 - target;
    zeta = std::max(0.0, zeta);
    if (zeta < 1.0 - 1e-4) {
        const double wd = omega * std::sqrt(1.0 - zeta * zeta);
        const double b = (zeta * omega * a + v0) / wd;
        const double e = std::exp(-zeta * omega * t);
        const double cs = std::cos(wd * t), sn = std::sin(wd * t);
        outX = target + e * (a * cs + b * sn);
        outV = e * ((wd * b - zeta * omega * a) * cs - (wd * a + zeta * omega * b) * sn);
    } else if (zeta <= 1.0 + 1e-4) {
        const double b = v0 + omega * a;
        const double e = std::exp(-omega * t);
        outX = target + e * (a + b * t);
        outV = e * (b - omega * (a + b * t));
    } else {
        const double s = omega * std::sqrt(zeta * zeta - 1.0);
        const double r1 = -omega * zeta + s;
        const double r2 = -omega * zeta - s;
        const double c1 = (v0 - r2 * a) / (r1 - r2);
        const double c2 = a - c1;
        const double e1 = std::exp(r1 * t), e2 = std::exp(r2 * t);
        outX = target + c1 * e1 + c2 * e2;
        outV = c1 * r1 * e1 + c2 * r2 * e2;
    }
}

// Advance a spring parameterized by stiffness k and damping c by dt seconds.
// Returns true while still moving.
inline bool stepSpring(double& x, double& v, double target, double dt, double stiffness, double damping,
                       double epsX = 0.0008, double epsV = 0.01) {
    if (std::fabs(target - x) < epsX && std::fabs(v) < epsV) {
        x = target;
        v = 0.0;
        return false;
    }
    if (stiffness <= 0.0 || dt <= 0.0) return true;
    const double omega = std::sqrt(stiffness);
    const double zeta = damping / (2.0 * omega);
    springEval(x, v, target, std::min(dt, 0.1), omega, zeta, x, v);
    if (std::fabs(target - x) < epsX && std::fabs(v) < epsV) {
        x = target;
        v = 0.0;
        return false;
    }
    return true;
}

// Advance a spring parameterized by CUI-style (duration, bounce).
// Returns true while still moving.
inline bool stepSpringSpec(double& x, double& v, double target, double dt, double duration, double bounce,
                           double epsX = 0.0008, double epsV = 0.01) {
    if (duration <= 0.0) { x = target; v = 0.0; return false; }
    const double omega = kTau / duration;
    const double zeta = std::clamp(1.0 - bounce, 0.05, 4.0);
    return stepSpring(x, v, target, dt, omega * omega, 2.0 * zeta * omega, epsX, epsV);
}

inline bool stepSpringSpec(double& x, double& v, double target, double dt, const SpringSpec& spec,
                           double epsX = 0.0008, double epsV = 0.01) {
    return stepSpringSpec(x, v, target, dt, spec.duration, spec.bounce, epsX, epsV);
}

}  // namespace rei::anim
