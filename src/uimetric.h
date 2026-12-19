#pragma once

// The corner radii of the interface, shared by every window and surface of the shell (a restrained,
// Material-inspired scale):
//   kWindow  main containers: windows, panels, dialogs, cards, top-level menus
//   kControl inputs, search fields, file items, menus, dropdowns, rows, interactive surfaces
//   kSmall   small badges, compact controls and subtle nested elements
//   kCircle  things meant to be circular (icon buttons, avatars, dots): rrect clamps it to half the side
//
// A nested surface follows its parent: inside a kWindow container with padding, use kControl (or
// kSmall for a tiny inner element) rather than a radius close to the container's, so the corners stay
// visually parallel instead of turning into a pill.
namespace uimetric {

inline constexpr double kWindow = 12;
inline constexpr double kControl = 8;
inline constexpr double kSmall = 4;
inline constexpr double kCircle = 1e4;

}  // namespace uimetric
