// SecondSonPC — standalone unit tests of the compute push-descriptor shadow helper (vk_push_shadow.h).
//
// HELPER UNIT TEST, NOT GPU ACCEPTANCE. These tests compile the real helper against the real Khronos
// <vulkan/vulkan_core.h> and exercise only its pure comparison/record logic: no Vulkan instance, device,
// command buffer, shader, dispatch or push call is made here. The Vulkan semantics the helper relies on
// (per-bind-point push banks, incremental updates, layout-change invalidation) are implemented in
// vk_executor.cpp; this file simulates their state transitions without executing them.
//
// See tests/run_push_descriptor_shadow_tests.py. Set VULKAN_HEADERS_INCLUDE to a directory containing
// vulkan/vulkan_core.h (the Windows build cache supplies this on Windows).
#include "runtime/gpu/vulkan/vk_push_shadow.h"

// Guard against a hand-written ABI mirror ever sneaking back in: the real header defines this macro.
#ifndef VULKAN_CORE_H_
#error "This test requires the real Khronos vulkan_core.h, not a stub/ABI mirror."
#endif

#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <type_traits>
#include <vector>

namespace S = SecondSon::Gpu::Vk;
using S::DescShadow;
using S::DescriptorShadowApply;
using S::DescriptorShadowMatches;

namespace {

int failures = 0;
#define CHECK(expr)                                                                                     \
    do {                                                                                                \
        if (!(expr)) {                                                                                  \
            std::fprintf(stderr, "line %d: CHECK failed: %s\n", __LINE__, #expr);                       \
            ++failures;                                                                                 \
        }                                                                                               \
    } while (0)

using u32 = std::uint32_t;

// Vulkan non-dispatchable handles are opaque pointers on LP64 and uint64_t otherwise. Build distinct,
// non-null values portably without assuming either representation.
template <class Handle>
Handle HandleOf(std::uintptr_t value) {
    if constexpr (std::is_pointer_v<Handle>) {
        return reinterpret_cast<Handle>(value);
    } else {
        return static_cast<Handle>(value);
    }
}

VkDescriptorBufferInfo Buf(std::uintptr_t handle, VkDeviceSize offset, VkDeviceSize range) {
    return {HandleOf<VkBuffer>(handle), offset, range};
}

// 0 is a portable null sentinel for Vulkan handles on both LP64 (pointer) and Win64 (uint64_t) builds.
VkDescriptorImageInfo Img(std::uintptr_t sampler, std::uintptr_t view, VkImageLayout layout) {
    return {HandleOf<VkSampler>(sampler), HandleOf<VkImageView>(view), layout};
}

VkWriteDescriptorSet Write(VkDescriptorType type, const VkDescriptorBufferInfo* buffer,
                           const VkDescriptorImageInfo* image, u32 count = 1) {
    VkWriteDescriptorSet w{};
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.descriptorType = type;
    w.descriptorCount = count;
    w.pBufferInfo = buffer;
    w.pImageInfo = image;
    return w;
}

// A record starts invalid and matches nothing, even a write whose data would otherwise be equal.
void InvalidInitial() {
    DescShadow d;
    CHECK(!d.valid);
    CHECK(d.type == VK_DESCRIPTOR_TYPE_MAX_ENUM);
    CHECK(d.buffer.buffer == VkBuffer{});
    CHECK(d.buffer.offset == 0);
    CHECK(d.buffer.range == 0);
    CHECK(d.image.sampler == VkSampler{});
    CHECK(d.image.imageView == VkImageView{});
    CHECK(d.image.imageLayout == VK_IMAGE_LAYOUT_UNDEFINED);

    auto b = Buf(0x100, 0, 64);
    auto i = Img(0x110, 0x120, VK_IMAGE_LAYOUT_GENERAL);
    CHECK(!DescriptorShadowMatches(d, Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &b, nullptr)));
    CHECK(!DescriptorShadowMatches(d, Write(VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, nullptr, &i)));

    // Applying the first write makes the record valid for that write.
    auto w = Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &b, nullptr);
    DescriptorShadowApply(d, w);
    CHECK(d.valid);
    CHECK(d.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
    CHECK(DescriptorShadowMatches(d, w));
}

// Identical writes compare by value, not by descriptor-info pointer address: the executor rebuilds its
// write array and infos every dispatch, so a repeat must still be recognised.
void RepeatedEqual() {
    auto b = Buf(0x200, 16, 256);
    auto w = Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &b, nullptr);
    DescShadow d;
    DescriptorShadowApply(d, w);
    CHECK(DescriptorShadowMatches(d, w));
    CHECK(DescriptorShadowMatches(d, w)); // repeated equal storage buffer

