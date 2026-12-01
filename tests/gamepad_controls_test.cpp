// SecondSonPC — controller chords translated into virtual touch/motion actions. Translator only:
// Native selftests cover contacts and guest packing; this test has no SDL or game dependency.
#include "input/gamepad_controls.h"
#include "input/keyboard_mouse.h" // Button bits only (portable; no SDL symbols)

#include <cmath>
#include <cstdio>

namespace I = SecondSon::Input;
namespace B = SecondSon::Input::Button;
using I::GamepadControls; using I::GamepadSample;
using SecondSon::u32; using SecondSon::u8;

namespace {
int failures = 0;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++failures; } } while (0)

GamepadSample Pad(u8 rx = 128, u8 ry = 128, u32 buttons = 0, bool view = false) {
    GamepadSample s;
    s.connected = s.emulate_touch = s.emulate_motion = true;
    s.view = view; s.buttons = buttons; s.rx = rx; s.ry = ry;
    return s;
}

// The input layer's byte -> axis decode (centre 128); proves the fixtures straddle the constants.
double Axis(u8 b) { return b >= 128 ? (b - 128) / 127.0 : (b - 128) / 128.0; }

void PressHold() {
    GamepadControls c;
    auto a = c.Update(Pad(), false); // neutral: nothing held
    CHECK(!a.press && !a.two_fingers && !a.drag && a.swipe_x == 0 && a.swipe_y == 0);
    CHECK(!a.toggle_motion && !a.recenter && !a.shake && !a.suppress_right_stick);
    CHECK((a.consumed_buttons & ~B::TouchPad) == 0); // an emulating pad owns the TouchPad bit only
    a = c.Update(Pad(131, 125, 0, true), false); // View held, drift well under kSwipeOff
    CHECK(a.press && !a.drag && a.swipe_x == 0 && a.swipe_y == 0);
    for (int i = 0; i < 4; ++i) { a = c.Update(Pad(131, 125, 0, true), false); CHECK(a.press && !a.drag); }
    a = c.Update(Pad(222, 128, 0, true), false);
    CHECK(!a.press && a.drag && a.swipe_x == 1); // the swipe cancels the click
    for (int i = 0; i < 3; ++i) { // drag holds after recentring; the click stays cancelled
        a = c.Update(Pad(128, 128, 0, true), false);
        CHECK(!a.press && a.drag && a.swipe_x == 1 && a.swipe_y == 0);
    }
    a = c.Update(Pad(128, 128, 0, false), false); CHECK(!a.press && !a.drag && a.swipe_x == 0);
}

void Directions() {
    struct Dir { u8 rx, ry; int sx, sy; } dirs[] = {{222, 128, 1, 0}, {34, 128, -1, 0}, {128, 222, 0, 1}, {128, 34, 0, -1}};
    for (const auto& d : dirs) {
        GamepadControls c;
        auto a = c.Update(Pad(d.rx, d.ry, 0, true), false);
        CHECK(a.drag && !a.press && a.swipe_x == d.sx && a.swipe_y == d.sy);
        a = c.Update(Pad(d.rx, d.ry, 0, true), false); // endpoint held, not an accumulating count
        CHECK(a.drag && a.swipe_x == d.sx && a.swipe_y == d.sy);
        a = c.Update(Pad(d.rx, d.ry, 0, false), false); CHECK(!a.press && !a.drag && a.swipe_x == 0);
    }
    GamepadControls c; // diagonal: the dominant axis locks a cardinal swipe
    auto a = c.Update(Pad(236, 180, 0, true), false); CHECK(a.drag && a.swipe_x == 1 && a.swipe_y == 0);
}

