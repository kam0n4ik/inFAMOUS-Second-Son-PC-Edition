// SPDX-License-Identifier: GPL-2.0-or-later
// Isolated unit tests for SecondSon::Engine::Particles::LateRead.
//
// IMPORTANT: These tests use synthetic in-memory buffers populated only with the
// expected byte sequences to verify the patch planning, bounds checking, all-or-nothing
// verification, refusal, and buffer-application algorithms. They do NOT embed any
// proprietary game fixture and do NOT prove live gameplay compatibility.
#include "engine/particles/particle_late_read.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace SecondSon;
using namespace SecondSon::Engine::Particles::LateRead;

constexpr u8 kSentinel = 0xCC;
constexpr u64 kSyntheticSize = 0x400000; // Covers up to 0x3f4036 + 5 with margin

int g_failures = 0;

#define EXPECT(cond, msg)                                                                   \
    do {                                                                                    \
        if (!(cond)) {                                                                      \
            std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg));        \
            ++g_failures;                                                                   \
        }                                                                                   \
    } while (0)

std::vector<u8> MakeSyntheticImage(bool include_light_site = true) {
    std::vector<u8> img(kSyntheticSize, kSentinel);
    for (const ByteSite& s : LateReadOriginalSites()) {
        std::memcpy(img.data() + s.rva, s.bytes.data(), s.bytes.size());
    }
    if (include_light_site) {
        const ByteSite light = LightOneSubmitOriginalSite();
        std::memcpy(img.data() + light.rva, light.bytes.data(), light.bytes.size());
    }
    return img;
}

s32 ReadLe32(std::span<const u8> bytes, size_t offset) {
    u32 raw = 0;
    std::memcpy(&raw, bytes.data() + offset, sizeof(raw));
    return static_cast<s32>(raw);
}

void TestEnvParser() {
    EXPECT(!ParseBoolEnvValue(""), "empty string must be off");
    EXPECT(!ParseBoolEnvValue("0"), "0 must be off");
    EXPECT(!ParseBoolEnvValue("2"), "2 must be off");
    EXPECT(!ParseBoolEnvValue("10"), "10 must be off (strict exact match)");
    EXPECT(!ParseBoolEnvValue("true"), "true must be off");
    EXPECT(!ParseBoolEnvValue(" 1"), "leading space must be off");
    EXPECT(!ParseBoolEnvValue("1 "), "trailing space must be off");
    EXPECT(ParseBoolEnvValue("1"), "exact 1 must be on");
}

void TestDefaultsAndDisabled() {
    const Options defaults{};
    EXPECT(!defaults.late_read, "late_read must default to false");
    EXPECT(!defaults.light_one_submit, "light_one_submit must default to false");

    std::vector<u8> img = MakeSyntheticImage();
    const std::vector<u8> snapshot = img;
    PlanResult plan;
    std::string err;
    EXPECT(!ApplyToBuffer(defaults, img, plan, err), "disabled ApplyToBuffer returns false");
    EXPECT(plan.status == PlanStatus::Disabled, "status must be Disabled");
    EXPECT(plan.writes.empty(), "disabled plan must have zero writes");
    EXPECT(img == snapshot, "disabled plan must leave image untouched");
}

void TestLightOneSubmitRequiresLateRead() {
    std::vector<u8> img = MakeSyntheticImage();
    const std::vector<u8> snapshot = img;
    PlanResult plan;
    std::string err;
    const Options opts{.late_read = false, .light_one_submit = true};
    EXPECT(!ApplyToBuffer(opts, img, plan, err), "light_one_submit without late_read must be refused");
    EXPECT(plan.status == PlanStatus::RefusedRequiresLateRead, "status must be RefusedRequiresLateRead");
    EXPECT(plan.writes.empty(), "refused plan must have zero writes");
    EXPECT(!plan.detail.empty(), "refusal must explain reason");
    EXPECT(img == snapshot, "refused plan must leave image untouched");
}

