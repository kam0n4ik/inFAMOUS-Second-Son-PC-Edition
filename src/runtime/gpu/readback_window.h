// SecondSonPC — Workstream D (resource streaming & memory): a configurable readback/download window
// around CPU reads of memory the GPU has modified. This is the target's analog of the donor fork's
// TLG_DOWNLOAD_WINDOW_KB (HayatoG §F-7, commit 335c0b7): the GPU's kept-back blocks (FrameBreak FB-7)
// come as many small scattered islands, and a CPU read of one otherwise waits for the GPU once per
// 64 KiB block it touches. Widening the read to an N KB window around it flushes the surrounding
// kept-back blocks in the same GPU wait. The bytes written back are identical — only which blocks are
// flushed together changes. OFF (window == 0) returns the range unchanged.
//
// This header is pure math (no Vulkan/Windows includes) so the regression test compiles it standalone.
#pragma once

#include <cstdint>
#include <utility>

#include "base/abi.h"

namespace SecondSon::Gpu {

/// Rounds `kb` up to the nearest power of two (bytes), capped at 1 GiB; 0 stays 0 (off). A power-of-two
/// window lets the range be aligned with a mask. `ReadbackWindowBytes(512)` == 512 KiB (the donor's
/// default), `ReadbackWindowBytes(100)` == 128 KiB.
inline u64 ReadbackWindowBytes(u64 kb) {
    if (kb == 0) {
        return 0;
    }
    constexpr u64 kMaxKb = 1ull << 20; // 1 GiB
    if (kb >= kMaxKb) {
        return kMaxKb << 10;
    }
    u64 w = 1;
    while (w < kb) {
        w <<= 1;
    }
    return w << 10;
}

/// Widens [addr, addr + size) to the `window`-byte window around it and clamps to [0, space). `window`
/// must be 0 (off) or a power of two. The result is a superset of the input and window-aligned; when
/// `window == 0` it is exactly the input (the unwidened path, bit for bit). Precondition: `addr < space`
/// (a read inside the mirrored guest address space) and `window <= 1 GiB`, so `addr + size + window`
/// cannot overflow; callers pass `size` of a page, a block or a short read.
inline std::pair<u64, u64> WidenReadback(u64 addr, u64 size, u64 window, u64 space) {
    if (window == 0 || size == 0 || addr >= space) {
        return {addr, addr + size};
    }
    const u64 lo = addr & ~(window - 1);
    const u64 hi_raw = (addr + size + (window - 1)) & ~(window - 1);
    return {lo, hi_raw > space ? space : hi_raw};
}

} // namespace SecondSon::Gpu
