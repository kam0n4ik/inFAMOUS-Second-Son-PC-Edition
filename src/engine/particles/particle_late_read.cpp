// SPDX-License-Identifier: GPL-2.0-or-later
// SecondSonPC — experimental particle late read and per-light single ring submit
// (see particle_late_read.h and docs/PARTICLE_LATE_READ.md).
//
// Port of axylpup/shadPS4 second-son-v1.1.1, SHADPS4_PARTICLE_LATE_READ V1 /
// SHADPS4_PARTICLE_LIGHT_ONE_SUBMIT, GPL-2.0-or-later; integration path from
// castlesea-port commit 935b0e7.
#include "engine/particles/particle_late_read.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <limits>

#ifdef _WIN32
#include <windows.h>
#include "base/log.h"
#endif

namespace SecondSon::Engine::Particles::LateRead {

namespace {

constexpr u64 kCaveRva = 0x3ee160;
constexpr u64 kLoopVerifyRva = 0x29cc84;
constexpr u64 kLoopJumpRva = 0x29cc89;
constexpr u64 kReadVerifyRva = 0x29cd14;
constexpr u64 kReadNopRva = 0x29cd1e;
constexpr u64 kJoinVerifyRva = 0x29cd53;
constexpr u64 kLightSubmitRva = 0x3f4036;

// Unreferenced function at eboot+0x3ee160: 43 code bytes + 5 NOP padding bytes (48 bytes total).
constexpr std::array<u8, 48> kCaveOriginal = {
    0x55, 0x48, 0x89, 0xe5, 0x53, 0x50, 0x48, 0x8b, 0x5f, 0x58, 0xeb, 0x13,
    0x0f, 0x1f, 0x40, 0x00, 0x48, 0x89, 0xdf, 0xe8, 0x58, 0x5d, 0x00, 0x00,
    0x48, 0x8b, 0x9b, 0xb0, 0x00, 0x00, 0x00, 0x48, 0x85, 0xdb, 0x75, 0xec,
    0x48, 0x83, 0xc4, 0x08, 0x5b, 0x5d, 0xc3, 0x90, 0x90, 0x90, 0x90, 0x90,
};

// Main loop @ eboot+0x29cc84 (31 bytes):
//   call 0x41b8d0; lea rax,[0xf1bcd0]; lea rdi,[0x7d3eb10]; mov rsi,[rax+0x1dca0]; call 0x3ee7d0
constexpr std::array<u8, 31> kLoopOriginal = {
    0xe8, 0x47, 0xec, 0x17, 0x00, 0x48, 0x8d, 0x05, 0x40, 0xf0, 0xc7, 0x00,
    0x48, 0x8d, 0x3d, 0x79, 0x1e, 0xaa, 0x07, 0x48, 0x8b, 0xb0, 0xa0, 0xdc,
    0x01, 0x00, 0xe8, 0x2d, 0x1b, 0x15, 0x00,
};

// Mid-frame particle readback @ eboot+0x29cd14 (15 bytes):
//   lea rbx,[0x7d3eb10]; mov rdi,rbx; call 0x3edef0
constexpr std::array<u8, 15> kReadOriginal = {
    0x48, 0x8d, 0x1d, 0xf5, 0x1d, 0xaa, 0x07, 0x48, 0x89, 0xdf, 0xe8, 0xcd, 0x11, 0x15, 0x00,
};

// End-of-frame collision join + compute wait B @ eboot+0x29cd53 (8 bytes, kept untouched for REA-3):
//   mov rdi,rbx; call 0x3ee470 (return address 0x29cd5b = REA-3 kWaitBReturn)
constexpr std::array<u8, 8> kJoinOriginal = {
    0x48, 0x89, 0xdf, 0xe8, 0x15, 0x17, 0x15, 0x00,
};

// Per-particle-light compute ring submit @ eboot+0x3f4036 (5 bytes, inside 0x3f3ed0):
//   call 0x1691e0
constexpr std::array<u8, 5> kLightSubmitOriginal = {
    0xe8, 0xa5, 0x51, 0xd7, 0xff,
};

// Cave @ eboot+0x3ee160 (45 bytes, leaves 3 trailing 0x90 pad bytes untouched):
//   lea rbx,[0x7d3eb10]; mov rdi,rbx; call 0x3edef0; mov rdi,rbx; call 0x3ee470;
//   lea rax,[0xf1bcd0]; mov rdi,rbx; mov rsi,[rax+0x1dca0]; jmp 0x29cc9e
constexpr std::array<u8, 45> kCavePatch = {
    0x48, 0x8d, 0x1d, 0xa9, 0x09, 0x95, 0x07, 0x48, 0x89, 0xdf, 0xe8, 0x81,
    0xfd, 0xff, 0xff, 0x48, 0x89, 0xdf, 0xe8, 0xf9, 0x02, 0x00, 0x00, 0x48,
    0x8d, 0x05, 0x52, 0xdb, 0xb2, 0x00, 0x48, 0x89, 0xdf, 0x48, 0x8b, 0xb0,
    0xa0, 0xdc, 0x01, 0x00, 0xe9, 0x11, 0xeb, 0xea, 0xff,
};

// Jump to cave @ eboot+0x29cc89 (21 bytes): jmp 0x3ee160 + 16 NOPs up to call 0x3ee7d0 at 0x29cc9e.
constexpr std::array<u8, 21> kLoopJumpPatch = {
    0xe9, 0xd2, 0x14, 0x15, 0x00, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
    0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
};

// 5-byte NOP (nopl 0x0(%rax,%rax,1)) replacing call 0x3edef0 at 0x29cd1e and optionally call 0x1691e0 at 0x3f4036.
constexpr std::array<u8, 5> kNop5Patch = {
    0x0f, 0x1f, 0x44, 0x00, 0x00,
};

// Compile-time invariants: every write range lies strictly within a verified original range.
static_assert(kCavePatch.size() <= kCaveOriginal.size());
static_assert(kLoopJumpRva >= kLoopVerifyRva &&
              kLoopJumpRva + kLoopJumpPatch.size() <= kLoopVerifyRva + kLoopOriginal.size());
static_assert(kReadNopRva >= kReadVerifyRva &&
              kReadNopRva + kNop5Patch.size() <= kReadVerifyRva + kReadOriginal.size());
static_assert(kNop5Patch.size() == kLightSubmitOriginal.size());
// Verified sites are pairwise disjoint.
static_assert(kLoopVerifyRva + kLoopOriginal.size() <= kReadVerifyRva);
static_assert(kReadVerifyRva + kReadOriginal.size() <= kJoinVerifyRva);
static_assert(kJoinVerifyRva + kJoinOriginal.size() <= kCaveRva);
static_assert(kCaveRva + kCaveOriginal.size() <= kLightSubmitRva);

constexpr std::array<ByteSite, 4> kLateReadOriginalSites = {{
    {kCaveRva, kCaveOriginal, "cave (0x3ee160)"},
    {kLoopVerifyRva, kLoopOriginal, "main loop (0x29cc84)"},
    {kReadVerifyRva, kReadOriginal, "mid-frame readback (0x29cd14)"},
    {kJoinVerifyRva, kJoinOriginal, "end-of-frame join (0x29cd53)"},
}};

constexpr std::array<PatchWrite, 3> kLateReadPatchWrites = {{
    {kCaveRva, kCavePatch, "cave (0x3ee160)"},
    {kLoopJumpRva, kLoopJumpPatch, "main loop jump (0x29cc89)"},
    {kReadNopRva, kNop5Patch, "mid-frame readback nop (0x29cd1e)"},
}};

constexpr ByteSite kLightOneSubmitOriginalSite = {
    kLightSubmitRva, kLightSubmitOriginal, "per-light ring submit (0x3f4036)",
};

constexpr PatchWrite kLightOneSubmitPatchWrite = {
    kLightSubmitRva, kNop5Patch, "per-light ring submit nop (0x3f4036)",
};

constexpr size_t kMaxSiteBytes = 48;
static_assert(kCaveOriginal.size() <= kMaxSiteBytes);
static_assert(kLoopOriginal.size() <= kMaxSiteBytes);
static_assert(kReadOriginal.size() <= kMaxSiteBytes);
static_assert(kJoinOriginal.size() <= kMaxSiteBytes);
static_assert(kLightSubmitOriginal.size() <= kMaxSiteBytes);

std::atomic<bool> g_late_read_installed{false};
std::atomic<bool> g_light_one_submit_installed{false};

bool InBounds(u64 rva, size_t size, u64 image_size) {
    return rva <= image_size && size <= image_size - rva;
}

std::string FormatHexAddress(u64 rva) {
    char buf[32] = {};
    std::snprintf(buf, sizeof(buf), "0x%llx", static_cast<unsigned long long>(rva));
    return std::string(buf);
}

std::string FormatHexBytes(std::span<const u8> bytes) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const u8 b : bytes) {
        out.push_back(kHex[(b >> 4) & 0xf]);
        out.push_back(kHex[b & 0xf]);
    }
    return out;
}

