// SecondSonPC — static draw-distance scaling (see draw_distance.h).
#include "engine/render/draw_distance.h"

#include <cstdint>
#include <cstring>
#include <limits>

#include <fmt/format.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include "base/log.h"

namespace SecondSon::Engine::Render::DrawDistance {

namespace {

bool VerifyTableValues(std::span<const u8> table, std::string* error) {
    if (table.size() < kLodTableBytes) {
        if (error != nullptr) {
            *error = fmt::format("LOD table slice is {} bytes, need {}", table.size(), kLodTableBytes);
        }
        return false;
    }
    for (size_t row = 0; row < kLodRowCount; ++row) {
        float actual = 0.0f;
        std::memcpy(&actual, table.data() + row * kLodRowStride, sizeof(float));
        const float expected = kOriginalLodFactors[row];
        if (std::memcmp(&actual, &expected, sizeof(float)) != 0) {
            if (error != nullptr) {
                *error = fmt::format("LOD table row {} is {}, expected {}", row, actual, expected);
            }
            return false;
        }
    }
    return true;
}

#ifdef _WIN32
struct TableAccess {
    bool readable = false;
    bool writable = false;
    bool executable = false;
};

TableAccess CheckTableAccess(u64 address, size_t size) {
    constexpr DWORD kReadableMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                                    PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    constexpr DWORD kWritableMask =
        PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    constexpr DWORD kExecutableMask =
        PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

    TableAccess out{.readable = true, .writable = true, .executable = false};
    u64 cur = address;
    const u64 end = address + size;
    while (cur < end) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(cur), &mbi, sizeof(mbi)) == 0 || mbi.State != MEM_COMMIT ||
            mbi.RegionSize == 0) {
            return {};
        }
        const DWORD protect = mbi.Protect;
        if ((protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0 || (protect & kReadableMask) == 0) {
            return {};
        }
        out.writable = out.writable && ((protect & kWritableMask) != 0);
        out.executable = out.executable || ((protect & kExecutableMask) != 0);
        const u64 base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        if (base > (std::numeric_limits<u64>::max)() - mbi.RegionSize) {
            break;
        }
        const u64 region_end = base + mbi.RegionSize;
        if (region_end <= cur) {
            return {};
        }
        cur = region_end;
    }
    return out;
}
#endif

} // namespace

std::optional<float> ScaleForLevel(std::string_view level) {
    if (level == "original") {
        return 1.0f;
    }
    if (level == "short") {
        return 0.6f;
    }
    if (level == "long") {
        return 1.5f;
    }
    return std::nullopt;
}

bool ApplyToTable(std::span<u8> table, std::string_view level, std::string* error) {
    if (level == "original") {
        return true;
    }
    const auto scale = ScaleForLevel(level);
    if (!scale.has_value()) {
        if (error != nullptr) {
            *error = fmt::format("unknown draw distance level '{}'", level);
        }
        return false;
    }
    if (!VerifyTableValues(table, error)) {
        return false;
    }
    for (size_t row = 0; row < kLodRowCount; ++row) {
        const float scaled = kOriginalLodFactors[row] * *scale;
        std::memcpy(table.data() + row * kLodRowStride, &scaled, sizeof(float));
    }
    return true;
}

bool Install(u64 eboot_base, std::string_view level) {
    if (level == "original") {
        return true; // nothing written, the game's own LOD table
    }
    const auto scale = ScaleForLevel(level);
    if (!scale.has_value()) {
        SSPC_LOG(Engine, Error, "Draw distance '{}' not applied (the game's own): unknown level", level);
        return false;
    }
    if (eboot_base == 0 || eboot_base > (std::numeric_limits<u64>::max)() - (kLodTableRva + kLodTableBytes)) {
        SSPC_LOG(Engine, Error, "Draw distance {} not applied (the game's own): invalid eboot base {:#x}", level,
                 eboot_base);
        return false;
    }
    const u64 table_addr = eboot_base + kLodTableRva;
#ifdef _WIN32
    const TableAccess access = CheckTableAccess(table_addr, kLodTableBytes);
    if (!access.readable) {
        SSPC_LOG(Engine, Error, "Draw distance {} not applied (the game's own): eboot+{:#x} is not accessible", level,
                 kLodTableRva);
        return false;
    }
#endif
    auto* table_ptr = reinterpret_cast<u8*>(table_addr);
    std::span<u8> table(table_ptr, kLodTableBytes);
    std::string error;
    if (!VerifyTableValues(table, &error)) {
        SSPC_LOG(Engine, Error, "Draw distance {} not applied (the game's own): {}", level, error);
        return false;
    }
#ifdef _WIN32
    DWORD old_protect = 0;
    const bool changed_protect = !access.writable;
    if (changed_protect) {
        const DWORD desired = access.executable ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE;
        if (!VirtualProtect(table_ptr, kLodTableBytes, desired, &old_protect)) {
            SSPC_LOG(Engine, Error, "Draw distance {} not applied (the game's own): VirtualProtect failed ({})", level,
                     GetLastError());
            return false;
        }
    }
#endif
    const bool applied = ApplyToTable(table, level, &error);
#ifdef _WIN32
    if (changed_protect) {
        DWORD unused = 0;
        VirtualProtect(table_ptr, kLodTableBytes, old_protect, &unused);
    }
#endif
    if (!applied) {
        SSPC_LOG(Engine, Error, "Draw distance {} not applied (the game's own): {}", level, error);
        return false;
    }
    SSPC_LOG(Engine, Warning, "Draw distance {}: scaled {} LOD rows by {:.1f}x (eboot+{:#x})", level, kLodRowCount,
             *scale, kLodTableRva);
    return true;
}

} // namespace SecondSon::Engine::Render::DrawDistance