void Hysteresis() {
    CHECK(std::hypot(Axis(197), Axis(128)) < GamepadControls::kSwipeOn);
    CHECK(std::hypot(Axis(198), Axis(128)) >= GamepadControls::kSwipeOn);
    CHECK(std::hypot(Axis(159), Axis(128)) <= GamepadControls::kSwipeOff);
    GamepadControls c;
    auto a = c.Update(Pad(197, 128, 0, true), false); // just under kSwipeOn: still a click hold
    CHECK(a.press && !a.drag && a.swipe_x == 0);
    a = c.Update(Pad(198, 128, 0, true), false); // at kSwipeOn: swipe latches, click cancelled
    CHECK(!a.press && a.drag && a.swipe_x == 1);
    a = c.Update(Pad(159, 128, 0, true), false); // back under kSwipeOff while held: endpoint stays
    CHECK(a.drag && a.swipe_x == 1 && a.swipe_y == 0);
    a = c.Update(Pad(30, 128, 0, true), false); // opposite deflection: no second swipe in one hold
    CHECK(a.drag && a.swipe_x == 1 && a.swipe_y == 0);
    a = c.Update(Pad(198, 128, 0, false), false); CHECK(!a.press && !a.drag && a.swipe_x == 0); // released deflected
    // Released while deflected: the stick was never brought back, so the next View press cannot swipe.
    GamepadControls d;
    d.Update(Pad(198, 128, 0, true), false);
    d.Update(Pad(198, 128, 0, false), false);
    auto b = d.Update(Pad(198, 128, 0, true), false); CHECK(!b.drag && b.swipe_x == 0);
    b = d.Update(Pad(128, 128, 0, true), false); CHECK(b.press && !b.drag); // centred re-arms the stick
    b = d.Update(Pad(198, 128, 0, true), false); CHECK(b.drag && b.swipe_x == 1);
}

void AttackDuringDrag() {
    GamepadControls c;
    auto a = c.Update(Pad(128, 128, B::R2, true), false); // attack held before the swipe
    CHECK(a.press && (a.consumed_buttons & B::R2) == 0);
    a = c.Update(Pad(222, 128, B::R2, true), false); CHECK(!a.press && a.drag && a.swipe_x == 1);
    a = c.Update(Pad(128, 128, B::R2 | B::Square, true), false); // centred, attack + square held
    CHECK(a.drag && a.swipe_x == 1 && a.swipe_y == 0 && !a.press);
    CHECK((a.consumed_buttons & (B::R2 | B::Square)) == 0); // attacks stay with the guest
    a = c.Update(Pad(128, 128, B::Square, true), false); CHECK(a.drag && a.swipe_x == 1);
}

void TwoFingerMode() {
    GamepadControls c;
    auto a = c.Update(Pad(128, 128, B::L1, true), false);
    CHECK(a.two_fingers && !a.press && !a.drag && a.swipe_x == 0 && a.swipe_y == 0);
    a = c.Update(Pad(222, 222, B::L1, true), false); // full deflection: two fingers never swipe
    CHECK(a.two_fingers && !a.drag && a.swipe_x == 0 && a.swipe_y == 0);
    a = c.Update(Pad(222, 222, B::L1, false), false); CHECK(!a.two_fingers && !a.press && !a.drag);
    a = c.Update(Pad(128, 128, B::L1, false), false); CHECK(!a.two_fingers && !a.press); // L1 alone
}

void TwoFingerModifierRelease() {
    GamepadControls c; // the modifier is held continuously: both reference ports drop the gesture with it
    auto a = c.Update(Pad(128, 128, B::L1, true), false);
    CHECK(a.two_fingers && !a.press && (a.consumed_buttons & B::L1) == B::L1);
    a = c.Update(Pad(128, 128, 0, true), false); // LB released, View still held
    CHECK(!a.two_fingers && a.press && (a.consumed_buttons & B::L1) == 0); // the click comes back
    a = c.Update(Pad(222, 128, 0, true), false); // the swipe stays spent for the rest of this hold
    CHECK(!a.drag && a.press && a.swipe_x == 0 && a.swipe_y == 0);
    a = c.Update(Pad(128, 128, B::L1, true), false); // LB again: two fingers again
    CHECK(a.two_fingers && !a.press && (a.consumed_buttons & B::L1) == B::L1);
    a = c.Update(Pad(128, 128, 0, false), false); // View released: the hold is over
    CHECK(!a.two_fingers && !a.press && !a.drag);
    a = c.Update(Pad(222, 128, 0, true), false); // a fresh hold swipes normally
    CHECK(a.drag && a.swipe_x == 1);
}

void MotionToggle() {
    GamepadControls c;
    auto a = c.Update(Pad(128, 128, B::L3), false);
    CHECK(!a.toggle_motion && (a.consumed_buttons & B::L3) == 0);
    a = c.Update(Pad(128, 128, B::L3 | B::R3), false); // rising chord
    CHECK(a.toggle_motion && (a.consumed_buttons & (B::L3 | B::R3)) == (B::L3 | B::R3));
    a = c.Update(Pad(128, 128, B::L3 | B::R3), false); CHECK(!a.toggle_motion); // held: one toggle
    a = c.Update(Pad(128, 128, B::R3), false);
    a = c.Update(Pad(128, 128, B::L3 | B::R3), false); CHECK(a.toggle_motion); // re-formed chord
    a = c.Update(Pad(128, 128, 0), false); CHECK(!a.toggle_motion && (a.consumed_buttons & ~B::TouchPad) == 0);
    GamepadSample native = Pad(128, 128, B::L3 | B::R3); // native gyro: the chord is the guest's
    native.emulate_motion = false;
    GamepadControls n;
    a = n.Update(native, false);
    CHECK(!a.toggle_motion && (a.consumed_buttons & ~B::TouchPad) == 0); // only existing spray motion
}

