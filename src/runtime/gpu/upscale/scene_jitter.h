// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace SecondSon::Gpu::Upscale {
// Match the material/depth-pass restriction used by Kyty's effects-flicker fix.
// Single/dual-target forward effects keep their original texture sampling.
constexpr bool UsesMaterialLodBias(std::uint32_t color_targets) {
    return color_targets == 0 || color_targets >= 3;
}
// A vertex count alone cannot distinguish world-space quads from screen-space
// passes. Depth-writing and equality-tested small surfaces need scene jitter;
// unconditional depth clears/copies must remain unshifted.
constexpr bool IsJitteredGeometry(std::uint32_t indices, std::uint32_t instances,
                                  bool indirect, std::uint32_t depth_control) {
    if ((depth_control & 2) == 0) return false;
    if (indirect || indices > 6 || instances > 1) return true;
    const auto compare = (depth_control >> 4) & 7;
    return compare != 7 && ((depth_control & 4) != 0 || compare == 2);
}
// A frame shown without the upscaler (no velocity pass) keeps the temporal history when it is still the 3D scene
// (no menu, the scene depth drawn) and the run of such frames is at most `hold` long; 0 = reset at once (old).
constexpr bool KeepHistoryWithoutVelocity(bool scene_3d, std::uint32_t missed_run, std::uint32_t hold) {
    return hold != 0 && scene_3d && missed_run <= hold;
}
}
