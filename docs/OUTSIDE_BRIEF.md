# GEOMEUSIC — context for an outside optimization / visual-design review

This document is self-contained. The reviewer has no access to the codebase; they are shown two screenshots
separately. Please suggest concrete, code-level improvements. Plain C, no libraries, no floating point on the
target device, no heap allocations.

## 1. What this is

GEOMEUSIC is a fork of Felucca / Rainbow firmware for the **M-VAVE FM-1**, a pocket synthesizer with a 240×240
ST7789-class LCD, 27 note keys, 14 buttons, 7 rotary encoders, and a JieLi pi32v2 CPU at 240 MHz. The display has
**no framebuffer**: pixels go over SPI1 at 12 MHz, and a full 240×240 RGB565 frame takes about 77 ms. The firmware
is one C translation unit (`firmware/src/felucca.c`) that includes all modules in order; `firmware/src/geomode.c`
is included after `audio.c`, `ui.c` and `kid.c`, and before `project.c` and `main.c`.

The fork keeps Felucca's sound engine and hardware layer. It changes:
- `core.h`: `NPART`/`NTRK` 4 → 5, plus extern hooks for geomode.
- `engines.c`: fifth default part; `project.c`: `PROJ_TRK 4` so the four project slots keep their frozen layout.
- `fx.c`: delay buffer 65,536 → 32,768 samples; `song_chain.c`: chain struct moved from `.bss` to `.pool`.
- `seq.c`: `keyboard_block()` hands note keys to `geomode_keys()`; the normal UI frame is bypassed in `main.c`.
- `audio.c`: a mono tap into `liss_m[512]` for the scope.
- `geomode.c`: everything visual and the gesture mapping.

Licensing: GPL-3.0-only, inherited from Felucca by Leo Kuroshita (@kurogedelic), Hügelton Instruments. Attribution
files must stay. Independent fan project, not endorsed by M-VAVE.

## 2. What the player sees and does

- Dark grey background (`#383838` in RGB565).
- 27 keys are split into five groups, each owning one synth voice and one flat primitive:
  - keys 1–6: circle / ANALOG SUB BASS / near red
  - keys 7–12: triangle / FM6 PLUCK / near green
  - keys 13–17: square / ANALOG SOFT PAD / near blue
  - keys 18–22: pentagon / FM6 BELL / near yellow
  - keys 23–27: star / NOISE ARCADE / near cyan
- One key → one note → **one shape**. Shapes slide in a random direction, spin around their centre, bounce off the
  edges, and can overlap. Overlaps use **ADD** blending, so red+green→yellow, red+blue→magenta, three→white.
- A shape lives while its key is held; after release it fades toward **black** (not the background) over a release
  time set by the PRESET knob (0–8 s, default 2.5 s). Because its colour contribution shrinks, an older shape adds
  less under newer ones and blending stays order-independent. This was a specific user requirement.
- Up to 32 shapes survive at once (the user wanted "many surviving polygons over time" with five voices).
- A single white Lissajous curve is centred on the whole 240×240 screen, slowly rotating.
- No words anywhere. LEDs show held keys and active voice groups.

Controls for grown-ups: PRESET = release time, EDIT = throw one extra shape of the next voice, K1–K4 = distortion /
chorus / delay / reverb sends in the sound, HOME = clear, OCT± = transpose.

## 3. Sound path

Felucca's existing audio ISR remains. `mix_block(out, n)` produces stereo Q15 at 44.1 kHz, eight voices shared
across five parts. `audio_block()` taps `liss_m[liss_w++ & 511] = (left+right)/2` once every two frames, i.e. about
22 kHz. That is the only source for the scope. Everything visual runs in the main loop, never in the audio ISR,
except `geomode_keys()` which is called from `keyboard_block()` on note edges and does `input_on()/input_off()`.

## 4. Renderer, in detail

### 4.1 Geometry

The screen is a 60×60 grid of cells; each cell is 4×4 screen pixels. A 32-shape pool holds:
```c
typedef struct {
    int32_t x, y, vx, vy, rad, spin;   /* Q4 units: one screen pixel = 4 units */
    uint32_t expire, fade_len, born;
    uint8_t ang, voice, live, nv;
    int16_t v[10][2];                  /* corners relative to centre, Q4 */
} gm_shape_t;
```
Shapes: circle (distance test), triangle (3 corners), square (4 corners at +45° so edges stay axis-aligned),
pentagon (5), star (10 corners alternating radius `r` and `0.45r`). Corners are regenerated every frame with a
64-step integer sine table.

### 4.2 The bit-packed pipeline (this is the main optimization)

No pixel ever tests a polygon. Per cell-row `y` (0..59):

1. `gm_raster_row(y)` clears `uint16_t gm_rowmask[32][60]` and, for each live shape, rasterises four physical
   sub-rows. Circles use `gm_half[5][321]`, a boot-time table of integer half-widths. Polygons use
   `gm_crossings()`: intersections of rotated edges with a horizontal sub-row, insertion-sorted and paired into
   spans. `gm_span(row, xa, xb, row_base)` sets bit `row_base + sx` in the cells covered by `[xa,xb]`.
   So **each cell holds a 16-bit mask, one bit per screen pixel in the 4×4 block**.
2. For each cell, a 32-bit signature hashes `(shape index, mask, tint)` for all shapes with a nonzero mask, plus
   the scope mask (below). If the signature equals `gm_sig[y*60+x]` from the last frame, the cell is skipped.
   Fade tints are quantised to 64 steps so a fading shape doesn't force a repaint every frame.
3. Changed cells are composited into `uint16_t gm_cellpx[60][16]`: per screen pixel, start at background and add
   each covering shape's tint channels, clamped at 31/63/31.