    auto b_copy = b; // equal contents at a different address
    auto w_copy = Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &b_copy, nullptr);
    CHECK(DescriptorShadowMatches(d, w_copy));

    // Every non-buffer descriptor type this executor produces goes through image info.
    auto i = Img(0x210, 0x220, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    for (VkDescriptorType type : {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                                  VK_DESCRIPTOR_TYPE_SAMPLER}) {
        auto wi = Write(type, nullptr, &i);
        DescShadow e;
        CHECK(!DescriptorShadowMatches(e, wi));
        DescriptorShadowApply(e, wi);
        CHECK(e.type == type);
        CHECK(DescriptorShadowMatches(e, wi));
        CHECK(DescriptorShadowMatches(e, wi)); // repeated equal image / sampler
        auto i_copy = i;
        CHECK(DescriptorShadowMatches(e, Write(type, nullptr, &i_copy)));
    }
}

// Any change to identity, type, layout, offset or range must force a re-push, and the new write becomes
// the record once applied.
void IdentityTypeLayoutOffsetRangeChanges() {
    auto b = Buf(0x300, 32, 128);
    auto w = Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &b, nullptr);
    DescShadow d;
    DescriptorShadowApply(d, w);
    CHECK(DescriptorShadowMatches(d, w));

    auto other_buffer = b;
    other_buffer.buffer = HandleOf<VkBuffer>(0x301);
    CHECK(!DescriptorShadowMatches(d, Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &other_buffer, nullptr)));

    auto other_offset = b;
    other_offset.offset = 33;
    CHECK(!DescriptorShadowMatches(d, Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &other_offset, nullptr)));

    auto other_range = b;
    other_range.range = 64;
    CHECK(!DescriptorShadowMatches(d, Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &other_range, nullptr)));

    // Type change: an image write must not match a buffer record (and must not read pBufferInfo).
    auto i = Img(0x310, 0x320, VK_IMAGE_LAYOUT_GENERAL);
    auto wi = Write(VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, nullptr, &i);
    CHECK(!DescriptorShadowMatches(d, wi));
    DescriptorShadowApply(d, wi);
    CHECK(d.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE);
    CHECK(DescriptorShadowMatches(d, wi));
    CHECK(!DescriptorShadowMatches(d, w)); // reverse type change

    auto other_sampler = i;
    other_sampler.sampler = HandleOf<VkSampler>(0x311);
    CHECK(!DescriptorShadowMatches(d, Write(VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, nullptr, &other_sampler)));

    auto other_view = i;
    other_view.imageView = HandleOf<VkImageView>(0x321);
    CHECK(!DescriptorShadowMatches(d, Write(VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, nullptr, &other_view)));

    auto other_layout = i;
    other_layout.imageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    CHECK(!DescriptorShadowMatches(d, Write(VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, nullptr, &other_layout)));

    // A pure sampler write still compares sampler identity and must re-push when it changes.
    auto si = Img(0x330, 0 /*unused*/, VK_IMAGE_LAYOUT_UNDEFINED /*unused*/);
    auto ws = Write(VK_DESCRIPTOR_TYPE_SAMPLER, nullptr, &si);
    DescShadow s;
    DescriptorShadowApply(s, ws);
    CHECK(DescriptorShadowMatches(s, ws));
    auto si2 = si;
    si2.sampler = HandleOf<VkSampler>(0x331);
    CHECK(!DescriptorShadowMatches(s, Write(VK_DESCRIPTOR_TYPE_SAMPLER, nullptr, &si2)));

    // After a mismatch, applying the new write re-arms the record.
    DescriptorShadowApply(s, Write(VK_DESCRIPTOR_TYPE_SAMPLER, nullptr, &si2));
    CHECK(DescriptorShadowMatches(s, Write(VK_DESCRIPTOR_TYPE_SAMPLER, nullptr, &si2)));
    CHECK(!DescriptorShadowMatches(s, ws));
}

// An array write (descriptorCount != 1) is never skipped and is recorded invalid, so the next array push
// happens in full. A later single write still gets a fresh record.
void ArraysAreAlwaysRepushed() {
    auto b = Buf(0x400, 0, 64);
    auto i = Img(0x410, 0x420, VK_IMAGE_LAYOUT_GENERAL);
    for (u32 count : {0u, 2u, 4u}) { // 0 is invalid Vulkan usage but the helper's contract is count != 1
        auto wb = Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &b, nullptr, count);
        DescShadow d;
        CHECK(!DescriptorShadowMatches(d, wb)); // invalid record
        DescriptorShadowApply(d, wb);
        CHECK(!d.valid);
        CHECK(d.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER); // type is recorded even for an array
        CHECK(!DescriptorShadowMatches(d, wb));             // array always re-pushed

        auto wi = Write(VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, nullptr, &i, count);
        DescShadow e;
        DescriptorShadowApply(e, wi);
        CHECK(!e.valid);
        CHECK(!DescriptorShadowMatches(e, wi));
    }

    auto single = Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &b, nullptr, 1);
    DescShadow d;
    DescriptorShadowApply(d, Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &b, nullptr, 3));
    CHECK(!DescriptorShadowMatches(d, single)); // an array cannot satisfy a single write
    DescriptorShadowApply(d, single);
    CHECK(DescriptorShadowMatches(d, single)); // a single write records a valid record again
}

