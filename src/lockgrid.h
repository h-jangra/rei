#pragma once
// Material UI lock screen grid geometry, theme-driven palette, randomized icons, and tile state machine.
#include "uitext.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

namespace lockgrid {

constexpr int kTileCount = 9;
constexpr int kIconCount = 4;

// Honeycomb axial-half coordinates: (q, hy) where x = cx + q * (1.5 * S), y = cy + hy * (0.5 * sqrt(3) * S).
struct HexCoord {
    int q = 0;
    int hy = 0;
};

// 9-tile symmetrical honeycomb (center, inner ring, left/right tips), spiraling center -> inner ring -> tips.
inline constexpr std::array<HexCoord, kTileCount> kTileOrder = {{
    {0, 0},    // 0: center
    {-1, -1},  // 1: inner top-left
    {1, -1},   // 2: inner top-right
    {1, 1},    // 3: inner bottom-right
    {-1, 1},   // 4: inner bottom-left
    {0, -2},   // 5: inner top
    {0, 2},    // 6: inner bottom
    {2, 0},    // 7: outer right
    {-2, 0},   // 8: outer left
}};

enum class IconKind : int {
    Leaf = 0,
    Sprout = 1,
    Lilypad = 2,
    Hexagon = 3,
};

struct ThemePalette {
    Color bgTop{0x11 / 255.0, 0x11 / 255.0, 0x1b / 255.0};
    Color bgMid{0x28 / 255.0, 0x2c / 255.0, 0x42 / 255.0};
    Color bgAccent{0x44 / 255.0, 0x3b / 255.0, 0x5c / 255.0};
    Color bgBottom{0x18 / 255.0, 0x18 / 255.0, 0x25 / 255.0};

    Color tileIdleFill{0x18 / 255.0, 0x18 / 255.0, 0x25 / 255.0};
    Color tileBorder{0x6c / 255.0, 0x70 / 255.0, 0x86 / 255.0};
    Color idleDot{0xcb / 255.0, 0xa6 / 255.0, 0xf7 / 255.0};

    // The full-screen honeycomb around the password tiles: barely there, so only the input reads as lit.
    Color bgHexLine{0x6c / 255.0, 0x70 / 255.0, 0x86 / 255.0};
    double bgHexAlpha = 0.10;

    Color activeFill{0xf5 / 255.0, 0xc2 / 255.0, 0xe7 / 255.0};
    Color activeDot{0x11 / 255.0, 0x11 / 255.0, 0x1b / 255.0};

    Color settledFill{0x52 / 255.0, 0x47 / 255.0, 0x6a / 255.0};
    Color settledIcon{0xcd / 255.0, 0xd6 / 255.0, 0xf4 / 255.0};

    Color errorFill{0xf3 / 255.0, 0x8b / 255.0, 0xa8 / 255.0};
    Color errorIcon{0x11 / 255.0, 0x11 / 255.0, 0x1b / 255.0};

    Color unlockFill{0x89 / 255.0, 0xb4 / 255.0, 0xfa / 255.0};
    Color unlockIcon{0x11 / 255.0, 0x11 / 255.0, 0x1b / 255.0};

    Color textPrimary{0xcd / 255.0, 0xd6 / 255.0, 0xf4 / 255.0};
    Color badgeFill{0x52 / 255.0, 0x47 / 255.0, 0x6a / 255.0};
    Color badgeText{0xcd / 255.0, 0xd6 / 255.0, 0xf4 / 255.0};
    Color badgeBorder{0xcb / 255.0, 0xa6 / 255.0, 0xf7 / 255.0};

