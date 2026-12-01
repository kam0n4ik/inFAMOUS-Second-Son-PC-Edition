# Experimental Particle Late Read & Single-Submit Particle Lights

**Status:** Experimental, **OFF by default**.
**Supported guest image:** inFAMOUS Second Son `CUSA00004` `01.07` (strict all-or-nothing byte verification before any write; any other version or modified site is left untouched).
**Attribution / License:** `SPDX-License-Identifier: GPL-2.0-or-later`. Port of `axylpup/shadPS4` (`second-son-v1.1.1`, `SHADPS4_PARTICLE_LATE_READ` V1 and `SHADPS4_PARTICLE_LIGHT_ONE_SUBMIT`, GPL-2.0-or-later); integration structure informed by `castlesea-port` commit `935b0e7`.

## Switches

Both switches are registered in `src/settings/experiments.cpp` under **Particles and weather (R12)** and read once during the loader window (`src/bridge/shadps4/bootstrap.cpp`) before any guest thread starts:

| Environment variable | Default | Dependency | Effect |
|---|---|---|---|
| `SSPC_PARTICLE_LATE_READ` | Off (`0` / unset) | None | Moves particle control-block readback (`0x3edef0`) from mid-frame (`0x29cd1e`) to the start of the next frame via a code cave at `0x3ee160`, right before `ParticleUpdate` (`0x3ee7d0`). Keeps end-of-frame `0x3ee470` at `0x29cd56`. |
| `SSPC_PARTICLE_LIGHT_ONE_SUBMIT` | Off (`0` / unset) | Requires `SSPC_PARTICLE_LATE_READ=1` | Replaces the per-particle-light compute ring submit (`call 0x1691e0` at `0x3f4036`, inside `0x3f3ed0`) with a 5-byte NOP so light DMAs ride `0x3ee7d0`'s submit. Refused if `SSPC_PARTICLE_LATE_READ` is not enabled. |

Only exact `"1"` enables either switch. Both switches also refuse to install when the unsafe REA-3
diagnostic override `SSPC_R9_REA3_SAFE_RESET=0` is set (see §2); that refusal is enforced before any guest
byte is written, and with both switches off the guard is not reached.

## Verified Byte Sites (`CUSA00004` `01.07`)

All required original ranges are verified against live committed memory **before any write** (all-or-nothing). Every written range is a strict subset of a verified original range:

| Site | Verify RVA | Verify Size | Patch RVA | Patch Size | Role |
|---|---|---|---|---|---|
| Cave (`0x3ee160`) | `0x3ee160` | 48 bytes (43 code + 5 pad) | `0x3ee160` | 45 bytes | Unreferenced function repurposed as cave: calls `0x3edef0`, calls `0x3ee470`, reloads `0x3ee7d0` args, jumps to `0x29cc9e` (3 trailing `0x90` bytes untouched) |
| Main loop | `0x29cc84` | 31 bytes | `0x29cc89` | 21 bytes | `jmp 0x3ee160` + 16 NOPs up to `call 0x3ee7d0` (`0x29cc9e`) |
| Mid-frame readback | `0x29cd14` | 15 bytes | `0x29cd1e` | 5 bytes | Replaces `call 0x3edef0` with 5-byte NOP (`0f 1f 44 00 00`) |
| End-of-frame join | `0x29cd53` | 8 bytes | *(none)* | 0 bytes | Verified only; kept untouched (`mov rdi, rbx; call 0x3ee470`, return `0x29cd5b`) |
| Per-light ring submit *(only when `SSPC_PARTICLE_LIGHT_ONE_SUBMIT=1`)* | `0x3f4036` | 5 bytes | `0x3f4036` | 5 bytes | Replaces `call 0x1691e0` with 5-byte NOP (`0f 1f 44 00 00`) |

Note: The earlier audit note `FEPES-CASTLESEA.md` listed the cave as 46/44 bytes; the actual donor arrays are **48 bytes original / 45 bytes patched**. All five original arrays (48, 31, 15, 8, and 5 bytes) were independently verified as matching against an installed read-only `eboot.bin` SELF image (`base 0`). Byte matching proves binary layout compatibility only — **not** live gameplay compatibility.

## Target Safety & Architecture Analysis

### 1. Static CPU / FS Patcher (`src/runtime/cpu/fs_patcher.cpp`) & Guest Hooks (`src/engine/guest_hooks.cpp`)
- `PatchModuleStatically` runs inside `Module::Load` before `bootstrap.cpp` calls `InstallFromEnvironment`. It rewrites only `%fs:` instructions, SSE4a instructions, and leaf-function red-zone entries (`!calls`).
- None of the five verified ranges contain `%fs:` or SSE4a instructions, and all enclosing functions (`0x3ee160`, `0x29c8d0`, `0x3f3ed0`) contain `call` instructions.
- Because `InstallFromEnvironment` checks **live** committed bytes (via `VirtualQuery` across the full range) without mutating anything beforehand, any unexpected static CPU patcher rewrite, red-zone trampoline, or earlier guest hook overlapping a site causes an immediate all-or-nothing refusal rather than clobbering patched code.
- No other module in `src/` hooks or patches these five RVAs.
- On Windows, each site's pre-write bytes are backed up before `VirtualProtect`; if a subsequent write fails, already-written sites are rolled back.