bool ReadFromBuffer(void* ctx, u64 rva, u8* out, size_t size) {
    const auto* image = static_cast<const std::span<const u8>*>(ctx);
    if (image == nullptr || !InBounds(rva, size, image->size())) {
        return false;
    }
    if (size != 0) {
        std::memcpy(out, image->data() + rva, size);
    }
    return true;
}

#ifdef _WIN32
std::string ReadEnv(const char* name) {
    char v[32] = {};
    const DWORD n = GetEnvironmentVariableA(name, v, sizeof(v));
    return n > 0 && n < sizeof(v) ? std::string(v, n) : std::string{};
}

bool IsCommittedReadable(u64 address, size_t size) {
    if (size == 0) {
        return true;
    }
    if (size > std::numeric_limits<u64>::max() - address) {
        return false;
    }
    const u64 end = address + size;
    u64 cur = address;
    while (cur < end) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(cur), &mbi, sizeof(mbi)) == 0) {
            return false;
        }
        if (mbi.State != MEM_COMMIT) {
            return false;
        }
        if ((mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) {
            return false;
        }
        const u64 region_base = reinterpret_cast<u64>(mbi.BaseAddress);
        const u64 region_size = static_cast<u64>(mbi.RegionSize);
        if (region_size == 0 || region_size > std::numeric_limits<u64>::max() - region_base) {
            return false;
        }
        const u64 region_end = region_base + region_size;
        if (region_end <= cur) {
            return false;
        }
        cur = region_end;
    }
    return true;
}