void SprayMasks() {
    GamepadControls c;
    auto a = c.Update(Pad(220, 128, B::Cross), true); // spray: mouse drives motion, stick suppressed
    CHECK(a.suppress_right_stick && a.shake && (a.consumed_buttons & B::Cross) == B::Cross);
    CHECK(a.swipe_x == 0 && a.swipe_y == 0);
    a = c.Update(Pad(220, 128, B::Cross), true); CHECK(a.shake); // held shake stays on
    a = c.Update(Pad(220, 128, B::R1), true); // rising recenter
    CHECK(a.recenter && (a.consumed_buttons & B::R1) == B::R1 && !a.shake && a.suppress_right_stick);
    a = c.Update(Pad(220, 128, B::R1), true); CHECK(!a.recenter); // held: one recenter
    a = c.Update(Pad(220, 128, 0), true);
    a = c.Update(Pad(220, 128, B::R1), true); CHECK(a.recenter);
    a = c.Update(Pad(220, 128, B::R2), true); // attack remains available
    CHECK(!a.shake && !a.recenter && (a.consumed_buttons & B::R2) == 0 && a.suppress_right_stick);
    a = c.Update(Pad(220, 128, B::Cross), false); // outside spray Cross is not a shake
    CHECK(!a.shake && !a.suppress_right_stick && (a.consumed_buttons & B::Cross) == 0);
    c.Update(Pad(128, 128, B::Cross), true);
    a = c.Update(Pad(128, 128, B::Cross), false);
    CHECK(!a.shake && (a.consumed_buttons & B::Cross) != 0); // exiting spray cannot turn held shake into jump
    c.Update(Pad(), false);
    a = c.Update(Pad(128, 128, B::Cross), false);
    CHECK((a.consumed_buttons & B::Cross) == 0); // normal input resumes after release
}

void Safety() {
    GamepadControls c;
    const auto fresh = [&] { // released and centred, then pressed again: a legal new gesture
        c.Update(Pad(128, 128, 0, false), false);
        const auto r = c.Update(Pad(128, 128, 0, true), false);
        CHECK(r.press && !r.drag);
    };
    auto a = c.Update(Pad(220, 128, 0, true), false); CHECK(a.drag && a.swipe_x == 1);
    GamepadSample lost = Pad(220, 128, 0, true); lost.connected = false;
    a = c.Update(lost, false); // disconnect mid-gesture
    CHECK(!a.press && !a.drag && a.swipe_x == 0 && (a.consumed_buttons & ~B::TouchPad) == 0);
    a = c.Update(Pad(220, 128, 0, true), false); CHECK(!a.press && !a.drag && a.swipe_x == 0); // View still held
    fresh();
    a = c.Update(Pad(220, 128, 0, true), false); CHECK(a.drag && a.swipe_x == 1);
    GamepadSample blurred = Pad(220, 128, 0, true); blurred.focused = false;
    a = c.Update(blurred, false); // focus loss mid-gesture
    CHECK(!a.press && !a.drag && a.swipe_x == 0);
    a = c.Update(Pad(220, 128, 0, true), false); CHECK(!a.drag && a.swipe_x == 0); // View held through it
    fresh();
    GamepadSample d1 = Pad(220, 128, 0, true); d1.device = 1; // real ids start at 1 (SDL instance id)
    c.Update(d1, false);
    a = c.Update(d1, false); CHECK(a.drag && a.swipe_x == 1);
    GamepadSample d2 = Pad(220, 128, 0, true); d2.device = 2;
    a = c.Update(d2, false); // device swap mid-gesture
    CHECK(!a.press && !a.drag && a.swipe_x == 0);
    a = c.Update(d2, false); CHECK(!a.press && !a.drag); // the new device's View must be released
    GamepadSample d2_up = Pad(128, 128, 0, false); d2_up.device = 2; c.Update(d2_up, false);
    GamepadSample d2_view = Pad(128, 128, 0, true); d2_view.device = 2;
    a = c.Update(d2_view, false); CHECK(a.press && !a.drag);
    GamepadSample d2_def = Pad(222, 128, 0, true); d2_def.device = 2;
    a = c.Update(d2_def, false); CHECK(a.drag && a.swipe_x == 1);
    c.Cancel(); // menu opened: the chord must be released before another gesture
    a = c.Update(d2_def, false); CHECK(!a.press && !a.drag && a.swipe_x == 0);
    c.Update(d2_up, false);
    a = c.Update(d2_view, false); CHECK(a.press && !a.drag);
}

