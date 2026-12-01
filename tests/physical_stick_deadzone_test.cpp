// SecondSonPC — physical stick regression tests; compile with the real gamepad_tuning.cpp.
#include "input/gamepad_tuning.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>

namespace I = SecondSon::Input;
using SecondSon::s16;
using SecondSon::u8;

namespace {
int failures = 0;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++failures; } } while (0)

double Decode(int b) {
    return b >= 128 ? (b - 128) / 127.0 : (b - 128) / 128.0;
}

void Conversion() {
    struct Case { int raw, byte; };
    for (auto c : {Case{-32768, 0}, {-16384, 64}, {-8192, 96}, {-1, 128}, {0, 128},
                   {1, 128}, {8192, 160}, {16384, 192}, {32767, 255}}) {
        CHECK(I::EncodePhysicalStickAxis(static_cast<s16>(c.raw)) == c.byte);
    }
    int previous = 0;
    for (int raw = -32768; raw <= 32767; ++raw) {
        const int byte = I::EncodePhysicalStickAxis(static_cast<s16>(raw));
        CHECK(byte >= previous);
        const double norm = raw < 0 ? raw / 32768.0 : raw / 32767.0;
        CHECK(std::abs(Decode(byte) - norm) <= 0.5 / 127.0 + 1e-12);
        previous = byte;
    }
}

void Goldens() {
    struct Case { int x, y; double dz; int ox, oy; };
    const Case cases[] = {
        {128, 128, .15, 128, 128},
        {104, 128, .25, 128, 128}, // below
        {96, 128, .25, 128, 128},  // exact boundary (-32/128)
        {92, 128, .25, 123, 128},  // above
        {88, 128, .25, 117, 128},
        {200, 200, .25, 194, 194}, {160, 160, .25, 141, 141},
        {250, 150, .25, 249, 150}, {30, 80, .25, 36, 83}, {100, 200, .25, 106, 185},
        {96, 128, .15, 113, 128}, {96, 128, .10, 107, 128}, // independent settings
    };
    for (auto c : cases) {
        u8 x = static_cast<u8>(c.x), y = static_cast<u8>(c.y);
        I::ApplyStickDeadzone(x, y, c.dz);
        CHECK(x == c.ox && y == c.oy);
    }
    const I::GamepadTuning defaults;
    CHECK(defaults.left_deadzone == .15 && defaults.right_deadzone == .10);
    struct Rest { const char* name; double x, y, dz; };
    for (auto rest : {Rest{"left", .03529, -.09841, defaults.left_deadzone},
                      Rest{"right", -.01460, -.03316, defaults.right_deadzone}}) {
        const auto axis = [](double n) {
            return I::EncodePhysicalStickAxis(static_cast<s16>(std::lround(n * (n < 0 ? 32768 : 32767))));
        };
        u8 x = axis(rest.x), y = axis(rest.y);
        std::printf("Reported %s rest: (%u,%u)", rest.name, unsigned(x), unsigned(y));
        I::ApplyStickDeadzone(x, y, rest.dz);
        std::printf(" -> (%u,%u)\n", unsigned(x), unsigned(y));
        CHECK(x == 128 && y == 128);
    }
}

void Exhaustive() {
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (int ix = 0; ix < 256; ++ix) {
        for (int iy = 0; iy < 256; ++iy) {
            for (double disabled : {0.0, -1.0, nan, inf, -inf}) {
                u8 x = static_cast<u8>(ix), y = static_cast<u8>(iy);
                I::ApplyStickDeadzone(x, y, disabled);
                CHECK(x == ix && y == iy);
            }
            // Camera tuning must not apply the physical deadzone a second time.
            u8 cx = static_cast<u8>(ix), cy = static_cast<u8>(iy);
            I::TuneRightStick(cx, cy, {});
            CHECK(cx == ix && cy == iy);
            const double vx = Decode(ix), vy = Decode(iy), r = std::hypot(vx, vy);
            for (double dz : {.01, .10, .15, .25, .50, 1.0, 2.0}) {
                u8 x = static_cast<u8>(ix), y = static_cast<u8>(iy);
                I::ApplyStickDeadzone(x, y, dz);
                const double effective = dz > .5 ? .5 : dz;
                if (r <= effective) {
                    CHECK(x == 128 && y == 128);
                } else if (r >= 1.0) {
                    CHECK(x == ix && y == iy); // unit edge, square edge, all four corners
                } else {
                    const double ox = Decode(x), oy = Decode(y);
                    // Geometric properties, not another copy of the implementation.
                    CHECK(std::abs(std::hypot(ox, oy) - (r - effective) / (1.0 - effective)) < .006);
                    CHECK(std::abs(vx * oy - vy * ox) <= (std::abs(vx) + std::abs(vy)) * .5 / 127.0 + 1e-12);
                    CHECK(vx * ox >= 0 && vy * oy >= 0);
                }
            }
        }
    }
}

void CameraOrder() {
    I::GamepadTuning tuning;
    tuning.camera_sensitivity = 1.5;
    u8 x = 200, y = 100;
    I::ApplyStickDeadzone(x, y, tuning.right_deadzone);
    I::TuneRightStick(x, y, tuning);
    CHECK(x == 229 && y == 89);
    x = y = 128;
    tuning.invert_camera_x = tuning.invert_camera_y = true;
    I::TuneRightStick(x, y, tuning);
    CHECK(x == 128 && y == 128); // no anti-deadzone or sensitivity-induced drift
    x = 200; y = 100;
    tuning.camera_sensitivity = 1;
    tuning.invert_camera_y = false;
    I::TuneRightStick(x, y, tuning);
    CHECK(x == 55 && y == 100); // existing inversion encoding
}
} // namespace

int main() {
    Conversion();
    Goldens();
    Exhaustive();
    CameraOrder();
    std::printf("Physical sticks: conversion, resting values, boundaries, exhaustive geometry/identity, camera order: %s\n",
                failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
