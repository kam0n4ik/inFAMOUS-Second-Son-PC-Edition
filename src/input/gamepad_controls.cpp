// SecondSonPC — physical controls -> the existing touchpad and VirtualMotion actions.
#include "input/gamepad_controls.h"

#include <cmath>
#include "input/keyboard_mouse.h" // shared guest button bits; no SDL calls in this state machine

namespace SecondSon::Input {

void GamepadControls::Cancel() {
    rearm_ = true;
    stick_armed_ = false;
    swiped_ = two_ = false;
    swipe_x_ = swipe_y_ = 0;
    chord_down_ = recenter_down_ = false;
}

GamepadActions GamepadControls::Update(const GamepadSample& pad, bool motion_mode) {
    GamepadActions out;
    const u32 owned = (pad.emulate_touch ? Button::TouchPad | Button::L1 : 0) |
                      (pad.emulate_motion ? Button::Cross | Button::R1 | Button::L3 | Button::R3 : 0);
    release_buttons_ &= pad.buttons & owned;
    out.consumed_buttons = release_buttons_;
    if (pad.emulate_touch) {
        out.consumed_buttons |= Button::TouchPad; // raw View never leaks a click after a swipe
    }
    if (!pad.connected || !pad.focused) {
        Cancel();
        return out;
    }
    if (device_ != 0 && device_ != pad.device) {
        Cancel();
    }
    device_ = pad.device;
    const auto axis = [](u8 v) { return v >= 128 ? (v - 128) / 127.0 : (v - 128) / 128.0; };
    const double x = axis(pad.rx), y = axis(pad.ry);
    const double radius = std::hypot(x, y);
    const bool sticks = (pad.buttons & (Button::L3 | Button::R3)) == (Button::L3 | Button::R3);
    if (rearm_) {
        if (pad.view || (pad.buttons & (Button::L3 | Button::R3)) != 0 || radius > kSwipeOff) {
            out.suppress_right_stick = pad.emulate_touch && pad.view;
            return out;
        }
        rearm_ = false;
    }
    if (radius <= kSwipeOff) {
        stick_armed_ = true;
    }
    if (!pad.view) {
        swiped_ = two_ = false;
        swipe_x_ = swipe_y_ = 0;
    } else if (pad.emulate_touch) {
        out.suppress_right_stick = true;
        if (!swiped_ && (pad.buttons & Button::L1) != 0) {
            two_ = true;
        }
        if (!two_ && !swiped_ && stick_armed_ && radius >= kSwipeOn) {
            swiped_ = true;
            stick_armed_ = false;
            if (std::abs(x) > std::abs(y)) {
                swipe_x_ = x > 0 ? 1 : -1;
            } else {
                swipe_y_ = y > 0 ? 1 : -1;
            }
        }
        out.press = !swiped_ && !two_;
        out.two_fingers = two_;
        out.drag = swiped_;
        out.swipe_x = swipe_x_;
        out.swipe_y = swipe_y_;
        if (two_) {
            out.consumed_buttons |= Button::L1;
        }
    }
    out.toggle_motion = pad.emulate_motion && pad.motion_chord && !pad.view && sticks && !chord_down_;
    chord_down_ = sticks;
    if (out.toggle_motion) {
        motion_mode = !motion_mode;
    }
    if (pad.emulate_motion && !pad.view && (motion_mode || (sticks && pad.motion_chord))) {
        out.consumed_buttons |= Button::L3 | Button::R3;
        out.suppress_right_stick = true;
        if (motion_mode) {
            out.shake = (pad.buttons & Button::Cross) != 0;
            out.recenter = (pad.buttons & Button::R1) != 0 && !recenter_down_;
            out.consumed_buttons |= Button::Cross | Button::R1;
        }
    }
    recenter_down_ = (pad.buttons & Button::R1) != 0;
    release_buttons_ |= out.consumed_buttons & pad.buttons;
    return out;
}

} // namespace SecondSon::Input