void Rearm() {
    GamepadControls c; // disconnect while deflected: centring is part of rearming
    c.Update(Pad(220, 128, 0, true), false);
    GamepadSample lost = Pad(220, 128, 0, true); lost.connected = false; c.Update(lost, false);
    c.Update(Pad(220, 128, 0, false), false); // View released, stick still out
    auto a = c.Update(Pad(220, 128, 0, true), false); CHECK(!a.drag && a.swipe_x == 0);
    c.Update(Pad(128, 128, 0, false), false); // centred and released: rearmed
    a = c.Update(Pad(220, 128, 0, true), false); CHECK(a.drag && a.swipe_x == 1);
    GamepadControls m; // the stick-click chord needs a full release too
    auto t = m.Update(Pad(128, 128, B::L3 | B::R3), false); CHECK(t.toggle_motion);
    m.Cancel();
    t = m.Update(Pad(128, 128, B::L3), false); CHECK(!t.toggle_motion);
    t = m.Update(Pad(128, 128, B::L3 | B::R3), false); CHECK(!t.toggle_motion); // both must be released
    t = m.Update(Pad(128, 128, 0), false);
    t = m.Update(Pad(128, 128, B::L3 | B::R3), false); CHECK(t.toggle_motion);
}

void RearmSuppression() {
    GamepadControls c; // a cancelled View hold keeps its stick off the camera while it is released
    c.Update(Pad(222, 128, 0, true), false);
    c.Cancel();
    auto a = c.Update(Pad(222, 128, 0, true), false);
    CHECK(a.suppress_right_stick && !a.press && !a.drag && a.swipe_x == 0);
    GamepadControls m; // the chord that keeps the re-arm alive owns the stick as well
    m.Update(Pad(128, 128, B::L3 | B::R3), false);
    m.Cancel();
    a = m.Update(Pad(222, 128, B::L3 | B::R3), false);
    CHECK(a.suppress_right_stick && !a.toggle_motion);
    CHECK((a.consumed_buttons & (B::L3 | B::R3)) == (B::L3 | B::R3)); // the held chord stays swallowed
    GamepadControls d; // a plain deflection is not a gesture: the camera keeps it
    d.Update(Pad(222, 128, 0, true), false);
    d.Cancel();
    a = d.Update(Pad(222, 128, 0, false), false);
    CHECK(!a.suppress_right_stick && !a.drag && a.swipe_x == 0);
    GamepadControls n; // a native touchpad's View is its own click: nothing is suppressed for it
    GamepadSample native = Pad(222, 128, 0, true);
    native.emulate_touch = false;
    n.Update(native, false);
    n.Cancel();
    a = n.Update(native, false);
    CHECK(!a.suppress_right_stick && !a.drag);
}

void RecenterEdge() {
    GamepadControls c; // a press outside spray is not a latch
    auto a = c.Update(Pad(128, 128, B::R1), false);
    CHECK(!a.recenter);
    a = c.Update(Pad(128, 128, B::L3 | B::R3 | B::R1), false); // entering spray with RB already held
    CHECK(a.toggle_motion && a.recenter && (a.consumed_buttons & B::R1) == B::R1);
    a = c.Update(Pad(128, 128, B::R1), true); // held: the one recenter is not repeated
    CHECK(!a.recenter);
    a = c.Update(Pad(128, 128, 0), true);
    a = c.Update(Pad(128, 128, B::R1), true);
    CHECK(a.recenter); // a fresh press inside spray
}