    Color btnFill{0x2b / 255.0, 0x2e / 255.0, 0x45 / 255.0};
    Color btnHover{0x45 / 255.0, 0x47 / 255.0, 0x5a / 255.0};
    Color btnCircle{0x52 / 255.0, 0x47 / 255.0, 0x6a / 255.0};
    Color btnIcon{0xcd / 255.0, 0xd6 / 255.0, 0xf4 / 255.0};
};

struct Rect {
    double x = 0, y = 0, w = 0, h = 0;
    bool contains(double px, double py) const {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

struct Point {
    double x = 0, y = 0;
};

struct Layout {
    int W = 0, H = 0;
    double scale = 1.0;
    double hexR = 44.0;
    double hexW = 88.0;
    double hexH = 76.21;
    double gap = 6.0;
    double hexStep = 47.46;
    double dx = 71.20;
    double dy = 82.21;
    double hexCorner = 9.0;
    double cx = 960.0, cy = 540.0;
    double gridX0 = 773.6, gridY0 = 419.7;
    double gridW = 372.8, gridH = 240.6;
    double dateTimeH = 34.0;
    Rect sleepBtn;
    Rect powerBtn;
    Point hostHex;
    double leftSpanStart = 74.0;
    double leftSpanEnd = 745.6;
    double rightSpanStart = 1174.4;
    double rightSpanEnd = 1846.0;

    Point tileCenter(const HexCoord& h) const {
        return {cx + h.q * dx, cy + h.hy * (0.5 * dy)};
    }
};

inline Layout computeLayout(int W, int H) {
    Layout l;
    l.W = W;
    l.H = H;
    l.scale = std::clamp(std::min(W / 1920.0, H / 1080.0), 0.5, 2.5);
    l.hexR = std::round(44.0 * l.scale);
    l.hexW = 2.0 * l.hexR;
    l.hexH = std::sqrt(3.0) * l.hexR;
    l.gap = std::round(6.0 * l.scale);
    l.hexStep = l.hexR + l.gap / std::sqrt(3.0);
    l.dx = 1.5 * l.hexStep;
    l.dy = std::sqrt(3.0) * l.hexStep;
    l.hexCorner = std::round(9.0 * l.scale);
    l.gridW = 4.0 * l.dx + l.hexW;
    l.gridH = 2.0 * l.dy + l.hexH;
    l.cx = std::round(W * 0.5);
    l.cy = std::round(H * 0.5);
    l.gridX0 = l.cx - l.gridW * 0.5;
    l.gridY0 = l.cy - l.gridH * 0.5;
    l.dateTimeH = std::round(34.0 * l.scale);

    // Hostname, sleep and shutdown: three hexagons of the grid's size, tucked near the screen edges.
    const double edgePad = std::round(14.0 * l.scale);
    l.hostHex = {l.cx, edgePad + l.hexH * 0.5};
    l.sleepBtn = {edgePad, std::round(l.cy - l.hexH * 0.5), l.hexW, l.hexH};
    l.powerBtn = {W - edgePad - l.hexW, std::round(l.cy - l.hexH * 0.5), l.hexW, l.hexH};

    const double pad = std::round(28.0 * l.scale);
    l.leftSpanStart = l.sleepBtn.x + l.sleepBtn.w + pad;
    l.leftSpanEnd = std::max(l.leftSpanStart, l.gridX0 - pad);
    l.rightSpanStart = l.gridX0 + l.gridW + pad;
    l.rightSpanEnd = std::max(l.rightSpanStart, l.powerBtn.x - pad);
    return l;
}

// Every hexagon of the screen-wide honeycomb except the password tiles, on the same lattice
// (even q + hy) and pitch as the input, so the pattern is even and the input stays the only lit part.
inline std::vector<HexCoord> backdropHexes(const Layout& l) {
    std::vector<HexCoord> out;
    const double halfDy = l.dy * 0.5;
    const int q0 = static_cast<int>(std::ceil((-l.hexR - l.cx) / l.dx));
    const int q1 = static_cast<int>(std::floor((l.W + l.hexR - l.cx) / l.dx));
    const int h0 = static_cast<int>(std::ceil((-l.hexR - l.cy) / halfDy));
    const int h1 = static_cast<int>(std::floor((l.H + l.hexR - l.cy) / halfDy));
    for (int q = q0; q <= q1; q++)
        for (int hy = h0; hy <= h1; hy++) {
            if (((q + hy) % 2) != 0) continue;
            bool input = false;
            for (const HexCoord& t : kTileOrder) input = input || (t.q == q && t.hy == hy);
            if (!input) out.push_back({q, hy});
        }
    return out;
}

inline Color lerpColor(const Color& a, const Color& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

inline double easeOutQuad(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return 1.0 - (1.0 - t) * (1.0 - t);
}

struct TileVisual {
    Color fill{};
    double fillAlpha = 0.0;
    bool showDot = false;
    Color dotColor{};
    double dotAlpha = 0.0;
    bool showIcon = false;
    IconKind icon = IconKind::Leaf;
    Color iconColor{};
    double iconAlpha = 0.0;
};

struct GridVisual {
    std::array<TileVisual, kTileCount> tiles{};
    Color borderColor{};
    double borderAlpha = 0.55;
};

struct State {
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    static constexpr double kActiveInSec = 0.08;
    static constexpr double kActiveHoldSec = 0.22;
    static constexpr double kActiveFadeSec = 0.08;
    static constexpr double kPinkFlashSec = 0.16;
    static constexpr double kRemoveDotSec = 0.15;
    static constexpr double kSettleFadeSec = 0.07;
    static constexpr double kWrongFlashSec = 0.45;
    static constexpr double kUnlockStepSec = 0.036;
    static constexpr double kUnlockFadeSec = 0.05;
    static constexpr double kUnlockBorderStartSec = 0.18;
    static constexpr double kUnlockBorderDurSec = 0.14;
    static constexpr double kUnlockTotalSec = 0.38;

    struct TypedChar {
        IconKind icon = IconKind::Leaf;
        TimePoint typedAt{};
    };

    std::mt19937 rng;
    std::vector<TypedChar> chars;
    TimePoint lastTypeAt{};
    int activeSlot = -1;

    int pinkSlot = -1;
    IconKind pinkIcon = IconKind::Leaf;
    TimePoint pinkAt{};

    int removedDotSlot = -1;
    TimePoint removedDotAt{};

    std::array<TimePoint, kTileCount> settledAt{};

    std::vector<int> wrongSlots;
    TimePoint wrongAt{};

    bool unlocking = false;
    std::vector<int> unlockSlots;
    std::vector<IconKind> unlockIcons;
    TimePoint unlockAt{};

    bool checking = false;
    TimePoint checkingAt{};

    State() {
        std::random_device rd;
        const uint64_t seed = (static_cast<uint64_t>(rd()) << 32) ^
                              static_cast<uint64_t>(Clock::now().time_since_epoch().count());
        rng.seed(static_cast<uint32_t>(seed ^ (seed >> 32)));
    }

    IconKind pickRandomIcon() {
        std::uniform_int_distribution<int> dist(0, kIconCount - 1);
        int pick = dist(rng);
        if (!chars.empty() && kIconCount > 1 && pick == static_cast<int>(chars.back().icon)) {
            pick = (pick + 1 + (dist(rng) % (kIconCount - 1))) % kIconCount;
        }
        return static_cast<IconKind>(pick);
    }

    void resetTransient() {
        pinkSlot = -1;
        removedDotSlot = -1;
        wrongSlots.clear();
        wrongAt = TimePoint{};
    }

    void onType(TimePoint now = Clock::now()) {
        if (unlocking) return;
        wrongSlots.clear();
        wrongAt = TimePoint{};
        pinkSlot = -1;
        removedDotSlot = -1;

        const size_t pos = chars.size();
        const int slot = static_cast<int>(pos % kTileCount);
        if (!chars.empty()) {
            const int prevSlot = static_cast<int>((pos - 1) % kTileCount);
            settledAt[prevSlot] = now;
        }
        chars.push_back({pickRandomIcon(), now});
        activeSlot = slot;
        lastTypeAt = now;
    }

    void onBackspace(TimePoint now = Clock::now()) {
        if (unlocking || chars.empty()) return;
        wrongSlots.clear();
        wrongAt = TimePoint{};

        const size_t oldSize = chars.size();
        removedDotSlot = static_cast<int>((oldSize - 1) % kTileCount);
        removedDotAt = now;
        chars.pop_back();

        if (chars.empty()) {
            activeSlot = -1;
            pinkSlot = -1;
            return;
        }
        const int newTop = static_cast<int>((chars.size() - 1) % kTileCount);
        activeSlot = newTop;
        pinkSlot = newTop;
        pinkIcon = chars.back().icon;
        pinkAt = now;
        lastTypeAt = now - std::chrono::milliseconds(1000);
    }

    void onClear(TimePoint now = Clock::now()) {
        if (unlocking) return;
        if (!chars.empty()) {
            removedDotSlot = static_cast<int>((chars.size() - 1) % kTileCount);
            removedDotAt = now;
        }
        chars.clear();
        activeSlot = -1;
        pinkSlot = -1;
        wrongSlots.clear();
        wrongAt = TimePoint{};
    }

    void onChecking(TimePoint now = Clock::now()) {
        checking = true;
        checkingAt = now;
        pinkSlot = -1;
        removedDotSlot = -1;
    }

    void onWrong(TimePoint now = Clock::now()) {
        checking = false;
        wrongSlots.clear();
        if (!chars.empty()) {
            const size_t shown = std::min<size_t>(chars.size(), kTileCount);
            const size_t start = chars.size() - shown;
            for (size_t i = start; i < chars.size(); i++) {
                wrongSlots.push_back(static_cast<int>(i % kTileCount));
            }
        } else {
            wrongSlots.push_back(0);
        }
        chars.clear();
        activeSlot = -1;
        pinkSlot = -1;
        removedDotSlot = -1;
        wrongAt = now;
    }

    void onUnlock(TimePoint now = Clock::now()) {
        checking = false;
        unlocking = true;
        unlockAt = now;
        unlockSlots.clear();
        unlockIcons.clear();
        if (!chars.empty()) {
            const size_t shown = std::min<size_t>(chars.size(), kTileCount);
            for (size_t i = 0; i < shown; i++) {
                unlockSlots.push_back(static_cast<int>(i % kTileCount));
                unlockIcons.push_back(chars[i].icon);
            }
        } else {
            unlockSlots.push_back(0);
            unlockIcons.push_back(IconKind::Leaf);
        }
        pinkSlot = -1;
        removedDotSlot = -1;
        wrongSlots.clear();
    }

    bool unlockCascadeDone(TimePoint now) const {
        if (!unlocking) return false;
        return std::chrono::duration<double>(now - unlockAt).count() >= kUnlockTotalSec;
    }

    GridVisual evaluate(const ThemePalette& pal, TimePoint now) const {
        GridVisual out;
        out.borderColor = pal.tileBorder;
        out.borderAlpha = 0.55;
        for (TileVisual& tv : out.tiles) {
            tv.fill = pal.tileIdleFill;
            tv.fillAlpha = 0.40;
        }
        auto sec = [&](TimePoint t) -> double {
            return std::chrono::duration<double>(now - t).count();
        };

        if (unlocking) {
            const double elapsed = sec(unlockAt);
            for (size_t i = 0; i < unlockSlots.size(); i++) {
                const int slot = unlockSlots[i];
                const double t = (elapsed - i * kUnlockStepSec) / kUnlockFadeSec;
                const double k = easeOutQuad(t);
                TileVisual& tv = out.tiles[slot];
                if (k <= 0.0) {
                    if (i + 1 < unlockSlots.size()) {
                        tv.fill = pal.settledFill;
                        tv.fillAlpha = 1.0;
                        tv.showIcon = true;
                        tv.icon = unlockIcons[i];
                        tv.iconColor = pal.settledIcon;
                        tv.iconAlpha = 1.0;
                    } else {
                        tv.showDot = true;
                        tv.dotColor = pal.idleDot;
                        tv.dotAlpha = 1.0;
                    }
                } else {
                    const Color from = i + 1 < unlockSlots.size() ? pal.settledFill : pal.tileIdleFill;
                    tv.fill = lerpColor(from, pal.unlockFill, k);
                    tv.fillAlpha = i + 1 < unlockSlots.size() ? 1.0 : 0.40 + 0.60 * k;
                    if (i + 1 < unlockSlots.size() && k < 0.7) {
                        tv.showIcon = true;
                        tv.icon = unlockIcons[i];
                        tv.iconColor = pal.settledIcon;
                        tv.iconAlpha = 1.0 - k / 0.7;
                    }
                }
            }
            const double bt = easeOutQuad((elapsed - kUnlockBorderStartSec) / kUnlockBorderDurSec);
            out.borderColor = lerpColor(pal.tileBorder, pal.unlockFill, bt);
            out.borderAlpha = 0.55 + (0.95 - 0.55) * bt;
            return out;
        }

        if (!wrongSlots.empty()) {
            const double elapsed = sec(wrongAt);
            if (elapsed < kWrongFlashSec) {
                const double fade = elapsed < 0.25 ? 1.0 : 1.0 - easeOutQuad((elapsed - 0.25) / (kWrongFlashSec - 0.25));
                for (const int slot : wrongSlots) {
                    TileVisual& tv = out.tiles[slot];
                    tv.fill = lerpColor(pal.tileIdleFill, pal.errorFill, fade);
                    tv.fillAlpha = 0.40 + 0.60 * fade;
                    tv.showDot = true;
                    tv.dotColor = pal.errorIcon;
                    tv.dotAlpha = fade;
                }
                if (fade < 0.5) {
                    out.tiles[0].showDot = true;
                    out.tiles[0].dotColor = pal.idleDot;
                    out.tiles[0].dotAlpha = std::max(out.tiles[0].dotAlpha, (0.5 - fade) * 2.0);
                }
                return out;
            }
        }

        if (chars.empty()) {
            out.tiles[0].showDot = true;
            out.tiles[0].dotColor = pal.idleDot;
            out.tiles[0].dotAlpha = 1.0;
            if (removedDotSlot > 0 && removedDotSlot < kTileCount) {
                const double dt = sec(removedDotAt);
                if (dt < kRemoveDotSec) {
                    out.tiles[removedDotSlot].showDot = true;
                    out.tiles[removedDotSlot].dotColor = pal.idleDot;
                    out.tiles[removedDotSlot].dotAlpha = 1.0 - easeOutQuad(dt / kRemoveDotSec);
                }
            }
            return out;
        }

        const size_t n = chars.size();
        const int topSlot = static_cast<int>((n - 1) % kTileCount);
        const size_t start = n > kTileCount ? n - kTileCount : 0;
        for (size_t i = start; i + 1 < n; i++) {
            const int slot = static_cast<int>(i % kTileCount);
            if (slot == topSlot) continue;
            TileVisual& tv = out.tiles[slot];
            const double st = settledAt[slot] == TimePoint{} ? 1.0 : easeOutQuad(sec(settledAt[slot]) / kSettleFadeSec);
            tv.fill = lerpColor(pal.activeFill, pal.settledFill, st);
            tv.fillAlpha = 1.0;
            tv.showIcon = true;
            tv.icon = chars[i].icon;
            tv.iconColor = pal.settledIcon;
            tv.iconAlpha = st;
        }

        if (removedDotSlot >= 0 && removedDotSlot < kTileCount && removedDotSlot != topSlot) {
            const double dt = sec(removedDotAt);
            if (dt < kRemoveDotSec && out.tiles[removedDotSlot].fillAlpha <= 0.45) {
                out.tiles[removedDotSlot].showDot = true;
                out.tiles[removedDotSlot].dotColor = pal.idleDot;
                out.tiles[removedDotSlot].dotAlpha = 1.0 - easeOutQuad(dt / kRemoveDotSec);
            }
        }

        TileVisual& top = out.tiles[topSlot];
        if (pinkSlot == topSlot) {
            const double pt = sec(pinkAt);
            if (pt < kPinkFlashSec) {
                const double fade = pt < 0.09 ? 1.0 : 1.0 - easeOutQuad((pt - 0.09) / (kPinkFlashSec - 0.09));
                top.fill = lerpColor(pal.tileIdleFill, pal.errorFill, fade);
                top.fillAlpha = 0.40 + 0.60 * fade;
                top.showIcon = true;
                top.icon = pinkIcon;
                top.iconColor = pal.errorIcon;
                top.iconAlpha = fade;
                if (fade < 0.7) {
                    top.showDot = true;
                    top.dotColor = pal.idleDot;
                    top.dotAlpha = 1.0 - fade / 0.7;
                }
                return out;
            }
        }

        const double ot = sec(lastTypeAt);
        if (ot < kActiveInSec) {  // a typed character eases in instead of popping
            const double k = easeOutQuad(ot / kActiveInSec);
            top.fill = lerpColor(pal.tileIdleFill, pal.activeFill, k);
            top.fillAlpha = 0.40 + 0.60 * k;
            top.showDot = true;
            top.dotColor = lerpColor(pal.idleDot, pal.activeDot, k);
            top.dotAlpha = k;
        } else if (ot < kActiveHoldSec) {
            top.fill = pal.activeFill;
            top.fillAlpha = 1.0;
            top.showDot = true;
            top.dotColor = pal.activeDot;
            top.dotAlpha = 1.0;
        } else if (ot < kActiveHoldSec + kActiveFadeSec) {
            const double k = easeOutQuad((ot - kActiveHoldSec) / kActiveFadeSec);
            top.fill = lerpColor(pal.activeFill, pal.tileIdleFill, k);
            top.fillAlpha = 1.0 - 0.60 * k;
            top.showDot = true;
            top.dotColor = lerpColor(pal.activeDot, pal.idleDot, k);
            top.dotAlpha = 1.0;
        } else {
            top.showDot = true;
            top.dotColor = pal.idleDot;
            top.dotAlpha = 1.0;
        }

        if (checking) {
            const double pulse = 0.85 + 0.15 * std::cos(sec(checkingAt) * 6.0);
            for (TileVisual& tv : out.tiles) {
                if (tv.fillAlpha > 0.45) tv.fillAlpha *= pulse;
                if (tv.dotAlpha > 0) tv.dotAlpha *= pulse;
            }
        }
        return out;
    }

    bool isAnimating(TimePoint now) const {
        auto within = [&](TimePoint t, double dur) {
            return t != TimePoint{} && std::chrono::duration<double>(now - t).count() < dur;
        };
        if (unlocking) return !unlockCascadeDone(now);
        if (checking) return true;
        if (!wrongSlots.empty() && within(wrongAt, kWrongFlashSec)) return true;
        if (removedDotSlot >= 0 && within(removedDotAt, kRemoveDotSec)) return true;
        if (pinkSlot >= 0 && within(pinkAt, kPinkFlashSec)) return true;
        if (!chars.empty() && within(lastTypeAt, kActiveHoldSec + kActiveFadeSec)) return true;
        for (const TimePoint t : settledAt)
            if (within(t, kSettleFadeSec)) return true;
        return false;
    }
};

}  // namespace lockgrid