void TestApplyLateReadOnly() {
    std::vector<u8> img = MakeSyntheticImage();
    const std::vector<u8> original = img;
    PlanResult plan;
    std::string err;
    const Options opts{.late_read = true, .light_one_submit = false};
    EXPECT(ApplyToBuffer(opts, img, plan, err), "late_read on matching synthetic image must succeed");
    EXPECT(plan.status == PlanStatus::Ready, "status must be Ready");
    EXPECT(plan.late_read && !plan.light_one_submit, "flags must reflect late_read only");
    EXPECT(plan.writes.size() == 3, "late_read only must produce exactly 3 writes");

    // Build expected buffer by applying only the 3 expected ranges.
    std::vector<u8> expected = original;
    for (const PatchWrite& w : LateReadPatchWrites()) {
        std::memcpy(expected.data() + w.rva, w.bytes.data(), w.bytes.size());
    }
    EXPECT(img == expected, "only the 3 late-read ranges may change (including 3 trailing cave NOPs preserved)");

    // Verify kept join call (0x29cd53) and per-light submit (0x3f4036) are completely untouched.
    const ByteSite light = LightOneSubmitOriginalSite();
    EXPECT(std::memcmp(img.data() + light.rva, light.bytes.data(), light.bytes.size()) == 0,
           "0x3f4036 must remain untouched when light_one_submit is off");
    const ByteSite join = LateReadOriginalSites()[3];
    EXPECT(std::memcmp(img.data() + join.rva, join.bytes.data(), join.bytes.size()) == 0,
           "0x29cd53 (REA-3 join site) must remain untouched");

    // Re-applying to an already patched buffer must be refused cleanly.
    const std::vector<u8> patched_snapshot = img;
    PlanResult second_plan;
    EXPECT(!ApplyToBuffer(opts, img, second_plan, err), "double-apply must be refused");
    EXPECT(second_plan.status == PlanStatus::RefusedByteMismatch, "double-apply must report mismatch");
    EXPECT(img == patched_snapshot, "double-apply refusal must leave buffer unchanged");
}

void TestApplyLateReadAndLightOneSubmit() {
    std::vector<u8> img = MakeSyntheticImage();
    const std::vector<u8> original = img;
    PlanResult plan;
    std::string err;
    const Options opts{.late_read = true, .light_one_submit = true};
    EXPECT(ApplyToBuffer(opts, img, plan, err), "both switches on matching synthetic image must succeed");
    EXPECT(plan.status == PlanStatus::Ready, "status must be Ready");
    EXPECT(plan.late_read && plan.light_one_submit, "both flags must be true");
    EXPECT(plan.writes.size() == 4, "both switches must produce exactly 4 writes");

    std::vector<u8> expected = original;
    for (const PatchWrite& w : LateReadPatchWrites()) {
        std::memcpy(expected.data() + w.rva, w.bytes.data(), w.bytes.size());
    }
    const PatchWrite light_w = LightOneSubmitPatchWrite();
    std::memcpy(expected.data() + light_w.rva, light_w.bytes.data(), light_w.bytes.size());
    EXPECT(img == expected, "only the 4 expected ranges may change");
}

void TestSingleByteMismatchAllOrNothing() {
    const auto sites = LateReadOriginalSites();
    const ByteSite light = LightOneSubmitOriginalSite();

    // Corrupt first, middle, and last byte of each late-read site.
    for (const ByteSite& s : sites) {
        const size_t offsets[3] = {0, s.bytes.size() / 2, s.bytes.size() - 1};
        for (const size_t off : offsets) {
            std::vector<u8> img = MakeSyntheticImage();
            img[s.rva + off] ^= 0x01;
            const std::vector<u8> snapshot = img;

            for (const bool with_light : {false, true}) {
                PlanResult plan;
                std::string err;
                const Options opts{.late_read = true, .light_one_submit = with_light};
                EXPECT(!ApplyToBuffer(opts, img, plan, err), "corrupted byte must refuse patch");
                EXPECT(plan.status == PlanStatus::RefusedByteMismatch, "status must be RefusedByteMismatch");
                EXPECT(plan.failed_rva == s.rva, "failed_rva must pinpoint corrupted site");
                EXPECT(plan.writes.empty(), "refused plan must have zero writes");
                EXPECT(img == snapshot, "all-or-nothing: entire buffer must remain untouched");
            }
        }
    }

    // Corrupt only 0x3f4036 while all 4 late-read sites match: requesting both must refuse ALL writes.
    for (const size_t off : {size_t{0}, size_t{2}, light.bytes.size() - 1}) {
        std::vector<u8> img = MakeSyntheticImage();
        img[light.rva + off] ^= 0xFF;
        const std::vector<u8> snapshot = img;

        PlanResult plan;
        std::string err;
        const Options both{.late_read = true, .light_one_submit = true};
        EXPECT(!ApplyToBuffer(both, img, plan, err), "corrupted 0x3f4036 must refuse combined plan");
        EXPECT(plan.status == PlanStatus::RefusedByteMismatch, "status must be RefusedByteMismatch");
        EXPECT(plan.failed_rva == light.rva, "failed_rva must be 0x3f4036");
        EXPECT(plan.writes.empty(), "combined refusal must produce zero writes");
        EXPECT(img == snapshot, "all-or-nothing: late-read sites must stay untouched when 0x3f4036 differs");

        // Meanwhile late_read alone must still succeed on the same buffer.
        PlanResult late_only_plan;
        const Options late_only{.late_read = true, .light_one_submit = false};
        EXPECT(ApplyToBuffer(late_only, img, late_only_plan, err),
               "late_read alone should ignore unrelated 0x3f4036 mismatch");
        EXPECT(late_only_plan.status == PlanStatus::Ready && late_only_plan.writes.size() == 3,
               "late_read alone should plan 3 writes");
    }
}

