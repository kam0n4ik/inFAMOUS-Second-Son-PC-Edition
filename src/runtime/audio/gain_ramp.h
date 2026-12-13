// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace SecondSon::Audio {
// One buffer's gain ramp: `from` moves toward `to` by at most `frames / fade_frames` of full scale, so a mute or
// a volume change is a short fade instead of a click (fade_frames 0 = the old step).
constexpr float GainRampEnd(float from, float to, std::uint32_t frames, std::uint32_t fade_frames) {
    if (fade_frames == 0 || frames >= fade_frames) return to;
    const float step = static_cast<float>(frames) / static_cast<float>(fade_frames);
    return to > from ? (to - from > step ? from + step : to) : (from - to > step ? from - step : to);
}
}
