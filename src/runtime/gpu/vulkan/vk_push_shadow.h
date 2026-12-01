// SecondSonPC — the push-descriptor shadow: what descriptors the current command buffer already pushed for one
// pipeline bind point, so a repeat push can leave the unchanged bindings out. The comparison and the record are pure
// (no Vulkan calls) and are exercised on their own; the Vulkan semantics they rely on live in vk_executor.cpp
// (Executor::PushDescriptors) and are: push descriptor bindings are per pipeline bind point (VK_KHR_push_descriptor
// "There is a separate set of push descriptor bindings for each pipeline type, so binding one does not disturb the
// others"), push descriptors are updated incrementally, and a push with a different descriptor set layout makes the
// whole set undefined (so the executor invalidates the shadow on any layout change, command-buffer begin, descriptor-
// set bind, or internal compute pass).
#pragma once

#include <vulkan/vulkan_core.h>

namespace SecondSon::Gpu::Vk {

/// What one binding's descriptors were the last time they were pushed (or that they must be pushed whole: an array).
struct DescShadow {
    bool valid = false;
    VkDescriptorType type = VK_DESCRIPTOR_TYPE_MAX_ENUM;
    VkDescriptorBufferInfo buffer{};
    VkDescriptorImageInfo image{};
};

/// True when the single-descriptor write `x` equals what `d` records. An array write (descriptorCount != 1) is never
/// equal: the whole array is re-pushed each time. Only STORAGE_BUFFER is a buffer; every other descriptor type this
/// executor produces (SAMPLED_IMAGE, STORAGE_IMAGE, SAMPLER) is compared through its image info.
inline bool DescriptorShadowMatches(const DescShadow& d, const VkWriteDescriptorSet& x) {
    if (x.descriptorCount != 1 || !d.valid || d.type != x.descriptorType) {
        return false;
    }
    if (x.descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) {
        return d.buffer.buffer == x.pBufferInfo->buffer && d.buffer.offset == x.pBufferInfo->offset &&
               d.buffer.range == x.pBufferInfo->range;
    }
    return d.image.sampler == x.pImageInfo->sampler && d.image.imageView == x.pImageInfo->imageView &&
           d.image.imageLayout == x.pImageInfo->imageLayout;
}

/// Record `x` into `d` so a later equal write matches. Arrays are recorded invalid so they keep being pushed whole.
inline void DescriptorShadowApply(DescShadow& d, const VkWriteDescriptorSet& x) {
    d.valid = x.descriptorCount == 1;
    d.type = x.descriptorType;
    if (x.descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) {
        d.buffer = *x.pBufferInfo;
    } else {
        d.image = *x.pImageInfo;
    }
}

} // namespace SecondSon::Gpu::Vk