// The executor keeps a separate record vector per pipeline bind point (desc_shadow_ vs desc_shadow_cs_).
// Same binding index in different banks must not alias.
void DistinctBanksAreIndependent() {
    std::vector<DescShadow> graphics(2), compute(2);
    auto gb = Buf(0x500, 0, 128);
    auto cb = Buf(0x600, 0, 256);
    auto gw = Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &gb, nullptr);
    auto cw = Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &cb, nullptr);

    CHECK(!graphics[1].valid && !compute[1].valid);
    DescriptorShadowApply(graphics[1], gw);
    DescriptorShadowApply(compute[1], cw);
    CHECK(DescriptorShadowMatches(graphics[1], gw));
    CHECK(DescriptorShadowMatches(compute[1], cw));
    CHECK(!DescriptorShadowMatches(graphics[1], cw));
    CHECK(!DescriptorShadowMatches(compute[1], gw));
    CHECK(!graphics[0].valid && !compute[0].valid); // other bindings untouched

    // Changing the compute record alone leaves graphics' record intact.
    auto cb2 = cb;
    cb2.offset = 8;
    auto cw2 = Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &cb2, nullptr);
    CHECK(!DescriptorShadowMatches(compute[1], cw2));
    DescriptorShadowApply(compute[1], cw2);
    CHECK(DescriptorShadowMatches(graphics[1], gw));
    CHECK(!DescriptorShadowMatches(compute[1], cw));
    CHECK(DescriptorShadowMatches(compute[1], cw2));
}

// Layout change is executor state, not helper state: the executor clears valid=false for one bank's records
// when that bind point's layout changes. Simulate that reset on one vector and verify the other bank keeps
// its records (independent invalidation), then re-push as the executor would.
void LayoutResetTouchesOnlyOwnBank() {
    std::vector<DescShadow> graphics(2), compute(2);
    auto gb0 = Buf(0x700, 0, 64);
    auto gb1 = Img(0x710, 0x720, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    auto cb0 = Buf(0x800, 0, 64);
    auto cb1 = Img(0x810, 0x820, VK_IMAGE_LAYOUT_GENERAL);
    auto gw0 = Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &gb0, nullptr);
    auto gw1 = Write(VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, nullptr, &gb1);
    auto cw0 = Write(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &cb0, nullptr);
    auto cw1 = Write(VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, nullptr, &cb1);
    for (int k = 0; k < 2; ++k) {
        DescriptorShadowApply(graphics[k], k == 0 ? gw0 : gw1);
        DescriptorShadowApply(compute[k], k == 0 ? cw0 : cw1);
    }

    // Simulate a compute-layout change: invalidate every record of that bank only.
    for (DescShadow& d : compute) {
        d.valid = false;
    }
    for (DescShadow& d : compute) {
        CHECK(!d.valid);
    }
    CHECK(DescriptorShadowMatches(graphics[0], gw0));
    CHECK(DescriptorShadowMatches(graphics[1], gw1));
    CHECK(!DescriptorShadowMatches(compute[0], cw0));
    CHECK(!DescriptorShadowMatches(compute[1], cw1));

    // Next compute push re-pushes every binding; after applying them the bank is valid again, and graphics
    // was never disturbed.
    for (int k = 0; k < 2; ++k) {
        const auto& w = k == 0 ? cw0 : cw1;
        DescriptorShadowApply(compute[k], w);
        CHECK(DescriptorShadowMatches(compute[k], w));
    }
    CHECK(DescriptorShadowMatches(graphics[0], gw0));
    CHECK(DescriptorShadowMatches(graphics[1], gw1));

    // Simulate the inverse (graphics layout change); the compute bank must survive it.
    for (DescShadow& d : graphics) {
        d.valid = false;
    }
    CHECK(!DescriptorShadowMatches(graphics[0], gw0));
    CHECK(!DescriptorShadowMatches(graphics[1], gw1));
    CHECK(DescriptorShadowMatches(compute[0], cw0));
    CHECK(DescriptorShadowMatches(compute[1], cw1));
}

} // namespace

int main() {
    InvalidInitial();
    RepeatedEqual();
    IdentityTypeLayoutOffsetRangeChanges();
    ArraysAreAlwaysRepushed();
    DistinctBanksAreIndependent();
    LayoutResetTouchesOnlyOwnBank();
    if (failures != 0) {
        std::fprintf(stderr, "push descriptor shadow: %d check(s) failed\n", failures);
        return 1;
    }
    std::printf("push descriptor shadow helper: all checks passed (real Vulkan headers; helper only, no GPU)\n");
    return 0;
}
