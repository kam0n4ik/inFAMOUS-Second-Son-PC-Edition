// SPDX-License-Identifier: GPL-2.0-or-later
// Build: clang-cl /std:c++20 /EHsc /W4 /WX /Isrc tests\integration_fixes.cpp
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include "runtime/gpu/upscale/scene_jitter.h"

static void Check(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
int main() {
    using SecondSon::Gpu::Upscale::UsesMaterialLodBias;
    Check(UsesMaterialLodBias(0), "depth coverage retains material texture bias");
    Check(!UsesMaterialLodBias(1), "single-target effects retain original texture sampling");
    Check(!UsesMaterialLodBias(2), "dual-target effects retain original texture sampling");
    Check(UsesMaterialLodBias(3) && UsesMaterialLodBias(8), "G-buffer materials retain detail bias");
    using SecondSon::Gpu::Upscale::IsJitteredGeometry;
    Check(IsJitteredGeometry(6, 1, false, 0x767), "small world quad uses the same jitter as the road");
    Check(IsJitteredGeometry(3, 1, false, 0x22), "equality-tested small surface follows scene depth");
    Check(!IsJitteredGeometry(3, 1, false, 0x76), "always-passing depth clear remains unshifted");
    Check(!IsJitteredGeometry(6, 1, false, 0x72), "screen-space composite remains unshifted");
    Check(!IsJitteredGeometry(30, 1, false, 0), "UI without depth test is not scene geometry");
    Check(IsJitteredGeometry(30, 1, false, 0x62), "ordinary scene meshes retain jitter");
    Check(IsJitteredGeometry(0, 1, true, 0x62), "indirect scene meshes retain jitter");
    std::cout << "PASS: upscaler scene jitter rules\n";
}