void TestBoundsAndTruncatedImages() {
    // Empty image
    {
        std::vector<u8> empty;
        const PlanResult p = PlanPatchesInBuffer({.late_read = true, .light_one_submit = false}, empty);
        EXPECT(p.status == PlanStatus::RefusedOutOfBounds, "empty image must be RefusedOutOfBounds");
        EXPECT(p.writes.empty(), "empty image must produce zero writes");
    }

    // Truncated 1 byte before end of kCaveOriginal (0x3ee160 + 47)
    {
        std::vector<u8> img = MakeSyntheticImage(false);
        img.resize(0x3ee160 + 47);
        const PlanResult p = PlanPatchesInBuffer({.late_read = true, .light_one_submit = false}, img);
        EXPECT(p.status == PlanStatus::RefusedOutOfBounds, "short cave must be RefusedOutOfBounds");
        EXPECT(p.failed_rva == 0x3ee160, "failed_rva must be 0x3ee160");
    }

    // Exact fit for late-read (0x3ee160 + 48): passes late_read alone, refuses light_one_submit.
    {
        std::vector<u8> img = MakeSyntheticImage(false);
        img.resize(0x3ee160 + 48);
        const PlanResult p_late = PlanPatchesInBuffer({.late_read = true, .light_one_submit = false}, img);
        EXPECT(p_late.status == PlanStatus::Ready, "exact-fit cave image must pass late_read");
        const PlanResult p_both = PlanPatchesInBuffer({.late_read = true, .light_one_submit = true}, img);
        EXPECT(p_both.status == PlanStatus::RefusedOutOfBounds && p_both.failed_rva == 0x3f4036,
               "exact-fit cave image must refuse light_one_submit out of bounds");
    }

    // Truncated 1 byte before end of 0x3f4036 + 5
    {
        std::vector<u8> img = MakeSyntheticImage(true);
        img.resize(0x3f4036 + 4);
        const PlanResult p = PlanPatchesInBuffer({.late_read = true, .light_one_submit = true}, img);
        EXPECT(p.status == PlanStatus::RefusedOutOfBounds && p.failed_rva == 0x3f4036,
               "1-byte-short light site must be RefusedOutOfBounds");
    }

    // Exact fit for both (0x3f4036 + 5)
    {
        std::vector<u8> img = MakeSyntheticImage(true);
        img.resize(0x3f4036 + 5);
        const PlanResult p = PlanPatchesInBuffer({.late_read = true, .light_one_submit = true}, img);
        EXPECT(p.status == PlanStatus::Ready && p.writes.size() == 4,
               "exact-fit full image must pass both");
    }

    // ApplyPlannedWritesToBuffer must reject a valid plan against a smaller destination buffer without mutating it.
    {
        std::vector<u8> full = MakeSyntheticImage(true);
        const PlanResult p = PlanPatchesInBuffer({.late_read = true, .light_one_submit = true}, full);
        EXPECT(p.status == PlanStatus::Ready, "plan should be ready");
        std::vector<u8> small(0x300000, kSentinel);
        const std::vector<u8> snapshot = small;
        std::string err;
        EXPECT(!ApplyPlannedWritesToBuffer(p, small, err), "undersized destination must be refused");
        EXPECT(small == snapshot, "undersized destination must remain completely untouched");
    }
}

struct FaultingReaderCtx {
    std::span<const u8> image;
    u64 fail_rva;
};

