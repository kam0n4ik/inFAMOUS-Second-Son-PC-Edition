// SecondSonPC — dynamic resolution ([Graphics] dynamicResolution; docs: README "Dynamic resolution").
//
// With an upscaler (DLSS / FSR) rendering below the display size, the scene's render size follows the GPU's time per
// frame against a target frame rate: down in 1/8 steps of the upscaler's base size (its quality's) while the GPU is over
// the frame's budget, back up when there is headroom (dyn_res_governor.h). The size changes through the engine's own
// switch (Engine::Render::RequestRenderSize, the PS4 Pro path); the upscaler keeps its feature and its history at the
// base size and is told each frame which top-left part was rendered. Effects first (SSPC_DYN_RES_FX=0: off): before
// the scene steps down, the translucent particles go to the engine's half, then quarter resolution level
// (Engine::Particles::SetDynamicReduction); on the way up they come back after the scene.
#pragma once

#include "base/abi.h"

namespace SecondSon::Gpu::DynRes {

/// [Graphics] dynamicResolution ("off" | "on"), dynamicResolutionFloor (50..95 % of the base per side),
/// dynamicResolutionMaxFps (30..240: the target is at most this, the frame rate limit and the display's refresh rate).
/// Any thread; from the next window.
void Configure(bool on, u32 floor_percent, u32 max_fps);
/// The upscaler's base render size (ApplyUpscaling) and whether dynamic resolution may act: an upscaler runs and the base
/// is below the display size. Back to the base size.
void SetBase(u32 width, u32 height, bool upscaling_below_native);
/// Every flip (the GPU backend's): the executor's cumulative GPU busy time and its async lane's overlap with the main
/// queue (ns).
void OnFlip(u64 gpu_busy_ns, u64 aq_overlap_ns);

} // namespace SecondSon::Gpu::DynRes
