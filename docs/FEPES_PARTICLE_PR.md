# Particles: experimental late read and per-light single ring submit (OFF by default)

## Problem

The game's particle update reads back particle control blocks mid-frame (`0x29cd1e: call 0x3edef0`), so the
CPU/GPU handoff for particles sits inside the frame it belongs to. The donor had already demonstrated a
late-read layout that moves that readback to the start of the next frame via a code cave at `0x3ee160`, and an
optional single ring submit for particle lights that removes the per-light `0x1691e0` submit at `0x3f4036`.
This PR ports that layout to SecondSonPC for the supported guest image `CUSA00004` `01.07`, both parts **OFF by
default**, with no claim of measured benefit on this runtime.

## Provenance / attribution

- Upstream: `axylpup/shadPS4`, tag `second-son-v1.1.1`
  (`57c9f746bbc3b91966b216435a14447c13a89da3`), `SHADPS4_PARTICLE_LATE_READ` V1 and
  `SHADPS4_PARTICLE_LIGHT_ONE_SUBMIT`, GPL-2.0-or-later.
- Integration donor: `castlesea-port` commit `935b0e70752b44e4d916ef58830c008de4609ce4`
  ("Fights: particle late read and one ring submit for particle lights").

## Switches and dependencies (both default OFF)

| Environment variable | Default | Dependency |
|---|---|---|
| `SSPC_PARTICLE_LATE_READ` | Off (`0` / unset) | None |
| `SSPC_PARTICLE_LIGHT_ONE_SUBMIT` | Off (`0` / unset) | Requires `SSPC_PARTICLE_LATE_READ=1` |

Only exact `"1"` enables a switch. Requesting `SSPC_PARTICLE_LIGHT_ONE_SUBMIT=1` without the late read is
refused with no guest writes. Both switches are also refused, before any guest byte is touched, when the
explicitly unsafe REA-3 diagnostic override `SSPC_R9_REA3_SAFE_RESET=0` is set: the relocated wait relies on
REA-3's safe reset at frame boundaries. The guard is placed after the both-off early return, so default/off
behavior is unchanged.

## Byte verification and writes

All five original sites are checked all-or-nothing against live committed bytes before any write; a single
mismatched byte refuses the whole install and leaves the image untouched. Every written range is a strict
subset of a verified range, and the sites are pairwise disjoint:

- cave `0x3ee160` (48 verified / 45 written),
- main loop `0x29cc84` (31 verified; jump written at `0x29cc89`, 21 bytes),
- mid-frame readback `0x29cd14` (15 verified; 5-byte NOP at `0x29cd1e`),
- end-of-frame join `0x29cd53` (8 verified, kept untouched for REA-3 `kWaitBReturn`),
- per-light ring submit `0x3f4036` (verified/written only when `SSPC_PARTICLE_LIGHT_ONE_SUBMIT=1`).

On Windows, writes back up the exact original bytes; a partial `VirtualProtect` failure rolls back every
applied site and restores the original page protection.

## What was and was not verified

- The native test added by this PR (`tests/particle_late_read_test.cpp`) compiles clean locally with C++20 and
  `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`, and reports "all checks passed".
- The new REA-3 safe-reset guard is Windows-loader-only (`#ifdef _WIN32`) and was verified by source
  inspection, not by the Linux test.
- Windows integration Release runtime compiled before the final REA-3 guard was added; the final particle
  translation unit, including that Windows guard, compiled in isolated staging against the real Windows SDK and
  fmt headers (clang-cl, C++20). That is compilation evidence, not execution of the enabled guest patch.
- **No gameplay run was executed on SecondSonPC for this PR.** No FPS/frame-time improvement is claimed, and
  visual parity, cutscenes, save/load transitions, and combined flags (`SSPC_REA_DEFER_WAIT_B`,
  `SSPC_FB_ASYNC_COMPUTE`, `SSPC_R10_AQ_MAIN_FREE`, `SSPC_R11_AQ_ORDER_EPOCH`, `SSPC_P54_EARLY_SUBMIT`)
  remain unverified. See `docs/PARTICLE_LATE_READ.md` for the full residual-risk list.

## License

`SPDX-License-Identifier: GPL-2.0-or-later`.
