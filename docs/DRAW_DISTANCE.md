# Draw distance ([Graphics] drawDistance)

Scales the game's static LOD distance table so geometry switches between detail levels closer to
(*short*) or farther from (*long*) the camera. Quality only: it does not change resolution, shadows,
textures or the frame rate cap.

## What is written

`eboot.bin` at module offset `0xda08c0` holds a 21-row table, 20 bytes (`0x14`) per row, one row per
dynamic quality step. Only the **first float of each row** — the LOD distance factor applied to the
camera's LOD scale — is multiplied. The remaining 16 bytes of every row (unrelated fields) are never
touched.

| level      | factor | effect |
|------------|--------|--------|
| `short`    | 0.6×   | lower-detail geometry closer to the camera: fewer draws and less streaming, more visible pop-in |
| `original` | 1.0×   | the game's own table; **no writes at all** (default) |
| `long`     | 1.5×   | higher-detail geometry farther out: more draws, streaming and video memory, possible hitching |

There is no `auto` level: the table is fixed for the run, and no frame-time measurement chooses it.

The write happens in the loader **before the guest runs**. It is a data patch only — no mid-function
code hook and no per-frame work — so a change **takes effect at the next start**, like shadow quality
and texture quality. The launcher, the in-game Settings → Additional Settings and the user settings
file all store the same `[Graphics] drawDistance` value; the user file overrides `SecondSonPC.toml`.

## Safety

- The 21 expected original floats are verified first. Any mismatch (a different game build, a patched
  eboot, a wrong base) or an unknown level writes **nothing**, logs the row and value, and leaves the
  game's own table in place.
- `original` returns before any verification or write.
- On Windows the range is checked with `VirtualQuery` (committed, readable, not `PAGE_GUARD`/
  `PAGE_NOACCESS`) and, if it is not already writable, its page protection is changed only around the
  write and restored afterwards. The table spans `0xda08c0..0xda0a64` (420 bytes), inside one 4 KiB
  page (`0xda08c0 & 0xfff = 0x8c0`), so the restore covers exactly the page that was changed.
- Base + RVA + size is overflow-checked before the pointer is formed, and a zero base is rejected.

## Provenance

The data facts — the address, the 20-byte stride, 21 rows and the 21 original factors — are taken from
**Liondarkz** (`Liondarkz/issn_pc` `4c73f692f7ffba21e215dae0cec45aa67b52a12a`, `src/view_hook.h`) and
**HayatoG** (`HayatoG/iss_pc` `fadf93461afe75931cb7418b5374303bddd292da`, `port/src/view_hook.h`). This
implementation was written independently from those facts; no code was copied.