bool FaultingReader(void* ctx, u64 rva, u8* out, size_t size) {
    const auto* f = static_cast<const FaultingReaderCtx*>(ctx);
    if (rva == f->fail_rva) {
        return false;
    }
    std::memcpy(out, f->image.data() + rva, size);
    return true;
}

void TestUnmappedReaderRefusal() {
    const std::vector<u8> img = MakeSyntheticImage(true);
    // Null reader
    {
        const PlanResult p = PlanPatches({.late_read = true, .light_one_submit = false}, img.size(), nullptr, nullptr);
        EXPECT(p.status == PlanStatus::RefusedUnmapped && p.writes.empty(), "null reader must be RefusedUnmapped");
    }
    // Simulate unmapped page at each required site
    for (const u64 rva : {u64{0x3ee160}, u64{0x29cc84}, u64{0x29cd14}, u64{0x29cd53}, u64{0x3f4036}}) {
        FaultingReaderCtx ctx{img, rva};
        const PlanResult p =
            PlanPatches({.late_read = true, .light_one_submit = true}, img.size(), &FaultingReader, &ctx);
        EXPECT(p.status == PlanStatus::RefusedUnmapped, "unmapped site must be RefusedUnmapped");
        EXPECT(p.failed_rva == rva, "failed_rva must identify unmapped site");
        EXPECT(p.writes.empty(), "unmapped refusal must emit zero writes");
    }
}

void TestPatchDisplacementMath() {
    const auto writes = LateReadPatchWrites();
    const PatchWrite& cave = writes[0];
    const PatchWrite& jump = writes[1];

    // Verify cave RIP-relative targets from base RVA 0x3ee160:
    //   +0x00 (7B): lea rbx, [rip + disp32] -> 0x7d3eb10
    EXPECT(static_cast<s64>(cave.rva + 7) + ReadLe32(cave.bytes, 3) == 0x7d3eb10,
           "cave lea rbx must resolve to 0x7d3eb10");
    //   +0x0a (5B): call 0x3edef0
    EXPECT(static_cast<s64>(cave.rva + 0x0f) + ReadLe32(cave.bytes, 0x0b) == 0x3edef0,
           "cave call 1 must resolve to 0x3edef0");
    //   +0x12 (5B): call 0x3ee470 (return address 0x3ee177 != REA-3 kWaitBReturn 0x29cd5b)
    EXPECT(static_cast<s64>(cave.rva + 0x17) + ReadLe32(cave.bytes, 0x13) == 0x3ee470,
           "cave call 2 must resolve to 0x3ee470");
    EXPECT(cave.rva + 0x17 == 0x3ee177 && cave.rva + 0x17 != 0x29cd5b,
           "cave call 0x3ee470 return address must not collide with REA-3 kWaitBReturn");
    //   +0x17 (7B): lea rax, [rip + disp32] -> 0xf1bcd0
    EXPECT(static_cast<s64>(cave.rva + 0x1e) + ReadLe32(cave.bytes, 0x1a) == 0xf1bcd0,
           "cave lea rax must resolve to 0xf1bcd0");
    //   +0x28 (5B): jmp 0x29cc9e (call 0x3ee7d0)
    EXPECT(static_cast<s64>(cave.rva + 0x2d) + ReadLe32(cave.bytes, 0x29) == 0x29cc9e,
           "cave tail jmp must resolve to 0x29cc9e");

    // Verify main loop jump at 0x29cc89 -> 0x3ee160
    EXPECT(static_cast<s64>(jump.rva + 5) + ReadLe32(jump.bytes, 1) == 0x3ee160,
           "main loop jmp must resolve to 0x3ee160");

    // Verify original per-light call at 0x3f4036 -> 0x1691e0
    const ByteSite light = LightOneSubmitOriginalSite();
    EXPECT(static_cast<s64>(light.rva + 5) + ReadLe32(light.bytes, 1) == 0x1691e0,
           "0x3f4036 original call must resolve to 0x1691e0");
}

} // namespace

int main() {
    TestEnvParser();
    TestDefaultsAndDisabled();
    TestLightOneSubmitRequiresLateRead();
    TestApplyLateReadOnly();
    TestApplyLateReadAndLightOneSubmit();
    TestSingleByteMismatchAllOrNothing();
    TestBoundsAndTruncatedImages();
    TestUnmappedReaderRefusal();
    TestPatchDisplacementMath();

    if (g_failures != 0) {
        std::fprintf(stderr, "particle_late_read_test: %d failure(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("particle_late_read_test: all checks passed");
    return EXIT_SUCCESS;
}
