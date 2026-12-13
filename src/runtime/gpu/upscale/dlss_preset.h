// SecondSonPC — SSPC_DLSS_PRESET: the DLSS model picked for an A/B (README, Upscaling). Header-only (tests).
#pragma once

#include <cstdint>
#include <string_view>

namespace SecondSon::Gpu::Upscale {

inline constexpr std::uint32_t kNoDlssPreset = ~0u;

/// The NGX render preset of SSPC_DLSS_PRESET: "default"/"0" (the driver's choice: M at Performance with 310.9),
/// J, K, L, M (transformer) or E, F (the older, cheaper CNN models). Anything else: kNoDlssPreset (unset, or a preset
/// NGX reverts to its default anyway).
constexpr std::uint32_t ParseDlssPreset(std::string_view v) {
    if (v == "default") {
        return 0;
    }
    if (v.size() != 1) {
        return kNoDlssPreset;
    }
    char c = v[0];
    if (c >= 'a' && c <= 'z') {
        c = static_cast<char>(c - 'a' + 'A');
    }
    switch (c) {
    case '0': return 0;
    case 'E': return 5;
    case 'F': return 6;
    case 'J': return 10;
    case 'K': return 11;
    case 'L': return 12;
    case 'M': return 13;
    default: return kNoDlssPreset;
    }
}

} // namespace SecondSon::Gpu::Upscale
