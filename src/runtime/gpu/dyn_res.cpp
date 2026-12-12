// SecondSonPC — dynamic resolution. See dyn_res.h.
#include <windows.h>

#include "runtime/gpu/dyn_res.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <string_view>

#include "base/log.h"
#include "engine/particles/smoke_quality.h"
#include "engine/render/render_resolution.h"
#include "engine/ui/game_menu.h"
#include "runtime/gpu/dyn_res_governor.h"
#include "runtime/gpu/native_videoout.h"
#include "runtime/gpu/upscale/upscale_settings.h"

namespace SecondSon::Gpu::DynRes {

namespace {

constexpr u32 kWindowFlips = 12; ///< flips per measured window (~0.2 s at 60 FPS)
constexpr double kGapMs = 250.0; ///< a flip this late: a loading screen or a hitch - the window is not counted

bool FxEnvEnabled() {
    char v[8]{};
    const DWORD n = GetEnvironmentVariableA("SSPC_DYN_RES_FX", v, sizeof(v));
    return n == 0 || n >= sizeof(v) || v[0] != '0';
}

struct State {
    std::mutex mutex;
    bool on = false;
    u32 floor_percent = 75, max_fps = 72;
    Size base;
    bool active = false; ///< an upscaler below the display size
    u32 refresh_hz = 0;  ///< the display's (0: unknown)
    Governor governor;
    // the window
    u32 flips = 0;
    u64 start_gpu_ns = 0;
    bool spoiled = false;
    bool has_last = false;
    std::chrono::steady_clock::time_point last_flip{}, t0 = std::chrono::steady_clock::now();
    Size requested; ///< the last size asked for (0: the base, as ApplyUpscaling asked)
    bool fx_enabled = FxEnvEnabled(); ///< SSPC_DYN_RES_FX=0: no effect stages, the scene steps at once
    u32 fx_applied = 0;     ///< the effect stage the particles were last given
};

State& S() {
    static State s;
    return s;
}

/// The effect stages: the engine's own reduced-resolution translucent particles (TranslucentParticles' level, full ->
/// half -> quarter of the scene), as many as the player's Particle Resolution leaves.
u32 FxStages(const State& s) {
    if (!s.fx_enabled || !Engine::Particles::ParticleResolutionInstalled()) {
        return 0;
    }
    return 2 - Engine::Particles::ParticleBaseLevel();
}

u32 FxPercent(u32 stage) {
    return 100u >> std::min<u32>(Engine::Particles::ParticleBaseLevel() + stage, 2);
}

/// Gives the particles the governor's effect stage (the lock held).
void ApplyFx(State& s, std::string_view why) {
    const u32 to = s.governor.Fx();
    if (to == s.fx_applied) {
        return;
    }
    SSPC_LOG(GPU, Info, "[dynres] effects {}% -> {}% (translucent particles, the engine's own level): {}",
             FxPercent(s.fx_applied), FxPercent(to), why);
    Engine::Particles::SetDynamicReduction(to);
    s.fx_applied = to;
}

u32 QueryRefreshHz() {
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1) {
        return dm.dmDisplayFrequency;
    }
    return 0;
}

/// The frame rate aimed at: the [Graphics] maximum, within the frame rate limit and the display's refresh rate.
double TargetFps(const State& s) {
    double fps = static_cast<double>(std::max<u32>(s.max_fps, 1));
    const VideoOut::Pacing p = VideoOut::GetPacing();
    if (p.vblank) {
        fps = std::min(fps, 59.94);
    } else if (p.cap_fps != 0) {
        fps = std::min(fps, static_cast<double>(p.cap_fps));
    }
    if (s.refresh_hz != 0) {
        fps = std::min(fps, static_cast<double>(s.refresh_hz));
    }
    return fps;
}

void StartWindow(State& s, u64 gpu_ns) {
    s.flips = 0;
    s.start_gpu_ns = gpu_ns;
    s.spoiled = false;
}

/// Asks the engine for the governor's level (the lock held).
void RequestLevel(State& s, std::string_view why) {
    const Size size = LevelSize(s.base, s.governor.Level());
    s.requested = size;
    Engine::Render::RequestRenderSize({size.width, size.height});
    SSPC_LOG(GPU, Info, "[dynres] {}: {}x{} ({}/8 of {}x{})", why, size.width, size.height, s.governor.Level(),
             s.base.width, s.base.height);
}

} // namespace

