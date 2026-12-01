// SecondSonPC — the game's LOD distances ([Graphics] drawDistance; docs\DRAW_DISTANCE.md).
//
// Data facts verified against inFAMOUS Second Son eboot.bin (attributed to Liondarkz, liondarkz-issn_pc
// src/view_hook.h, and HayatoG, port/src/view_hook.h; own implementation from those facts, no code copied):
//   eboot+0xda08c0 holds a 21-row quality-level table (stride 0x14 / 20 bytes per row). The first float of each
//   row is the LOD distance factor applied to the camera's LOD scale across the game's 21 dynamic quality steps:
//     1.0, 0.9, 0.8, 0.7, 0.6, 0.5, 0.5, 0.4, 0.4, 0.3, 0.2, 0.2, 0.2, 0.1, 0.1, 0.1, 0.1, 0.1, 0.1, 0.1, 0.1
//   The remaining 16 bytes of each row are unrelated fields and are never modified.
//
// Levels: "original" (1.0x, no writes) | "short" (0.6x) | "long" (1.5x).
// Startup-only data write before the guest runs; no mid-function code hooks and no dynamic FPS mode.
#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "base/abi.h"

namespace SecondSon::Engine::Render::DrawDistance {

inline constexpr u64 kLodTableRva = 0xda08c0;
inline constexpr size_t kLodRowCount = 21;
inline constexpr size_t kLodRowStride = 0x14; // 20 bytes
inline constexpr size_t kLodTableBytes = kLodRowCount * kLodRowStride;

inline constexpr std::array<float, kLodRowCount> kOriginalLodFactors = {
    1.0f, 0.9f, 0.8f, 0.7f, 0.6f, 0.5f, 0.5f, 0.4f, 0.4f, 0.3f, 0.2f,
    0.2f, 0.2f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f,
};

/// Multiplier for a valid [Graphics] drawDistance value, or std::nullopt when unrecognized.
std::optional<float> ScaleForLevel(std::string_view level);

/// Scales only the first float of each of the 21 rows in `table` (size >= kLodTableBytes) after verifying every
/// expected original float. "original" returns true without writing; any mismatch or invalid level writes nothing
/// and returns false.
bool ApplyToTable(std::span<u8> table, std::string_view level, std::string* error = nullptr);

/// Loader window before the guest runs: verifies table accessibility and all 21 original floats at
/// eboot_base + kLodTableRva before scaling only the first float of each row. "original" performs no writes.
bool Install(u64 eboot_base, std::string_view level);

} // namespace SecondSon::Engine::Render::DrawDistance