void Aim() {
    const double full = GamepadControls::kAimRadiansPerSecond;
    CHECK(GamepadControls::AimRate(0.0, 0.0) == 0.0);
    CHECK(std::abs(GamepadControls::AimRate(1.0, 0.0) - full) < 1e-12); // 30 deg/s at full deflection
    CHECK(std::abs(GamepadControls::AimRate(0.0, -1.0) - full) < 1e-12);
    CHECK(std::abs(GamepadControls::AimRate(0.5, 0.0) - 0.25 * full) < 1e-12); // half: a quarter speed
    CHECK(std::abs(GamepadControls::AimRate(0.0, 0.5) - 0.25 * full) < 1e-12);
    CHECK(GamepadControls::AimRate(0.4, 0.0) < 0.5 * GamepadControls::AimRate(0.8, 0.0)); // quadratic
    // No extra dead zone: the physical stick dead zone was already applied upstream.
    CHECK(GamepadControls::AimRate(0.094, 0.0) > 0.0);
    // Radial: any direction of the same deflection has the same speed, and a diagonal is capped.
    CHECK(std::abs(GamepadControls::AimRate(0.6, 0.8) - full) < 1e-12);
    CHECK(std::abs(GamepadControls::AimRate(0.7071, 0.7071) - full) < 1e-4);
}

void SpraySticks() {
    GamepadControls c;
    auto a = c.Update(Pad(222, 222, 0), true);
    CHECK(a.suppress_right_stick && !a.exit_motion);
    a = c.Update(Pad(222, 222, 0, true), true); // a View swipe keeps the left stick (walking)
    CHECK(a.drag && a.suppress_right_stick);
    // The left stick is walking intent: a deliberate push ends controller-owned spray at once, and
    // nothing is suppressed on that reading (the camera and the character both get their sticks).
    GamepadControls d;
    auto b = d.Update(Pad(128, 128, 0), true);
    CHECK(!b.exit_motion && b.suppress_right_stick);
    GamepadSample drift = Pad(128, 128, 0);
    drift.lx = 140; // 0.094: noise, under the exit threshold
    b = d.Update(drift, true);
    CHECK(!b.exit_motion && b.suppress_right_stick);
    GamepadSample walk = Pad(128, 128, 0);
    walk.lx = 0; // full left: walking
    b = d.Update(walk, true);
    CHECK(b.exit_motion && !b.suppress_right_stick);
    b = d.Update(walk, false); // the caller holds spray off: the held stick is just walking
    CHECK(!b.exit_motion && !b.suppress_right_stick);
    // A simultaneous new toggle edge must not re-enable motion after the walking exit.
    walk.buttons = B::L3 | B::R3;
    b = d.Update(walk, true);
    CHECK(b.exit_motion && !b.toggle_motion && !b.suppress_right_stick);
    walk.buttons = 0;
    // A keyboard-owned motion mode is not ended by the controller's left stick.
    GamepadControls k;
    k.Update(Pad(128, 128, 0), true, false);
    b = k.Update(walk, true, false);
    CHECK(!b.exit_motion && b.suppress_right_stick);
    GamepadControls n; // native sensors are never touched
    GamepadSample native = Pad(222, 222, 0);
    native.emulate_motion = false;
    a = n.Update(native, true);
    CHECK(!a.suppress_right_stick && !a.exit_motion);
}

void NativePassthrough() {
    GamepadControls c;
    GamepadSample native = Pad(222, 128, B::L1 | B::R2, true);
    native.emulate_touch = false; // a native touchpad: View is its click, not a synthetic gesture
    auto a = c.Update(native, false);
    CHECK(!a.press && !a.two_fingers && !a.drag && a.swipe_x == 0 && a.swipe_y == 0);
    CHECK(a.consumed_buttons == 0);
    a = c.Update(native, false); CHECK(!a.press && !a.drag && a.swipe_x == 0);
    GamepadSample plain = Pad(128, 128, B::Triangle | B::Options, false);
    a = c.Update(plain, false); // ordinary guest buttons are never translated or consumed
    CHECK(!a.press && (a.consumed_buttons & ~B::TouchPad) == 0 && !a.shake && !a.recenter && !a.toggle_motion);
}
} // namespace

int main() {
    PressHold(); Directions(); Hysteresis(); AttackDuringDrag(); TwoFingerMode();
    TwoFingerModifierRelease(); MotionToggle(); SprayMasks(); Safety(); Rearm();
    RearmSuppression(); RecenterEdge(); Aim(); SpraySticks(); NativePassthrough();
    std::printf("Gamepad controls: neutral, directions, hysteresis, press-hold/cancel, drag latch, "
                "two fingers (modifier held, released), motion toggle, spray masks, safety rearm, "
                "re-arm stick suppression, recenter edge, radial quadratic aim, left-stick spray exit, "
                "native passthrough: %s\n",
                failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