struct LiveImageReaderCtx {
    u64 base;
    u64 size;
};

bool ReadFromLiveImage(void* ctx, u64 rva, u8* out, size_t size) {
    const auto* img = static_cast<const LiveImageReaderCtx*>(ctx);
    if (img == nullptr || img->base == 0 || !InBounds(rva, size, img->size)) {
        return false;
    }
    if (rva > std::numeric_limits<u64>::max() - img->base) {
        return false;
    }
    const u64 addr = img->base + rva;
    if (!IsCommittedReadable(addr, size)) {
        return false;
    }
    if (size != 0) {
        std::memcpy(out, reinterpret_cast<const void*>(addr), size);
    }
    return true;
}

// Makes [addr, addr+size) writable, copies `bytes` in, and puts the page protection back. `old_protect_out`
// receives the protection that was in force before the write even when the restore itself fails, so a caller
// rolling back can return the page to its real original state instead of the PAGE_EXECUTE_READWRITE left behind.
// `memory_written` is true once the memcpy has landed (the bytes changed even if the restore/flush then failed).
bool WriteProtected(u64 addr, const u8* bytes, size_t size, DWORD& old_protect_out, DWORD& win_error,
                    bool& memory_written) {
    memory_written = false;
    old_protect_out = 0;
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(addr), size, PAGE_EXECUTE_READWRITE, &old)) {
        win_error = GetLastError();
        return false;
    }
    old_protect_out = old;
    std::memcpy(reinterpret_cast<void*>(addr), bytes, size);
    memory_written = true;
    DWORD unused = 0;
    const bool restored = VirtualProtect(reinterpret_cast<void*>(addr), size, old, &unused) != 0;
    const bool flushed = FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(addr), size) != 0;
    if (!restored || !flushed) {
        win_error = GetLastError();
        return false;
    }
    win_error = 0;
    return true;
}
#endif

} // namespace

bool ParseBoolEnvValue(std::string_view value) {
    return value == "1";
}

std::span<const ByteSite> LateReadOriginalSites() {
    return kLateReadOriginalSites;
}

std::span<const PatchWrite> LateReadPatchWrites() {
    return kLateReadPatchWrites;
}

ByteSite LightOneSubmitOriginalSite() {
    return kLightOneSubmitOriginalSite;
}

PatchWrite LightOneSubmitPatchWrite() {
    return kLightOneSubmitPatchWrite;
}