### 2. REA-3 (`SSPC_REA_DEFER_WAIT_B=1`) Interaction (`src/engine/render/frame_trace.cpp`)
- REA-3 hooks `0x1695e0` (`ComputeWaitHook`) and defers only waits whose return address equals `eboot_base + 0x29cd5b` (`kWaitBReturn`, the return address of `0x29cd56: call 0x3ee470`).
- The kept join call at `0x29cd56` is untouched (verified via `kJoinOriginal`), so REA-3 continues to match `kWaitBReturn` for end-of-frame wait B.
- The cave's `call 0x3ee470` at `0x3ee172` returns to `0x3ee177 != 0x29cd5b`, so REA-3 does **not** falsely defer the cave's synchronous wait before `ParticleUpdate` (`0x3ee7d0`).
- With REA-3 safe reset enabled (the default), `ComputeResetBarrier()` at `SubmitFrame`'s return ensures frame $N$'s compute submission finishes before `0x169660` resets the compute command buffer — so frame $N+1$'s cave readback sees completed frame $N$ results. The late read depends on that ordering, so `InstallFromEnvironment` **refuses to install** when the explicitly unsafe A/B diagnostic `SSPC_R9_REA3_SAFE_RESET=0` is set: it logs an error and returns before reading or writing any guest byte (the image stays untouched, the rest of the boot continues).

### 3. Why `SSPC_PARTICLE_LIGHT_ONE_SUBMIT` Is an Independent Switch
- With `SSPC_PARTICLE_LATE_READ=1`, `0x3edef0` -> `0x3f3ed0` runs in the cave immediately before `0x3ee7d0` (`ParticleUpdate`). NOPing `0x3f4036` (`call 0x1691e0`) defers submission of the recorded particle-light `DMA_DATA` packets until `0x3ee7d0`'s first ring submit.
- Correctness of this single-submit assumption across SecondSonPC's native Gnm driver (`SSPC_P54_EARLY_SUBMIT`, `SSPC_REA_DEFER_WAIT_B`, `SSPC_FB_ASYNC_COMPUTE`, `SSPC_R10_AQ_MAIN_FREE`, `SSPC_R11_AQ_ORDER_EPOCH`) has **not** yet been runtime-verified, so it is kept behind its own opt-in switch.

## Remaining Gameplay Risks (Not Yet Runtime-Verified on SecondSonPC)

1. **Live gameplay & A/B validation pending:** No live game run has been executed on SecondSonPC yet; frame-time benefit and visual parity in D.U.P. fights, cutscenes, save/load transitions, and emitter teardown remain unmeasured on this runtime.
2. **Single-submit edge cases (`SSPC_PARTICLE_LIGHT_ONE_SUBMIT=1`):** If a frame records particle-light DMAs in `0x3edef0`/`0x3f3ed0` but `0x3ee7d0` performs no `0x1691e0` compute submit in that frame (e.g., paused/transition frame), those light DMAs will remain unsubmitted until end-of-frame reset `0x169660`.
3. **Async-compute / Gnm interaction:** Combined behavior with `SSPC_REA_DEFER_WAIT_B=1`, `SSPC_FB_ASYNC_COMPUTE=1`, `SSPC_R10_AQ_MAIN_FREE=1`, `SSPC_R11_AQ_ORDER_EPOCH=1`, `SSPC_P54_EARLY_SUBMIT=1`, and `SSPC_FB_LAZY_WB=1` must be explicitly verified in live A/B runs.
4. **`rbx` register assumption in the cave:** The donor cave overwrites `rbx` at `0x3ee160` (`lea rbx, [0x7d3eb10]`) before `0x29cc9e: call 0x3ee7d0` (matching donor CUSA00004 `01.07` analysis where `0x29cd14` unconditionally overwrites `rbx`); any unexpected path reading `rbx` between `0x29cc9e` and `0x29cd14` would only show up in runtime testing.

## Isolated Tests

`tests/particle_late_read_test.cpp` builds directly against `src/engine/particles/particle_late_read.cpp` using synthetic buffers (no proprietary game fixture) to test env parsing, default-OFF behavior, dependency enforcement, exact byte writes, single-byte mismatch refusals across all 5 sites, all-or-nothing guarantees, truncated/empty/unmapped image refusals, double-apply refusal, and x86-64 RIP-relative displacement math.

The `SSPC_R9_REA3_SAFE_RESET=0` refusal lives in the Windows loader path (`#ifdef _WIN32`); it is verified by source inspection and is not exercisable from the Linux native test, which calls the non-Windows stub.
