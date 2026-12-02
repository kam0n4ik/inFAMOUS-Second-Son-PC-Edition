// SecondSonPC — PC options of a real controller (see gamepad_tuning.h).
#include "input/gamepad_tuning.h"

#include <algorithm>
#include <cmath>

namespace SecondSon::Input {

namespace {

double DecodeAxis(u8 v) {
    return v >= 128 ? (v - 128) / 127.0 : (v - 128) / 128.0;
}

u8 EncodeAxis(double v) {
    return static_cast<u8>(std::clamp(std::lround(128.0 + v * (v >= 0 ? 127.0 : 128.0)), 0L, 255L));
}

} // namespace

u8 EncodePhysicalStickAxis(s16 raw) {
    return EncodeAxis(raw >= 0 ? raw / 32767.0 : raw / 32768.0);
}

void ApplyStickDeadzone(u8& x, u8& y, double deadzone) {
    if (!std::isfinite(deadzone) || deadzone <= 0.0) {
        return;
    }
    deadzone = std::min(deadzone, 0.5);
    const double vx = DecodeAxis(x);
    const double vy = DecodeAxis(y);
    const double radius = std::hypot(vx, vy);
    if (radius <= deadzone) {
        x = y = 128;
        return;
    }
    // Outside the unit circle the square range is already fully deflected. Leave it intact
    // instead of clipping diagonals to a circle or amplifying them beyond the square.
    const double r = std::min(radius, 1.0);
    const double scale = (r - deadzone) / (r * (1.0 - deadzone));
    x = EncodeAxis(vx * scale);
    y = EncodeAxis(vy * scale);
}

void TuneRightStick(u8& x, u8& y, const GamepadTuning& tuning) {
    if (tuning.NeutralStick()) {
        return;
    }
    // centre 128 (where a resting stick reports): 128..255 -> 0..1, 0..128 -> -1..0
    double vx = DecodeAxis(x);
    double vy = DecodeAxis(y);
    if (tuning.camera_sensitivity != 1.0) {
        vx *= tuning.camera_sensitivity;
        vy *= tuning.camera_sensitivity;
        const double over = std::max(std::abs(vx), std::abs(vy));
        if (over > 1.0) { // keep the direction: both axes shrink together
            vx /= over;
            vy /= over;
        }
    }
    // mirrored about the centre (a resting 128 stays 128)
    vx = tuning.invert_camera_x ? -vx : vx;
    vy = tuning.invert_camera_y ? -vy : vy;
    x = EncodeAxis(vx);
    y = EncodeAxis(vy);
}

u8 ScaleMotor(u8 strength, u32 percent) {
    return static_cast<u8>(static_cast<u32>(strength) * std::min(percent, 100u) / 100u);
}

} // namespace SecondSon::Input