PlanResult PlanPatches(const Options& options, u64 image_size, ByteReader read_bytes, void* read_ctx) {
    PlanResult result;
    if (!options.late_read && !options.light_one_submit) {
        result.status = PlanStatus::Disabled;
        return result;
    }
    if (!options.late_read && options.light_one_submit) {
        result.status = PlanStatus::RefusedRequiresLateRead;
        result.detail = "SSPC_PARTICLE_LIGHT_ONE_SUBMIT=1 requires SSPC_PARTICLE_LATE_READ=1; refused";
        return result;
    }
    if (read_bytes == nullptr) {
        result.status = PlanStatus::RefusedUnmapped;
        result.detail = "no guest byte reader available";
        return result;
    }

    std::array<ByteSite, 5> required_sites{};
    size_t required_count = 0;
    for (const ByteSite& s : kLateReadOriginalSites) {
        required_sites[required_count++] = s;
    }
    if (options.light_one_submit) {
        required_sites[required_count++] = kLightOneSubmitOriginalSite;
    }

    std::array<u8, kMaxSiteBytes> live{};
    for (size_t i = 0; i < required_count; ++i) {
        const ByteSite& site = required_sites[i];
        if (!InBounds(site.rva, site.bytes.size(), image_size)) {
            result.status = PlanStatus::RefusedOutOfBounds;
            result.failed_rva = site.rva;
            result.failed_site = site.name;
            result.detail = "eboot+" + FormatHexAddress(site.rva) + " (" + site.name +
                            ") exceeds mapped image size " + FormatHexAddress(image_size);
            return result;
        }
        if (!read_bytes(read_ctx, site.rva, live.data(), site.bytes.size())) {
            result.status = PlanStatus::RefusedUnmapped;
            result.failed_rva = site.rva;
            result.failed_site = site.name;
            result.detail = "eboot+" + FormatHexAddress(site.rva) + " (" + site.name + ") is not mapped/readable";
            return result;
        }
        if (std::memcmp(live.data(), site.bytes.data(), site.bytes.size()) != 0) {
            result.status = PlanStatus::RefusedByteMismatch;
            result.failed_rva = site.rva;
            result.failed_site = site.name;
            result.detail = "eboot+" + FormatHexAddress(site.rva) + " (" + site.name + ") holds " +
                            FormatHexBytes(std::span<const u8>(live.data(), site.bytes.size())) +
                            " (CUSA00004 01.07 original bytes required; image left untouched)";
            return result;
        }
    }

    result.writes.reserve(kLateReadPatchWrites.size() + (options.light_one_submit ? 1u : 0u));
    for (const PatchWrite& w : kLateReadPatchWrites) {
        result.writes.push_back(w);
    }
    if (options.light_one_submit) {
        result.writes.push_back(kLightOneSubmitPatchWrite);
    }
    result.status = PlanStatus::Ready;
    result.late_read = true;
    result.light_one_submit = options.light_one_submit;
    return result;
}

PlanResult PlanPatchesInBuffer(const Options& options, std::span<const u8> image) {
    return PlanPatches(options, image.size(), &ReadFromBuffer, const_cast<std::span<const u8>*>(&image));
}

bool ApplyPlannedWritesToBuffer(const PlanResult& plan, std::span<u8> image, std::string& error) {
    if (plan.status != PlanStatus::Ready || plan.writes.empty()) {
        error = "patch plan is not ready";
        return false;
    }
    for (const PatchWrite& w : plan.writes) {
        if (!InBounds(w.rva, w.bytes.size(), image.size())) {
            error = "planned write at eboot+" + FormatHexAddress(w.rva) + " exceeds target buffer size";
            return false;
        }
    }
    for (const PatchWrite& w : plan.writes) {
        std::memcpy(image.data() + w.rva, w.bytes.data(), w.bytes.size());
    }
    return true;
}

bool ApplyToBuffer(const Options& options, std::span<u8> image, PlanResult& out_plan, std::string& error) {
    out_plan = PlanPatchesInBuffer(options, std::span<const u8>(image.data(), image.size()));
    if (out_plan.status != PlanStatus::Ready) {
        error = out_plan.detail;
        return false;
    }
    return ApplyPlannedWritesToBuffer(out_plan, image, error);
}

bool LateReadInstalled() {
    return g_late_read_installed.load(std::memory_order_acquire);
}

bool LightOneSubmitInstalled() {
    return g_light_one_submit_installed.load(std::memory_order_acquire);
}

