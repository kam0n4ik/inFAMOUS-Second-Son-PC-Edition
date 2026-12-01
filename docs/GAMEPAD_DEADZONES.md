# Physical stick deadzones

The launcher's controller settings and the in-game Controls page expose independent **left** (movement) and
**right** (camera) radial deadzones. Defaults are **15 % / 10 %**; the supported range is **0–50 %**, in 1 % steps.
Changes made in-game apply live. The Qt launcher saves them for the next start.

```toml
[Gamepad]
leftDeadzone = 15
rightDeadzone = 10
```

The shipped `SecondSonPC.toml` provides defaults; `%LOCALAPPDATA%\SecondSonPC\settings.toml` holds user overrides.
Existing files without these keys use the new defaults. Set either value to `0` to disable that stick's physical
filter (this uses raw SDL stick input, not shadPS4's old per-axis deadzone). Out-of-range runtime configuration
values are rejected by the existing settings validator.

Only physical sticks are filtered, before right-stick sensitivity/inversion and before the physical/keyboard-mouse
merge. Keyboard/mouse emulation and `Input.mouseDeadzone` (the mouse's anti-deadzone) are unchanged. Physical stick
samples bypass shadPS4's per-axis deadzone so this filter is not applied on top of it. The game's own response curve
is not changed. Inside the deadzone the guest receives exactly `(128, 128)`; remaining radial travel is rescaled,
with direction and full deflection preserved (within guest byte precision). The square range outside the unit
circle is retained rather than clipped.

## Checking

Run `python tests/run_physical_stick_deadzone_tests.py` with a C++20 compiler for the dependency-free math tests.
The runtime's `SSPC_SELFTEST_ONLY=settings` / `--selftest` checks include configuration validation/persistence and
reported resting-axis regression checks. The Qt launcher's `tst_settings` covers independent save/reload and range
clamping. These checks do **not** substitute for gameplay acceptance.

For manual acceptance, use a separate game copy: release both sticks after movement in each direction, confirm
no character/camera drift, then check slow diagonals, full travel, independent sliders, save/restart, keyboard/mouse,
unplug/reconnect and focus changes. Compare `0 %` against the defaults. Record Xbox Guide behaviour separately;
this change does not claim to fix a stale-state or Guide-button defect.