void Configure(bool on, u32 floor_percent, u32 max_fps) {
    State& s = S();
    std::scoped_lock lock{s.mutex};
    const bool was_on = s.on;
    s.on = on;
    s.floor_percent = std::clamp<u32>(floor_percent, 50, 95);
    s.max_fps = std::clamp<u32>(max_fps, 30, 240);
    s.refresh_hz = QueryRefreshHz();
    s.has_last = false;
    s.flips = 0;
    s.spoiled = true;
    const u32 floor_level = FloorLevel(s.floor_percent);
    SSPC_LOG(GPU, Info,
             "[dynres] {}: floor {} % ({}/8 per side), at most {} FPS, display {} Hz; {}", on ? "on" : "off",
             s.floor_percent, floor_level, s.max_fps, s.refresh_hz,
             s.active ? "an upscaler renders below the display size" : "waiting for an upscaler below native");
    if (on) {
        const u32 stages = FxStages(s);
        SSPC_LOG(GPU, Info, "[dynres] effects first: {}", stages != 0
                     ? fmt::format("{} stage(s), translucent particles {}% -> {}% before the scene steps down",
                                   stages, FxPercent(0), FxPercent(stages))
                     : !s.fx_enabled ? std::string("off (SSPC_DYN_RES_FX=0)")
                     : Engine::Particles::ParticleResolutionInstalled()
                         ? std::string("none (Particle Resolution is already at quarter)")
                         : std::string("none (the particle probe is not installed)"));
    }
    if (!s.active || s.base.width == 0) {
        s.governor.Reset();
        ApplyFx(s, "inactive");
        return;
    }
    if (!on) {
        if (was_on && s.governor.Level() != kTopLevel) {
            s.governor.Reset();
            RequestLevel(s, "off, back to the base size");
        }
        s.governor.Reset();
        ApplyFx(s, "off");
        return;
    }
    s.governor.SetFxStages(FxStages(s));
    ApplyFx(s, "the effect stages changed");
    if (s.governor.ClampTo(floor_level)) {
        RequestLevel(s, "the floor rose");
    }
}

void SetBase(u32 width, u32 height, bool upscaling_below_native) {
    State& s = S();
    std::scoped_lock lock{s.mutex};
    s.base = {width, height};
    s.active = upscaling_below_native;
    s.governor.Reset(); // (ApplyUpscaling asked for the base size itself)
    ApplyFx(s, "a new base size");
    s.requested = {};
    s.has_last = false;
    s.flips = 0;
    s.spoiled = true;
    s.refresh_hz = QueryRefreshHz();
    if (s.on) {
        SSPC_LOG(GPU, Info, "[dynres] base {}x{}: {}", width, height,
                 upscaling_below_native ? "active" : "inactive (needs DLSS / FSR below the display size)");
    }
}

void OnFlip(u64 gpu_busy_ns, u64 aq_overlap_ns) {
    State& s = S();
    std::scoped_lock lock{s.mutex};
    if (!s.on || !s.active || s.base.width == 0) {
        return;
    }
    // the GPU's time: the batches' (both queues' overlap counted once)
    const u64 gpu = gpu_busy_ns >= aq_overlap_ns ? gpu_busy_ns - aq_overlap_ns : 0;
    const auto now = std::chrono::steady_clock::now();
    if (!s.has_last) {
        s.has_last = true;
        s.last_flip = now;
        StartWindow(s, gpu);
        return;
    }
    const double gap = std::chrono::duration<double, std::milli>(now - s.last_flip).count();
    s.last_flip = now;
    if (gap > kGapMs || Engine::GameMenu::Current().open > 0) {
        s.spoiled = true;
    }
    if (++s.flips < kWindowFlips) {
        return;
    }
    const u32 flips = s.flips;
    const u64 start = s.start_gpu_ns;
    bool spoiled = s.spoiled;
    StartWindow(s, gpu);
    if (!spoiled && Upscale::GetStatus().active == Upscale::Backend::Off) {
        spoiled = true; // (no upscaler ran: the game's own scaling, a movie)
    }
    if (spoiled || gpu < start) {
        s.governor.Skip();
        return;
    }
    const double ms = static_cast<double>(gpu - start) / 1e6 / flips;
    const double fps = TargetFps(s);
    const double budget = 1000.0 / fps;
    const double now_ms = std::chrono::duration<double, std::milli>(now - s.t0).count();
    if (s.governor.SetFxStages(FxStages(s))) {
        ApplyFx(s, "Particle Resolution changed");
    }
    const Governor::Result r = s.governor.OnWindow(ms, budget, FloorLevel(s.floor_percent), now_ms);
    if (r.up_windows_reset) {
        SSPC_LOG(GPU, Info, "[dynres] steady for 60 s: a step up needs {} windows again", s.governor.UpWindows());
    }
    if (r.up_windows_doubled) {
        SSPC_LOG(GPU, Info, "[dynres] a step up undone within 15 s: a step up now needs {} windows",
                 s.governor.UpWindows());
    }
    if (r.step != Governor::Step::None && r.fx_step) {
        ApplyFx(s, r.step == Governor::Step::Down
                       ? fmt::format("down (GPU {:.2f} ms > {:.2f} ms for {:.1f} FPS)", ms, budget, fps)
                       : fmt::format("up (GPU {:.2f} ms, predicted under {:.2f} ms)", ms, kUpHeadroom * budget));
    } else if (r.step != Governor::Step::None) {
        RequestLevel(s, r.step == Governor::Step::Down
                            ? fmt::format("down (GPU {:.2f} ms > {:.2f} ms for {:.1f} FPS)", ms, budget, fps)
                            : fmt::format("up (GPU {:.2f} ms, predicted under {:.2f} ms)", ms, kUpHeadroom * budget));
    }
}

} // namespace SecondSon::Gpu::DynRes
