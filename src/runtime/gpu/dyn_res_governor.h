// SecondSonPC — dynamic resolution's decisions (dyn_res.h runs them; no engine or Vulkan here, for the tests).
//
// A ladder of render sizes k/8 of the upscaler's base size per side (k = 8: the base; the floor: the lowest k allowed).
// Each window of frames gives the GPU's mean time per frame at the current level:
//   - over the budget in 2 windows in a row: one level down;
//   - the time predicted one level up (the time x the pixels' ratio) under 0.8 x the budget in N windows in a row: one
//     level up. N starts at 3; a step down within 15 s of a step up (a step up undone) doubles it (at most 48); 60 s
//     without such a doubling bring it back to 3;
//   - the window after a step is not counted (its frames may have rendered at either size).
#pragma once

#include <algorithm>

#include "base/abi.h"

namespace SecondSon::Gpu::DynRes {

constexpr u32 kTopLevel = 8;
constexpr u32 kOverWindows = 2;
constexpr u32 kUpWindowsMin = 3, kUpWindowsMax = 48;
constexpr double kUpHeadroom = 0.8;
constexpr double kUndoneWithinMs = 15000.0, kUpResetAfterMs = 60000.0;

struct Size {
    u32 width = 0, height = 0;
};

/// The lowest level the floor (% of the base per side, 25..100) allows: k/8 >= floor.
inline u32 FloorLevel(u32 floor_percent) {
    const u32 p = std::clamp<u32>(floor_percent, 25, 100);
    return std::clamp<u32>((p * kTopLevel + 99) / 100, 1, kTopLevel);
}

/// Level k's render size: k/8 of `base` per side, rounded to 16 pixels in width and 8 in height (the engine's
/// targets), at least 640x360, at most `base`.
inline Size LevelSize(Size base, u32 level) {
    level = std::clamp<u32>(level, 1, kTopLevel);
    if (level == kTopLevel) {
        return base;
    }
    u32 w = (base.width * level / kTopLevel + 8) / 16 * 16;
    u32 h = (base.height * level / kTopLevel + 4) / 8 * 8;
    w = std::min(std::max<u32>(w, 640), base.width);
    h = std::min(std::max<u32>(h, 360), base.height);
    return {w, h};
}

class Governor {
public:
    enum class Step { None, Down, Up };
    struct Result {
        Step step = Step::None;
        u32 level = kTopLevel;
        bool up_windows_doubled = false, up_windows_reset = false;
    };

    /// Back to the base size (a new base, dynamic resolution switched on).
    void Reset() {
        level_ = kTopLevel;
        over_ = under_ = 0;
        up_windows_ = kUpWindowsMin;
        settle_ = false;
        has_up_ = has_double_ = false;
    }
    /// A window not counted (a loading screen, a menu, no upscaler): the runs of windows start again.
    void Skip() { over_ = under_ = 0; }
    /// The floor changed: the level is kept within it (true: it moved).
    bool ClampTo(u32 min_level) {
        if (level_ >= min_level) {
            return false;
        }
        level_ = min_level;
        over_ = under_ = 0;
        settle_ = true;
        return true;
    }
    /// One window: the GPU's mean time per frame `gpu_ms`, the budget (1000 / target FPS), the floor's level, the time.
    Result OnWindow(double gpu_ms, double budget_ms, u32 min_level, double now_ms) {
        Result r;
        if (up_windows_ > kUpWindowsMin && has_double_ && now_ms - last_double_ms_ >= kUpResetAfterMs) {
            up_windows_ = kUpWindowsMin;
            has_double_ = false;
            r.up_windows_reset = true;
        }
        min_level = std::clamp<u32>(min_level, 1, kTopLevel);
        if (settle_) {
            settle_ = false;
            r.level = level_;
            return r;
        }
        if (gpu_ms > budget_ms) {
            under_ = 0;
            if (++over_ >= kOverWindows && level_ > min_level) {
                --level_;
                over_ = 0;
                settle_ = true;
                r.step = Step::Down;
                if (has_up_ && now_ms - last_up_ms_ < kUndoneWithinMs) {
                    up_windows_ = std::min(up_windows_ * 2, kUpWindowsMax);
                    has_double_ = true;
                    last_double_ms_ = now_ms;
                    r.up_windows_doubled = true;
                }
                has_up_ = false;
            }
        } else {
            over_ = 0;
            const double k = static_cast<double>(level_), k1 = k + 1.0;
            const double predicted = gpu_ms * (k1 * k1) / (k * k);
            if (level_ < kTopLevel && predicted < kUpHeadroom * budget_ms) {
                if (++under_ >= up_windows_) {
                    ++level_;
                    under_ = 0;
                    settle_ = true;
                    has_up_ = true;
                    last_up_ms_ = now_ms;
                    r.step = Step::Up;
                }
            } else {
                under_ = 0;
            }
        }
        r.level = level_;
        return r;
    }
    u32 Level() const { return level_; }
    u32 UpWindows() const { return up_windows_; }

private:
    u32 level_ = kTopLevel, over_ = 0, under_ = 0, up_windows_ = kUpWindowsMin;
    bool settle_ = false, has_up_ = false, has_double_ = false;
    double last_up_ms_ = 0.0, last_double_ms_ = 0.0;
};

} // namespace SecondSon::Gpu::DynRes
