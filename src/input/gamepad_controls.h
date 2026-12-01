// SecondSonPC — controller chords translated into the existing virtual touch/motion actions.
// This layer owns no guest contacts or sensors; KeyboardMouse supplies those through its normal pipeline.
#pragma once

#include "base/abi.h"

namespace SecondSon::Input {

struct GamepadSample {
    u32 device = 0;
    bool connected = false;
    bool focused = true;
    bool emulate_touch = false;  // no native touchpad
    bool emulate_motion = false; // no native gyro
    bool motion_chord = true;    // false when L3+R3 is assigned to the settings menu
    bool view = false;           // SDL Back/View, not a native PlayStation touchpad click
    u32 buttons = 0;             // guest button bits
    u8 rx = 128, ry = 128;       // deadzoned, before camera sensitivity/inversion
    u8 lx = 128, ly = 128;       // deadzoned left stick: either stick aims the spray can
    bool operator==(const GamepadSample&) const = default;
};

struct GamepadActions {
    bool press = false, two_fingers = false, drag = false;
    int swipe_x = 0, swipe_y = 0; // latched cardinal direction; hold endpoint until View is released
    bool toggle_motion = false, recenter = false, shake = false;
    bool suppress_right_stick = false, suppress_left_stick = false;
    u32 consumed_buttons = 0;
};

class GamepadControls {
public:
    GamepadActions Update(const GamepadSample& pad, bool motion_mode);
    // Menu/focus loss and disconnect require a fresh released chord before accepting another gesture.
    void Cancel();
    static constexpr double kSwipeOn = 0.55;
    static constexpr double kSwipeOff = 0.25;
    static constexpr double kSwipeSeconds = 0.25;
    static constexpr double kSwipeWidth = 1400.0, kSwipeHeight = 700.0;
    static constexpr double kMotionRadiansPerSecond = 1.5;
    /// Spray aim from one deadzoned stick axis: nothing inside the dead zone, then the square of
    /// the rest — slow enough to trace a stencil, fast at full deflection (both reference ports).
    static constexpr double kAimDeadzone = 0.15;
    static double AimCurve(double v);

private:
    u32 device_ = 0;
    bool rearm_ = false, stick_armed_ = true;
    bool swiped_ = false, two_ = false;
    bool two_used_ = false; // a two-finger gesture was used this View hold: no swipe until it is released
    int swipe_x_ = 0, swipe_y_ = 0;
    bool chord_down_ = false, recenter_down_ = false;
    u32 release_buttons_ = 0; // borrowed buttons remain swallowed until released, including after cancellation
};

} // namespace SecondSon::Input