4. Contiguous changed cells form exact runs (a gap cell was not composited, so merging runs across gaps caused
   stripes — see dead ends). Each run is packed row-major into one half of gfx.c's `cv_px[240*124]` canvas and
   sent with `lcd_blit()`; the next run is built while the last goes out on SPI.
5. `geomode_frame()` throttles repaints to 16 ms.

Memory: row masks 3.8 KB in `.bss`, cell signatures 14.4 KB in `.pool`, cell pixel buffer 1.9 KB in `.pool`.

### 4.3 The Lissajous

- `liss_m[512]` mono ring at ~22 kHz; `gm_liss_seen` tracks what the main loop consumed.
- `gm_scope_draw()` runs a 256-point DFT for bins k=1..6 over the newest 256 samples, using only the 64-step sine
  table. Coefficients are divided by 2048; no `sqrt`, `atan`, or float.
- The curve is evaluated as a parametric formula at 128 angles:
  `q = s*k`, `b = q + gm_scope_phase` (advanced one per call, so the figure orbits);
  `x = Σ re[k]·cos(q) − im[k]·sin(q)`, `y = Σ re[k]·cos(b) − im[k]·sin(b)`.
  `gm_sin_h()` interpolates half table steps so 128 points don't look polygonal.
- Auto-scale uses **mean** absolute amplitude (a single attack peak made the old peak-based scale blow out to a
  border). The scale drops immediately when the signal grows and only eases back up when it shrinks. Points clamp
  to 6..233 so no hard border is drawn.
- The curve is drawn with a fixed-step DDA into `uint8_t gm_scope[240][30]`, one bit per screen pixel.
- `gm_scope_cell()` hashes that bitmap into each cell's signature, and the composite step overrides the colour
  with white where a scope bit is set. So scope motion repaints only touched cells.

## 5. Constraints and budget

Latest build:
```
image 442052 B; RAM .data+.bss 96084 of 98304; pool 334480 of 344064
package build/felucca.fwsc 610086 B
```
Only ~3.2 KB RAM and ~9.6 KB POOL remain. No malloc, no C++ stdlib, no libm. The toolchain is clang 4.0.1 for
pi32v2 (JieLi), compiled through `tools/build.py`. The build fails if RAM or POOL overflows. Integer maths only;
the CPU is 32-bit and 64-bit ops are expensive, so avoid int64 in hot loops.

Build:
```sh
cd /mnt/e/fm1-geomeusic/geomeusic
JIELI_TOOLCHAIN=$HOME/.jieli/toolchain AC79_SDK=$HOME/fw-AC79_AIoT_SDK python3 tools/build.py
```
Test (from `fm1-emu/`):
```sh
FM1_LCD_TIMED=1 cargo run --release -p fm1-live -- \
  --fwsc ../geomeusic/build/felucca.fwsc --shot 2200 --lcd-only
```
Headless numbers with eight shapes: ~36–44% of wall time on the wire, ~16–24% of instructions in ISRs, no starved
audio halves. A 3 s bench with eight shapes ran 2.83× real time before the latest scope work.

## 6. Screenshots the reviewer is seeing

- **Image 1** — an earlier failed frame: the Lissajous clips to a full white border rectangle on the first transient,
  with only a diagonal line inside. Cause at the time: DFT coefficients were not normalised and scale was smoothed
  from a bad initial value. Fixed by normalising (`/2048`), mean-based scale, and instant shrink.
- **Image 2** — a later good frame: a rotating, slightly looped white figure over bright flat shapes on dark grey.
  The reviewer should judge whether the figure is beautiful enough and whether the remaining parallel lines are
  pleasing or still read as "ghosting".

## 7. Dead ends already tried — please don't repeat them

1. Per-pixel point-in-polygon tests for 32 shapes on every dirty cell. Far too slow; replaced by bit-packed scanline masks.
2. Storing a full mask per shape per cell (32×3600×2 bytes) — doesn't fit POOL. One row of masks at a time does.
3. Merging nearby dirty runs across cells that were never composited — produced horizontal stripes. Runs are exact.
4. Raw waveform Lissajous from a slow tap — high harmonics aliased into a scribble. Formula-based DFT curve fixed it.
5. Peak-based auto-scale — a single attack transient blew the figure to a border rectangle.
6. Eight harmonics — looked like a thicket of ghost lines; reduced to six.
7. `gm_span()` originally set bits 0–3 for every sub-row, ignoring which physical row inside the cell it was
   drawing, which produced horizontal stripes. Fixed by passing a `row_base`.

## 8. What we want from the reviewer

Please propose improvements in two buckets, with specific function names from section 4 where relevant:

**Performance / "gigachad optimization"**
- Better ways to avoid SPI traffic or shrink the dirty set further, given that moving shapes change most of their
  bounding boxes every frame.
- Faster integer rasterisation, signature hashing, or ADD compositing on a 32-bit CPU.
- Anything Carmack-style: bit tricks, branch elimination, lookup tables, SIMD-like word-at-a-time operations,
  better memory layout, cache/DMA-aware strip scheduling.
- Whether the frame throttle, run packing, or double-buffer strategy can be improved without visual regressions.

**Beauty / interface**
- Making the Lissajous feel more like a Phase Music / demoscene oscilloscope: pleasing rotation, line weight,
  subtle colouring or persistence that stays order-independent with ADD blends.
- Better colour choices and overlap behaviour for five flat primitives on dark grey.
- Ways to make high-harmonic bells interesting without turning the figure into a thicket.
- Small, word-free visual feedback ideas that fit the existing LED/primitive language.

Please be concrete about trade-offs against the ~3 KB RAM / ~9 KB POOL headroom and the 16 ms frame budget, and
flag anything that would need changes in `audio.c`, `seq.c`, or the linker script. We will implement the parts that
fit; we do not need a full rewrite.
