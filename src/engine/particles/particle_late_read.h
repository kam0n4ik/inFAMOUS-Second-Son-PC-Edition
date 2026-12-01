// SPDX-License-Identifier: GPL-2.0-or-later
// SecondSonPC — experimental particle late read and per-light single ring submit
// (docs/PARTICLE_LATE_READ.md).
//
// Port of axylpup/shadPS4 second-son-v1.1.1, SHADPS4_PARTICLE_LATE_READ V1 /
// SHADPS4_PARTICLE_LIGHT_ONE_SUBMIT, GPL-2.0-or-later; integration path from
// castlesea-port commit 935b0e7.
//
// Both switches are OFF by default and gated by all-or-nothing byte verification
// against CUSA00004 01.07 before any write; any mismatch leaves the image untouched.
#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "base/abi.h"

namespace SecondSon::Engine::Particles::LateRead {

/// Expected original guest bytes at an eboot RVA (checked before any write).
struct ByteSite {
    u64 rva;
    std::span<const u8> bytes;
    const char* name;
};

/// Planned guest code write at an eboot RVA.
struct PatchWrite {
    u64 rva;
    std::span<const u8> bytes;
    const char* name;
};

/// Independent opt-in switches (both OFF by default).
/// `light_one_submit` requires `late_read`; requesting it alone is refused.
struct Options {
    bool late_read = false;        // SSPC_PARTICLE_LATE_READ=1
    bool light_one_submit = false; // SSPC_PARTICLE_LIGHT_ONE_SUBMIT=1 (requires late_read)
};

enum class PlanStatus : u8 {
    Disabled,
    Ready,
    RefusedRequiresLateRead,
    RefusedOutOfBounds,
    RefusedUnmapped,
    RefusedByteMismatch,
};

struct PlanResult {
    PlanStatus status = PlanStatus::Disabled;
    bool late_read = false;
    bool light_one_submit = false;
    std::vector<PatchWrite> writes;
    u64 failed_rva = 0;
    const char* failed_site = nullptr;
    std::string detail;
};

/// Reads `size` live guest bytes starting at `rva` into `out`; returns false if not mapped/readable.
using ByteReader = bool (*)(void* ctx, u64 rva, u8* out, size_t size);

/// Strict boolean environment parser: only exact "1" enables an opt-in experiment.
bool ParseBoolEnvValue(std::string_view value);

/// Verified CUSA00004 01.07 original byte sites and replacement writes.
std::span<const ByteSite> LateReadOriginalSites();
std::span<const PatchWrite> LateReadPatchWrites();
ByteSite LightOneSubmitOriginalSite();
PatchWrite LightOneSubmitPatchWrite();

/// Verifies every required original byte site all-or-nothing and produces the planned writes.
/// Never mutates guest memory; returns an empty write list unless `status == PlanStatus::Ready`.
PlanResult PlanPatches(const Options& options, u64 image_size, ByteReader read_bytes, void* read_ctx);

/// Convenience overload operating on an in-memory byte buffer.
PlanResult PlanPatchesInBuffer(const Options& options, std::span<const u8> image);

/// Applies a `PlanStatus::Ready` plan to `image`, pre-checking all write bounds before any write.
bool ApplyPlannedWritesToBuffer(const PlanResult& plan, std::span<u8> image, std::string& error);

/// All-or-nothing plan + apply on an in-memory buffer. Leaves `image` untouched on any refusal/error.
bool ApplyToBuffer(const Options& options, std::span<u8> image, PlanResult& out_plan, std::string& error);

/// Loader-window entry point before any guest thread starts.
/// Reads SSPC_PARTICLE_LATE_READ and SSPC_PARTICLE_LIGHT_ONE_SUBMIT (both OFF by default).
/// Returns true when disabled or successfully installed; returns false and logs when enabled but refused/failed.
bool InstallFromEnvironment(u64 eboot_base, u64 eboot_size);

bool LateReadInstalled();
bool LightOneSubmitInstalled();

} // namespace SecondSon::Engine::Particles::LateRead
