// SecondSonPC — Workstream D regression tests for the configurable readback/download window
// (runtime/gpu/readback_window.h). Pure math, no Vulkan/Windows dependencies.
#include "runtime/gpu/readback_window.h"

#include <cstdio>
#include <utility>

using SecondSon::u64;

namespace {
int failures = 0;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++failures; } } while (0)

constexpr u64 kSpace = 1ull << 40;

// SSPC_READBACK_WINDOW_KB unset/0 (the flag off): the widened range is bit-for-bit the unwidened range.
void OffIsIdentity() {
    const u64 cases[][2] = {{0, 4}, {0x1234, 1}, {0x26c000000ull, 16}, {0xABCDEF000ull, 0x1000},
                            {0, kSpace}, {kSpace - 1, 1}};
    for (const auto& c : cases) {
        const auto [lo, hi] = SecondSon::Gpu::WidenReadback(c[0], c[1], 0, kSpace);
        CHECK(lo == c[0] && hi == c[0] + c[1]);
    }
    // a zero-size read is also identity whatever the window.
    const auto z = SecondSon::Gpu::WidenReadback(0x5000, 0, 512ull << 10, kSpace);
    CHECK(z.first == 0x5000 && z.second == 0x5000);
}

// The window (on) is a superset, window-aligned, and exactly one window for a read that fits in one.
void OnIsSupersetAndAligned() {
    const u64 win = 512ull << 10;
    const u64 addr = 0x26c000000ull + 0x12345, size = 8; // a scattered 8-byte read in the particle area
    const auto [lo, hi] = SecondSon::Gpu::WidenReadback(addr, size, win, kSpace);
    CHECK(lo <= addr && hi >= addr + size); // superset of the requested read
    CHECK((lo & (win - 1)) == 0);           // window-aligned
    CHECK((hi & (win - 1)) == 0);
    CHECK(hi - lo == win);                  // one window: an 8-byte read fits one
    // a read straddling a window boundary spans two windows
    const u64 a2 = 0x80000 - 4, s2 = 8;
    const auto [l2, h2] = SecondSon::Gpu::WidenReadback(a2, s2, win, kSpace);
    CHECK(l2 == 0 && h2 == 2 * win);
}

void ClampedToSpace() {
    const u64 win = 512ull << 10;
    // a read near the end of the address space must not widen past it
    const u64 addr = kSpace - 1, size = 1;
    const auto [lo, hi] = SecondSon::Gpu::WidenReadback(addr, size, win, kSpace);
    CHECK(lo <= addr && hi <= kSpace);
    CHECK(lo == kSpace - win); // align_down(kSpace - 1, 512 KiB)
    CHECK(hi == kSpace);
    // addr >= space: identity (nothing to flush there)
    const auto o = SecondSon::Gpu::WidenReadback(kSpace, 4, win, kSpace);
    CHECK(o.first == kSpace && o.second == kSpace + 4);
    // a window larger than the space left below the read still clamps to space, never to a smaller value
    const u64 big = 1ull << 30; // 1 GiB
    const u64 a3 = kSpace - 0x1000, s3 = 0x2000; // end = kSpace + 0x1000, beyond space
    const auto [l3, h3] = SecondSon::Gpu::WidenReadback(a3, s3, big, kSpace);
    CHECK(l3 <= a3 && h3 == kSpace);
}

// The correctness property: every 64 KiB block the unwidened read covers is also covered by the widened
// range. The bytes written back are therefore identical - the window flushes a superset of blocks, each
// with the same GPU data - only which blocks are flushed together changes.
void SupersetOfBlocks() {
    const u64 kBlock = 1ull << 16;
    for (u64 win : {64ull << 10, 512ull << 10, 1ull << 20}) {
        for (u64 addr = 0x26c000000ull; addr < 0x26c000000ull + 0x400000ull; addr += 0x777) {
            const u64 size = 0x123;
            const auto [lo, hi] = SecondSon::Gpu::WidenReadback(addr, size, win, kSpace);
            for (u64 b = addr & ~(kBlock - 1); b < addr + size; b += kBlock) {
                CHECK(lo <= b && b + kBlock <= hi); // the block the read touches lies inside the window
            }
        }
    }
}

void WindowBytes() {
    CHECK(SecondSon::Gpu::ReadbackWindowBytes(0) == 0);               // off stays off
    CHECK(SecondSon::Gpu::ReadbackWindowBytes(512) == 512ull << 10);  // the donor's default
    CHECK(SecondSon::Gpu::ReadbackWindowBytes(64) == 64ull << 10);    // the donor's floor
    CHECK(SecondSon::Gpu::ReadbackWindowBytes(100) == 128ull << 10);  // round up to a power of two
    CHECK(SecondSon::Gpu::ReadbackWindowBytes(1) == 1ull << 10);      // 1 KiB minimum
    CHECK(SecondSon::Gpu::ReadbackWindowBytes(1ull << 20) == 1ull << 30); // 1 GiB cap
    CHECK(SecondSon::Gpu::ReadbackWindowBytes(1ull << 40) == 1ull << 30); // beyond the cap: capped
}

} // namespace

int main() {
    OffIsIdentity();
    OnIsSupersetAndAligned();
    ClampedToSpace();
    SupersetOfBlocks();
    WindowBytes();
    std::printf("Readback window: off-is-identity, on-is-superset-aligned, clamp-to-space, block superset, "
                "window bytes: %s\n",
                failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
