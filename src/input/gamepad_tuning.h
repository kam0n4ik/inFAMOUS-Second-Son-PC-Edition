// SecondSonPC — PC options of a real controller ([Gamepad] in SecondSonPC.toml): right stick (camera) sensitivity and
// inversion, physical stick deadzones, rumble strength. Applied by libScePad (src/runtime/pad) to what the controller
// reports and to what the game asks of its motors. Zero deadzones and neutral camera tuning change nothing.
#pragma once

#include "base/abi.h"

namespace SecondSon::Input {

struct GamepadTuning {
    double camera_sensitivity = 1.0; // right stick deflection multiplier
    bool invert_camera_x = false;
    bool invert_camera_y = false;
    u32 vibration_percent = 100; // 0 = off
    double left_deadzone = 0.15;  // radial fraction, 0..0.5
    double right_deadzone = 0.10;
    bool motion_chord = true; // optional L3+R3 settings shortcut takes precedence over spray mode

    bool NeutralStick() const {
        return camera_sensitivity == 1.0 && !invert_camera_x && !invert_camera_y;
    }
};

/// SDL's signed 16-bit physical stick axis -> guest byte (0..255, exact centre 128).
u8 EncodePhysicalStickAxis(s16 raw);

/// Radial deadzone, before camera tuning and before merging physical and virtual sticks.
/// Rescales the remaining unit radius; preserves the square's outer edge and direction.
/// Zero/negative/non-finite values disable filtering; finite values above 0.5 clamp to 0.5.
void ApplyStickDeadzone(u8& x, u8& y, double deadzone);

/// The right stick of a real controller (0..255, centre 128): the deflection scaled about the centre, its
/// direction kept (clamped into the square the stick reports), then mirrored per axis.
void TuneRightStick(u8& x, u8& y, const GamepadTuning& tuning);

/// Motor strength the game asks for, scaled by `percent` (0..100).
u8 ScaleMotor(u8 strength, u32 percent);

} // namespace SecondSon::Input