bool InstallFromEnvironment(u64 eboot_base, u64 eboot_size) {
#ifdef _WIN32
    const Options options{
        .late_read = ParseBoolEnvValue(ReadEnv("SSPC_PARTICLE_LATE_READ")),
        .light_one_submit = ParseBoolEnvValue(ReadEnv("SSPC_PARTICLE_LIGHT_ONE_SUBMIT")),
    };
    if (!options.late_read && !options.light_one_submit) {
        return true;
    }
    // The relocated wait relies on REA-3 clearing deferred state at safe frame boundaries.
    // Refuse the explicitly unsafe diagnostic override before touching guest code.
    if (ReadEnv("SSPC_R9_REA3_SAFE_RESET") == "0") {
        SSPC_LOG(Engine, Error, "particle late read refused: SSPC_R9_REA3_SAFE_RESET=0 is incompatible");
        return false;
    }
    if (eboot_base == 0 || eboot_size == 0) {
        SSPC_LOG(Engine, Error, "particle late read not installed: invalid guest image ({:#x}, {:#x})",
                 eboot_base, eboot_size);
        return false;
    }

    LiveImageReaderCtx reader_ctx{eboot_base, eboot_size};
    const PlanResult plan = PlanPatches(options, eboot_size, &ReadFromLiveImage, &reader_ctx);
    if (plan.status != PlanStatus::Ready) {
        SSPC_LOG(Engine, Warning, "particle late read refused (image left untouched): {}", plan.detail);
        return false;
    }

    // Save exact pre-write bytes and the page's original protection so a partial VirtualProtect failure can be
    // rolled back all-or-nothing, including the site whose own restore/flush failed (which leaves the page RWX).
    struct Backup {
        u64 addr = 0;
        std::array<u8, kMaxSiteBytes> original{};
        size_t size = 0;
        DWORD original_protect = 0;
    };
    std::vector<Backup> applied;
    applied.reserve(plan.writes.size());

    const auto rollback = [&]() {
        for (auto it = applied.rbegin(); it != applied.rend(); ++it) {
            DWORD rollback_err = 0;
            DWORD rollback_protect = 0;
            bool rollback_written = false;
            if (!WriteProtected(it->addr, it->original.data(), it->size, rollback_protect, rollback_err,
                                rollback_written)) {
                SSPC_LOG(Engine, Critical,
                         "particle late read rollback failed at {:#x} (Win32 error {})", it->addr, rollback_err);
            }
            // WriteProtected restored whatever protection it saw (RWX if a prior restore failed): put the page
            // back to its real original protection explicitly.
            if (rollback_protect != it->original_protect && it->original_protect != 0) {
                DWORD unused = 0;
                if (!VirtualProtect(reinterpret_cast<void*>(it->addr), it->size, it->original_protect, &unused)) {
                    SSPC_LOG(Engine, Critical, "particle late read protection restore failed at {:#x} (Win32 error {})",
                             it->addr, GetLastError());
                }
            }
        }
    };

    for (const PatchWrite& w : plan.writes) {
        if (w.rva > std::numeric_limits<u64>::max() - eboot_base ||
            w.bytes.size() > std::numeric_limits<u64>::max() - (eboot_base + w.rva)) {
            SSPC_LOG(Engine, Error, "particle late read failed: address overflow at eboot+{:#x}", w.rva);
            return false;
        }
    }

    for (const PatchWrite& w : plan.writes) {
        const u64 addr = eboot_base + w.rva;
        Backup saved{};
        saved.addr = addr;
        saved.size = w.bytes.size();
        std::memcpy(saved.original.data(), reinterpret_cast<const void*>(addr), w.bytes.size());

        DWORD win_error = 0;
        DWORD original_protect = 0;
        bool memory_written = false;
        if (!WriteProtected(addr, w.bytes.data(), w.bytes.size(), original_protect, win_error, memory_written)) {
            if (memory_written) {
                saved.original_protect = original_protect;
                applied.push_back(saved);
            }
            SSPC_LOG(Engine, Error,
                     "particle late read write failed at eboot+{:#x} ({}, Win32 error {}); rolling back {} site(s)",
                     w.rva, w.name, win_error, applied.size());
            rollback();
            return false;
        }
        saved.original_protect = original_protect;
        applied.push_back(saved);
    }

    g_late_read_installed.store(plan.late_read, std::memory_order_release);
    g_light_one_submit_installed.store(plan.light_one_submit, std::memory_order_release);
    SSPC_LOG(Engine, Warning,
             "EXPERIMENT: SSPC_PARTICLE_LATE_READ=1 - particle control blocks read at next frame start "
             "(cave {:#x}, jump {:#x}, nop {:#x}; 0x29cd56 join kept)",
             eboot_base + kCaveRva, eboot_base + kLoopJumpRva, eboot_base + kReadNopRva);
    if (plan.light_one_submit) {
        SSPC_LOG(Engine, Warning,
                 "EXPERIMENT: SSPC_PARTICLE_LIGHT_ONE_SUBMIT=1 - per-light compute ring submit at {:#x} "
                 "replaced with 5-byte NOP (rides 0x3ee7d0 submit)",
                 eboot_base + kLightSubmitRva);
    }
    return true;
#else
    (void)eboot_base;
    (void)eboot_size;
    return false;
#endif
}

} // namespace SecondSon::Engine::Particles::LateRead
