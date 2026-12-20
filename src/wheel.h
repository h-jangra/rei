// One wheel notch, one unit. Wayland sends a wheel notch as a value around 15 and a touchpad as many
// small values: a wheel notch moves exactly `unit` (one row, one line), a touchpad keeps its smooth motion.
#pragma once

#include <cmath>

namespace wheel {

inline double pixels(double value, double unit) {
    if (value == 0) return 0;
    if (std::abs(value) >= 8.0) return (value > 0 ? 1 : -1) * unit;
    return value;
}

}  // namespace wheel
