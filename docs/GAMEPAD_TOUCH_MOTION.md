# Controller touchpad and motion emulation

For controllers without a native touchpad/gyro (including Xbox One), SecondSonPC translates controller chords into
its existing synthetic touchpad and `VirtualMotion` pipeline. Native touchpads and gyros are not remapped.
Physical stick deadzones remain independent and are applied once, before gesture interpretation/camera tuning.

| Xbox control | Action |
|---|---|
| View | Touchpad press/hold (power absorption); the finger lands at once and the click follows 50 ms later |
| Hold View + push right stick | Swipe up/down/left/right |
| Keep View held after the swipe | Keep the finger at the endpoint; release the stick and attack with RT/X if needed |
| Release View | Release the finger (100 ms after the click ends); re-centre the stick before the next swipe |
| View + LB | Two-finger press while LB is held; right stick moves both fingers together |
| L3 + R3 | Toggle spray-can mode on controllers without gyro |
| Right stick in spray mode | Aim the can; the camera stick is suppressed, the left stick still walks |
| Move the left stick in spray mode | Leave spray at once: virtual motion resets, camera and walking return on the same frame |
| A in spray mode | Shake, without also sending a jump |
| RT in spray mode | Spray; the normal trigger reaches the game |
| RB in spray mode | Re-centre the can (each fresh press inside spray) |

If `Gamepad.menuButton="l3r3"`, that existing settings shortcut takes precedence: set it to `off` (default) or `guide`
to use the spray chord. Keyboard/mouse motion controls remain available and use the same virtual can.

## Gesture contract

- Intent threshold is 55 % of the **already deadzoned** radial right-stick range; re-arm requires at most 25 %.
  The threshold is not a second physical axis filter. Direction is latched to the dominant axis.
- View alone: the centre contact lands with the press; the click follows 50 ms later, is held while View is held
  (at least 50 ms) and the finger lingers 100 ms after the click ends, so a quick tap is a 200 ms contact. A swipe,
  two fingers or a lost pad cancel the click at once. Starting a swipe ends that contact and emits a fresh contact
  ID, with no click; the guest hold timer restarts for the new ID. A re-press inside the tail likewise lands a fresh
  contact ID, so the guest hold timer restarts instead of reading two quick taps as one continuous hold.
- A swipe crosses 1400 horizontal / 700 vertical units in 250 ms, within the 1920×942 virtual touch space. Its
  endpoint remains down while View is held, even with a centred stick and simultaneous attacks.
- After a swipe, the View click stays suppressed until View is released. It cannot fall back into absorption.
- Two-finger mode uses the existing pair of distinct contact IDs and keeps their spacing while dragging. The
  bounded shared offset prevents either contact leaving the touch surface. LB is read continuously: releasing it
  while View stays held ends the two fingers and the click comes back, and pressing it again during the same View
  hold restores them. The click follows the contacts by the same 50 ms. The gesture ends on View release; a
  two-finger use spends the swipe for the rest of that View hold, so it cannot also start a swipe.
- Spray aims from the **right stick only**, with a quadratic radial response: the stick's direction is the turn
  and its length the speed — 30°/s at full deflection, a quarter of that at half, full speed capped at the unit
  circle so a diagonal is not faster. There is no extra dead zone in the aim curve: the physical right-stick
  dead zone was already applied once, upstream. Only the camera stick is suppressed while the can is owned; the
  left stick is never hidden and never aims. A deliberate left-stick push (more than 25 % of the deadzoned travel)
  is walking intent: controller-owned spray ends immediately, the virtual sensor resets to rest, and the guest's
  left and right sticks are back on that same reading. Smaller drift does not exit. RB recentre is an edge: only
  a fresh press inside spray recentres, RB already held when spray starts recentres once, and a press held across
  an exit does not carry over.
- Disconnect, device replacement, focus loss and menu/overlay capture cancel controller gestures and
  controller-owned spray mode. A released chord and centred stick are required before re-arming.
- While re-arming after a cancel, the modifier that keeps the re-arm alive (View, or the held spray chord) also
  keeps its stick off the camera, so a cancelled swipe or chord cannot steer the game while it is released. A
  plain stick deflection is not a gesture and passes through.
- Guest release is represented by disappearance of the old contact ID / zero contacts, as in the existing pad ABI.

## References / licensing

Behaviour was compared with HayatoG/iss_pc (`fadf934`), Liondarkz/issn_pc (`4c73f69`) and
Castlesea/infamous-second-son-pc-port (`1b29914`). The 250 ms full-span swipe / two-finger movement approach follows
the Liondarkz behaviour; the modifier, click latch and spray controls are also present in the other references.
Unlike their timed/deflection-dependent release, this implementation holds the endpoint until View release so
an attack does not require keeping the thumb on the stick. LB is the two-finger modifier here, leaving RB for recenter.

Those repositories contain GPLv2 / GPL-2.0-or-later notices. No source was copied: these actions are independently
implemented in the target's existing C++ pipeline; no new dependencies or game assets are included.

## Verification / manual acceptance

Automated: `python tests/run_gamepad_controls_tests.py`, the existing physical-stick regression runner, and
`SSPC_SELFTEST_ONLY=settings` with `SecondSonPC.exe --selftest --no-launcher` (requires a valid base TOML / game path,
but does not launch the game). Native tests exercise real synthetic contacts, IDs, release/reset, two-finger drag,
held swipes, guest byte packing, simultaneous attack, camera suppression, native sensors and existing keyboard/mouse.

Manual acceptance is still required: absorption press/hold, all four swipes, panel lifting and command-centre core
exposure while attacking, two-finger prompts, spray tilt/shake/aim/recenter/exit, focus/reconnect, and a native Sony
controller. Automated checks cannot establish that every mandatory mission is playable. Do not copy this test
runtime over an installed build until accepting that separate test deployment.
