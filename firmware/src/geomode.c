/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 the GEOMEUSIC contributors
 * Based on Felucca / Rainbow by Leo Kuroshita (@kurogedelic), Hügelton Instruments.
 *
 * GEOMEUSIC (Paint Blobs): poster paint on a black sheet. Press a key
 * and a big wobbly blob of red, yellow or blue pops out of the keyboard
 * and sings. Blobs bounce, squash and fade. Two different blobs that
 * meet merge into orange, green or purple. All three primaries make
 * mud. Same colours feed each other. There are no menus or goals:
 * every knob and button does one visible thing and says its name in a
 * short pixel word (FAST, BIG, MUD, ORANGE) for a moment. Idle blobs
 * rain gently on their own until a hand takes over.
 *
 * C64-style rendering: no point-in-polygon tests in the pixel loop. Each
 * shape is rasterised into coverage masks, one bit per screen pixel in
 * an SXN x SXN cell, using scanline spans from the polygon edges. A 32-bit
 * signature per cell says whether anything visible changed, so still
 * cells cost nothing. Strips are built row by row into gfx.c's cv_px
 * while the last strip goes out on SPI. Overlaps are paint, not XOR:
 * each pixel adds up how much red, yellow and blue paint covers it, then
 * takes the colour that the real paint pots would make.
 */
#ifndef GEOMUSIC
#define GEOMUSIC 1
#endif

volatile uint8_t geomode_on = 1;
static void settings_poll(void);

/* SXN is the cell size in screen pixels (the whole scene's resolution):
 * 2 is the original 120x120 cells, 4 is the half-resolution 60x60 grid
 * the paint pass now runs on (a quarter of the cells to scan, rasterise
 * and composite). Rollback to full resolution is this one number back
 * to 2 (the scope has its own GM_SC_HALF switch below). */
#define SXN 4u
#define GW (240u / SXN)
#define GH (240u / SXN)
#define GS (GW * GH)
#define SPN (SXN * SXN)
#define UPS (16u / SXN)                                  /* Q4 units per screen pixel */
#define GMX ((int32_t)(GW * 16u - 1u))
#define GMY ((int32_t)(GH * 16u - 1u))
#define NS 24u                                           /* blob slots */

#define GM_RGB(r, g, b) (uint16_t)(((r) >> 3) << 11 | ((g) >> 2) << 5 | ((b) >> 3))
/* paints: 0 red, 1 yellow, 2 blue (the keys), then the mixtures a child
 * makes: 3 orange (red+yellow), 4 green (yellow+blue), 5 purple
 * (blue+red), 6 mud (all three) */
#define GM_NPAINT 7u
/* THE palettes: every colour in the toy comes from one of these
 * tables — the CA sheet and the Lissajous tones cycle through the
 * current one (gm_pal_rgb), and the seven paints pick their entries
 * by index. The GLO button hot-swaps between schemes. Each scheme
 * parks its darkest entries at the tail, past its cycle length
 * (the ground is black, so near-black inks would sink). */
#define GM_PAL_N 24u
#define GM_PAL_MAX 21u   /* longest cycle of any scheme (array sizing) */
static const uint8_t GM_PAL_EARTH[GM_PAL_N][3] = {
    {198u, 202u, 150u},   /* 0  #c6ca96 */
    {218u, 165u, 73u},    /* 1  #daa549 */
    {185u, 111u, 44u},    /* 2  #b96f2c */
    {122u, 98u, 60u},     /* 3  #7a623c */
    {69u, 66u, 54u},      /* 4  #454236 */
    {165u, 74u, 52u},     /* 5  #a54a34 */
    {83u, 36u, 30u},      /* 6  #53241e */
    {159u, 160u, 137u},   /* 7  #9fa089 */
    {110u, 127u, 128u},   /* 8  #6e7f80 */
    {96u, 122u, 83u},     /* 9  #607a53 */
    {66u, 90u, 88u},      /* 10 #425a58 */
    {48u, 48u, 48u},      /* 11 #303030 */
    {170u, 126u, 107u},   /* 12 #aa7e6b */
    {117u, 96u, 106u},    /* 13 #75606a */
    {79u, 77u, 96u},      /* 14 #4f4d60 */
    {74u, 52u, 52u},      /* 15 #4a3434 */
    {108u, 172u, 181u},   /* 16 #6cacb5 */
    {66u, 121u, 159u},    /* 17 #42799f */
    {54u, 61u, 80u},      /* 18 #363d50 */
    {135u, 155u, 66u},    /* 19 #879b42 */
    {57u, 122u, 65u},     /* 20 #397a41 */
    {44u, 64u, 60u},      /* 21 #2c403c (out of cycle) */
    {38u, 41u, 33u},      /* 22 #262921 */
    {32u, 27u, 20u},      /* 23 #201b14 */
};
static const uint8_t GM_PAL_NEON[GM_PAL_N][3] = {
    {85u, 85u, 85u},      /* 0  #555555 */
    {170u, 170u, 170u},   /* 1  #aaaaaa */
    {255u, 255u, 255u},   /* 2  #ffffff (the cross) */
    {255u, 238u, 153u},   /* 3  #ffee99 */
    {170u, 0u, 0u},       /* 4  #aa0000 */
    {170u, 85u, 0u},      /* 5  #aa5500 */
    {255u, 119u, 34u},    /* 6  #ff7722 */
    {255u, 187u, 34u},    /* 7  #ffbb22 */
    {0u, 85u, 0u},        /* 8  #005500 */
    {0u, 170u, 0u},       /* 9  #00aa00 */
    {51u, 255u, 34u},     /* 10 #33ff22 */
    {255u, 255u, 68u},    /* 11 #ffff44 */
    {0u, 0u, 187u},       /* 12 #0000bb */
    {85u, 85u, 255u},     /* 13 #5555ff */
    {0u, 170u, 170u},     /* 14 #00aaaa */
    {51u, 255u, 255u},    /* 15 #33ffff */
    {85u, 85u, 0u},       /* 16 #555500 */
    {238u, 34u, 0u},      /* 17 #ee2200 */
    {0u, 85u, 119u},      /* 18 #005577 */
    {221u, 34u, 221u},    /* 19 #dd22dd */
    {0u, 0u, 85u},        /* 20 #000055 (out of cycle) */
    {85u, 0u, 0u},        /* 21 #550000 */
    {0u, 51u, 34u},       /* 22 #003322 */
    {0u, 0u, 0u},         /* 23 #000000 */
};
static const uint8_t GM_PAL_DUST[GM_PAL_N][3] = {
    {230u, 218u, 197u},   /* 0  #e6dac5 (the cross) */
    {164u, 153u, 131u},   /* 1  #a49983 */
    {110u, 112u, 92u},    /* 2  #6e705c */
    {74u, 72u, 74u},      /* 3  #4a484a */
    {143u, 92u, 102u},    /* 4  #8f5c66 */
    {90u, 66u, 86u},      /* 5  #5a4256 */
    {228u, 193u, 131u},   /* 6  #e4c183 */
    {191u, 141u, 119u},   /* 7  #bf8d77 */
    {159u, 87u, 69u},     /* 8  #9f5745 */
    {106u, 35u, 43u},     /* 9  #6a232b */
    {102u, 167u, 130u},   /* 10 #66a782 */
    {98u, 124u, 128u},    /* 11 #627c80 */
    {66u, 75u, 90u},      /* 12 #424b5a */
    {107u, 95u, 151u},    /* 13 #6b5f97 */
    {145u, 131u, 161u},   /* 14 #9183a1 */
    {116u, 141u, 65u},    /* 15 #748d41 */
    {96u, 106u, 64u},     /* 16 #606a40 */
    {26u, 73u, 41u},      /* 17 #1a4929 */
    {128u, 89u, 46u},     /* 18 #80592e */
    {85u, 67u, 35u},      /* 19 #554323 */
    {50u, 50u, 19u},      /* 20 #323213 (out of cycle) */
    {33u, 45u, 64u},      /* 21 #212d40 */
    {42u, 27u, 38u},      /* 22 #2a1b26 */
    {0u, 0u, 0u},         /* 23 #000000 */
};
static const uint8_t GM_PAL_BW[GM_PAL_N][3] = {          /* pure black and white, nothing else (cycle length 2) */
    {0u, 0u, 0u}, {255u, 255u, 255u}, {0u, 0u, 0u}, {255u, 255u, 255u}, {0u, 0u, 0u}, {255u, 255u, 255u},
    {0u, 0u, 0u}, {255u, 255u, 255u}, {0u, 0u, 0u}, {255u, 255u, 255u}, {0u, 0u, 0u}, {255u, 255u, 255u},
    {0u, 0u, 0u}, {255u, 255u, 255u}, {0u, 0u, 0u}, {255u, 255u, 255u}, {0u, 0u, 0u}, {255u, 255u, 255u},
    {0u, 0u, 0u}, {255u, 255u, 255u}, {0u, 0u, 0u}, {255u, 255u, 255u}, {0u, 0u, 0u}, {255u, 255u, 255u},
};
/* a scheme: its table, cycle length, paint entries (red, yellow, blue,
 * orange, green, purple, mud), the cross's entry, and its said word */
typedef struct {
    const uint8_t (*pal)[3];
    uint8_t use, cross;
    uint8_t paints[GM_NPAINT];
    const char *word;
} gm_scheme_t;
static const gm_scheme_t GM_SCHEMES[4] = {
    {GM_PAL_EARTH, 21u, 0u, {5u, 1u, 17u, 2u, 20u, 13u, 3u}, "EARTH"},
    {GM_PAL_NEON, 20u, 2u, {17u, 11u, 13u, 6u, 10u, 19u, 16u}, "NEON"},
    {GM_PAL_DUST, 20u, 0u, {8u, 6u, 12u, 7u, 15u, 13u, 19u}, "DUST"},
    {GM_PAL_BW, 2u, 1u, {1u, 0u, 1u, 0u, 1u, 0u, 1u}, "BW"},
};
static const uint8_t (*gm_pal_base)[3] = GM_PAL_EARTH;   /* the current scheme's table */
static uint32_t gm_pal_use = 21u, gm_scheme_idx, gm_cross_idx;
static uint8_t gm_paint_pal[GM_NPAINT] = {5u, 1u, 17u, 2u, 20u, 13u, 3u};
static const uint8_t GM_MASK[GM_NPAINT] = {1u, 2u, 4u, 3u, 6u, 5u, 7u};  /* red=1 yellow=2 blue=4 */
static const uint8_t GM_PAINT_OF_MASK[8] = {0u, 0u, 1u, 3u, 2u, 5u, 4u, 6u};
static const uint16_t GM_RAD[GM_NPAINT] = {224u, 208u, 196u, 244u, 232u, 232u, 224u};  /* Q4 units at SXN=2 */
/* a paint's radius in Q4 cell units at the current resolution: the
 * table is written for SXN=2, and halving the grid halves the cells
 * per screen pixel, so radii scale by 2/SXN to keep their screen size */
#define GM_RADU(p) ((int32_t)(GM_RAD[p] * 2u / SXN))
/* display forms, drawn at random per note and kept for its whole life
 * (the old paint-cycling made every shape morph forms in lockstep):
 * 0 blob, 1 triangle, 2 square, 3 pentagon, 4 hexagon, 5 diamond,
 * 6 circle, 7 cross (white) */
#define GM_NFORM 8u
static const uint8_t GM_NV[GM_NFORM] = {8u, 3u, 4u, 5u, 6u, 4u, 10u, 12u};
/* the same sine at 1/256-turn steps (the old gm_sin_q outputs, tabulated):
 * the decimated DFT and the scope evaluation both read this directly now,
 * instead of interpolating two table loads per value */
static const int8_t GM_SIN256[256] = {
    0, 1, 3, 4, 6, 7, 9, 10, 12, 13, 15, 16, 18, 19, 21, 22,
    24, 25, 27, 28, 30, 31, 33, 34, 36, 37, 38, 39, 41, 42, 43, 44,
    45, 46, 47, 48, 49, 50, 51, 52, 53, 53, 54, 55, 56, 56, 57, 58,
    59, 59, 60, 60, 61, 61, 62, 62, 63, 63, 63, 63, 64, 64, 64, 64,
    64, 64, 64, 64, 63, 63, 62, 62, 61, 61, 60, 60, 59, 59, 58, 57,
    56, 56, 55, 54, 53, 52, 51, 50, 49, 48, 47, 46, 45, 44, 43, 42,
    41, 40, 39, 38, 36, 35, 33, 32, 30, 29, 27, 26, 24, 23, 21, 20,
    18, 17, 15, 14, 12, 11, 9, 8, 6, 5, 3, 2, 0, 0, 0, 0,
    0, -1, -3, -4, -6, -7, -9, -10, -12, -13, -15, -16, -18, -19, -21, -22,
    -24, -25, -27, -28, -30, -31, -33, -34, -36, -37, -38, -39, -41, -42, -43, -44,
    -45, -46, -47, -48, -49, -50, -51, -52, -53, -53, -54, -55, -56, -56, -57, -58,
    -59, -59, -60, -60, -61, -61, -62, -62, -63, -63, -63, -63, -64, -64, -64, -64,
    -64, -64, -64, -64, -63, -63, -62, -62, -61, -61, -60, -60, -59, -59, -58, -57,
    -56, -56, -55, -54, -53, -52, -51, -50, -49, -48, -47, -46, -45, -44, -43, -42,
    -41, -40, -39, -38, -36, -35, -33, -32, -30, -29, -27, -26, -24, -23, -21, -20,
    -18, -17, -15, -14, -12, -11, -9, -8, -6, -5, -3, -2, 0, 0, 0, 0,
};
/* the sheet is black at boot; the world itself (float, bounce, rain)
 * is announced by a pixel word, so it needs no colour change. The FX
 * button lays a cellular sheet under the paint instead (see below) */
static const uint8_t GM_BG8[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
static uint8_t gm_bg8[3] = {0, 0, 0};
static uint16_t gm_bg_paper = GM_RGB(0, 0, 0);
static uint32_t gm_now;                                  /* this frame's fm1_ms, for paint + flash */
volatile uint32_t gm_paint_due;                          /* next paint's gate time (core.h) */

/* Performance tracer (default off, zero cost when off): set GM_PERF_TRACE to 1, rebuild, run the emulator
 * with FM1_DUMP=<gm_perf address from nm> for paints/cells/bytes/ticks over a tools/perf_scenario.py scene.
 * Indices: 0 paints, 1 cells composited, 2 blit bytes, 3 paint ticks total, 4 blits, 5 max paint ticks,
 * 6 geomode_frame iterations, 7 scope-draw ticks total. Ticks are TIMER4 (24 MHz). See DESIGN.md. */
#define GM_PERF_TRACE 0
#if GM_PERF_TRACE
volatile uint32_t gm_perf[8];
#define GM_PERF_ADD(i, v) do { gm_perf[i] += (uint32_t)(v); } while (0)
#else
#define GM_PERF_ADD(i, v) do { } while (0)
#endif

uint16_t geomode_paper(void) { return gm_bg_paper; }

static void gm_set_bg(uint32_t mood)
{
    mood %= 3u;
    gm_bg8[0] = GM_BG8[mood][0];
    gm_bg8[1] = GM_BG8[mood][1];
    gm_bg8[2] = GM_BG8[mood][2];
    gm_bg_paper = GM_RGB(gm_bg8[0], gm_bg8[1], gm_bg8[2]);
}

static const int8_t GM_SIN[64] = {
     0,  6, 12, 18, 24, 30, 36, 41, 45, 49, 53, 56, 59, 61, 63, 64,
    64, 63, 61, 59, 56, 53, 49, 45, 41, 36, 30, 24, 18, 12,  6,  0,
     0, -6,-12,-18,-24,-30,-36,-41,-45,-49,-53,-56,-59,-61,-63,-64,
   -64,-63,-61,-59,-56,-53,-49,-45,-41,-36,-30,-24,-18,-12, -6,  0
};
static inline int32_t gm_sin_i(int32_t i) { return GM_SIN[(uint32_t)i & 63u]; }




#define GMV 12u                                          /* vertex slots: 12 for the cross outline, 10 for the circle */
typedef struct {
    int32_t x, y, vx, vy, rad, spin;
    int32_t ymin, ymax;                                    /* vertex Y range (Q4), refreshed by gm_corners: the rasteriser skips whole rows outside it */
    int32_t xmin, xmax;                                    /* vertex X range (Q4), for the paint's dirty columns */
    int32_t sc, scv;                                     /* jelly spring scale, Q8 (256 = true size) */
    int16_t fx, fy;                                      /* movement fractions: the sub-step remainders of vx/vy * mdt / 16, kept so slow blobs move at any turn cadence */
    int32_t orb;                                         /* carousel orbit angle, 1/256 turns */
    uint32_t born, hit, tap_off, touch, trail, life;    /* life: ms from full opacity to gone */
    uint16_t op;                                         /* opacity, Q8: 255 << 8 at birth */
    uint8_t ang, paint, voice, pvoice, live, note, vel, vel0, tapped, quiet, tsnd;   /* pvoice: track sounding the tap (4 after a wall hit); vel0: spawn velocity, vel decays per hit; tsnd: this tapped blob turned its note on (a silent loop/poke blob over a held pitch turned on nothing, so its gate releases nothing) */
    uint8_t pal;                                       /* this spawn's random palette entry (display colour; paint above is only the mixing game) */
    uint8_t nv, dform, orb_ok;                           /* display form drawn for this note's whole life; carousel state */
    int16_t v[GMV][2];
} gm_shape_t;

static gm_shape_t gm[NS];
static uint16_t gm_tint[NS];
static volatile struct { uint8_t note, touched; } gm_vis;

/* one 16-bit mask per shape and cell for the row being drawn */
static uint16_t gm_rowmask[NS][GW];
static uint16_t gm_edge[NS][GW];                            /* per-shape 1 px outline bits (inside pixels with a 4-neighbour outside), stamped by gm_raster_row, drawn black by gm_composite */
/* composited pixels for one row of cells, packed into runs before blitting */
static uint16_t gm_cellpx[GW][SPN] __attribute__((section(".pool")));
/* what was last on screen, per cell: a hash of the masks and tints */
static uint32_t gm_sig[GS] __attribute__((section(".pool")));
/* dirty-row tracking for gm_paint: a row is scanned only if something
 * that can change its pixels moved (a shape's current or last-painted
 * row range, the scope's bounding rows while it is drawn, the word /
 * bar / ticker rows, a CA grid step, or a forced row from a signature
 * clear). Untouched rows keep their pixels and their signatures. */
static int32_t gm_pv_ymin[NS], gm_pv_ymax[NS];           /* each slot's row range at the last paint */
static int32_t gm_pv_xmin[NS], gm_pv_xmax[NS];
static uint8_t gm_pv_live[NS], gm_row_force[GH], gm_dirty_all;
static int16_t gm_clo[GH], gm_chi[GH];                   /* per-row dirty column ranges for this paint */
static void gm_mark_range(uint8_t *dirty, int32_t q4lo, int32_t q4hi, int32_t q4xlo, int32_t q4xhi)
{   /* Q4 box -> dirty cell rows and columns, padded by one cell */
    int32_t lo = (q4lo >> 4) - 1, hi = (q4hi >> 4) + 1, y;
    int32_t cx0 = (q4xlo >> 4) - 1, cx1 = (q4xhi >> 4) + 1;
    if (lo < 0) lo = 0;
    if (hi >= (int32_t)GH) hi = (int32_t)GH - 1;
    if (cx0 < 0) cx0 = 0;
    if (cx1 >= (int32_t)GW) cx1 = (int32_t)GW - 1;
    for (y = lo; y <= hi; y++) {
        dirty[y] = 1;
        if (cx0 < gm_clo[y]) gm_clo[y] = (int16_t)cx0;
        if (cx1 > gm_chi[y]) gm_chi[y] = (int16_t)cx1;
    }
}

/* ---------------- FX sheets ----------------
 * The FX button cycles seven 1D cellular automata as the sheet under
 * the paint: rules 110, 30, 101, 126, 90, 45 and 150 on the GW-cell
 * row, edges wrapped. The sheet breathes on the tempo grid: four
 * rows are born per beat (16 a second at 120 BPM, on the quavers,
 * the same grid as the tempo ticker), whether or not anyone is
 * playing. It used to step on note triggers instead, which made
 * every note and wall hit copy the whole sheet and force a full
 * repaint; on the grid it costs one row step per quaver and only
 * the cells that actually changed repaint (the paint signatures
 * carry each cell's CA bit and row colour). Rows live in a ring
 * (gm_ca_head is the storage slot of screen row 0), so a step
 * writes the new row into the slot the old top row just freed
 * instead of shifting every row.
 * Colour is one 8-bit register, not one ink per mode, and it does not
 * rotate row by row. Setting a new pattern steps it (an FX tap, or a
 * turn of the KNOB 3 rule dial): every row born after that takes the
 * new colour, and rows keep the colour they were born with as they
 * scroll up, so a change grows the sheet over from the bottom. Each
 * row stores its palette index (register % gm_pal_use, worked out
 * once when the row is born), and the register indexes GM_PAL (at
 * the top of the file: one table for the whole toy's colours, sheet,
 * scope and paints alike); live cells are the palette colour itself,
 * dead cells the same colour at a fifth, both precomputed in
 * gm_pal_rgb so the paint loop never divides.
 * KNOB 3 dials the rule itself (0..255, starting at the mode's preset):
 * turning it keeps the last row and computes onwards with the new rule.
 * The same press sets gm_fx_mode (fx.c),
 * and each mode carries one fixed master effect: 1 resonant low-pass,
 * 2 phaser, 3 tape flutter, 4 mild distortion, 5 vowel filter,
 * 6 crush, 7 compressor. At boot the sheet is the plain black of
 * gm_bg8 and no effect rides the master. */
#define GM_CA_WORDS 4u                                   /* 4 x 32 bits >= the cells of a row (120 at SXN=2, 60 at SXN=4) */
static uint32_t gm_ca[GH][GM_CA_WORDS];
static uint32_t gm_ca_rule;                              /* the rule in force now (KNOB 3 dials it) */
static uint8_t gm_ca_on;                                 /* sheet woken by a KNOB 3 twist while the FX mode is off (no effect sounds); cycling FX back to off clears it */
static int gm_ca_active(void)                            /* the sheet shows and scrolls: an FX mode selected, or woken by the rule dial */
{
    return (gm_fx_mode >= 1u && gm_fx_mode <= 7u) || gm_ca_on;
}
static uint32_t gm_ca_head;                              /* storage slot of screen row 0 (the sheet is a ring) */
static uint8_t gm_ca_col[GH];                            /* palette index (0..gm_pal_use-1) per row, born with its row */
static uint8_t gm_ca_reg, gm_ca_init;                    /* colour register for rows born now; steps only when a new pattern/rule is set */
static const uint8_t GM_CA_RULE[7] = {110u, 30u, 101u, 126u, 90u, 45u, 150u};
/* The cycle covers entries 0..gm_pal_use-1 (the darkest tail entries are
 * left out: the ground is black too, so near-black inks would sink).
 * gm_pal_rgb[idx][on] is that entry's colour, dead cells at a fifth. */
static uint8_t gm_pal_rgb[GM_PAL_MAX][2][3];
/* the same colours already packed for the LCD (byte-swapped RGB565),
 * plus the seven paints, the tempo ticker's three shades, and the
 * empty-cell paint signatures: the composite's fast paths and the
 * signature scan's empty-cell shortcut read these instead of
 * recomputing packed colours and hashes per cell */
static uint16_t gm_pal565s[GM_PAL_MAX][2], gm_paint565s[GM_NPAINT + 1u], gm_ticker565s[3][6];   /* [7] = the cross's pale stone */
static uint32_t gm_sig_ca[GM_PAL_MAX][2];
static void gm_pal_cache_init(void)
{
    uint32_t idx, k, p, cls;
    static const uint32_t TICK_PCT[3] = {100u, 55u, 25u};   /* current, passed, to come */
    for (idx = 0; idx < gm_pal_use; idx++) {
        for (k = 0; k < 3u; k++) {
            gm_pal_rgb[idx][1][k] = gm_pal_base[idx][k];
            gm_pal_rgb[idx][0][k] = gm_pal_use == 2u ? 0u : (uint8_t)(((uint32_t)gm_pal_base[idx][k] * 51u) >> 8);   /* dead: a fifth of live (BW: pure black, no greys) */
        }
        gm_pal565s[idx][1] = swap16(GM_RGB(gm_pal_rgb[idx][1][0], gm_pal_rgb[idx][1][1], gm_pal_rgb[idx][1][2]));
        gm_pal565s[idx][0] = swap16(GM_RGB(gm_pal_rgb[idx][0][0], gm_pal_rgb[idx][0][1], gm_pal_rgb[idx][0][2]));
        for (k = 0; k < 2u; k++) {
            uint32_t sig = 2166136261u;                /* an empty cell's signature: base hash, then its CA term */
            sig ^= (((idx << 1) | k) * 0x9E3779B9u);
            gm_sig_ca[idx][k] = sig * 16777619u;
        }
    }
    for (p = 0; p < GM_NPAINT; p++) {
        uint32_t e = gm_paint_pal[p];
        gm_paint565s[p] = swap16(GM_RGB(gm_pal_base[e][0], gm_pal_base[e][1], gm_pal_base[e][2]));
    }
    gm_paint565s[7] = swap16(GM_RGB(gm_pal_base[gm_cross_idx][0], gm_pal_base[gm_cross_idx][1], gm_pal_base[gm_cross_idx][2]));   /* the cross */
    for (cls = 0; cls < 3u; cls++)
        for (p = 0; p < 6u; p++) {
            uint32_t e = gm_paint_pal[p], tp = gm_pal_use == 2u ? 100u : TICK_PCT[cls];   /* BW ticket squares: full black/white, no dim greys */
            gm_ticker565s[cls][p] = swap16(GM_RGB((uint32_t)gm_pal_base[e][0] * tp / 100u,
                                                  (uint32_t)gm_pal_base[e][1] * tp / 100u,
                                                  (uint32_t)gm_pal_base[e][2] * tp / 100u));
        }
}
/* hot-swap the colour scheme (GLO button): rebuild every packed cache
 * from the new table, clamp the sheet's row colours into the new
 * cycle, and repaint the lot */
static void gm_scheme_apply(uint32_t idx)
{
    uint32_t y, p;
    gm_scheme_idx = idx % 4u;
    gm_pal_base = GM_SCHEMES[gm_scheme_idx].pal;
    gm_pal_use = GM_SCHEMES[gm_scheme_idx].use;
    gm_cross_idx = GM_SCHEMES[gm_scheme_idx].cross;
    for (p = 0; p < GM_NPAINT; p++)
        gm_paint_pal[p] = GM_SCHEMES[gm_scheme_idx].paints[p];
    gm_pal_cache_init();
    for (y = 0; y < GH; y++)
        if (gm_ca_col[y] >= gm_pal_use)
            gm_ca_col[y] = (uint8_t)(gm_pal_use - 1u);
    memset(gm_sig, 0, sizeof gm_sig);
    gm_dirty_all = 1;
}
static inline uint32_t gm_ca_srow(uint32_t y)            /* screen row y -> storage slot */
{
    uint32_t r = gm_ca_head + y;
    return r >= GH ? r - GH : r;
}
static inline uint32_t gm_ca_bit(const uint32_t *row, uint32_t x)
{
    return (row[x >> 5] >> (x & 31u)) & 1u;
}
static void gm_ca_step(const uint32_t *in, uint32_t *out, uint32_t rule)
{
    uint32_t x;
    for (x = 0; x < GM_CA_WORDS; x++)
        out[x] = 0;
    for (x = 0; x < GW; x++) {
        uint32_t l = gm_ca_bit(in, x ? x - 1u : GW - 1u), c = gm_ca_bit(in, x);
        uint32_t r = gm_ca_bit(in, x + 1u >= GW ? 0u : x + 1u);
        if ((rule >> ((l << 2) | (c << 1) | r)) & 1u)
            out[x >> 5] |= 1u << (x & 31u);
    }
}
static uint32_t gm_rnd(void);                            /* defined with the shapes below */
static void gm_ca_fill(uint32_t mode)                    /* a fresh sheet: one seed cell, run in */
{
    uint32_t seedx = mode == 1u ? GW / 4u : GW / 2u;     /* seed cell: quarter in for rule 110, centre otherwise */
    uint32_t cur[GM_CA_WORDS] = {0u, 0u, 0u, 0u}, nxt[GM_CA_WORDS], y, i;
    if (mode < 1u || mode > 7u)
        return;
    gm_ca_rule = GM_CA_RULE[mode - 1u];                  /* the dial starts at this mode's preset rule */
    if (!gm_ca_init)
        gm_ca_reg = gm_paint_pal[0];                     /* the first sheet opens in this palette's red, and new rows keep it until the next FX tap steps the register */
    gm_ca_init = 1;
    if (mode == 6u) {                                    /* rule 45: a fresh random seed every tap */
        for (i = 0; i < GM_CA_WORDS; i++)
            cur[i] = ((uint32_t)gm_rnd() << 16) | (uint32_t)gm_rnd();
        cur[GM_CA_WORDS - 1u] &= 0x00FFFFFFu;            /* cells 96..119 live in the top word's low bits */
    } else
        cur[seedx >> 5] |= 1u << (seedx & 31u);
    for (i = GW; i < GM_CA_WORDS * 32u; i++)             /* no live bits past the row's end, at any width */
        cur[i >> 5] &= ~(1u << (i & 31u));
    for (i = 0; i < 110u; i++) {                         /* pre-roll, so the whole sheet is patterned at once */
        gm_ca_step(cur, nxt, gm_ca_rule);
        for (y = 0; y < GM_CA_WORDS; y++)
            cur[y] = nxt[y];
    }
    gm_ca_head = 0;                                      /* the fill writes storage in screen order */
    for (y = 0; y < GH; y++) {
        gm_ca_col[y] = (uint8_t)(gm_pal_use == 2u ? 1u : gm_ca_reg % gm_pal_use);   /* the whole fresh sheet takes the pattern's colour (BW cycle: always white, entry 0 is black) */
        for (i = 0; i < GM_CA_WORDS; i++)
            gm_ca[y][i] = cur[i];
        gm_ca_step(cur, nxt, gm_ca_rule);
        for (i = 0; i < GM_CA_WORDS; i++)
            cur[i] = nxt[i];
    }
    memset(gm_sig, 0, sizeof gm_sig);                    /* every cell repaints over the new sheet */
    gm_dirty_all = 1;
}
static void gm_ca_advance(void)                          /* one grid step: the bottom row births a new one */
{
    uint32_t nxt[GM_CA_WORDS], i;
    if (!gm_ca_active())
        return;
    gm_ca_step(gm_ca[gm_ca_srow(GH - 1u)], nxt, gm_ca_rule);
    /* the ring turns: the slot the old top row occupied becomes the
       new bottom row, and every other row moves up one screen row
       without being copied. No signature clear either: the paint
       signatures carry (row colour, cell bit), so a cell repaints
       only where the pattern under it actually changed. */
    for (i = 0; i < GM_CA_WORDS; i++)
        gm_ca[gm_ca_head][i] = nxt[i];
    gm_ca_col[gm_ca_head] = (uint8_t)(gm_pal_use == 2u ? 1u : gm_ca_reg % gm_pal_use);   /* the new row takes the pattern's colour (no step here; BW: always white) */
    if (++gm_ca_head >= GH)
        gm_ca_head = 0;
    gm_dirty_all = 1;                                    /* every row's sheet bits just changed slot */
}

/* ---------------- spicy pixel words ----------------
 * Short, simple words in a chunky 5x5 pixel font (every glyph the same
 * width, one blank cell between letters), drawn into the
 * composite at the bottom of the screen for a moment at a time, only
 * when a hand turns a knob to change a setting. Blobs doing things on
 * their own never say a word. Words for people just learning to read:
 * FAST, BIG, CAROUSEL and so on. A knob with a range (size, wobble, echo,
 * speed, scale) grows the letters as its value rises, from a small
 * word at the low end to a big one at the high end, through an
 * in-between word on the way (SMALL, MID, BIG). Saying a word clears
 * the signatures of the bottom cells so the paint loop repaints the
 * strip; expiring does the same. gm_word_px() is the topmost layer in
 * gm_composite, over paint and over the Lissajous. */
static const uint8_t GM_FONT[38][5] = {
    {14, 17, 31, 17, 17}, {30, 17, 30, 17, 30}, {14, 17, 16, 17, 14}, {30, 17, 17, 17, 30},   /* A B C D */
    {31, 16, 30, 16, 31}, {31, 16, 30, 16, 16}, {14, 17, 23, 17, 14}, {17, 17, 31, 17, 17},   /* E F G H */
    {31, 4, 4, 4, 31}, {15, 2, 2, 2, 12}, {17, 18, 28, 18, 17}, {16, 16, 16, 16, 31},    /* I J K L */
    {17, 31, 21, 17, 17}, {17, 25, 21, 19, 17}, {14, 17, 17, 17, 14}, {30, 17, 30, 16, 16},    /* M N O P */
    {14, 17, 17, 21, 15}, {30, 17, 30, 20, 18}, {15, 16, 14, 1, 30}, {31, 4, 4, 4, 4},   /* Q R S T */
    {17, 17, 17, 17, 14}, {17, 17, 17, 10, 4}, {17, 17, 21, 31, 10}, {17, 10, 4, 10, 17},      /* U V W X */
    {17, 10, 4, 4, 4}, {31, 2, 4, 8, 31}, {4, 4, 4, 0, 4}, {10, 31, 10, 31, 10},  /* Y Z ! # */
    {14, 17, 17, 17, 14}, {4, 12, 4, 4, 14}, {14, 17, 6, 8, 31}, {30, 1, 14, 1, 30},    /* 0 1 2 3 */
    {18, 22, 31, 2, 2}, {31, 16, 30, 1, 30}, {14, 16, 30, 17, 14}, {31, 1, 2, 4, 4},  /* 4 5 6 7 */
    {14, 17, 14, 17, 14}, {14, 17, 15, 1, 14},                                          /* 8 9 */
};
static const char *gm_word_text;
static uint32_t gm_word_len, gm_word_until, gm_word_w;   /* gm_word_w: the said word's pixel width (no trailing blank cell) */
static uint32_t gm_word_scale = 4;
static uint32_t gm_word_echo, gm_echo_copies;            /* the ECHO word carries a fading trail of copies behind it */
static uint32_t gm_word_pending;                         /* a word said while a CA step's repaint is queued: its debut waits one paint, the sheet never does */
static uint32_t gm_bar_until, gm_bar_val;                /* KNOB 1's wordless intensity bar (0..127) */
static int32_t gm_word_x0, gm_word_y0 = 200;

static void gm_word_invalidate(void)
{
    uint32_t x, y;
    for (y = GH - 40u; y < GH; y++) {                      /* the bottom strip, where words live */
        gm_row_force[y] = 1;                             /* (and the paint must visit these rows) */
        for (x = 0; x < GW; x++)
            gm_sig[y * GW + x] = 0;
    }
}

static uint32_t gm_ca_k;                               /* CA step index (defined with gm_ca_tick below) */
static uint32_t gm_ca_due_ms(uint32_t k, uint32_t rate);
static void gm_say_scale(const char *w, uint32_t scale)
{
    uint32_t len = 0, maxs;
    while (w[len])
        len++;
    if (!len)
        return;
    maxs = 224u / (len * 6u - 1u);                         /* the widest that still fits the sheet (six cells a letter, no trailing blank) */
    if (scale > maxs)
        scale = maxs;
    if (!scale)
        scale = 1;
    gm_word_text = w;
    gm_word_len = len;
    gm_word_w = (len * 6u - 1u) * scale;
    gm_word_echo = 0;                                    /* a plain say carries no trail */
    gm_word_until = gm_now + 1500u;
    gm_word_scale = scale;
    gm_word_x0 = (240 - (int32_t)gm_word_w) / 2;
    gm_word_y0 = 240 - 12 - (int32_t)(5u * scale);         /* bottom-anchored, 12 px off the edge */
    {   /* debut after a queued/imminent CA step's repaint, not on it: defer when a step repaint is already
           queued, or the next step falls due within the coming paint's interval */
        uint32_t bpm = gm_bpm_pub ? gm_bpm_pub : 120u;   /* gm_ctl itself is defined further down; the published bpm is the same number */
        int32_t due_in = (int32_t)(gm_ca_due_ms(gm_ca_k, bpm * 6u) - gm_now);
        if (gm_dirty_all || (gm_ca_active() && due_in >= 0 && due_in <= 16))
            gm_word_pending = 1u;
        else
            gm_word_invalidate();
    }
}

/* every word at a comfortable fixed size by length: the letters never
 * grow or shrink with a knob's value (PENTA is not smaller than DORIAN;
 * a scale name carries no amount) */
static void gm_say(const char *w)
{
    uint32_t len = 0;
    while (w[len])
        len++;
    gm_say_scale(w, len <= 3u ? 4u : len <= 6u ? 3u : 2u);   /* smaller words at the half resolution */
}

void geomode_say(const char *w) { gm_say(w); }   /* main.c: the UBOOT countdown and its cancel */

/* the echo knob's word: ECHO with copies of itself trailing off
 * down-left, more copies the more echo is dialled in */
static void gm_say_echo(const char *w, uint32_t copies)
{
    gm_say(w);
    gm_word_echo = 1;
    gm_echo_copies = copies > 4u ? 4u : copies;          /* 0..4 trail copies */
}

static int gm_word_px_at(int32_t px, int32_t py, int32_t x0, int32_t y0)
{
    int32_t lx, ly;
    uint32_t adv, ci, col, row, gi;
    char c;
    if (!gm_word_text || gm_now >= gm_word_until)
        return 0;
    lx = px - x0;
    ly = py - y0;
    if (lx < 0 || ly < 0)
        return 0;
    adv = 6u * gm_word_scale;
    if ((uint32_t)ly >= 5u * gm_word_scale || (uint32_t)lx >= (int32_t)gm_word_w)   /* outside the word's box: no divisions */
        return 0;
    ci = (uint32_t)lx / adv;
    if (ci >= gm_word_len)
        return 0;
    col = ((uint32_t)lx % adv) / gm_word_scale;
    row = (uint32_t)ly / gm_word_scale;
    if (col > 4u || row > 4u)
        return 0;
    c = gm_word_text[ci];
    if (c == ' ')
        return 0;
    gi = c == '!' ? 26u : c == '#' ? 27u : (c >= 'A' && c <= 'Z') ? (uint32_t)(c - 'A') :
         (c >= '0' && c <= '9') ? 28u + (uint32_t)(c - '0') : 38u;
    if (gi > 37u)
        return 0;
    return (GM_FONT[gi][row] >> (4u - col)) & 1u;
}
static int gm_word_px(int32_t px, int32_t py) { return gm_word_px_at(px, py, gm_word_x0, gm_word_y0); }

/* the word's brightness at a pixel: full for the word itself, and for
 * an echo word a trail of copies drifting down-left, each fainter,
 * the count set by how much echo is dialled in */
static uint32_t gm_word_val(int32_t px, int32_t py)
{
    static const uint8_t ECHO_BRIGHT[4] = {170u, 120u, 75u, 40u};
    uint32_t v = gm_word_px(px, py) ? 255u : 0u, i;
    if (gm_pal_use == 2u)
        return v;   /* BW: no grey echo trails, just black and white */
    if (gm_word_echo) {
        for (i = 1; i <= gm_echo_copies; i++) {
            if (gm_word_px_at(px + 6 * (int32_t)i, py - 3 * (int32_t)i, gm_word_x0, gm_word_y0) && ECHO_BRIGHT[i - 1] > v)
                v = ECHO_BRIGHT[i - 1];
        }
    }
    return v;
}

/* the white scope: one bit per point, the whole screen. GM_SC_HALF
 * draws it at half resolution (one bit per 2x2 cell, so the line is a
 * chunky 2 px wide and the bitmap is a quarter the size); set it to 0
 * for the original full-resolution 240x240 line. Coordinates handed
 * to gm_scope_set are in the bitmap's own units either way. */
#define GM_SC_HALF 0
#if GM_SC_HALF
#define LISS_H GH
#define LISS_BPR ((GW + 7u) / 8u)
#define GM_SC_W GW
#else
#define LISS_H 240u
#define LISS_BPR 30u
#define GM_SC_W 240u
#endif
static uint8_t gm_scope[LISS_H][LISS_BPR] __attribute__((section(".pool")));
static uint32_t gm_liss_seen;
static uint8_t gm_scope_lum = 2;
static uint8_t gm_scope_prev_lum;                        /* last paint's lum, so a fading line's rows repaint once more */

static int32_t gm_sc_x0, gm_sc_y0, gm_sc_x1, gm_sc_y1;  /* the drawn line's bounding box (dirty rows) */
static int16_t gm_sc_rowx0[GH], gm_sc_rowx1[GH];        /* per cell-row: the line's column range there (dirty columns) */
/* last frame's box and row ranges: wherever the line was last frame
 * must repaint too, or a contracting figure leaves its outer rings
 * standing on the sheet (they would linger until the CA tick wiped
 * them, and forever with the sheet off) */
static int32_t gm_sc_p_y0 = 240, gm_sc_p_y1 = -1;
static int16_t gm_sc_prowx0[GH], gm_sc_prowx1[GH];
static inline void gm_scope_set(int32_t x, int32_t y)
{
    uint32_t r, c;
    if ((uint32_t)x >= GM_SC_W || (uint32_t)y >= LISS_H)
        return;
    gm_scope[y][(uint32_t)x >> 3] |= (uint8_t)(1u << ((uint32_t)x & 7u));
    if (x < gm_sc_x0) gm_sc_x0 = x;
    if (x > gm_sc_x1) gm_sc_x1 = x;
    if (y < gm_sc_y0) gm_sc_y0 = y;
    if (y > gm_sc_y1) gm_sc_y1 = y;
#if GM_SC_HALF
    r = (uint32_t)y;
    c = (uint32_t)x;
#else
    r = (uint32_t)y / SXN;
    c = (uint32_t)x / SXN;
#endif
    if ((int16_t)c < gm_sc_rowx0[r]) gm_sc_rowx0[r] = (int16_t)c;
    if ((int16_t)c > gm_sc_rowx1[r]) gm_sc_rowx1[r] = (int16_t)c;
}

static void gm_scope_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    /* fixed-point DDA: one division per segment instead of two per
       pixel (the old per-pixel dx*i/n). A pixel can land 1 px off
       the exact line now and then; on a glowing curve nobody sees it. */
    int32_t dx = x1 - x0, dy = y1 - y0;
    uint32_t n = (uint32_t)(dx < 0 ? -dx : dx);
    uint32_t m = (uint32_t)(dy < 0 ? -dy : dy), i;
    int32_t ax, ay, stepx, stepy;
    if (m > n) n = m;
    if (!n) { gm_scope_set(x0, y0); return; }
    stepx = (dx << 8) / (int32_t)n;
    stepy = (dy << 8) / (int32_t)n;
    ax = x0 << 8;
    ay = y0 << 8;
    for (i = 0; i <= n; i++) {
        gm_scope_set(ax >> 8, ay >> 8);
        if (gm_scope_lum == 3u)
            gm_scope_set((ax >> 8) + 1, ay >> 8);     /* a bolder line when the output is loud */
        ax += stepx;
        ay += stepy;
    }
}

static uint16_t gm_scope_cell(uint32_t cx, uint32_t cy)
{
#if GM_SC_HALF
    /* one bit per cell: a lit cell lights every sub-pixel in it */
    if (cy >= GH)
        return 0;
    return ((gm_scope[cy][cx >> 3] >> (cx & 7u)) & 1u) ? (uint16_t)(SPN >= 16u ? 0xFFFFu : ((1u << SPN) - 1u)) : 0u;
#else
    /* full-resolution bitmap. At SXN=4 a cell's four pixel columns are
       one nibble of one byte per row: four loads folded into the mask
       (sub-pixel bit k = sy*4+sx, the nibble's bit sx at sy*4+sx). At
       other SXN gather bit by bit (correct, just slower). */
    if (cy >= GH)
        return 0;
#if SXN == 4
    {
        uint32_t sy, sh = (cx & 1u) * 4u;
        uint16_t m = 0;
        for (sy = 0; sy < 4u; sy++)
            m |= (uint16_t)(((gm_scope[cy * 4u + sy][cx >> 1] >> sh) & 15u) << (sy * 4u));
        return m;
    }
#else
    {
        uint32_t k;
        uint16_t m = 0;
        for (k = 0; k < SPN; k++) {
            uint32_t px = cx * SXN + (k & (SXN - 1u)), py = cy * SXN + (k / SXN);
            if ((gm_scope[py][px >> 3] >> (px & 7u)) & 1u)
                m |= (uint16_t)(1u << k);
        }
        return m;
    }
#endif
#endif
}

/* The curve comes from a small DFT of the master, not from raw samples.
 * Eight harmonics are evaluated at 64 display angles, so high bells give a
 * detailed but smooth figure instead of aliased spikes. No float, no atan. */
#define LISS_K 6u
#define LISS_PTS 256u
#define LISS_W 1024u                                     /* averaging window (rollback: pre-smooth3 bak) */
/* sine with half-table-step interpolation, q in 1/128 turns */
static inline int32_t gm_sin_h(int32_t q)
{
    int32_t a = gm_sin_i(q >> 1), b = gm_sin_i((q >> 1) + 1);
    return a + ((b - a) * (q & 1)) / 2;
}
/* sine in 1/256 turns is GM_SIN256 now (tabulated above, and used for
 * both the decimated DFT bins and the 256 display points) */
static int32_t gm_sx[LISS_PTS], gm_sy[LISS_PTS];
static int16_t gm_liss_avg[LISS_W / 4u];                 /* the master window, block-averaged by 4 for the DFT */
static int32_t gm_re[LISS_K + 1u], gm_im[LISS_K + 1u];
static const uint8_t GM_HW[LISS_K + 1u] = {0u, 255u, 218u, 179u, 154u, 128u, 115u};
#define GM_FIXED_SCALE 14                                /* tenths of a Q12 unit: gain floor 0.35x at the lowest key (low notes draw big) */
static int32_t gm_scope_scale = GM_FIXED_SCALE;        /* in tenths, moves toward the key-average target */
/* Rolling window of the last 3 manually triggered keys (0..26). The
 * Lissajous gain targets 0.35x at the lowest key and 10.0x at the highest
 * (in tenths of the old base unit: 14..400), from their weighted average
 * (weights 1:2:3, newest heaviest, so a leap to a high key pulls the
 * scale with it at once), so high notes (which draw small at fixed gain)
 * get more detail. Auto-rain never enters it. */
static uint8_t gm_key_hist[3];
static uint32_t gm_key_hist_n;
static void gm_key_hist_push(uint32_t k)
{
    gm_key_hist[0] = gm_key_hist[1];
    gm_key_hist[1] = gm_key_hist[2];
    gm_key_hist[2] = (uint8_t)(k > 26u ? 26u : k);
    if (gm_key_hist_n < 3u)
        gm_key_hist_n++;
}
/* Rolling window of the last 5 pitches a hand played (MIDI notes): BOUNCE
 * retriggers anchor their I/V to the lowest note the hand is holding, or
 * failing that to the most recent note here, so wall echoes harmonize
 * with what the player is playing instead of only KNOB 4's root. */
static uint8_t gm_anchor_hist[5];
static uint32_t gm_anchor_n;
static void gm_anchor_push(uint32_t note)
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        gm_anchor_hist[i] = gm_anchor_hist[i + 1u];
    gm_anchor_hist[4] = (uint8_t)(note > 127u ? 127u : note);
    if (gm_anchor_n < 5u)
        gm_anchor_n++;
}
static int32_t gm_key_scale_target(void)
{
    uint32_t sum = 0, wsum = 0, i;
    if (!gm_key_hist_n)
        return GM_FIXED_SCALE;
    /* weighted average, biased to the most recent key: the valid entries
     * (oldest..newest in hist[3-n .. 2]) carry weights 1, 2, 3 */
    for (i = 0; i < gm_key_hist_n; i++) {
        uint32_t w = i + 1u;
        sum += (uint32_t)gm_key_hist[3u - gm_key_hist_n + i] * w;
        wsum += w;
    }
    /* weighted average key (Q8) -> tenths 14 + avg*386/26, i.e. 0.35x..10.0x of the old base */
    return GM_FIXED_SCALE + (int32_t)(((sum << 8) / wsum) * 386u / (26u * 256u));
}
static uint32_t gm_scope_phase;
static uint32_t gm_level_smooth;                         /* smoothed level for brightness thresholds */

static void gm_scope_draw(void)
{
    uint32_t w = liss_w, n = w - gm_liss_seen, k, j, s, shift = n;
    uint32_t raw = 0;
    int32_t px = 0, py = 0;
    memset(gm_scope, 0, sizeof gm_scope);
    gm_sc_p_y0 = gm_sc_y0;                               /* last frame's footprint, kept for the dirty union */
    gm_sc_p_y1 = gm_sc_y1;
    {   uint32_t ri;
        for (ri = 0; ri < GH; ri++) {
            gm_sc_prowx0[ri] = gm_sc_rowx0[ri];
            gm_sc_prowx1[ri] = gm_sc_rowx1[ri];
            gm_sc_rowx0[ri] = (int16_t)GW;
            gm_sc_rowx1[ri] = -1;
        }
    }
    gm_sc_x0 = gm_sc_y0 = (int32_t)GM_SC_W;
    gm_sc_x1 = gm_sc_y1 = -1;
    if (n > LISS_N) { gm_liss_seen = w - LISS_N; n = LISS_N; }
    gm_liss_seen = w;
    if (n < 2u)
        return;
    /* Bin sums over the last LISS_W master samples, decimated by 4:
     * bins 1..6 of a 1024 window at 44.1 kHz sit at 43..258 Hz, so the
     * signal only has to be sampled at 256 points (each the average of
     * 4 consecutive master samples, itself a tidy little low-pass) to
     * get the same bins. The within-block phase spread at bin 6 is a
     * few hundredths of a radian, invisible in the figure. This reads
     * the window once instead of six times, and the inner loop is a
     * table lookup and a multiply instead of two interpolated sines. */
    {
        uint32_t idx = w - LISS_W, b = 0;
        int32_t acc = 0;
        for (j = 0; j < LISS_W; j++) {
            int32_t v = liss_m[idx & (LISS_N - 1u)];
            idx++;
            raw += (uint32_t)(v < 0 ? -v : v);
            acc += v;
            if ((j & 3u) == 3u) {
                gm_liss_avg[b++] = (int16_t)(acc >> 2);
                acc = 0;
            }
        }
    }
    for (k = 1; k <= LISS_K; k++) {
        int32_t re = 0, im = 0;
        uint32_t b, ang = 0;
        for (b = 0; b < LISS_W / 4u; b++) {
            int32_t v = gm_liss_avg[b];
            re += v * GM_SIN256[(ang + 64u) & 255u];
            im += v * GM_SIN256[ang];
            ang = (ang + k) & 255u;                    /* bin k over 256 blocks: k steps of 1/256 turn */
        }
        {
            int32_t tr = (re / 2048 * GM_HW[k]) >> 8;   /* /2048: 256 bin terms at the old 1024-window scale */
            int32_t ti = (im / 2048 * GM_HW[k]) >> 8;
            /* the window slides by `shift` samples; undo that phase so a steady
               note holds still instead of spinning between frames */
            uint32_t ai = (k * shift * 128u / LISS_W) & 127u;
            int32_t c = gm_sin_h((int32_t)ai + 32), sn = gm_sin_h((int32_t)ai);
            int32_t rr = (tr * c + ti * sn) / 64;
            int32_t ri = (ti * c - tr * sn) / 64;
            gm_re[k] += (rr - gm_re[k]) >> 4;          /* one-pole 1/16, twice a frame count: the scope redraws every other paint (below), so the time constant stays */
            gm_im[k] += (ri - gm_im[k]) >> 4;
        }
    }
    {   /* gain follows the rolling 3-key average (0.35x..10.0x), easing a
         * quarter of the way per frame so a new key glides the size
         * instead of popping it */
        int32_t target = gm_key_scale_target(), diff = target - gm_scope_scale;
        int32_t step = diff >> 2;
        if (diff && !step)
            step = diff > 0 ? 1 : -1;
        gm_scope_scale += step;
    }
    {   /* gate on the smoothed input: a quiet tail must not be auto-scaled
         * back up, and brightness must not pop frame to frame */
        uint32_t level = raw / LISS_W;
        gm_level_smooth = (uint32_t)((int32_t)gm_level_smooth + (((int32_t)level - (int32_t)gm_level_smooth) >> 3));
        gm_scope_lum = (uint8_t)(gm_level_smooth > 200u ? 3u : gm_level_smooth > 80u ? 2u : gm_level_smooth > 24u ? 1u : 0u);
        if (level < 24u) {
            for (k = 1; k <= LISS_K; k++) {
                gm_re[k] -= gm_re[k] >> 4;
                gm_im[k] -= gm_im[k] >> 4;
            }
        }
    }
    if (!gm_scope_lum)
        return;                                        /* inaudible: the bitmap stays blank and no cell reads it */
    /* evaluate the harmonic sum at display resolution, one point per angle
     * (256 points, angles in 1/256 turns; the orbit phase still steps every
     * 32 ms as before, just doubled into the finer units) */
    gm_scope_phase = (gm_now >> 5) & 127u;             /* slow orbit, tied to time not frame count (gm_now: the splash's synthetic clock too) */
    for (s = 0; s < LISS_PTS; s++) {
        int32_t x = 0, y = 0;
        for (k = 1; k <= LISS_K; k++) {
            int32_t q = (int32_t)(s * k) & 255;
            int32_t b = (q + (int32_t)(gm_scope_phase << 1)) & 255;  /* the phasing delay turns */
            x += gm_re[k] * GM_SIN256[(q + 64) & 255] - gm_im[k] * GM_SIN256[q];
            y += gm_re[k] * GM_SIN256[(b + 64) & 255] - gm_im[k] * GM_SIN256[b];
        }
        gm_sx[s] = x;
        gm_sy[s] = y;
    }
    if (gm_scope_scale < 1) gm_scope_scale = 1;
    {
        int32_t x0 = 0, y0 = 0;
        for (s = 0; s < LISS_PTS; s++) {
            /* tenths of a Q12 unit, then a radial soft clamp: low
               fundamentals draw huge, and no figure may leave the
               sheet. The octagonal radius (max + min/2 >= the true
               radius) needs no sqrt and never under-clamps. */
            int32_t dx = (gm_sx[s] * gm_scope_scale) / 40960;
            int32_t dy = (gm_sy[s] * gm_scope_scale) / 40960;
            int32_t ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            int32_t am = ax > ay ? ax : ay, an = ax > ay ? ay : ax;
            int32_t rr = am + (an >> 1);
            if (rr > 112) {
                dx = dx * 112 / rr;
                dy = dy * 112 / rr;
            }
            int32_t x = 120 + dx;
            int32_t y = 120 - dy;
#if GM_SC_HALF
            x /= (int32_t)SXN;                           /* plot the same 240-space points into the cell bitmap */
            y /= (int32_t)SXN;
#endif
            if (s)
                gm_scope_line(px, py, x, y);
            else {
                x0 = x;
                y0 = y;
            }
            px = x; py = y;
        }
        gm_scope_line(px, py, x0, y0);                 /* close the loop: the last point joins the first */
    }
}

static uint32_t gm_rnd_s = 0x13572468u;
static uint32_t gm_rnd(void) { gm_rnd_s = gm_rnd_s * 1664525u + 1013904223u; return gm_rnd_s >> 16; }

static struct {
    int8_t trans;
    uint16_t tempo;                                      /* Q8 speed scale, derived from bpm (120 = 256) */
    uint16_t bpm;                                        /* 40..240 (SELECT); REC loop is one bar of it */
    uint16_t tap;                                        /* gate length of a wall-hit note, ms */
    uint8_t decay;                                       /* fixed lifetime setting */
    uint8_t scale;                                       /* SCL button's scale index */
    int8_t root;                                         /* -5..+6 root offset (KNOB 4; 0 = C at boot) */
    uint8_t wob;                                         /* fixed jelly wobble + chorus */
    uint8_t echo;                                        /* KNOB 2: echo ghosts + delay amount */
    int16_t size;                                        /* percent: blob size, locked at 40 */
    uint8_t mood;                                        /* 0 carousel, 1 bounce, 2 none (ALGORITHM) */
    uint8_t family;                                      /* 0..3 sound paints (PRESETS) */
    uint8_t freeze, hold_level, flip, auto_on, seq_on, arp_mode;   /* hold_level: SAVE's frozen-chord volume 0 high, 1 med, 2 low */     /* arp_mode: 0 off, 1 up, 2 down, 3 up/down, 4 random (ARP button cycles); seq_on: 0 off, 1 beat, 2 bossa (SEQ cycles) */
    uint8_t env_mode;                                    /* ENV button: 0 off (family envelope), 1 staccato, 2 mid, 3 open */
    uint32_t wiggle_until, last_hand, next_auto;
} gm_ctl;
static uint32_t gm_wob_amp(void)
{
    return (uint32_t)gm_ctl.wob * 3u / 4u;               /* fixed jelly amount: no knob, no burst */
}
#define GM_HIT_GAP 140u                                  /* shortest gap between any two wall notes */
#define GM_SHAPE_GAP 500u                                /* one shape cannot retrigger faster than this */
static uint32_t gm_next_hit;

static uint32_t gm_harmonize(uint32_t note);             /* defined with the keys below */
static int gm_note_held(uint32_t note);                  /* hand-held or SAVE-frozen pitch (defined below) */
static int gm_frozen_pitch(uint32_t note);

/* Note on/off from this (frame) thread is queued to the audio block
 * instead of touching voice state directly. Calling the note functions
 * from here used to rewrite voices' phases, filters and envelopes
 * while the audio ISR rendered those same voices, and the torn updates
 * came out as loud clicks on the hardware whenever several notes
 * landed together (hand + loop + wall retrigger + kick). The queue is
 * single-producer (frame) / single-consumer (audio block, drained at
 * the top of mix_block via gm_drain_events), one packed word per event,
 * dropped only if 128 events pile up inside one ~3 ms block. */
#define GM_EVQ_N 128u
static volatile uint32_t gm_evq[GM_EVQ_N];
static volatile uint32_t gm_evq_head, gm_evq_tail;
static void gm_q_push(uint32_t track, uint32_t note, uint32_t vel, uint32_t on)
{
    uint32_t h = gm_evq_head;
    if (h - gm_evq_tail >= GM_EVQ_N)
        return;                                          /* full: drop (needs a storm of notes in one block) */
    gm_evq[h & (GM_EVQ_N - 1u)] = (on << 31) | (track << 24) | (note << 16) | vel;
    RING_PUBLISH();
    gm_evq_head = h + 1u;
}
static void gm_q_on(track_t *t, uint32_t note, uint32_t vel) { gm_q_push((uint32_t)(t - trk), note, vel, 1u); }
static void gm_q_off(track_t *t, uint32_t note) { gm_q_push((uint32_t)(t - trk), note, 0u, 0u); }
void gm_drain_events(void)                               /* audio thread: apply the frame thread's notes before rendering */
{
    uint32_t t = gm_evq_tail;
    while (t != gm_evq_head) {
        uint32_t e = gm_evq[t & (GM_EVQ_N - 1u)];
        t++;
        if (e & 0x80000000u)
            input_on(&trk[(e >> 24) & 7u], (e >> 16) & 127u, e & 255u);
        else
            input_off(&trk[(e >> 24) & 7u], (e >> 16) & 127u);
    }
    gm_evq_tail = t;
}

/* one short sounded blip with no blob of its own (merges, feeds, tricks) */
static struct { uint8_t track, note, on; uint32_t off; } gm_blip;
static void gm_blip_play(uint32_t track, uint32_t note, uint32_t vel, uint32_t ms)
{
    if (note < 1u)
        note = 1u;
    if (note > 127u)
        note = 127u;
    note = gm_harmonize(note);                           /* sparkles stay in harmony with the player too */
    if (gm_note_held(note))
        return;                                        /* already ringing from a hand or the frozen chord: a sparkle here would only cut/retrigger it */
    if (gm_blip.on && !(gm_blip.track == 4u && gm_frozen_pitch(gm_blip.note)))
        gm_q_off(&trk[gm_blip.track], gm_blip.note);       /* (a frozen pitch's voice on track 4 is the layer's now) */
    gm_q_on(&trk[track], note, vel);
    gm_blip.track = (uint8_t)track;
    gm_blip.note = (uint8_t)note;
    gm_blip.on = 1u;
    gm_blip.off = gm_now + ms;
}

/* REC loop: tap REC to record two bars of keys, tap again to loop it.
 * Two bars at the SELECT bpm: 8 beats, so 120 bpm loops in 4 seconds,
 * 60 bpm in 8 seconds. Tap REC while it loops to record a new pass. */
static uint32_t gm_loop_ms(void)
{
    uint32_t bpm = gm_ctl.bpm ? gm_ctl.bpm : 120u;
    return 480000u / bpm;
}

/* Tempo ticker: eight 2 px squares along the bottom edge, one per quaver
 * (eighth note) of the bar, in the blob paint colours. It free-runs on
 * fm1_ms at the SELECT bpm, always looping, whether or not REC is on:
 * tap REC when the first square lights and the loop starts on the bar.
 * The current quaver is full colour, ones already passed this bar are
 * dimmed to 55%, ones still to come to 25%. */
#define GM_TEMPO_N 8u
static uint32_t gm_tempo_idx;
static void gm_arp_step(void);                         /* defined with the keys below */
static void gm_tempo_poll(void)
{
    static uint32_t last = 0xFFFFFFFFu;
    uint32_t bar = 240000u / (gm_ctl.bpm ? gm_ctl.bpm : 120u);   /* the ticker ticks one bar, whatever the loop's length */
    uint32_t idx = bar ? (gm_now % bar) * GM_TEMPO_N / bar : 0u;
    gm_tempo_idx = idx;
    if (idx != last) {
        uint32_t x;
        for (x = 0; x < GW; x++)
            gm_sig[(GH - 1u) * GW + x] = 0;
        last = idx;
        if (gm_ctl.arp_mode)
            gm_arp_step();                               /* one arpeggio note per quaver, on the ticker's grid */
    }
}
/* The CA sheet's rows are born on the same absolute tempo grid as the
 * ticker: six per beat (one per dotted quaver), 24 a second at 120 BPM.
 * Boundaries are counted by index (k) at the current rate, not by
 * chaining floored millisecond times, and a SELECT turn re-grids the
 * next boundary at once. While no sheet is up the index just follows
 * the clock, so entering FX mode starts on the next step. */
static uint32_t gm_ca_bpm_seen;                        /* (gm_ca_k itself is declared up with the words, for gm_say_scale's deferral test) */
static uint32_t gm_ca_due_ms(uint32_t k, uint32_t rate)  /* ms of boundary k, 32-bit decomposed like the kick grid */
{
    return (k / rate) * 60000u + ((k % rate) * 60000u) / rate;
}
static uint32_t gm_ca_k_after(uint32_t now, uint32_t rate)   /* first boundary index strictly after now */
{
    uint32_t a = now / 60000u, b = now % 60000u;
    return a * rate + (b * rate) / 60000u + 1u;
}
static void gm_ca_tick(uint32_t now)
{
    uint32_t bpm = gm_ctl.bpm ? gm_ctl.bpm : 120u, rate = bpm * 6u, guard = 0;
    if (!gm_ca_active() || bpm != gm_ca_bpm_seen) {
        gm_ca_bpm_seen = bpm;                            /* (re)grid: the next row falls on the next step */
        gm_ca_k = gm_ca_k_after(now, rate);
        return;
    }
    while ((int32_t)(now - gm_ca_due_ms(gm_ca_k, rate)) >= 0 && guard++ < 8u) {
        gm_ca_advance();                                 /* one row per semiquaver, whatever the hands are doing */
        gm_ca_k++;
    }
    if ((int32_t)(now - gm_ca_due_ms(gm_ca_k, rate)) >= 0)
        gm_ca_k = gm_ca_k_after(now, rate);              /* a long stall: drop the missed rows rather than burst them */
}
#define GM_LOOP_MAX 64u
static struct { uint16_t t; uint16_t len; uint8_t k; } gm_loop[GM_LOOP_MAX];   /* len: held ms at the recording tempo (0 = still held) */
static uint32_t gm_gate_ms;                            /* loop playback: gate for the next tapped trigger (0 = the usual tap) */
static uint8_t gm_loop_n, gm_loop_state;                 /* 0 off, 1 recording, 2 playing, 3 paused (PLAY) */
static uint32_t gm_loop_start, gm_loop_next;
static uint16_t gm_loop_pos;
/* SEQ kick timing: beats fall on the absolute tempo grid (the same
 * phase as the tempo ticker), never on whenever SEQ was pressed, and
 * the due time is published for fx.c to fire in the audio block the
 * moment it falls due — the main loop's ~15 ms cadence must not be
 * allowed to quantise the kick (that jitter was the sloppiness). */
volatile uint32_t gm_kick_due = 0xFFFFFFFFu;             /* next grid beat (fm1_ms); fx.c consumes it */
static uint32_t gm_kick_bpm_seen;                        /* bpm the publisher last saw: a change skips the upcoming kick (below) */
static uint32_t gm_kick_hold;                           /* 1 while a post-tempo-change skip holds its published due */
/* the bossa kick pattern over two bars: the 16 steps read as quavers, hits at semiquavers 0, 6, 12, 20, 24 */
#define GM_BOSSA_MASK 0x01101041u
static uint32_t gm_kick_next_due(uint32_t now)           /* first kick boundary strictly after now, exact to the SELECT bpm:
                                                            every beat in mode 1, the next bossa-pattern semiquaver in mode 2 */
{
    uint32_t bpm = gm_ctl.bpm ? gm_ctl.bpm : 120u;
    uint32_t rate = gm_ctl.seq_on == 2u ? bpm * 4u : bpm;
    uint32_t a = now / 60000u, b = now % 60000u;         /* 32-bit decomposition: now*rate would overflow, and */
    uint32_t k = a * rate + (b * rate) / 60000u + 1u;    /* the 64-bit div helper is not linked in this build */
    if (gm_ctl.seq_on == 2u)
        while (!((GM_BOSSA_MASK >> (k & 31u)) & 1u))
            k++;
    return (k / rate) * 60000u + ((k % rate) * 60000u) / rate;
}
static uint16_t gm_loop_bpm;                             /* SELECT bpm when the recording was made */
static uint32_t gm_loop_ref_ms(void)                     /* two bars at the recording tempo */
{
    uint32_t bpm = gm_loop_bpm ? gm_loop_bpm : (gm_ctl.bpm ? gm_ctl.bpm : 120u);
    return 480000u / bpm;
}
static uint32_t gm_loop_at(uint32_t pos)                 /* event pos's ms offset, scaled to the SELECT bpm now */
{
    uint32_t ref = gm_loop_bpm ? gm_loop_bpm : (gm_ctl.bpm ? gm_ctl.bpm : 120u);
    uint32_t cur = gm_ctl.bpm ? gm_ctl.bpm : 120u;
    return (uint32_t)gm_loop[pos].t * ref / cur;         /* stored t is ms at the recording tempo: */
}                                                        /* turning SELECT hastens/slows the whole loop */
static uint32_t gm_loop_len_at(uint32_t pos)             /* event pos's held length, scaled likewise */
{
    uint32_t ref = gm_loop_bpm ? gm_loop_bpm : (gm_ctl.bpm ? gm_ctl.bpm : 120u);
    uint32_t cur = gm_ctl.bpm ? gm_ctl.bpm : 120u;
    return (uint32_t)gm_loop[pos].len * ref / cur;
}
static void gm_loop_finish(void)                         /* barline cutoff: notes still held run to the bar's end */
{
    uint32_t i, bar = gm_loop_ref_ms();
    for (i = 0; i < gm_loop_n; i++)
        if (!gm_loop[i].len) {
            uint32_t room = bar > gm_loop[i].t ? bar - gm_loop[i].t : 0u;
            gm_loop[i].len = (uint16_t)(room ? room : 1u);
        }
}

/* EDIT's stored sequence: a random walk on the quaver grid, written in
 * the REC loop's own event shape (t/len in ms at the tempo now), so
 * playback, SELECT scaling and the arpeggio all treat it like a hand's
 * recording. Nine to thirteen notes over the two bars, the first always
 * on the downbeat, lengths of one to three quavers, an occasional harmony
 * note a fifth (in keys) either way at the same instant. */
static void gm_loop_randomize(void)
{
    static const int8_t GM_WALK[9] = {-4, -2, -1, -1, 0, 1, 1, 2, 4};
    uint32_t bar = gm_loop_ms(), step = bar / 16u, slots[16], count, i, key, n = 0;
    if (!step)
        step = 1;
    gm_rnd_s ^= fm1_ms ^ (fm1_ms << 13) ^ 0x9E3779B9u;   /* seed with the clock, so every press differs */
    count = 9u + gm_rnd() % 5u;                          /* 9..13 notes over two bars */
    slots[0] = 0;                                        /* the downbeat always sounds */
    for (i = 0; i < 15u; i++)
        slots[1u + i] = i + 1u;
    for (i = 1u; i < count; i++) {                       /* shuffle slots 1..15, take the rest */
        uint32_t j = i + gm_rnd() % (16u - i), tmp = slots[i];
        slots[i] = slots[j];
        slots[j] = tmp;
    }
    for (i = 1u; i < count; i++)                         /* ascending, like a recording */
        while (i > 1u && slots[i] < slots[i - 1u]) {
            uint32_t tmp = slots[i];
            slots[i] = slots[i - 1u];
            slots[i - 1u] = tmp;
            i--;
        }
    key = 8u + gm_rnd() % 12u;                           /* start near the middle keys */
    for (i = 0; i < count; i++) {
        uint32_t slot = slots[i], len_slots = 1u, r = gm_rnd() % 10u, t = slot * step, len;
        int32_t hk;
        if (n)
            key = (uint32_t)clamp((int32_t)key + GM_WALK[gm_rnd() % 9u], 0, 26);
        if (key < 3u)                                    /* stay off the very bottom keys */
            key += 2u;
        if (key > 23u)
            key -= 2u;
        if (r >= 9u)
            len_slots = 3u;
        else if (r >= 6u)
            len_slots = 2u;
        if (len_slots > 16u - slot)
            len_slots = 16u - slot;
        len = len_slots * step;
        if (len > 65535u)
            len = 65535u;
        gm_loop[n].t = (uint16_t)t;
        gm_loop[n].len = (uint16_t)(len ? len : 1u);
        gm_loop[n].k = (uint8_t)key;
        n++;
        if (gm_rnd() % 5u == 0u && n < GM_LOOP_MAX) {    /* now and then, a harmony note with it */
            hk = (int32_t)key + ((gm_rnd() & 1u) ? 7 : -7);
            hk = clamp(hk, 0, 26);
            if (hk != (int32_t)key) {
                gm_loop[n].t = (uint16_t)t;
                gm_loop[n].len = (uint16_t)(len ? len : 1u);
                gm_loop[n].k = (uint8_t)hk;
                n++;
            }
        }
    }
    gm_loop_n = (uint8_t)n;
    gm_loop_bpm = gm_ctl.bpm ? gm_ctl.bpm : 120u;        /* event times are ms at this tempo */
    gm_loop_pos = 0;
}

static uint32_t gm_decay_ms(void)
{
    uint32_t ms = 5000u + (uint32_t)gm_ctl.decay * 35000u / 127u;
    ms = ms * 256u / gm_ctl.tempo;                       /* faster shapes die sooner, so the hit rate holds */
    return ms < 3000u ? 3000u : ms > 40000u ? 40000u : ms;
}

static uint8_t gm_fxbase[5][4];                           /* per-track DIST/CHOR/DLY/REV base sends (the one sound) */
/* All 27 keys are unique notes, low to high: key 0 is the lowest note
 * of the scale and every key to the right is the next scale step up,
 * repeating the pattern at the octave. No pitch repeats anywhere on
 * the keyboard. The paint pots still change colour and shape at keys
 * 9 and 18, they just no longer restart the pitch or the sound. SCL scrolls the
 * scale (pentatonic at power-on), KNOB 4 sets its root. JAPAN is
 * Hirajoshi: 0 2 3 7 8. */
static const uint8_t GM_PENT[9] = {0u, 2u, 4u, 7u, 9u, 12u, 14u, 16u, 19u};   /* sparkle blips only */
#define GM_NSCALE 17u
static const uint8_t GM_SCALES[GM_NSCALE][12] = {
    {0u, 2u, 4u, 7u, 9u},                                 /* PENTA */
    {0u, 2u, 3u, 7u, 8u},                                 /* JAPAN (Hirajoshi) */
    {0u, 2u, 3u, 5u, 7u, 8u, 10u},                        /* MINOR */
    {0u, 2u, 4u, 5u, 7u, 9u, 11u},                        /* MAJOR */
    {0u, 3u, 5u, 6u, 7u, 10u},                            /* BLUES */
    {0u, 2u, 4u, 6u, 8u, 10u},                            /* WHOLE */
    {0u, 2u, 3u, 5u, 7u, 9u, 10u},                        /* DORIAN */
    {0u, 2u, 4u, 6u, 7u, 9u, 11u},                        /* LYDIAN */
    {0u, 2u, 4u, 5u, 7u, 9u, 10u},                        /* MIXO (mixolydian) */
    {0u, 1u, 3u, 5u, 7u, 8u, 10u},                        /* PHRYG (phrygian) */
    {0u, 2u, 3u, 5u, 7u, 9u, 11u},                        /* MELODIC (melodic minor) */
    {0u, 3u, 5u, 7u, 10u},                                /* MINPENT (minor pentatonic) */
    {0u, 2u, 3u, 6u, 7u, 8u, 11u},                        /* HUNGAR (hungarian minor) */
    {0u, 1u, 4u, 5u, 7u, 8u, 11u},                        /* PERSIA (persian) */
    {0u, 1u, 4u, 7u, 8u},                                 /* INSEN (in-sen) */
    {0u, 3u, 4u, 7u, 8u},                                 /* AUG (augmented) */
    {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u},   /* CHROME (chromatic) */
};
static const uint8_t GM_SCALE_LEN[GM_NSCALE] = {5u, 5u, 7u, 7u, 6u, 6u, 7u, 7u, 7u, 7u, 7u, 5u, 7u, 7u, 5u, 5u, 12u};
static const char *const GM_SCALE_WORD[GM_NSCALE] = {"PENTA", "JAPAN", "MINOR", "MAJOR", "BLUES", "TONE", "DORIAN",
    "LYDIAN", "MIXO", "PHRYG", "MELODIC", "MINPENT", "HUNGAR", "PERSIA", "INSEN", "AUG", "CHROME"};
#define GM_PBASE 36u                                     /* MIDI note of key 0 in C (before the root offset) */
/* root words for KNOB 4: pairs of MAJ/MIN per chromatic root from C */
static const char *const GM_ROOT_WORD[24] = {
    "C MAJ", "C MIN", "C# MAJ", "C# MIN", "D MAJ", "D MIN", "D# MAJ", "D# MIN",
    "E MAJ", "E MIN", "F MAJ", "F MIN", "F# MAJ", "F# MIN", "G MAJ", "G MIN",
    "G# MAJ", "G# MIN", "A MAJ", "A MIN", "A# MAJ", "A# MIN", "B MAJ", "B MIN",
};
static const uint8_t GM_SCALE_MINOR[GM_NSCALE] = {0u, 1u, 1u, 0u, 1u, 0u, 1u, 0u, 0u, 1u, 1u, 1u, 1u, 0u, 0u, 0u, 0u};   /* the MAJ/MIN suffix for KNOB 4's root word */
static uint8_t gm_key[27];
static uint8_t gm_hold_note[27];                         /* SAVE-frozen chord: pitch by key snapshot at freeze-on (0 = none); those notes sustain after the hand lets go until unfreeze */
static const uint8_t GM_HOLD_LVL[3] = {100u, 88u, 76u};   /* SAVE's volume steps on the background track's LEVEL (0.5 dB steps: today, -6 dB, -12 dB) */
static uint32_t gm_arp_prev, gm_arp_prevz[3];            /* the arpeggio lanes' currently sounding pitches (0 = none): voice-protected below */
static uint8_t gm_arp_trans[27];                         /* one-shot notes (EDIT pokes) in the arpeggio set until their gate ends, pitch by key (0 = none) */
static uint32_t gm_arp_trans_off[27];
static uint32_t gm_slot_of[27];
/* Pitches a hand is holding right now (by MIDI note). voice.c's shared
 * voice budget skips these when it needs a victim (gm_protect_note in
 * core.h), so no loop note, retrigger or sparkle can steal the voice of
 * a note still under the player's fingers. */
volatile uint8_t gm_protect_note[128];
static void gm_protect_refresh(void)
{
    uint32_t k;
    memset((void *)gm_protect_note, 0, sizeof gm_protect_note);
    for (k = 0; k < 27u; k++) {
        if (gm_key[k])
            gm_protect_note[gm_key[k]] = 1u;
        if (gm_hold_note[k])
            gm_protect_note[gm_hold_note[k]] = 1u;       /* a frozen chord's voices are not shed either */
    }
    if (gm_arp_prev)
        gm_protect_note[gm_arp_prev & 127u] = 1u;        /* nor the arpeggio lane's (a hand bossing in must not cut its notes) */
    for (k = 0; k < 3u; k++)
        if (gm_arp_prevz[k])
            gm_protect_note[gm_arp_prevz[k] & 127u] = 1u;
}
/* Is slot s the live blob of a hand-held key? (A tapped blob that later
 * recycled the slot does not count: held blobs are never tapped.) */
static int gm_slot_is_held(uint32_t s)
{
    uint32_t k;
    if (s >= NS || !gm[s].live || gm[s].tapped)
        return 0;
    for (k = 0; k < 27u; k++)
        if (gm_key[k] && gm_slot_of[k] == s && gm[s].note == gm_key[k])
            return 1;
    return 0;
}

/* ----------------------------------------------------------- polygons ---- */
static uint32_t gm_wob_amp(void);                        /* defined with the controls below */
/* A shape's display form (dform) is drawn at random when it spawns
 * and kept for its whole life; its colour is its true paint (crosses
 * excepted: they are pale). Mixing still uses the true paint. */
static void gm_corners(uint32_t s)
{
    gm_shape_t *l = &gm[s];
    uint32_t k, n = l->nv;
    uint8_t form = l->dform;
    /* the blob form spins and wobbles; the poster polygons hold a
     * canonical pose (triangle and pentagon point up, square flat,
     * hexagon flat-top) so they read as their shapes at this size —
     * a slowly rotating triangle just looks like a wobbly blob */
    int32_t a = form == 0u ? (int32_t)l->ang * 64 / 256 : 0;
    static const uint8_t GM_POFF[GM_NFORM] = {0u, 48u, 8u, 48u, 0u, 0u, 0u, 0u};   /* vertex-0 angle offset, 64ths of a turn
                                                           * (diamond: vertices at compass points) */
    static const int8_t GM_CROSS[12][2] = {   /* the plus outline, in 64ths of the radius (arm half-thickness 24) */
        {24, -64}, {24, -24}, {64, -24}, {64, 24}, {24, 24}, {24, 64},
        {-24, 64}, {-24, 24}, {-64, 24}, {-64, -24}, {-24, -24}, {-24, -64},
    };
    int32_t wob = (int32_t)gm_wob_amp();
    if (l->quiet)
        wob = 0;
    if (!n)
        n = GM_NV[form];
    l->ymin = 0x7FFFFFFF;
    l->ymax = -0x7FFFFFFF;
    l->xmin = 0x7FFFFFFF;
    l->xmax = -0x7FFFFFFF;
    for (k = 0; k < n; k++) {
        int32_t vx, vy;
        if (form == 7u) {                                /* cross: the plus outline scaled by the radius */
            int32_t r = l->rad * l->sc >> 8;
            vx = (GM_CROSS[k][0] * r) / 64;
            vy = (GM_CROSS[k][1] * r) / 64;
        } else {
            int32_t ai = (a + GM_POFF[form] + (int32_t)(k * 64u / n)) & 63;
            int32_t lobe = 256;                          /* only the blob form wobbles; the poster polygons stay clean */
            int32_t r;
            if (form == 0u)
                lobe += gm_sin_i((2 * ai + (int32_t)(l->ang >> 3)) & 63) * wob / 448;
            r = (l->rad * l->sc >> 8) * lobe >> 8;
            vx = (gm_sin_i(ai + 16) * r) / 64;
            vy = (gm_sin_i(ai) * r) / 64;
        }
        l->v[k][0] = (int16_t)vx;
        l->v[k][1] = (int16_t)vy;
        if (l->y + vy < l->ymin)
            l->ymin = l->y + vy;
        if (l->y + vy > l->ymax)
            l->ymax = l->y + vy;
        if (l->x + vx < l->xmin)
            l->xmin = l->x + vx;
        if (l->x + vx > l->xmax)
            l->xmax = l->x + vx;
    }
}

static void gm_shape_set(uint32_t s)
{
    gm_shape_t *l = &gm[s];
    l->nv = GM_NV[l->dform];
    gm_corners(s);
}

/* ------------------------------------------------------ span rasterising --- */
/* one row's shape presence: only cells with a bit are hashed or composited */
static uint32_t gm_present[GW], gm_was[GW];
static uint16_t gm_sc_m[GW];                             /* scope mask per cell, filled by the signature scan for the composite to read */

/* set the bits whose pixel centres lie in [xa, xb], in Q4 screen units */
static inline void gm_span(uint16_t *row, int32_t xa, int32_t xb, uint32_t row_base,
                           uint32_t bit, int32_t solid_lo, int32_t solid_hi)
{
    int32_t cell = xa >> 4, last = xb >> 4, sx;
    if (cell < 0) cell = 0;
    if (last >= (int32_t)GW) last = (int32_t)GW - 1;
    for (; cell <= last; cell++) {
        uint16_t bits = 0;
        if (cell >= solid_lo && cell <= solid_hi)
            continue;
        for (sx = 0; sx < (int32_t)SXN; sx++) {
            int32_t centre = cell * 16 + sx * (int32_t)UPS + (int32_t)(UPS / 2u);
            if (centre >= xa && centre <= xb)
                bits |= (uint16_t)(1u << (row_base + (uint32_t)sx));
        }
        if (bits) {
            row[cell] |= bits;
            gm_present[cell] |= bit;
        }
    }
}

/* horizontal crossings of a polygon at yq, as sorted x pairs */
static uint32_t gm_crossings(uint32_t s, int32_t yq, int32_t *xs)
{
    gm_shape_t *l = &gm[s];
    uint32_t i, j, n = 0;
    for (i = 0, j = l->nv - 1u; i < l->nv; j = i++) {
        int32_t y1 = l->y + l->v[j][1], y2 = l->y + l->v[i][1];
        int32_t x1 = l->x + l->v[j][0], x2 = l->x + l->v[i][0];
        if ((y1 <= yq && y2 > yq) || (y2 <= yq && y1 > yq)) {
            int32_t x = x1 + (x2 - x1) * (yq - y1) / (y2 - y1);
            xs[n++] = x;
            if (n == GMV) break;
        }
    }
    for (i = 1; i < n; i++) {                             /* insertion sort, n <= 10 */
        int32_t t = xs[i];
        j = i;
        while (j && xs[j - 1] > t) { xs[j] = xs[j - 1]; j--; }
        xs[j] = t;
    }
    return n & ~1u;
}

static inline void gm_edge_range(uint32_t s, uint32_t bit, uint32_t sy, int32_t lo, int32_t hi)
{
    int32_t last = (int32_t)(GW * SXN) - 1, px;
    if (lo < 0) lo = 0;
    if (hi > last) hi = last;
    for (px = lo; px <= hi; px++) {
        uint32_t cell = (uint32_t)px / SXN;
        gm_edge[s][cell] |= (uint16_t)(1u << (sy * SXN + (uint32_t)px % SXN));
        gm_present[cell] |= bit;
    }
}

static void gm_raster_row(uint32_t y)
{
    uint32_t i, sy, cx, s;
    int32_t xa[SXN], xb[SXN], c0, c1;
    /* clear only what the previous row of cells actually used: walk
       the set bits of gm_was[cx] (typically 0..3) instead of scanning
       all NS shapes for every cell — that scan was a third of the CPU */
    for (cx = 0; cx < GW; cx++) {
        uint32_t w = gm_was[cx];
        while (w) {
            s = (uint32_t)__builtin_ctz(w);
            gm_rowmask[s][cx] = 0;
            gm_edge[s][cx] = 0;
            w &= w - 1u;
        }
        gm_present[cx] = 0;
    }
    for (i = 0; i < NS; i++) {
        gm_shape_t *l = &gm[i];
        uint32_t bit = 1u << i, have = 0;
        int32_t plo[SXN], phi[SXN];
        uint8_t phave[SXN] = {0u, 0u, 0u, 0u};
        if (!l->live)
            continue;
        {   /* the whole cell row above or below the shape cannot cross it: test the row's LAST pixel
               centre against the top (testing only the first chopped up to 3 pixel rows off shape tops
               that entered a cell row below its first centre) */
            int32_t rowlo = (int32_t)(y * 16u) + (int32_t)(UPS / 2u);
            if (rowlo + (int32_t)(SXN - 1u) * (int32_t)UPS < l->ymin || rowlo > l->ymax)
                continue;
        }
        for (sy = 0; sy < SXN; sy++) {
            int32_t yq = (int32_t)(y * 16u + sy * UPS + UPS / 2u);
            xa[sy] = xb[sy] = 0;
            {
                int32_t xs[GMV];
                uint32_t n = gm_crossings(i, yq, xs);
                if (!n)
                    continue;
                xa[sy] = xs[0];
                xb[sy] = xs[1];
                phave[sy] = 1u;
            }
            have = 1;
            {   /* the first/last screen pixels whose centres lie in the span */
                int32_t lo2 = xa[sy] - (int32_t)(UPS / 2u), hi2 = xb[sy] - (int32_t)(UPS / 2u);
                plo[sy] = lo2 >= 0 ? (lo2 + (int32_t)UPS - 1) / (int32_t)UPS : lo2 / (int32_t)UPS;
                phi[sy] = hi2 >= 0 ? hi2 / (int32_t)UPS : -((-hi2 + (int32_t)UPS - 1) / (int32_t)UPS);
            }
        }
        if (!have)
            continue;
        /* cells wholly inside EVERY span take one 0xFFFF store, no edge tests. (The old union-of-spans
         * range overpainted rows the polygon never reached at its top/bottom — 4 px blocky steps.) */
        c0 = 0;
        c1 = (int32_t)GW - 1;
        for (sy = 0; sy < SXN; sy++) {
            int32_t slo, shi, t;
            if (!phave[sy]) { c0 = 1; c1 = 0; break; }
            t = xa[sy] - (int32_t)(UPS / 2u);
            slo = t >= 0 ? (t + 15) / 16 : t / 16;
            t = xb[sy] - 16 + (int32_t)(UPS / 2u);
            shi = t >= 0 ? t / 16 : -((-t + 15) / 16);
            if (slo > c0) c0 = slo;
            if (shi < c1) c1 = shi;
        }
        if (c0 < 0) c0 = 0;
        if (c1 >= (int32_t)GW) c1 = (int32_t)GW - 1;
        if (c0 <= c1)
            for (cx = (uint32_t)c0; cx <= (uint32_t)c1; cx++) {
                gm_rowmask[i][cx] = 0xFFFFu;
                gm_present[cx] |= bit;
            }
        for (sy = 0; sy < SXN; sy++)
            if (phave[sy])
                gm_span(gm_rowmask[i], xa[sy], xb[sy], sy * SXN, bit, c0, c1);
        /* the 1 px outline: the first/last inside pixel of each span, and pixels whose above/below
         * neighbour falls outside the shape (neighbour row = sy+d for d -1..1) */
        for (sy = 0; sy < SXN; sy++) {
            int32_t dd;
            if (!phave[sy])
                continue;
            gm_edge_range(i, bit, sy, plo[sy], plo[sy]);
            gm_edge_range(i, bit, sy, phi[sy], phi[sy]);
            for (dd = -1; dd <= 1; dd++) {
                int32_t nlo = 0, nhi = 0, rowpx;
                uint32_t have_nr;
                if (!dd)
                    continue;
                rowpx = (int32_t)(y * SXN + sy) + dd;
                if (rowpx >= (int32_t)(y * SXN) && rowpx < (int32_t)((y + 1u) * SXN)) {
                    have_nr = phave[rowpx - (int32_t)(y * SXN)];
                    nlo = plo[rowpx - (int32_t)(y * SXN)];
                    nhi = phi[rowpx - (int32_t)(y * SXN)];
                } else if (rowpx >= 0 && rowpx < (int32_t)(GH * SXN)) {
                    int32_t xs[GMV];
                    have_nr = gm_crossings(i, rowpx * (int32_t)UPS + (int32_t)(UPS / 2u), xs) >= 2u;
                    if (have_nr) {
                        int32_t lo2 = xs[0] - (int32_t)(UPS / 2u), hi2 = xs[1] - (int32_t)(UPS / 2u);
                        nlo = lo2 >= 0 ? (lo2 + (int32_t)UPS - 1) / (int32_t)UPS : lo2 / (int32_t)UPS;
                        nhi = hi2 >= 0 ? hi2 / (int32_t)UPS : -((-hi2 + (int32_t)UPS - 1) / (int32_t)UPS);
                    }
                } else
                    have_nr = 0;
                if (!have_nr)
                    gm_edge_range(i, bit, sy, plo[sy], phi[sy]);
                else {
                    gm_edge_range(i, bit, sy, plo[sy], nlo - 1 < phi[sy] ? nlo - 1 : phi[sy]);
                    gm_edge_range(i, bit, sy, nhi + 1 > plo[sy] ? nhi + 1 : plo[sy], phi[sy]);
                }
            }
        }
    }
    for (cx = 0; cx < GW; cx++)   /* word copy (memcpy compiled to a byte loop here) */
        gm_was[cx] = gm_present[cx];
}

/* ------------------------------------------------------------- painting --- */
/* gm_tint[i] packs one blob's look for a cell: display paint << 8 | amount
 * (always 4: the paint is opaque). gm_composite adds amounts per primary
 * colour. Red paint over a pixel adds to its red pot, orange adds to red
 * and yellow, and so on. The pot totals name the paint you would get in a
 * real pot: red+yellow is orange, all three is mud. The music
 * Lissajous is drawn over the paint as an invert overlay (white over the
 * black sheet, complementary over a blob, stronger when loud), and
 * a spicy pixel word, if one is up, is drawn over everything. */
static inline uint32_t gm_hash(uint32_t h, uint32_t a, uint32_t b, uint32_t c)
{
    h ^= a * 0x9E3779B9u + b * 0x85EBCA6Bu + c * 0xC2B2AE35u;
    return h * 16777619u;
}

/* The Lissajous colour dance: the line is SET to a tone from GM_PAL
 * (the same table and lookup the CA sheet uses, gm_pal_rgb live)
 * that steps once per half note (two beats) at the SELECT tempo,
 * rolling through entries 0..gm_pal_use-1 in turn — the darkest tail
 * entries are skipped so the line never sinks into the black ground.
 * DIFFERENCE and EXCLUDE both bent the
 * result back toward the ground colour and washed out; the pure tone
 * is the vibrant choice, with one guard in gm_composite: where the
 * ground falls within 80 (per channel) of the tone, the tone's inverse
 * is used instead, so the line always contrasts with what is under it. */
static uint32_t gm_scope_hue(void)
{
    /* cached per millisecond: this runs per scope pixel, and the
       60000/bpm division per pixel was measurable in the profile */
    static uint32_t gm_hue_ms = 0xFFFFFFFFu, gm_hue_val;
    if (gm_now != gm_hue_ms) {
        uint32_t beat = 60000u / (gm_ctl.bpm ? gm_ctl.bpm : 120u);
        gm_hue_ms = gm_now;
        gm_hue_val = (gm_now / (2u * (beat ? beat : 1u))) % gm_pal_use;   /* a half note per palette colour */
    }
    return gm_hue_val;
}

static inline uint8_t gm_amt8(uint8_t v, uint32_t amt) { uint32_t s = (uint32_t)v + amt; return (uint8_t)(s > 8u ? 8u : s); }

static void gm_composite(uint32_t y, uint32_t cx)
{
    /* Two fast paths carry most cells: an empty cell is one packed
     * sheet colour four times, and a cell one blob covers completely
     * is that paint's packed colour four times. Everything else (part
     * cover, overlaps, the scope line, word, ticker, bar) takes the
     * slow path below. The gates are all decided once per cell here,
     * so the common paths never touch a per-pixel test. */
    uint16_t scope_m = gm_scope_lum ? gm_sc_m[cx] : 0;   /* (gm_paint's signature scan already read this cell's mask) */
    /* the cell's pixel range must intersect the word's box (the +1
     * fudge here used to clip glyph edges at SXN=4), widened by the
     * echo word's trail when one is up */
    int32_t wbx0 = gm_word_x0 - (gm_word_echo ? (int32_t)gm_echo_copies * 6 : 0);
    int32_t wby1 = gm_word_y0 + (int32_t)(5u * gm_word_scale) + (gm_word_echo ? (int32_t)gm_echo_copies * 3 : 0);
    int word_col = gm_word_text && !gm_word_pending && gm_now < gm_word_until &&
                   (int32_t)(cx * SXN) + (int32_t)SXN - 1 >= wbx0 - 2 && (int32_t)(cx * SXN) <= gm_word_x0 + (int32_t)gm_word_w + 1 &&
                   (int32_t)(y * SXN) + (int32_t)SXN - 1 >= gm_word_y0 - 2 && (int32_t)(y * SXN) <= wby1 + 1;
    int ticker_cell = 0;
    uint16_t ticker565 = 0;
    if (y == GH - 1u && cx >= 84u / SXN && (cx - 84u / SXN) % (10u / SXN) == 0u) {   /* one cell square per quaver */
        uint32_t ti = (cx - 84u / SXN) / (10u / SXN);
        if (ti < GM_TEMPO_N) {
            ticker_cell = 1;
            ticker565 = gm_ticker565s[ti == gm_tempo_idx ? 0u : ti < gm_tempo_idx ? 1u : 2u][ti % 6u];
        }
    }
    int bar_active = gm_now < gm_bar_until;
    /* who covers this cell? (collected first; the paint pots are only
       mixed on the slow path, which most cells no longer take) */
    uint16_t shapem[NS], shapedge[NS];
    uint8_t shapepal[NS];
    uint32_t shapet[NS], nshape = 0;
    {
        uint32_t pr = gm_present[cx];
        while (pr) {
            uint32_t i = (uint32_t)__builtin_ctz(pr);
            pr &= pr - 1u;
            shapem[nshape] = gm_rowmask[i][cx];
            shapedge[nshape] = gm_edge[i][cx];
            shapepal[nshape] = gm[i].pal;
            shapet[nshape] = gm_tint[i];
            nshape++;
        }
    }
    int ca_mode = gm_ca_active();
    uint16_t bg565 = swap16(gm_bg_paper);               /* (gm_pal565s are stored swapped already) */
    if (ca_mode) {
        uint32_t srow = gm_ca_srow(y);
        bg565 = gm_pal565s[gm_ca_col[srow]][(gm_ca[srow][cx >> 5] >> (cx & 31u)) & 1u];
    }
    if (!scope_m && !word_col && !ticker_cell && !(bar_active && y == 233u / SXN)) {
        uint32_t fk;
        if (!nshape) {                                 /* the bare sheet, packed */
            for (fk = 0; fk < SPN; fk++)
                gm_cellpx[cx][fk] = bg565;
            return;
        }
        if (nshape == 1u) {
            uint16_t s = ((shapet[0] >> 8) & 15u) == 7u ? gm_paint565s[7]   /* cross: pale stone */
                                                         : gm_pal565s[shapepal[0] % gm_pal_use][1];   /* else its rolled palette entry */
            if (shapem[0] == (uint16_t)(SPN >= 16u ? 0xFFFFu : ((1u << SPN) - 1u)) && !shapedge[0]) {   /* one blob, whole cell, no outline here */
                for (fk = 0; fk < SPN; fk++)
                    gm_cellpx[cx][fk] = s;
                return;
            }
            /* one blob, part of the cell (its edge): paint where it
               covers (black on its 1 px outline), sheet where it does not */
            uint16_t m = shapem[0];
            for (fk = 0; fk < SPN; fk++)
                gm_cellpx[cx][fk] = ((m >> fk) & 1u) ? ((shapedge[0] >> fk) & 1u ? 0u : s) : bg565;
            return;
        }
        {   /* several blobs, each covering the whole cell: the mix is one colour */
            uint32_t si, prim = 0, xonly = 1, all = 1;
            for (si = 0; si < nshape; si++) {
                if (shapem[si] != (uint16_t)(SPN >= 16u ? 0xFFFFu : ((1u << SPN) - 1u)) || shapedge[si]) { all = 0; break; }
                prim |= GM_MASK[(shapet[si] >> 12) & 7u];
                if (((shapet[si] >> 8) & 15u) != 7u)
                    xonly = 0;
            }
            if (all) {
                uint16_t s = xonly ? gm_paint565s[7] : gm_paint565s[GM_PAINT_OF_MASK[prim]];
                for (fk = 0; fk < SPN; fk++)
                    gm_cellpx[cx][fk] = s;
                return;
            }
        }
    }
    /* slow path: mix the pots per sub-pixel, then the top layers.
     * xon_[k] stays 1 while every shape covering sub-pixel k is a cross
     * (crosses paint pale stone whatever their true paint mixes as).
     * Shape masks walk by set bits (edge cells are sparse), the amount
     * adds switch on the paint once per shape, and the scope, ticker,
     * word and bar layers run below as passes over the sub-pixels they
     * touch instead of tests inside the paint loop. */
    uint8_t pr_[SPN], py_[SPN], pb_[SPN], xon_[SPN];
    uint32_t k, si;
    for (k = 0; k < SPN; k++) { pr_[k] = 0; py_[k] = 0; pb_[k] = 0; xon_[k] = 1; }
    for (si = 0; si < nshape; si++) {
        uint16_t m = shapem[si];
        uint32_t t = shapet[si];
        uint8_t mask = GM_MASK[(t >> 12) & 7u];
        uint32_t amt = t & 15u;
        uint32_t is_cross = ((t >> 8) & 15u) == 7u;
        while (m) {
            uint32_t b = (uint32_t)__builtin_ctz(m);
            m = (uint16_t)(m & (uint16_t)(m - 1u));
            if (!is_cross)
                xon_[b] = 0;
            switch (mask) {
            case 1u: pr_[b] = gm_amt8(pr_[b], amt); break;
            case 2u: py_[b] = gm_amt8(py_[b], amt); break;
            case 4u: pb_[b] = gm_amt8(pb_[b], amt); break;
            case 3u: pr_[b] = gm_amt8(pr_[b], amt); py_[b] = gm_amt8(py_[b], amt); break;
            case 5u: pr_[b] = gm_amt8(pr_[b], amt); pb_[b] = gm_amt8(pb_[b], amt); break;
            case 6u: py_[b] = gm_amt8(py_[b], amt); pb_[b] = gm_amt8(pb_[b], amt); break;
            default: pr_[b] = gm_amt8(pr_[b], amt); py_[b] = gm_amt8(py_[b], amt); pb_[b] = gm_amt8(pb_[b], amt); break;
            }
        }
    }
    /* the sheet under this cell in 8-bit channels (for scope blends;
       the packed form is bg565, computed above) */
    uint32_t bg_r = gm_bg8[0], bg_g = gm_bg8[1], bg_b = gm_bg8[2];
    if (ca_mode) {
        uint32_t srow = gm_ca_srow(y);
        const uint8_t *ca_rgb = gm_pal_rgb[gm_ca_col[srow]][(gm_ca[srow][cx >> 5] >> (cx & 31u)) & 1u];
        bg_r = ca_rgb[0]; bg_g = ca_rgb[1]; bg_b = ca_rgb[2];
    }
    int32_t tone_r = 0, tone_g = 0, tone_b = 0;
    if (scope_m) {
        const uint8_t *sc = gm_pal_rgb[gm_scope_hue()][1];
        tone_r = sc[0]; tone_g = sc[1]; tone_b = sc[2];
    }
    for (k = 0; k < SPN; k++) {
        uint32_t mask = (pr_[k] ? 1u : 0u) | (py_[k] ? 2u : 0u) | (pb_[k] ? 4u : 0u);
        uint32_t xonly = xon_[k] && mask;
        uint32_t edge = 0, cover = 0, cover_pal = 0;
        if (mask) {   /* black outline where every covering shape has its edge here (union silhouette);
                         a pixel only one shape covers takes that shape's rolled palette colour */
            uint32_t sj;
            edge = 1u;
            for (sj = 0; sj < nshape; sj++)
                if ((shapem[sj] >> k) & 1u) {
                    cover++;
                    cover_pal = shapepal[sj];
                    if (!((shapedge[sj] >> k) & 1u)) edge = 0;
                }
        }
        gm_cellpx[cx][k] = edge ? 0u : xonly ? gm_paint565s[7]
                                            : mask ? (cover == 1u ? gm_pal565s[cover_pal % gm_pal_use][1]
                                                                  : gm_paint565s[GM_PAINT_OF_MASK[mask]])
                                                   : bg565;
    }
    if (ticker_cell) {                               /* the ticker paints over everything but the word */
        for (k = 0; k < SPN; k++)
            gm_cellpx[cx][k] = ticker565;
    } else if (scope_m) {                            /* the Lissajous, SET to its stepping tone (pure waste under the ticker) */
        static const uint8_t SCOPE_PCT[4] = {0u, 35u, 65u, 100u};
        uint32_t pct0 = gm_pal_use == 2u ? 100u : SCOPE_PCT[gm_scope_lum];   /* BW: pure tone, no grey blends */
        uint16_t sm2 = scope_m;
        while (sm2) {
            uint32_t b = (uint32_t)__builtin_ctz(sm2);
            uint32_t mask, r8, g8, b8, pct = pct0;
            int32_t tr, tg, tb;
            sm2 = (uint16_t)(sm2 & (uint16_t)(sm2 - 1u));
            mask = (pr_[b] ? 1u : 0u) | (py_[b] ? 2u : 0u) | (pb_[b] ? 4u : 0u);
            if (!mask && ca_mode)
                pct = 100u;                            /* bare cellular pixels take the full effect */
            if (xon_[b] && mask) {                     /* a cross alone here: pale stone ground */
                r8 = g8 = b8 = 255u;
            } else if (!mask) {                        /* poster paint is opaque: full colour */
                r8 = bg_r; g8 = bg_g; b8 = bg_b;       /* however faint the blob is getting */
            } else {
                uint32_t e = gm_paint_pal[GM_PAINT_OF_MASK[mask]];
                r8 = gm_pal_base[e][0]; g8 = gm_pal_base[e][1]; b8 = gm_pal_base[e][2];
            }
            {   /* SET to the pure stepping tone (fetched once per cell, above):
                   flipped to its inverse where the ground is too close
                   to the tone, so the line always contrasts */
                int32_t bx = tone_r, by = tone_g, bz = tone_b;
                int32_t dr = (int32_t)r8 - bx, dg = (int32_t)g8 - by, db = (int32_t)b8 - bz;
                int32_t dm = dr < 0 ? -dr : dr, ad;
                ad = dg < 0 ? -dg : dg; if (ad > dm) dm = ad;
                ad = db < 0 ? -db : db; if (ad > dm) dm = ad;
                if (dm < 80) {
                    bx = 255 - bx; by = 255 - by; bz = 255 - bz;
                }
                tr = bx; tg = by; tb = bz;
            }
            r8 = (uint32_t)((int32_t)r8 + ((tr - (int32_t)r8) * (int32_t)pct) / 100);
            g8 = (uint32_t)((int32_t)g8 + ((tg - (int32_t)g8) * (int32_t)pct) / 100);
            b8 = (uint32_t)((int32_t)b8 + ((tb - (int32_t)b8) * (int32_t)pct) / 100);
            gm_cellpx[cx][b] = swap16(GM_RGB(r8, g8, b8));
        }
    }
    if (word_col || bar_active) {                    /* the word, then the KNOB 1 bar (py 233), over everything */
        int bar_row = bar_active && y == 233u / SXN;
        if (word_col || bar_row) {
            for (k = 0; k < SPN; k++) {
                uint16_t out565 = gm_cellpx[cx][k];
                if (word_col) {
                    int32_t px = (int32_t)(cx * SXN + (k & (SXN - 1u)));
                    int32_t py = (int32_t)(y * SXN + (k / SXN));
                    if (gm_word_px(px, py)) {
                        out565 = 0xFFFFu;   /* the word itself, full white over everything */
                    } else {   /* its 2 px black outline next, so echo-trail shadows fall UNDER the outline, never over it */
                        int32_t dx, dy;
                        uint32_t near_glyph = 0;
                        for (dy = -2; dy <= 2 && !near_glyph; dy++)
                            for (dx = -2; dx <= 2; dx++)
                                if ((dx || dy) && gm_word_px(px + dx, py + dy)) { near_glyph = 1; break; }
                        if (near_glyph)
                            out565 = 0u;
                        else {
                            uint32_t wv = gm_word_val(px, py);   /* an echo trail copy, with no main glyph near */
                            if (wv)
                                out565 = swap16(GM_RGB(wv, wv, wv));
                        }
                    }
                }
                if (bar_row) {
                    int32_t py = (int32_t)(y * SXN + (k / SXN));
                    if (py == 233) {
                        int32_t px = (int32_t)(cx * SXN + (k & (SXN - 1u)));
                        int32_t bx = px - 90;
                        if (bx >= 0 && bx <= 59 && (bx == 0 || bx == 59 || (uint32_t)bx * 127u <= gm_bar_val * 59u))
                            out565 = 0xFFFFu;
                    }
                }
                gm_cellpx[cx][k] = out565;
            }
        }
    }
}

static void gm_paint(void)
{
    uint32_t y, cx, sbuf = 0, i;
#if GM_PERF_TRACE
    uint32_t t0 = fm1_ticks();
    GM_PERF_ADD(0, 1);
#endif
    uint32_t ca_mode = gm_ca_active();
    uint8_t row_dirty[GH];
    memset(row_dirty, 0, sizeof row_dirty);
    for (i = 0; i < GH; i++) {                             /* dirty columns start empty; each source below widens its rows */
        gm_clo[i] = (int16_t)GW;
        gm_chi[i] = -1;
    }
    if (gm_dirty_all) {
        memset(row_dirty, 1, sizeof row_dirty);          /* a CA grid step (or a signature clear): every row may differ */
        for (i = 0; i < GH; i++) {
            gm_clo[i] = 0;
            gm_chi[i] = (int16_t)GW - 1;
        }
        gm_dirty_all = 0;
    }
    for (i = 0; i < GH; i++)                               /* rows forced by word changes and reseeds: full width */
        if (gm_row_force[i]) {
            row_dirty[i] = 1;
            gm_clo[i] = 0;
            gm_chi[i] = (int16_t)GW - 1;
            gm_row_force[i] = 0;
        }
    for (i = 0; i < NS; i++) {                             /* shapes: where they are now, and where they were last painted */
        if (gm[i].live) {
            gm_mark_range(row_dirty, gm[i].ymin, gm[i].ymax, gm[i].xmin, gm[i].xmax);
            if (gm_pv_live[i])
                gm_mark_range(row_dirty, gm_pv_ymin[i], gm_pv_ymax[i], gm_pv_xmin[i], gm_pv_xmax[i]);
            gm_pv_ymin[i] = gm[i].ymin;
            gm_pv_ymax[i] = gm[i].ymax;
            gm_pv_xmin[i] = gm[i].xmin;
            gm_pv_xmax[i] = gm[i].xmax;
            gm_pv_live[i] = 1;
        } else if (gm_pv_live[i]) {                        /* died or was cleared since the last paint: repaint its old box once */
            gm_mark_range(row_dirty, gm_pv_ymin[i], gm_pv_ymax[i], gm_pv_xmin[i], gm_pv_xmax[i]);
            gm_pv_live[i] = 0;
        }
    }
    if ((gm_scope_lum || gm_scope_prev_lum) && gm_sc_y1 >= 0) {   /* the line's rows (and once more as it fades out) */
        int32_t lo = (GM_SC_HALF ? gm_sc_y0 : gm_sc_y0 / (int32_t)SXN) - 1, hi = (GM_SC_HALF ? gm_sc_y1 : gm_sc_y1 / (int32_t)SXN) + 1;
        if (lo < 0) lo = 0;
        if (hi >= (int32_t)GH) hi = (int32_t)GH - 1;
        for (y = (uint32_t)lo; y <= (uint32_t)hi; y++) {
            row_dirty[y] = 1;
            if (gm_sc_rowx1[y] >= 0) {                     /* this row's own piece of line, padded */
                int32_t cx0 = gm_sc_rowx0[y] - 1, cx1 = gm_sc_rowx1[y] + 1;
                if (cx0 < 0) cx0 = 0;
                if (cx1 >= (int32_t)GW) cx1 = (int32_t)GW - 1;
                if (cx0 < gm_clo[y]) gm_clo[y] = (int16_t)cx0;
                if (cx1 > gm_chi[y]) gm_chi[y] = (int16_t)cx1;
            }
        }
    }
    if (gm_sc_p_y1 >= 0) {                               /* where the line was last frame: a contracting */
        int32_t lo = (GM_SC_HALF ? gm_sc_p_y0 : gm_sc_p_y0 / (int32_t)SXN) - 1, hi = (GM_SC_HALF ? gm_sc_p_y1 : gm_sc_p_y1 / (int32_t)SXN) + 1;
        if (lo < 0) lo = 0;                              /* figure (or a vanished one) leaves those cells */
        if (hi >= (int32_t)GH) hi = (int32_t)GH - 1;
        for (y = (uint32_t)lo; y <= (uint32_t)hi; y++) {
            row_dirty[y] = 1;
            if (gm_sc_prowx1[y] >= 0) {
                int32_t cx0 = gm_sc_prowx0[y] - 1, cx1 = gm_sc_prowx1[y] + 1;
                if (cx0 < 0) cx0 = 0;
                if (cx1 >= (int32_t)GW) cx1 = (int32_t)GW - 1;
                if (cx0 < gm_clo[y]) gm_clo[y] = (int16_t)cx0;
                if (cx1 > gm_chi[y]) gm_chi[y] = (int16_t)cx1;
            }
        }
    }
    gm_scope_prev_lum = gm_scope_lum;
    if (gm_word_text && gm_now < gm_word_until) {         /* the word's rows and columns */
        int32_t lo = gm_word_y0 / (int32_t)SXN, hi = (gm_word_y0 + (int32_t)(5u * gm_word_scale) + (gm_word_echo ? (int32_t)gm_echo_copies * 3 : 0) - 1) / (int32_t)SXN;
        int32_t cx0 = (gm_word_x0 - (gm_word_echo ? (int32_t)gm_echo_copies * 6 : 0)) / (int32_t)SXN, cx1 = (gm_word_x0 + (int32_t)gm_word_w - 1) / (int32_t)SXN;
        if (lo < 0) lo = 0;
        if (hi >= (int32_t)GH) hi = (int32_t)GH - 1;
        if (cx0 < 0) cx0 = 0;
        if (cx1 >= (int32_t)GW) cx1 = (int32_t)GW - 1;
        for (y = (uint32_t)lo; y <= (uint32_t)hi; y++) {
            row_dirty[y] = 1;
            if (cx0 < gm_clo[y]) gm_clo[y] = (int16_t)cx0;
            if (cx1 > gm_chi[y]) gm_chi[y] = (int16_t)cx1;
        }
    }
    if (gm_now < gm_bar_until) {                         /* the KNOB 1 bar's row and columns (px 90..149) */
        row_dirty[233u / SXN] = 1;
        if ((int32_t)(90u / SXN) < gm_clo[233u / SXN]) gm_clo[233u / SXN] = (int16_t)(90u / SXN);
        if ((int32_t)(149u / SXN) > gm_chi[233u / SXN]) gm_chi[233u / SXN] = (int16_t)(149u / SXN);
    }
    row_dirty[GH - 1u] = 1;                              /* the tempo ticker's row, full width */
    gm_clo[GH - 1u] = 0;
    gm_chi[GH - 1u] = (int16_t)GW - 1;
    for (y = 0; y < GH; y++) {
        uint32_t run_from = GW, run_to = 0, changed[GW];
        uint32_t ca_srow = gm_ca_srow(y);                /* this screen row's ring slot */
        if (!row_dirty[y])
            continue;                                    /* nothing landed here: pixels and signatures stand */
        gm_raster_row(y);
        memset(changed, 0, sizeof changed);              /* columns outside the dirty range keep their pixels */
        for (cx = gm_clo[y] > 0 ? (uint32_t)gm_clo[y] : 0u; gm_chi[y] >= 0 && cx <= (uint32_t)gm_chi[y]; cx++) {
            uint32_t sig;
            uint32_t pr = gm_present[cx];
            /* the scope mask joins the signature only while the line is
               actually drawn (lum > 0, as in the composite); a quiet
               tail then leaves the cells alone instead of repainting
               them for a line nobody can see */
            uint16_t sm = 0;
            if (gm_scope_lum) {                          /* only cells inside this row's piece of line can have mask bits */
                int32_t rx0 = gm_sc_rowx0[y], rx1 = gm_sc_rowx1[y];
                if ((int32_t)cx >= rx0 - 1 && (int32_t)cx <= rx1 + 1)
                    sm = gm_scope_cell(cx, y);
            }
            gm_sc_m[cx] = sm;
            if (!pr && !sm) {
                /* empty cell: its signature is a table entry, no hashing */
                sig = ca_mode ? gm_sig_ca[gm_ca_col[ca_srow]][(gm_ca[ca_srow][cx >> 5] >> (cx & 31u)) & 1u]
                              : 2166136261u;
            } else {
                uint32_t um = 0;                       /* every sub-pixel covered by some shape? */
                sig = 2166136261u;
                while (pr) {
                    uint32_t i = (uint32_t)__builtin_ctz(pr);
                    pr &= pr - 1u;
                    um |= gm_rowmask[i][cx];
                    sig = gm_hash(sig, i + 1u, gm_rowmask[i][cx], gm_tint[i]);
                    sig = gm_hash(sig, gm_edge[i][cx], gm_tint[i], i + 1u);   /* an outline change repaints too */
                    sig = gm_hash(sig, gm[i].pal, gm_tint[i], i + 1u);       /* and a respawn's new palette colour */
                }
                if (sm)
                    sig = gm_hash(sig, 0xFFFFu, sm, gm_scope_lum | (gm_scope_hue() << 3));
                /* the sheet under this cell: its row's colour and this cell's bit, so a grid step
                 * repaints only the cells it changes — except a cell some shape covers completely:
                 * opaque paint hides the sheet (scope ground included: it takes the paint colour
                 * wherever a pot covers the pixel), so the sheet term would only force repaints
                 * whose pixels come out identical. Word, ticker and bar changes zero these
                 * signatures outright, so their overlays still repaint on cue. */
                if (ca_mode && um != (uint32_t)(SPN >= 16u ? 0xFFFFu : ((1u << SPN) - 1u))) {
                    uint32_t on = (gm_ca[ca_srow][cx >> 5] >> (cx & 31u)) & 1u;
                    sig ^= (((uint32_t)gm_ca_col[ca_srow] << 1) | on) * 0x9E3779B9u;
                    sig *= 16777619u;
                }
            }
            changed[cx] = (uint8_t)(sig != gm_sig[y * GW + cx]);
            if (!changed[cx])
                continue;
            gm_sig[y * GW + cx] = sig;
            GM_PERF_ADD(1, 1);
            gm_composite(y, cx);
        }
        /* small gaps are composited too, then one transfer covers the whole run */
        for (cx = 0; cx <= GW; cx++) {
            if (cx < GW && changed[cx]) {
                if (run_from == GW) run_from = cx;
                run_to = cx;
                continue;
            }
            if (run_from == GW)
                continue;
            if (cx < GW && cx - run_to <= 0u) {
                uint32_t x;
                for (x = run_to + 1u; x < cx; x++)
                    gm_composite(y, x);
                run_to = cx;
                continue;
            }
            {
                uint16_t *px = cv_px + sbuf * (CV_MAX / 2u);
                uint32_t w = (run_to - run_from + 1u) * SXN, x, sy, sx;
                GM_PERF_ADD(2, w * SXN * 2u);
                GM_PERF_ADD(4, 1);
                for (x = run_from; x <= run_to; x++)
                    for (sy = 0; sy < SXN; sy++)
                        for (sx = 0; sx < SXN; sx++)
                            px[sy * w + (x - run_from) * SXN + sx] = gm_cellpx[x][sy * SXN + sx];
                lcd_blit(run_from * SXN, y * SXN, w, SXN, px);
                sbuf ^= 1u;
                run_from = GW;
            }
        }
    }
#if GM_PERF_TRACE
    { uint32_t dt = fm1_ticks() - t0; gm_perf[3] += dt; if (dt > gm_perf[5]) gm_perf[5] = dt; }
#endif
    if (gm_word_pending) {
        gm_word_pending = 0u;
        gm_word_invalidate();                            /* the CA repaint is spent: the word debuts on the next paint */
    }
}

/* ---------------------------------------------------------------- spawn --- */
/* Release a tapped blob's gate note, unless the blob never sounded it (a silent loop/poke blob over a held pitch:
 * its gate expiry used to note-off track 4 at the frozen pitch and kill the SAVE chord) or SAVE's frozen layer owns
 * that pitch on track 4 now (a wall hit that turned on before the freeze). GO and HOME release frozen pitches. */
static void gm_tap_release(uint32_t s)
{
    if (s < NS && gm[s].live && gm[s].tapped && gm[s].tsnd &&
        !(gm[s].pvoice == 4u && gm_frozen_pitch(gm[s].note)))
        gm_q_off(&trk[gm[s].pvoice], gm[s].note);
}

static void gm_release_shape(uint32_t s)
{
    gm_tap_release(s);
    if (s < NS) {
        gm[s].live = 0;
        gm[s].tapped = 0;
    }
}

/* quiet_only: splatters and echo ghosts may only take a free slot or an
 * older quiet slot, never a real blob. Returns NS when there is no slot. */
static uint32_t gm_spawn_paint(uint32_t paint, uint32_t track, uint32_t note, uint32_t vel,
                               int32_t x, int32_t y, int32_t vx, int32_t vy,
                               uint32_t life, uint32_t rad, uint32_t quiet, uint32_t quiet_only)
{
    uint32_t i, s = NS;
    gm_shape_t *l;
    for (i = 0; i < NS; i++)
        if (!gm[i].live) { s = i; break; }
    if (s == NS && quiet_only)
        for (i = 0; i < NS; i++)
            if (gm[i].quiet && (s == NS || gm[i].born < gm[s].born))
                s = i;
    if (s == NS) {
        if (quiet_only)
            return NS;
        s = NS;                                          /* steal the oldest blob that is not hand-held: */
        for (i = 0; i < NS; i++)                         /* a held blob keeps its slot however old it is, */
            if (!gm_slot_is_held(i) && (s == NS || gm[i].born < gm[s].born))
                s = i;
        if (s == NS) {                                   /* every slot held (only if > NS keys are down): the oldest goes */
            s = 0;
            for (i = 1; i < NS; i++)
                if (gm[i].born < gm[s].born)
                    s = i;
        }
    }
    gm_release_shape(s);
    l = &gm[s];
    memset(l, 0, sizeof *l);
    l->paint = (uint8_t)(paint % GM_NPAINT);
    l->pal = (uint8_t)(gm_rnd() % gm_pal_use);          /* every spawn rolls a fresh palette entry for its display colour */
    l->dform = (uint8_t)(gm_rnd() % GM_NFORM);           /* this note's shape, drawn once, kept for life */
    l->voice = (uint8_t)track;
    l->pvoice = (uint8_t)track;
    l->live = 1;
    l->quiet = (uint8_t)(quiet != 0u);
    l->born = fm1_ms;
    l->touch = fm1_ms;
    l->life = life ? life : gm_decay_ms();
    l->op = 255u << 8;
    l->note = (uint8_t)note;
    l->vel = (uint8_t)vel;
    l->vel0 = (uint8_t)vel;
    l->x = x;
    l->y = y;
    l->vx = vx;
    l->vy = vy;
    l->sc = quiet ? 195 : 150;     /* gentle pop from 150 (was 40: a 6x swell) */
    l->scv = quiet ? 25 : 0;
    l->spin = (int32_t)(gm_rnd() % 7u) - 3;
    if (!l->spin)
        l->spin = 1;
    l->ang = (uint8_t)(gm_rnd() & 255u);
    l->rad = (int32_t)(rad ? rad : (uint32_t)GM_RADU(l->paint) * (uint32_t)gm_ctl.size / 100u);
    if (l->rad < (int32_t)(48u / SXN))
        l->rad = (int32_t)(48u / SXN);
    gm_shape_set(s);
    gm_tint[s] = (uint16_t)((l->paint << 12) | (l->dform << 8) | 4u);   /* true paint high, form mid, amount 4 */
    return s;
}

/* a key pops out anywhere on the sheet: X and Y are both randomised on
 * every spawn (nothing about the place depends on the note), as are the
 * direction and speed. In the NONE world the shape instead sits still
 * at the centre, large. */
static void gm_key_pos(uint32_t k, int32_t *x, int32_t *y, int32_t *vx, int32_t *vy)
{
    uint32_t v = 6u + gm_rnd() % 9u;
    (void)k;
    v = v * gm_ctl.tempo / 256u;
    if (v < 2u)
        v = 2u;
    if (v > 26u)
        v = 26u;
    v = v * GW / 120u;                                   /* keep screen speeds when the grid halves */
    if (v < 1u)
        v = 1u;
    if (gm_ctl.mood == 2u) {                             /* none: the centre of the sheet, still */
        *x = GMX / 2;
        *y = GMY / 2;
        *vx = 0;
        *vy = 0;
        return;
    }
    {   /* anywhere across the field, Q4 units (margin scales with the grid) */
        int32_t mgx = GMX / 6, mgy = GMY / 6;
        *x = mgx + (int32_t)(gm_rnd() % (uint32_t)(GMX - 2 * mgx));
        *y = mgy + (int32_t)(gm_rnd() % (uint32_t)(GMY - 2 * mgy));
    }
    *vy = -(int32_t)(v * 3u / 4u + 3u);
    if (gm_ctl.flip)
        *vy = -(int32_t)*vy;
    *vx = (int32_t)(gm_rnd() % (2u * v + 1u)) - (int32_t)v;
    if (!*vx && !*vy)
        *vx = 2;
}

/* ------------------------------------------------------------ the keys --- */
static uint32_t gm_group(uint32_t k, uint32_t *deg)      /* 9 keys per paint pot */
{
    *deg = k % 9u;
    return k / 9u;
}

static uint32_t gm_note_key(uint32_t k)                  /* key 0..26, low to high, never repeating */
{
    uint32_t sc = gm_ctl.scale % GM_NSCALE, len = GM_SCALE_LEN[sc];
    int32_t step = (int32_t)GM_SCALES[sc][k % len] + 12 * (int32_t)(k / len);
    int32_t n = (int32_t)GM_PBASE + step + (((int32_t)gm_ctl.root % 12 + 12) % 12) + gm_ctl.trans;
    return (uint32_t)(n < 1 ? 1 : n > 127 ? 127 : n);
}

/* Scale, root (KNOB 4) and transpose (OCT buttons) all feed gm_note_key, and
 * the loop already follows them (it stores keys, not pitches). Notes already
 * sounding store pitches, so retune them here: a hand-held note moves on its
 * zone track, a SAVE-frozen note on track 4. The key's blob follows to the
 * new pitch, so held-slot and wall logic keep seeing the pitch it sounds. */
static void gm_retune_held(void)
{
    uint32_t k;
    for (k = 0; k < 27u; k++) {
        uint32_t n = gm_note_key(k), ok_hand = gm_key[k], ok_hold = gm_hold_note[k], s;
        if (ok_hand && ok_hand != n) {
            uint32_t deg;
            uint32_t li = gm_group(k, &deg);
            gm_q_off(&trk[li], ok_hand);
            gm_q_on(&trk[li], n, 100u);
            gm_key[k] = (uint8_t)n;
            gm_anchor_push(n);
        }
        if (ok_hold && ok_hold != n) {
            gm_q_off(&trk[4], ok_hold);
            gm_q_on(&trk[4], n, 80u);
            gm_hold_note[k] = (uint8_t)n;
        }
        s = gm_slot_of[k];
        if (s < NS && gm[s].live && (gm[s].note == ok_hand || gm[s].note == ok_hold))
            gm[s].note = (uint8_t)n;
    }
    gm_protect_refresh();
}


/* Every note the toy makes by itself (wall retriggers, merged chords,
 * sparkle blips) is retuned to the nearest I or V of the anchor: the
 * lowest note the hand is holding, or the most recent hand note in the
 * rolling 5-note window, or KNOB 4's root. Hand notes themselves and
 * loop playback keep their exact pitches. */
static uint32_t gm_harmonize(uint32_t note)
{
    int32_t anchor = -1, kk, pc, cand, best, bd = 1000000;
    for (kk = 0; kk < 27; kk++)
        if (gm_key[kk] && (anchor < 0 || gm_key[kk] < anchor))
            anchor = gm_key[kk];
    if (anchor < 0 && gm_anchor_n)
        anchor = gm_anchor_hist[4];
    if (anchor < 0)
        anchor = (int32_t)GM_PBASE + (((int32_t)gm_ctl.root % 12) + 12) % 12 + gm_ctl.trans;
    pc = ((anchor % 12) + 12) % 12;
    best = anchor;
    for (cand = pc ? pc : 12; cand <= 127; cand += 12) {
        int32_t dd = cand - (int32_t)note;
        if (dd < 0)
            dd = -dd;
        if (dd < bd) {
            bd = dd;
            best = cand;
        }
    }
    for (cand = (pc + 7) % 12 ? (pc + 7) % 12 : 12; cand <= 127; cand += 12) {
        int32_t dd = cand - (int32_t)note;
        if (dd < 0)
            dd = -dd;
        if (dd < bd) {
            bd = dd;
            best = cand;
        }
    }
    return (uint32_t)clamp(best, 1, 127);
}

static int gm_note_held(uint32_t note)                   /* a hand is sounding it, or the SAVE-frozen chord is */
{
    uint32_t k;
    if (!note)
        return 0;
    for (k = 0; k < 27u; k++)
        if (gm_key[k] == note || gm_hold_note[k] == note)
            return 1;
    return 0;
}

static int gm_frozen_pitch(uint32_t note)
{
    uint32_t k;
    if (!note)
        return 0;
    for (k = 0; k < 27u; k++)
        if (gm_hold_note[k] == note)
            return 1;
    return 0;
}

/* A wall hit is the same note again, quieter than a hand playing it:
 * a blob bouncing is background, a key pressed is the lead. Every hit
 * keeps two fifths of the blob's loudness, so bounces go roughly
 * 25%, 10%, 4% of the played note and stop, each gated for half the
 * usual tap: a short tail, never a long ringing. Two
 * gaps (500 ms for one blob, 140 ms between any two) keep it musical.
 * A bounce never interrupts a note a hand is holding: while that pitch
 * is held the blob still squashes, but it says nothing and spends
 * nothing, so the held note keeps ringing clean. */
static void gm_hit(gm_shape_t *l, uint32_t now, uint32_t *budget)
{
    uint32_t n = l->note;
    int32_t vel;
    if (l->quiet)
        return;
    if (gm_note_held(l->note)) {                         /* the hand owns this blob's pitch: it never */
        l->scv += 45;                                   /* retriggers, and nothing here touches that note */
        return;
    }
    n = gm_harmonize(n);                                 /* wall notes are I or V of the player's anchor */
    /* (adopted into l->note only once the hit actually plays, below) */
    if (gm_note_held(n)) {                               /* a hand owns this pitch: no re-attack */
        l->scv += 45;
        return;
    }
    if (!*budget || now < gm_next_hit || now - l->hit < GM_SHAPE_GAP)
        return;
    if (l->vel <= 10u)
        return;                                          /* this blob's echoes have tailed off */
    vel = (int32_t)l->vel * (int32_t)(l->op >> 8) / 255 / 4;   /* background, not lead (halved again from a half) */
    if (vel < 1) vel = 1;
    l->vel = (uint8_t)((uint32_t)l->vel * 2u / 5u);      /* keep 40%: the next hit is much quieter, then done */
    if (!gm_note_held(l->note))
        gm_q_off(&trk[l->pvoice], l->note);             /* release the pitch actually sounding (it may */
    gm_q_on(&trk[4], n, (uint32_t)vel);                 /* differ from n: the old off left notes stuck, */
                                                         /* and a held pitch is never released here) */
    l->note = (uint8_t)n;                                /* the blob adopts the I/V pitch from here on */
    l->pvoice = 4;                                       /* the background track: its own darker filter */
    /* (the CA sheet steps on the tempo grid now, not on notes) */
    l->tapped = 1;
    l->tsnd = 1;                                                   /* this hit turned the note on above */
    l->tap_off = now + gm_ctl.tap / 2 + (l->paint >= 3u ? 130u : 0u);   /* short gate: no long ringing */
    l->hit = now;
    l->scv += 45;                                       /* boing */
    gm_next_hit = now + GM_HIT_GAP;
    (*budget)--;
}

/* One key, whether a hand, the loop or the gentle auto rain, makes one
 * note and one paint blob. A hand (and the REC loop replaying a hand)
 * plays at full velocity; the auto rain plays at about half, so it
 * sits behind a human lead. Auto blobs are never written to the loop.
 * (Wall retriggers are quieter still: a quarter of the blob's loudness.)
 * Nothing but the hand itself re-attacks a pitch a hand is holding:
 * loop playback, the rain and EDIT all leave a held lead note alone.
 * A loop/edit note whose pitch is held still pops its blob, but makes
 * no sound at all: the hand owns that pitch outright, and a long held
 * note is never pulled out from under the player by its own loop. The
 * blob is marked silent (tsnd 0), so its gate releases nothing either;
 * a frozen pitch is in particular never noted-off on track 4 by a loop
 * gate, a recycled slot or a sparkle blip. */
static void gm_trigger(uint32_t k, int32_t hold, int32_t from_auto)
{
    uint32_t deg, li, n, vel, s;
    int32_t x, y, vx, vy;
    li = gm_group(k, &deg);
    n = gm_note_key(k);
    uint32_t gate = gm_gate_ms;                          /* the loop's gate for this trigger, consumed now */
    gm_gate_ms = 0;
    if (!hold && from_auto && gm_note_held(n))
        return;                                          /* the auto rain still skips a held pitch */
    int silent = (!hold && gm_note_held(n)) || (gm_ctl.arp_mode && !hold);   /* a loop/edit note on a held pitch: blob yes, sound no. While the arpeggio runs, one-shot notes (EDIT pokes) join its set instead of sounding direct — but a hand press (hold) always sounds direct at full velocity over the arp and never joins its set; wall bounces never come through gm_trigger, so they still sound on their own */
    if (silent && gm_ctl.arp_mode && !hold) {           /* a one-shot poke (EDIT) waits in the arpeggio set until the next quaver step has had its chance at it */
        gm_arp_trans[k] = (uint8_t)n;
        gm_arp_trans_off[k] = fm1_ms + gm_ctl.tap + gm_loop_ms() / 16u;   /* one quaver of the two-bar loop */
    }
    uint32_t tli = silent ? 4u : li;                     /* (its tapped gate releases the background track) */
    if (!from_auto)
        gm_key_hist_push(k);                             /* hands (and the loop replaying them) drive the scope scale */
    if (hold)
        gm_anchor_push(n);                               /* the player's own notes, for the retrigger anchor */
    vel = 100u;                                          /* hardware default: the FM-1 keys have no velocity */
    if (from_auto)
        vel = vel * 55u / 100u;                            /* background rain stays behind the lead */
    if (!silent)
        gm_q_on(&trk[tli], n, vel);
    gm_key_pos(k, &x, &y, &vx, &vy);
    if (gm_ctl.mood == 2u) {                             /* none: one large shape at a time, at the centre */
        uint32_t i2;
        for (i2 = 0; i2 < NS; i2++)                      /* hand-held blobs are never swept away */
            if (!gm_slot_is_held(i2))
                gm_release_shape(i2);
    }
    {   /* the mixing game spawns a pure primary at random (never a mixture or mud, which used to take the
           field); the display colour is a random palette entry rolled in gm_spawn_paint */
        uint32_t paint = gm_rnd() % 3u;
        s = gm_spawn_paint(paint, tli, n, vel, x, y, vx, vy, 0u,
                           gm_ctl.mood == 2u ? (uint32_t)GM_RADU(paint) * 140u / 100u : 0u, 0u, 0u);
    }
    if (s == NS)
        return;
    if (hold) {
        gm_key[k] = (uint8_t)n;
        gm_slot_of[k] = s;
        gm_protect_refresh();                            /* the voice budget must never steal this voice */
    } else {
        gm[s].tapped = 1;                                /* always tapped: the gate releases it, held pitch or not */
        gm[s].tsnd = silent ? 0u : 1u;                   /* a silent blob turned on nothing: its gate must release nothing (track 4 at a frozen pitch is the SAVE chord's voice) */
        gm[s].tap_off = fm1_ms + (gate ? gate : gm_ctl.tap);   /* the loop's held length, or the usual tap */
    }
    gm_vis.note = (uint8_t)k;
    gm_vis.touched = 1;
    /* (the CA sheet steps on the tempo grid now, not on notes) */
    if (!from_auto) {
        gm_ctl.last_hand = fm1_ms;
        if (gm_loop_state == 1u && gm_loop_n < GM_LOOP_MAX) {
            uint32_t dt = fm1_ms - gm_loop_start;
            if (dt < gm_loop_ref_ms()) {
                gm_loop[gm_loop_n].t = (uint16_t)dt;
                gm_loop[gm_loop_n].len = 0;              /* held length filled in on release (or at the barline) */
                gm_loop[gm_loop_n].k = (uint8_t)k;
                gm_loop_n++;
            }
        }
    }
}

/* The arpeggio (ARP button cycles off/up/down/up-down/random): one note per quaver on the tempo grid
 * in the mode's order, working its own set only — a SAVE-frozen chord, EDIT pokes until their gate ends,
 * and the REC loop's keys. Keys under the player's hands are NOT in the set: a hand press plays direct at
 * full velocity and sustains as a melody over the arp, and never steers its pattern. Two lanes: loop-only
 * notes are performed by the arp on their own zone tracks at full velocity — the loop bends to the arp
 * (gm_loop_poll rests its triggers) but keeps its sound — while frozen/poked steps ride quietly (55) on
 * the background track (track 4, one voice at a time). If the melody lands on a pitch the arp wants, the
 * arp rests that step (below) instead of doubling it. Wall bounces are exempt (they never come through
 * gm_trigger; gm_hit sounds them direct). With nothing in its set it rests. Each step pops its blob. */
static uint32_t gm_arp_last;                             /* last pitch the arp played (0 = none): stepping is anchored on pitch, so notes joining/leaving the set never restart the pattern */
static int32_t gm_arp_dir = 1;
static void gm_arp_step(void)
{
    uint32_t akeys[27], pitches[27], kinds[27], nh = 0, k, idx, kk, n, li, vel;
    int32_t x, y, vx, vy;
    uint32_t s;
    if (gm_loop_state != 2u) {                                     /* the loop stopped performing: release its arp lane */
        uint32_t z;
        for (z = 0; z < 3u; z++)
            if (gm_arp_prevz[z]) { gm_q_off(&trk[z], (uint8_t)gm_arp_prevz[z]); gm_arp_prevz[z] = 0; }
    }
    gm_protect_refresh();                                          /* arp lane pitches changed: re-mark who must not be shed */
    for (k = 0; k < 27u; k++) {                        /* the arp's own set, ascending by key: frozen, poked, looped (hands are isolated: they play over it, never in it) */
        uint32_t p, kind = 0;
        if (gm_hold_note[k])
            p = gm_hold_note[k];
        else if (gm_arp_trans[k] && fm1_ms < gm_arp_trans_off[k])
            p = gm_arp_trans[k];
        else if (gm_loop_state == 2u && gm_loop_n) {
            uint32_t i;
            p = 0;
            for (i = 0; i < gm_loop_n; i++)
                if (gm_loop[i].k == k) { p = gm_note_key(k); kind = 1u; break; }
        } else
            continue;
        if (!p)
            continue;
        akeys[nh] = k;
        pitches[nh] = p;
        kinds[nh] = kind;
        nh++;
    }
    if (!nh)
        return;
    if (gm_ctl.arp_mode == 4u) {                                   /* random */
        idx = gm_rnd() % nh;
    } else {
        int32_t dir = gm_ctl.arp_mode == 2u ? -1 : gm_ctl.arp_mode == 3u ? gm_arp_dir : 1;
        uint32_t i;
        idx = nh;
        for (i = 0; i < nh; i++)                                   /* the next pitch past the last one played, in the current direction */
            if (dir > 0 ? (pitches[i] > gm_arp_last && (idx == nh || pitches[i] < pitches[idx]))
                        : (pitches[i] < gm_arp_last && (idx == nh || pitches[i] > pitches[idx])))
                idx = i;
        if (idx == nh) {                                           /* ran off the end */
            if (gm_ctl.arp_mode == 3u) {
                gm_arp_dir = -gm_arp_dir;
                dir = gm_arp_dir;
                for (i = 0; i < nh; i++)
                    if (dir > 0 ? (pitches[i] > gm_arp_last && (idx == nh || pitches[i] < pitches[idx]))
                                : (pitches[i] < gm_arp_last && (idx == nh || pitches[i] > pitches[idx])))
                        idx = i;
            }
            if (idx == nh)
                idx = dir > 0 ? 0u : nh - 1u;                      /* wrap (up/down with one pitch lands here too) */
        }
    }
    kk = akeys[idx];
    n = pitches[idx];
    gm_arp_last = n;
    li = kk / 9u;
    if (gm_note_held(n)) {                               /* already ringing from a hand or the frozen chord? the arp rests on it (the pattern still advances, and its own lane releases the last note) */
            if (gm_arp_prev && !(gm_blip.on && gm_blip.note == gm_arp_prev)) {
                if (!gm_frozen_pitch(gm_arp_prev))       /* frozen since: the layer owns that voice now */
                    gm_q_off(&trk[4], (uint8_t)gm_arp_prev);
                gm_arp_prev = 0;
            }
            return;
    }
    if (kinds[idx]) {                                              /* a loop note: performed on its own track at loop velocity */
        vel = 100u;
        if (gm_arp_prevz[li] && gm_arp_prevz[li] != n)
            gm_q_off(&trk[li], (uint8_t)gm_arp_prevz[li]);
        gm_q_on(&trk[li], n, vel);
        gm_arp_prevz[li] = n;
    } else {                                                       /* held/frozen/poked: a quiet background layer over the direct sound */
        vel = 55u;
        if (gm_arp_prev && gm_arp_prev != n && !(gm_blip.on && gm_blip.note == gm_arp_prev) && !gm_frozen_pitch(gm_arp_prev))   /* (a sparkle blip sounding that pitch on track 4 releases it itself; a frozen pitch's voice is the layer's now) */
            gm_q_off(&trk[4], (uint8_t)gm_arp_prev);
        gm_q_on(&trk[4], n, vel);
        gm_arp_prev = n;
    }
    gm_protect_refresh();                                          /* (the lane pitches just changed hands) */
    gm_key_pos(kk, &x, &y, &vx, &vy);
    if (gm_ctl.mood == 2u) {                                       /* none: one large shape at a time, at the centre */
        uint32_t i2;
        for (i2 = 0; i2 < NS; i2++)
            if (!gm_slot_is_held(i2))
                gm_release_shape(i2);
    }
    {   /* arp spawns roll a pure primary too (see gm_trigger) */
        uint32_t paint = gm_rnd() % 3u;
        s = gm_spawn_paint(paint, li, n, vel, x, y, vx, vy, 0u,
                           gm_ctl.mood == 2u ? (uint32_t)GM_RADU(paint) * 140u / 100u : 0u, 0u, 0u);
    }
    if (s != NS) {
        gm[s].tapped = 1;
        gm[s].tsnd = 1;                                  /* the step turned its note on above */
        gm[s].tap_off = fm1_ms + gm_ctl.tap;
    }
    gm_vis.note = (uint8_t)kk;
    gm_vis.touched = 1;
}

/* two blobs meet: same paint feeds, mud eats, otherwise they mix.
 * A hand-held blob never takes part: it cannot be fed, eaten, mixed
 * away or have a loop blob merge into it from under the player's hand. */
static void gm_collide(uint32_t now)
{
    uint32_t i, j;
    for (i = 0; i < NS; i++) {
        gm_shape_t *a = &gm[i];
        if (!a->live || a->quiet || now - a->touch < 350u || gm_slot_is_held(i))
            continue;
        for (j = i + 1u; j < NS; j++) {
            gm_shape_t *b = &gm[j];
            int32_t dx, dy, ra, rb, rr;
            if (!b->live || b->quiet || now - b->touch < 350u || gm_slot_is_held(j))
                continue;
            dx = b->x - a->x;
            dy = b->y - a->y;
            ra = a->rad * a->sc >> 8;
            rb = b->rad * b->sc >> 8;
            /* same paint bounces at a touch; different paints must bump properly to mix.
             * In carousel the ring is calm: neighbours only engage on a deep
             * overlap (55% of the usual reach), so merely touching while
             * orbiting past stays quiet */
            rr = (GM_MASK[a->paint] == GM_MASK[b->paint]) ? (ra + rb) * 3 / 4 : (ra + rb) >> 1;
            if (gm_ctl.mood == 0u)
                rr = rr * 55 / 100;
            if (dx * dx + dy * dy >= rr * rr)
                continue;
            if (GM_MASK[a->paint] == GM_MASK[b->paint]) {   /* same paint: feed the bigger one */
                gm_shape_t *big = a->rad >= b->rad ? a : b;
                gm_shape_t *sml = big == a ? b : a;
                big->rad = (int32_t)((uint32_t)big->rad * 11u / 10u);
                if (big->rad > (int32_t)GM_RADU(big->paint) * gm_ctl.size / 100 * 15 / 10)
                    big->rad = (int32_t)GM_RADU(big->paint) * gm_ctl.size / 100 * 15 / 10;
                big->scv += 90;
                sml->scv -= 55;
                {   /* bounce apart */
                    int32_t tvx = a->vx, tvy = a->vy;
                    a->vx = b->vx; a->vy = b->vy;
                    b->vx = tvx; b->vy = tvy;
                    a->x = a->x - dx / 3; a->y = a->y - dy / 3;
                    b->x = b->x + dx / 3; b->y = b->y + dy / 3;
                }
                gm_blip_play(4u, (uint32_t)big->note + 12u + GM_PENT[gm_rnd() % 5u], 36u, 160u);   /* sparkle inherits the parent's octave */
                a->touch = b->touch = now;
            } else if (a->paint == 6u || b->paint == 6u) {  /* mud eats the other blob */
                gm_shape_t *mud = a->paint == 6u ? a : b;
                gm_shape_t *food = mud == a ? b : a;
                gm_release_shape(food == a ? i : j);
                mud->rad = (int32_t)((uint32_t)mud->rad * 21u / 20u);
                if (mud->rad > (int32_t)GM_RADU(6) * gm_ctl.size / 100 * 23 / 20)
                    mud->rad = (int32_t)GM_RADU(6) * gm_ctl.size / 100 * 23 / 20;
                mud->scv += 95;
                gm_blip_play(3u, (uint32_t)(mud->note ? mud->note + 12u : 48u), 40u, 180u);   /* mud's own octave, up one */
                mud->touch = now;
            } else {                                         /* mix! */
                uint8_t mask = (uint8_t)(GM_MASK[a->paint] | GM_MASK[b->paint]);
                uint32_t np = GM_PAINT_OF_MASK[mask];
                uint32_t note = a->note < b->note ? a->note : b->note;
                int32_t mx = (a->x + b->x) / 2, my = (a->y + b->y) / 2;
                int32_t mvx = (a->vx + b->vx) / 2, mvy = (a->vy + b->vy) / 2;
                uint32_t s;
                if (np == 6u) {
                    note = (uint32_t)(36 + gm_ctl.trans < 1 ? 1 : 36 + gm_ctl.trans);
                    mvx /= 2;                            /* mud is heavy and slow */
                    mvy /= 2;
                }
                uint32_t rem_a = a->life * (a->op >> 8) / 255u, rem_b = b->life * (b->op >> 8) / 255u;
                uint32_t rem = rem_a < rem_b ? rem_a : rem_b;   /* the mixture inherits the parents' remaining life, */
                uint16_t opm = a->op < b->op ? a->op : b->op;   /* so crowds cannot refresh each other for ever */
                if (rem < 600u)
                    rem = 600u;
                gm_release_shape(i);
                gm_release_shape(j);
                {   /* a mixture plays at 10% of a key trigger's velocity (about 10 against a hand's 100) */
                    uint32_t mvel = ((uint32_t)a->vel0 + (uint32_t)b->vel0) / 20u;
                    if (mvel < 4u)
                        mvel = 4u;
                    note = gm_harmonize(note);           /* merged chords land on I or V too */
                    gm_q_on(&trk[3], note, mvel);
                    s = gm_spawn_paint(np, 3u, note, mvel, mx, my, mvx, mvy, 0u, 0u, 0u, 0u);
                }
                if (s != NS) {
                    gm[s].tapped = 1;
                    gm[s].tsnd = 1;                      /* the mixture turned its note on above */
                    gm[s].tap_off = now + 1000u;       /* the mixed chord rings, then lets itself go */
                    gm[s].touch = now;
                    gm[s].sc = 205;
                    gm[s].scv = 55;
                    gm[s].op = opm;
                    gm[s].life = rem;
                    if (np == 6u) {                      /* mud is a brief monster, not a takeover */
                        gm[s].life = 2600u;
                        gm[s].rad = (int32_t)GM_RADU(6) * 85 / 100;
                        gm[s].spin /= 3;
                        gm[s].sc = 252;
                        gm[s].scv = 35;
                    }
                    gm_corners(s);
                }
                gm_blip_play(4u, note + 12u + GM_PENT[gm_rnd() % 3u], 12u, 160u);   /* the merged note's own octave */
                return;                                    /* slots moved: scan again next frame */
            }
            break;                                         /* a touched blob rests this frame */
        }
    }
}

void geomode_keys(uint32_t cur, uint32_t ch)
{
    uint32_t k;
    if (kb_boot_hold)
        return;
    for (k = 0; k < 27u; k++) {
        if (!((ch >> k) & 1u))
            continue;
        if ((cur >> k) & 1u) {
            uint32_t deg, li;
            li = gm_group(k, &deg);
            if (gm_key[k])
                gm_q_off(&trk[li], gm_key[k]);
            gm_trigger(k, 1, 0);
        } else if (gm_key[k]) {
            uint32_t deg, li, s;
            li = gm_group(k, &deg);
            gm_q_off(&trk[li], gm_key[k]);               /* the frozen copy lives on track 4 now, untouched by this */
            s = gm_slot_of[k];
            if (s < NS && gm[s].live && gm[s].note == gm_key[k] && gm[s].tapped) {
                gm_tap_release(s);                       /* (nothing if this blob never sounded the pitch, or the frozen layer owns it on track 4) */
                gm[s].tapped = 0;
            }
            if (gm_loop_state == 1u) {                   /* the held length: close this note's event */
                uint32_t ei = gm_loop_n;
                while (ei > 0u) {
                    ei--;
                    if (gm_loop[ei].k == (uint8_t)k && !gm_loop[ei].len) {
                        uint32_t dt = fm1_ms - gm_loop_start, t0 = gm_loop[ei].t;
                        uint32_t room = gm_loop_ref_ms() > t0 ? gm_loop_ref_ms() - t0 : 0u;
                        uint32_t d = dt > t0 ? dt - t0 : 1u;
                        if (d > room)
                            d = room;
                        gm_loop[ei].len = (uint16_t)(d ? d : 1u);
                        break;
                    }
                }
            }
            gm_key[k] = 0;
            gm_protect_refresh();
        }
    }
}

/* --------------------------------------------------------------- knobs --- */
/* Every knob does one thing you can see or hear at once. Nothing is
 * labelled on the screen; turn a knob and the blobs answer. Knobs are
 * read through panel_enc() (role -> the panel table's matrix encoder,
 * as calibrated on the unit): reading fm1_enc_take() by role number
 * instead shifts every knob after ALGORITHM by one position, so the
 * hardware PRESETS knob landed in the KNOB 4 slot. */
/* One sound for the whole keyboard, chosen by PRESETS: every track
 * (the three paint pots, the mixed paints and the sparkle blips) runs
 * the same engine, preset and envelope within a family. The colours
 * and shapes still change along the keys; the sound does not. Tracks
 * stay separate parts only so notes can overlap without stealing each
 * other's voices. Families: ROUND (sine, opened up), PLUCK (triangle,
 * the boot sound), TINE (FM6 tine EP: the bell's softer cousin, kept
 * for its difference from the others), DREAM (soft pad), SINE (analog
 * sine key: the gentle one, no bell anywhere near it), PWM (analog PWM
 * strings) and STRINGS (analog strings). ROUND is a re-voiced SUB BASS,
 * not a preset of its own. */
static const uint8_t GM_FAM_ENV[7][4] = {                /* ATK DEC SUS REL, per family (the default envelope) */
    {0u, 35u, 72u, 18u}, {0u, 35u, 72u, 18u}, {0u, 60u, 100u, 40u}, {30u, 60u, 90u, 60u}, {0u, 45u, 85u, 45u},
    {20u, 45u, 90u, 50u}, {40u, 50u, 95u, 65u},
};
static const uint8_t GM_ENV_SHORT[7][3] = {              /* SHORT's DEC SUS REL per family (ROUND, PLUCK, TINE, DREAM, SINE, PWM, STRINGS);
                                                        * DEC/REL are times (tools/gen_tables.py: index 0 = 1 ms, 127 = 10 s
                                                        * nominal): DEC settles to SUS, REL is the release tail. PLUCK and
                                                        * DREAM need a longer fall and more sustain to stay musical;
                                                        * ROUND and TINE keep the brief ping. Attack forced to 0 below */
    {24u, 22u, 40u}, {55u, 30u, 55u}, {24u, 22u, 40u}, {70u, 35u, 60u}, {40u, 28u, 50u},
    {45u, 30u, 55u}, {60u, 35u, 65u},
};
static const uint8_t GM_ENV_OVERRIDE[2][3] = {           /* MID, OPEN's DEC SUS REL */
    {60u, 55u, 88u},                                     /* MID: ~80 ms settle to 43%, ~0.6 s release */
    {85u, 110u, 102u},                                   /* OPEN: ~0.5 s settle to 86%, ~1.6 s release (long, not extreme) */
};
/* TINE is FM6 (ownenv): the track ADSR does nothing there, the patch's operator envelopes rule.
 * P_E4 is FM6's MEG macro; in geomode fm6_sync shifts every operator's rates by it (eng_fm6.c). */
static const int8_t GM_ENV_MEG[4] = {0, -64, -24, 40};   /* off, SHORT (rates +40), MID (+15), OPEN (-25) */
static void gm_env_apply(void)                           /* write the ENV mode's DEC/SUS/REL (or the family's, when off) on every track */
{
    uint32_t i;
    for (i = 0; i < 5u; i++) {
        if (gm_ctl.env_mode == 1u) {
            trk[i].p[P_DEC] = GM_ENV_SHORT[gm_ctl.family % 7u][0];
            trk[i].p[P_SUS] = GM_ENV_SHORT[gm_ctl.family % 7u][1];
            trk[i].p[P_REL] = GM_ENV_SHORT[gm_ctl.family % 7u][2];
        } else if (gm_ctl.env_mode >= 2u && gm_ctl.env_mode <= 3u) {
            trk[i].p[P_DEC] = GM_ENV_OVERRIDE[gm_ctl.env_mode - 2u][0];
            trk[i].p[P_SUS] = GM_ENV_OVERRIDE[gm_ctl.env_mode - 2u][1];
            trk[i].p[P_REL] = GM_ENV_OVERRIDE[gm_ctl.env_mode - 2u][2];
        } else {
            trk[i].p[P_DEC] = GM_FAM_ENV[gm_ctl.family % 7u][1];
            trk[i].p[P_SUS] = GM_FAM_ENV[gm_ctl.family % 7u][2];
            trk[i].p[P_REL] = GM_FAM_ENV[gm_ctl.family % 7u][3];
        }
        trk[i].p[P_ATK] = gm_ctl.env_mode == 1u ? 0 : GM_FAM_ENV[gm_ctl.family % 7u][0];
        /* SHORT's attack is forced to 0: DREAM's family attack (30, ~9 ms) would swallow the transient
         * before its fast decay even starts */
        if (gm_ctl.family == 2u)                         /* TINE (FM6): bend the patch envelopes instead (see GM_ENV_MEG) */
            trk[i].p[P_E4] = GM_ENV_MEG[gm_ctl.env_mode & 3u];
    }
}
static void gm_apply_family(uint32_t fam, uint32_t at_init)
{
    static const uint8_t ENG[7] = {0u, 0u, ENGI_FM6, 0u, 0u, 0u, 0u}; /* ANALOG, ANALOG, FM6, ANALOG, ANALOG, ANALOG, ANALOG */
    static const uint8_t PR[7] = {7u, 8u, 0u, 1u, 5u, 3u, 11u};   /* SUB BASS, PLUCK, TINE EP, SOFT PAD, SINE KEY, PWM STR, STRINGS */
    static const int8_t WAVE[7] = {3, 2, -1, -1, 3, -1, -1};     /* sine, triangle, FM patch, pad's saw, sine, preset's PWM, preset's saw */
    static const uint8_t CUT[7] = {92u, 80u, 0u, 0u, 0u, 0u, 0u};/* ROUND's SUB BASS preset sits at 40: too dark */
    static const uint8_t RES[7] = {14u, 0u, 0u, 0u, 0u, 0u, 0u}; /* a gentle presence peak for ROUND */
    static const uint8_t OMIX[7] = {20u, 0u, 0u, 0u, 0u, 0u, 0u};/* ROUND: a whisper of the detuned second osc */
    static const uint8_t ODTN[7] = {5u, 0u, 0u, 0u, 0u, 0u, 0u};
    uint32_t i;
    fam %= 7u;
    gm_ctl.family = (uint8_t)fam;
    for (i = 0; i < 5u; i++) {
        track_t *t = &trk[i];
        set_engine_of(t, ENG[fam]);
        apply_preset_to(t, PR[fam]);
        t->p[P_VOICE] = V_POLY;             /* Paint Blobs is chords and overlapping blobs: every family polyphonic
                                               * (ROUND's SUB BASS preset is mono: legato would slide the loop's
                                               * notes away under a hand on the same track) */
        if (at_init)
            t->engine = t->eng_req;
        if (ENG[fam] == 0u && WAVE[fam] >= 0)
            t->p[P_E0] = WAVE[fam];
        if (CUT[fam])
            t->p[P_E4] = CUT[fam];
        if (ENG[fam] == 0u) {
            if (RES[fam])
                t->p[P_E5] = RES[fam];
            if (OMIX[fam])
                t->p[P_E2] = OMIX[fam];
            if (ODTN[fam])
                t->p[P_E1] = ODTN[fam];
        }
        t->p[P_ATK] = GM_FAM_ENV[fam][0];
        t->p[P_DEC] = GM_FAM_ENV[fam][1];
        t->p[P_SUS] = GM_FAM_ENV[fam][2];
        t->p[P_REL] = GM_FAM_ENV[fam][3];
        t->p[P_LEVEL] = 100;
        gm_fxbase[i][0] = 6u;                            /* DIST */
        gm_fxbase[i][1] = 12u;                           /* CHOR (the fixed jelly amount adds to this) */
        gm_fxbase[i][2] = 18u;                           /* DLY base (KNOB 2 echo adds to this) */
        gm_fxbase[i][3] = 34u;                           /* REV base (KNOB 2 echo adds to this) */
        t->p[P_DIST] = 6;
        t->p[P_CHOR] = 12;
        t->p[P_DLY] = 18;
        t->p[P_REV] = 34;
    }
    /* track 4 is the background track (sparkle blips and wall retriggers):
     * same family sound, but darker, so retriggers sit behind the hand
     * notes with a filter of their own and never touch the hand tracks */
    if (ENG[fam] == 0u)
        trk[4].p[P_E4] = (int16_t)(trk[4].p[P_E4] * 55 / 100);
    else
        trk[4].p[P_E2] = (int16_t)clamp(trk[4].p[P_E2] - 24, -64, 63);
    gm_env_apply();                                      /* an ENV override rides on the new family too */
    if (!at_init && gm_ctl.freeze) {                       /* the preset load panicked track 4 (and may have switched its
                                                            * engine): re-voice the frozen chord on the new family, at its
                                                            * stepped volume, so changing PRESETS keeps what SAVE saved */
        trk[4].p[P_LEVEL] = GM_HOLD_LVL[gm_ctl.hold_level];
        for (i = 0; i < 27u; i++)
            if (gm_hold_note[i])
                gm_q_on(&trk[4], gm_hold_note[i], 80u);
        gm_protect_refresh();
    }
}

static void gm_knobs(void)
{
    int32_t d, i;
    static const uint8_t GM_MOOD_BG[3] = {0u, 1u, 2u};
    d = panel_enc(EN_SELECT);                        /* BPM: shown as a number at the bottom */
    if (d) {
        static char bpm_buf[6];
        uint32_t bpm;
        gm_ctl.bpm = (uint16_t)clamp((int32_t)gm_ctl.bpm + d * 2, 40, 240);
        gm_ctl.tempo = (uint16_t)(gm_ctl.bpm * 256u / 120u);   /* spawn speed follows the bpm */
        bpm = gm_ctl.bpm;
        bpm_buf[0] = (char)('0' + bpm / 100u);
        bpm_buf[1] = (char)('0' + (bpm / 10u) % 10u);
        bpm_buf[2] = (char)('0' + bpm % 10u);
        bpm_buf[3] = 0;
        gm_say(bpm_buf);
    }
    d = panel_enc(EN_ALGO);                          /* world: float / bounce / none */
    if (d) {
        int32_t m = (int32_t)gm_ctl.mood + d;
        uint8_t was_none = gm_ctl.mood == 2u;
        gm_ctl.mood = (uint8_t)((m % 3 + 3) % 3);
        gm_set_bg(GM_MOOD_BG[gm_ctl.mood]);
        for (i = 0; i < (int32_t)NS; i++)
            if (gm[i].live && !gm[i].quiet) {
                gm[i].scv += 60;
                if (gm_ctl.mood == 0u) { gm[i].vy /= 2; }
            }
        if (gm_ctl.mood == 2u)                         /* none starts empty: one centre shape at a time */
            for (i = 0; i < (int32_t)NS; i++)
                gm_release_shape((uint32_t)i);
        if (was_none && gm_ctl.mood != 2u)             /* leaving none: its centre blob was spawned oversize and still — shrink it to a normal blob */
            for (i = 0; i < (int32_t)NS; i++)
                if (gm[i].live)
                    gm[i].rad = (int32_t)((uint32_t)GM_RADU(gm[i].paint) * (uint32_t)gm_ctl.size / 100u);
        if (gm_ctl.mood == 1u)                         /* entering bounce: carousel zeroes velocities every frame, so blobs carried over would sit still forever — give the still ones a spawn velocity */
            for (i = 0; i < (int32_t)NS; i++)
                if (gm[i].live && !gm[i].vx && !gm[i].vy) {
                    int32_t tx, ty, tvx, tvy;
                    gm_key_pos(0, &tx, &ty, &tvx, &tvy);
                    gm[i].vx = tvx;
                    gm[i].vy = tvy;
                }
        memset(gm_sig, 0, sizeof gm_sig);               /* the sheet changed: repaint every cell */
        gm_dirty_all = 1;
        {
            static const char *const MOOD_WORD[3] = {"CAROUSEL", "BOUNCE", "NONE"};
            gm_say(MOOD_WORD[gm_ctl.mood]);
        }
    }
    d = panel_enc(EN_PRESET);                        /* PRESETS: the one sound for every key */
    if (d) {
        int32_t f = (int32_t)gm_ctl.family + (d > 0 ? 1 : -1);
        gm_apply_family((uint32_t)((f % 7 + 7) % 7), 0u);
        for (i = 0; i < (int32_t)NS; i++)
            if (gm[i].live)
                gm[i].scv += 110;                       /* every blob pops when the sound changes */
        {
            static const char *const FAM_WORD[7] = {"ROUND", "PLUCK", "TINE", "DREAM", "SINE", "PWM", "STRINGS"};
            gm_say(FAM_WORD[gm_ctl.family]);
        }
    }
    d = panel_enc(EN_K1);                            /* KNOB 1: the active effect's dry/wet intensity (fx.c) */
    if (d) {
        gm_fx_int = (uint8_t)clamp((int32_t)gm_fx_int + d * 4, 0, 127);
        gm_bar_val = gm_fx_int;                          /* no word for intensity: the little bar shows it */
        gm_bar_until = gm_now + 1500u;
        gm_word_invalidate();
        if (!gm_fx_mode) {                             /* effects off: twisting the dry/wet switches the first effect on */
            gm_fx_mode = 1u;                           /* (LOW, with its sheet; cycling FX back to NONE turns it off) */
            if (!gm_ca_init)
                gm_ca_fill(1u);
            else
                gm_dirty_all = 1;
        }
    }
    d = panel_enc(EN_K2);                            /* KNOB 2: echo = how much delay + reverb wet signal */
    if (d) {
        gm_ctl.echo = (uint8_t)clamp((int32_t)gm_ctl.echo + d * 4, 0, 127);
        gm_say_echo("ECHO", gm_ctl.echo / 26u);
    }
    d = panel_enc(EN_K3);                            /* KNOB 3: the CA rule dial (SCL steps the scale) */
    if (d) {
        uint32_t r = (gm_ca_rule + (uint32_t)d) & 255u;   /* drift rule by rule, wrapping 0..255 (no word: the number meant nothing to anyone) */
        gm_ca_rule = r;                                   /* new rows onwards from the last known row */
        if (!gm_ca_active()) {                            /* effects off: twisting the rule wakes the sheet (no effect sounds) */
            gm_ca_on = 1u;
            if (!gm_ca_init) {
                gm_ca_fill(1u);                           /* seed a patterned sheet (preset rule 110, pre-rolled) */
                gm_ca_rule = r;                           /* then the dial's rule owns the rows born from here */
            } else
                gm_dirty_all = 1;                         /* the kept sheet comes back whole */
        }
        if (gm_ca_active()) {                             /* a new rule is set: future rows take the next colour */
            uint32_t wi;                                  /* (and reseed it: rules like 0 and 255 collapse any row */
            gm_ca_reg = (uint8_t)(gm_ca_reg + 1u);        /* to all 0s or all 1s, absorbing states no rule) */
            for (wi = 0; wi < GM_CA_WORDS; wi++)          /* change can escape; a random last row cannot brick */
                gm_ca[gm_ca_srow(GH - 1u)][wi] = ((uint32_t)gm_rnd() << 16) | (uint32_t)gm_rnd();
            gm_ca[gm_ca_srow(GH - 1u)][GM_CA_WORDS - 1u] &= 0x00FFFFFFu;
            /* the reseeded row keeps the colour it was born with, and
               the signatures carry the CA bits, so only the flipped
               cells repaint (no full-sheet clear needed) */
            gm_row_force[GH - 1u] = 1;
        }
    }
    d = panel_enc(EN_K4);                            /* KNOB 4: the key (root note), centred on C */
    if (d) {
        int32_t r = (int32_t)gm_ctl.root + d;
        r = ((r + 5) % 12 + 12) % 12 - 5;                /* wrap into -5..+6: down from C goes to B, A, .. */
        gm_ctl.root = (int8_t)r;
        gm_say(GM_ROOT_WORD[(uint32_t)((r + 12) % 12) * 2u + GM_SCALE_MINOR[gm_ctl.scale % GM_NSCALE]]);
        gm_retune_held();                                /* held and frozen notes follow the new root */
    }
    for (i = 0; i < 5u; i++) {                          /* fixed jelly amount on chorus; echo knob rides the wet sends */
        trk[i].p[P_CHOR] = (int16_t)clamp(gm_fxbase[i][1] + (int32_t)gm_ctl.wob / 2, 0, 127);
        trk[i].p[P_DLY] = (int16_t)clamp(gm_fxbase[i][2] + (int32_t)gm_ctl.echo * 3 / 10, 0, 127);
        trk[i].p[P_REV] = (int16_t)clamp(gm_fxbase[i][3] + (int32_t)gm_ctl.echo * 3 / 10, 0, 127);
    }
}

/* every button does one obvious trick: poke a button, watch the blobs
 * answer. Buttons say a word where a mode needs naming, and none of them
 * sounds a note of its own (the SEQ kick is the music; SAVE's chord is the
 * player's own notes held). */
static void gm_buttons(uint32_t p, uint32_t b, uint32_t now)
{
    uint32_t i;
    if ((p >> panel.btn[B_REC]) & 1u) {                 /* loop: tap to record, tap to play it back */
        if (gm_loop_state != 1u) {
            gm_loop_state = 1u;
            gm_loop_n = 0;
            gm_loop_start = now;
            gm_loop_bpm = gm_ctl.bpm ? gm_ctl.bpm : 120u;   /* event times are ms at this tempo */
        } else {
            gm_loop_finish();                            /* notes still held are cut at the barline */
            gm_loop_state = gm_loop_n ? 2u : 0u;
            if (gm_loop_state == 2u) {
                gm_loop_start = now;
                gm_loop_pos = 0;
                gm_loop_next = gm_loop_start + gm_loop_at(0u);
            }
        }
    }
    if ((p >> panel.btn[B_PLAY]) & 1u) {                /* PLAY: loop transport; with no loop recorded, the gentle rain on/off */
        if (gm_loop_state == 2u) {                       /* playing: hold it (the bar is kept) */
            gm_loop_state = 3u;
        } else if (gm_loop_n && gm_loop_state != 1u) {   /* paused (or stopped): play from the top of the bar */
            gm_loop_state = 2u;
            gm_loop_start = now;
            gm_loop_pos = 0;
            gm_loop_next = gm_loop_start + gm_loop_at(0u);
        } else if (!gm_loop_n && gm_loop_state != 1u) {  /* no loop recorded: toggle the rain (it rests while a hand plays and returns after 8 s quiet) */
            gm_ctl.auto_on = gm_ctl.auto_on ? 0u : 1u;
            if (gm_ctl.auto_on)
                gm_ctl.next_auto = now + 450u;
        }
        /* SEQ kick either way */
    }
    if ((p >> panel.btn[B_ARP]) & 1u) {                 /* ARP: cycle the arpeggio mode (off, up, down, up/down, random) over the active notes */
        static const char *const ARP_WORD[5] = {"OFF", "UP", "DN", "UPDN", "RND"};
        gm_ctl.arp_mode = (uint8_t)((gm_ctl.arp_mode + 1u) % 5u);
        gm_say(ARP_WORD[gm_ctl.arp_mode]);
        if (!gm_ctl.arp_mode) {                           /* turning it off releases its lanes */
            uint32_t z;
            if (gm_arp_prev && !gm_frozen_pitch(gm_arp_prev)) gm_q_off(&trk[4], (uint8_t)gm_arp_prev);   /* a frozen pitch's voice is the layer's, not the arp lane's */
            gm_arp_prev = 0;
            for (z = 0; z < 3u; z++)
                if (gm_arp_prevz[z]) { gm_q_off(&trk[z], (uint8_t)gm_arp_prevz[z]); gm_arp_prevz[z] = 0; }
        }
    }
    if ((p >> panel.btn[B_SEQ]) & 1u) {                 /* SEQ: kick pattern cycle off / every beat / bossa, tempo-locked */
        static const char *const SEQ_WORD[3] = {"OFF", "BEAT", "BOSSA"};
        gm_ctl.seq_on = (uint8_t)((gm_ctl.seq_on + 1u) % 3u);   /* (the due time is published every frame, below) */
        gm_say(SEQ_WORD[gm_ctl.seq_on]);
    }
    if ((p >> panel.btn[B_FX]) & 1u) {                  /* next cellular sheet, with its fixed effect (fx.c); the eighth tap is none */
        static const char *const FX_WORD[8] = {"NONE", "LOW", "SPIN", "SLOP", "DIRT", "VOWEL", "CRUNCH", "STUTTER"};
        uint32_t prev_mode = gm_fx_mode;
        gm_fx_mode = (uint8_t)((gm_fx_mode + 1u) % 8u); /* cycles 1..7, then none (0), then round again */
        gm_ca_reg = (uint8_t)(gm_ca_reg + 1u);           /* a new pattern: future rows take the next colour */
        if (gm_fx_mode) {
            if (!gm_ca_init)                             /* first entry only: seed the sheet */
                gm_ca_fill(gm_fx_mode);                  /* later taps keep every row on screen */
            else if (!prev_mode)
                gm_dirty_all = 1;                        /* sheet back from none: repaint it whole */
        } else {                                         /* none: plain black sheet, no effect, CA stops (a rule-dial wake ends here too) */
            gm_ca_on = 0;
            memset(gm_sig, 0, sizeof gm_sig);
            gm_dirty_all = 1;
        }
        gm_say(FX_WORD[gm_fx_mode]);                     /* name the effect you just got */
    }
    if ((p >> panel.btn[B_SCL]) & 1u) {                 /* SCALE button: next scale */
        gm_ctl.scale = (uint8_t)(((uint32_t)gm_ctl.scale + 1u) % GM_NSCALE);
        gm_say(GM_SCALE_WORD[gm_ctl.scale]);
        gm_retune_held();                                /* notes already sounding follow the new scale */
        for (i = 0; i < NS; i++)
            if (gm[i].live)
                gm[i].scv += 60;
    }
    if ((p >> panel.btn[B_ENV]) & 1u) {                 /* ENV: cycle the note envelope — staccato, mid, open, then the family's own again */
        static const char *const ENV_WORD[4] = {"OFF", "SHORT", "MID", "OPEN"};
        gm_ctl.env_mode = (uint8_t)((gm_ctl.env_mode + 1u) % 4u);
        gm_env_apply();
        gm_say(ENV_WORD[gm_ctl.env_mode]);
    }
    if ((p >> panel.btn[B_LFO]) & 1u) {                 /* LFO: tempo-locked dry/wet sweep over the active FX effect (two sweeps a bar) */
        gm_lfo_on = gm_lfo_on ? 0u : 1u;
        gm_say(gm_lfo_on ? "LFO" : "OFF");
    }
    if ((p >> panel.btn[B_GLO]) & 1u) {                 /* GLO: hot-swap the colour scheme */
        gm_scheme_apply(gm_scheme_idx + 1u);
        gm_say(GM_SCHEMES[gm_scheme_idx].word);
    }
    if ((p >> panel.btn[B_SAVE]) & 1u) {                /* SAVE cycles the frozen chord's volume: HIGH, MED, LOW, then GO (snap to full size first, so nothing shrinks) */
        static const char *const HOLD_WORD[3] = {"HIGH", "MED", "LOW"};
        if (!gm_ctl.freeze) {
            gm_ctl.freeze = 1;
            gm_ctl.hold_level = 0;
            trk[4].p[P_LEVEL] = GM_HOLD_LVL[0];
            gm_say(HOLD_WORD[0]);
            for (i = 0; i < 27u; i++)                    /* freeze the chord: pitches held now keep ringing after hands leave (arp can work through them) */
                if (gm_key[i])
                    gm_hold_note[i] = gm_key[i];
            for (i = 0; i < 27u; i++)                    /* onto its own layer at velocity 80 (background track): hands, loop and arp lanes then never touch its voices */
                if (gm_hold_note[i]) {
                    gm_q_off(&trk[i / 9u], gm_hold_note[i]);
                    gm_q_on(&trk[4], gm_hold_note[i], 80u);
                }
            gm_protect_refresh();
        } else if (gm_ctl.hold_level < 2u) {
            gm_ctl.hold_level++;                       /* the level ramps in gm_frame_at; the chord keeps ringing */
            gm_say(HOLD_WORD[gm_ctl.hold_level]);
        } else {
            gm_ctl.freeze = 0;
            trk[4].p[P_LEVEL] = GM_HOLD_LVL[0];
            gm_say("GO");
            for (i = 0; i < 27u; i++)                    /* release the frozen chord from its layer (a hand still holding the pitch keeps its own direct note) */
                if (gm_hold_note[i]) {
                    gm_q_off(&trk[4], gm_hold_note[i]);
                    gm_hold_note[i] = 0;
                }
            gm_protect_refresh();
        }
        for (i = 0; i < NS; i++)
            if (gm[i].live) {
                if (gm_ctl.freeze) {
                    gm[i].sc = 256;
                    gm[i].scv = 0;
                } else {
                    gm[i].scv += 70;
                }
            }
    }
    if ((p >> panel.btn[B_EDIT]) & 1u) {                /* EDIT: throw a fresh random sequence into the REC loop and play it from the top */
        uint32_t z;
        gm_loop_randomize();
        if (gm_arp_prev && !gm_frozen_pitch(gm_arp_prev))   /* the arpeggio was working the old sequence: release its lanes */
            gm_q_off(&trk[4], (uint8_t)gm_arp_prev);
        gm_arp_prev = 0;
        for (z = 0; z < 3u; z++)
            if (gm_arp_prevz[z]) { gm_q_off(&trk[z], (uint8_t)gm_arp_prevz[z]); gm_arp_prevz[z] = 0; }
        gm_loop_state = 2u;
        gm_loop_start = now;
        gm_loop_pos = 0;
        gm_loop_next = gm_loop_start + gm_loop_at(0u);
        gm_say("EDIT");
    }
    if ((p >> panel.btn[B_HOME]) & 1u) {                /* HOME: stop every active note, clear the loop. Nothing else. */
        for (i = 0; i < 27u; i++) {
            if (gm_key[i]) {
                uint32_t deg2, zone2 = gm_group(i, &deg2);
                gm_q_off(&trk[zone2], gm_key[i]);
                gm_key[i] = 0;
                gm_slot_of[i] = 0;
            }
        }
        for (i = 0; i < 27u; i++)                        /* a frozen chord stops too (HOME stops every sounding note) */
            if (gm_hold_note[i]) {
                gm_q_off(&trk[4], gm_hold_note[i]);
                gm_hold_note[i] = 0;
            }
        gm_ctl.freeze = 0;
        gm_ctl.hold_level = 0;
        trk[4].p[P_LEVEL] = GM_HOLD_LVL[0];
        gm_protect_refresh();
        if (gm_blip.on) {
            gm_q_off(&trk[gm_blip.track], gm_blip.note);
            gm_blip.on = 0;
        }
        for (i = 0; i < NS; i++) {
            if (gm[i].live && gm[i].tapped)
                gm_tap_release(i);                       /* (the frozen notes were stopped above, with HOME's other notes) */
            gm[i].live = 0;
            gm[i].tapped = 0;
            gm[i].op = 0;
        }
        gm_loop_state = 0;
        gm_loop_n = 0;
        gm_loop_pos = 0;
        gm_next_hit = 0;
    }
    if ((b & (1u << panel.btn[B_OCTDN])) && !(b & (1u << panel.btn[B_OCTUP]))) {
        if ((p >> panel.btn[B_OCTDN]) & 1u) {
            gm_ctl.trans = (int8_t)clamp(gm_ctl.trans - 2, -24, 24);
            gm_retune_held();                            /* held and frozen notes follow the transpose */
            for (i = 0; i < NS; i++)
                if (gm[i].live)
                    gm[i].scv -= 42;
        }
    }
    if ((b & (1u << panel.btn[B_OCTUP])) && !(b & (1u << panel.btn[B_OCTDN]))) {
        if ((p >> panel.btn[B_OCTUP]) & 1u) {
            gm_ctl.trans = (int8_t)clamp(gm_ctl.trans + 2, -24, 24);
            gm_retune_held();                            /* held and frozen notes follow the transpose */
            for (i = 0; i < NS; i++)
                if (gm[i].live)
                    gm[i].scv += 55;
        }
    }
}

/* The key lights, in the same sizes as the sound (see "Velocity says who
 * is playing" in DESIGN.md): a hand on a key, and the REC loop replaying
 * a hand, light that key full; the toy's own quieter notes -- the auto
 * rain, a wall bounce, a mixture -- light the key of the pitch they sound
 * at the mid level, and only while they sound (a tapped blob's gate). A blob still bouncing after its note let go
 * lights nothing beyond the idle glow. Before this, one fixed key per
 * paint zone (0, 9, 18) stayed lit for a blob's whole life, whatever key
 * had played it and long after it fell silent. */
static int32_t gm_key_of_note(uint32_t note)             /* the key that plays this pitch now, or -1 */
{
    uint32_t k;
    for (k = 0; k < 27u; k++)
        if (gm_note_key(k) == note)
            return (int32_t)k;
    return -1;
}

static void gm_leds(void)
{
    uint8_t nl[LED_BUF] = {0}, nm[LED_BUF] = {0};          /* lit, and the mid level */
    uint32_t k, i;
    for (k = 0; k < 27u; k++)
        led_put(nl, LED_KEY0 + k, (int)((fm1_in.notes >> k) & 1u));
    if (gm_loop_state == 2u || (gm_loop_state == 1u && ((fm1_ms >> 8) & 1u)) ||
        (gm_loop_state == 3u && ((fm1_ms >> 9) & 1u)))      /* paused: a slow blink on REC */
        led_put(nl, panel.btn[B_REC], 1);
#if BOARD_SMK37
    if (gm_ctl.auto_on || gm_loop_state == 2u)           /* SMK: PLAY's own (green) LED */
        led_put(nl, panel.btn[B_PLAY], 1);
#endif
    if (gm_ctl.seq_on) {                                  /* SEQ flashes on every kick, so the kick's home is easy to find */
        uint32_t bpm = gm_ctl.bpm ? gm_ctl.bpm : 120u, now = fm1_ms;
        uint32_t rate = gm_ctl.seq_on == 2u ? bpm * 4u : bpm;
        uint32_t k = (now / 60000u) * rate + ((now % 60000u) * rate) / 60000u;   /* current grid step's index */
        uint32_t due;
        if (gm_ctl.seq_on == 2u)
            while (!((GM_BOSSA_MASK >> (k & 31u)) & 1u))
                k--;                                      /* back to the last pattern hit */
        due = (k / rate) * 60000u + ((k % rate) * 60000u) / rate;        /* that hit's boundary, exact to the bpm */
        if (now - due < 120u)
            led_put(nl, panel.btn[B_SEQ], 1);
    }
    if (gm_ctl.arp_mode)
        led_put(nl, panel.btn[B_ARP], 1);
    if (gm_lfo_on)
        led_put(nl, panel.btn[B_LFO], 1);
    if (gm_ctl.env_mode)
        led_put(nl, panel.btn[B_ENV], 1);
    if (gm_ctl.freeze)
        led_put(nl, panel.btn[B_SAVE], 1);
    for (i = 0; i < NS; i++) {
        gm_shape_t *l = &gm[i];
        int32_t kk;
        int mid;
        if (!l->live || l->quiet)
            continue;
        if (gm_slot_is_held(i))
            mid = 0;                                       /* a hand owns this blob (its key is lit anyway) */
        else if (!l->tapped || l->voice == 4u)
            continue;                                      /* silent now: a spent gate, or a blob on a held pitch (voice 4: no sound of its own) */
        else
            mid = l->pvoice == 4u || l->voice == 3u || l->vel0 < 100u;   /* a wall bounce, a mixture, or the rain: background, not lead */
        kk = gm_key_of_note(l->note);
        if (kk >= 0)
            led_put(mid ? nm : nl, LED_KEY0 + (uint32_t)kk, 1);
    }
#if BOARD_SMK37
    {   /* the pads take the mid level at a quarter (ui_input.c smk_leds) */
        uint8_t nb[64] = {0}, z[64] = {0};
        smk_leds(nl, nb, nm, z, z);
    }
#else
    {   /* every key and button keeps the dim glow, so the panel can be found in the dark */
        uint8_t nd[FM1_NCOL] = {0};
        uint32_t c;
        for (k = 0; k < 27u; k++) led_put(nd, LED_KEY0 + k, 1);
        for (k = 0; k < NB; k++) led_put(nd, panel.btn[k], 1);
        if (gm_ctl.auto_on || gm_loop_state == 2u)       /* PLAY's green LED (ui_input.c): the rain or the loop is playing */
            nl[LED_PLAY_GREEN >> 3] |= (uint8_t)(1u << (LED_PLAY_GREEN & 7u));
        if (gm_loop_state == 3u)                         /* paused: PLAY's red */
            led_put(nl, panel.btn[B_PLAY], 1);
        fm1_led_dim_level(0);
        for (c = 0; c < FM1_NCOL; c++) {
            fm1_led_dim[c] = nd[c];
            fm1_led_breath[c] = 0;
            fm1_led_mid[c] = (uint8_t)(nm[c] & (uint8_t)~nl[c]);
            fm1_led[c] = nl[c];
        }
    }
#endif
}

/* ------------------------------------------------------------- splash --- */
static int gm_frame_at(uint32_t now);           /* defined below (the main loop's frame) */

/* The boot hello, played by the toy itself: Paint Blobs boots, seeds a few blobs in the BOUNCE
 * world, wakes the cellular sheet and says its name, all through the real frame (gm_frame_at on a
 * synthetic clock: fm1_ms starts with TIMER5, after this in main.c). The scope's DFT gets
 * synthetic partials (bins 2, 3, 5, 6) so the real Lissajous draws. main.c re-inits right
 * after, so the toy itself still boots on a black sheet. */
void geomode_splash(void)
{
    static const uint8_t KEYS[6] = {3u, 12u, 21u, 7u, 16u, 24u};
    const uint32_t DUR_MS = 1600u;
    uint32_t t0 = fm1_ticks(), spawned = 0, ca_on = 0, said = 0, i;
    int32_t ph1 = 0, ph2 = 16384, ph3 = 32768;   /* synthetic partial phases (table steps x 256, quarter turns apart: a knot, not a line) */
    geomode_init();                       /* the real toy state: scheme colours, five layers, sounds */
    gm_ctl.mood = 1u;                     /* BOUNCE: blobs travel, bounce and mix */
    lcd_fill(0, 0, 240, 240, geomode_paper());
    for (i = 0; i * 16u <= DUR_MS; i++) {
        uint32_t now = i * 16u, j;
        {   /* pace to the synthetic clock; capped: hosts whose tick clock is driven by rendering
             * (the browser and native builds) never advance it during boot, and the splash must
             * play through there instead of deadlocking */
            uint32_t spins = 0;
            while ((fm1_ticks() - t0) / (1000u * FM1_TICKS_PER_US) < now && ++spins < 400000u)
                ;
        }
        if (spawned < 6u && now >= spawned * 220u) {
            uint32_t k = KEYS[spawned], track = k < 9u ? 0u : k < 18u ? 1u : 2u;
            int32_t x, y, vx, vy;
            gm_key_pos(k, &x, &y, &vx, &vy);
            gm_key_hist_push(k);          /* the scope's gain follows the hands, as in play */
            gm_spawn_paint(track, track, gm_note_key(k), 80u, x, y, vx, vy, 0u, 0u, 0u, 0u);
            spawned++;
        }
        if (!ca_on && now >= 700u) {
            gm_ca_on = 1u;                /* the KNOB 3 wake path (sheet on, no effect sound) */
            gm_ca_fill(1u);
            ca_on = 1;
        }
        if (!said && now >= 1050u) {
            gm_say("GEOMEUSIC");
            said = 1;
        }
        for (j = 0; j < 352u; j++) {      /* one frame of master samples at the half rate, bins 1/2/3 */
            int32_t v = GM_SIN256[(ph1 >> 8) & 255u] * 170 + GM_SIN256[(ph2 >> 8) & 255u] * 110 +
                        GM_SIN256[(ph3 >> 8) & 255u] * 70;
            ph1 += 64; ph2 += 2 * 64; ph3 += 3 * 64;
            liss_m[liss_w++ & (LISS_N - 1u)] = (int16_t)v;
        }
        gm_frame_at(now);
    }
    gm_word_text = 0;                     /* the hello ends with the splash (its until is synthetic time) */
    gm_word_until = 0;
}

/* ----------------------------------------------------------------- boot --- */
void geomode_init(void)
{
    uint32_t i;
    led_pos_init();                                      /* the key/button LED table (ui_input.c): without it led_pos stays zeroed and */
                                                       /* every led_put lands on column 0 bit 0, a row with no LED: nothing lights */
    memset(&gm_ctl, 0, sizeof gm_ctl);
    memset(gm, 0, sizeof gm);
    memset(&gm_blip, 0, sizeof gm_blip);
    gm_ctl.tempo = 256;
    gm_ctl.bpm = 120;
    gm_ctl.tap = 150;
    gm_ctl.decay = 48;
    gm_ctl.wob = 55;
    gm_ctl.echo = 36;                                    /* KNOB 2 echo default */
    gm_ctl.size = 54;                                    /* was 40 at the old resolution; at SXN=4 the shapes
                                                           * need the extra size to read as their polygons */
    gm_ctl.mood = 2;                                       /* boot world: none (one still centre shape); ALGORITHM turns to carousel/bounce */
    memset(gm_re, 0, sizeof gm_re);                        /* the scope starts blank (the splash's figure does not linger) */
    memset(gm_im, 0, sizeof gm_im);
    memset(gm_scope, 0, sizeof gm_scope);
    gm_scope_lum = 0;
    gm_level_smooth = 0;
    gm_scope_scale = GM_FIXED_SCALE;
    gm_liss_seen = liss_w;
    gm_ctl.auto_on = 0;                                    /* silent at boot: nothing spawns until a hand plays (ARP turns the rain on) */
    gm_set_bg(2u);
    gm_next_hit = 0;
    gm_fx_mode = 0;                                      /* plain black sheet until the FX button is tapped */
    gm_ca_on = 0;
    gm_ca_init = 0;
    gm_loop_state = 0;
    gm_loop_n = 0;
    gm_loop_bpm = 120u;
    gm_apply_family(1u, 1u);                             /* boot sound: PLUCK on every track */
    for (i = 0; i < NS; i++) {
        gm[i].paint = (uint8_t)(i % 3u);
        gm[i].voice = (uint8_t)(i % 3u);
        gm[i].rad = GM_RADU(gm[i].paint);
        gm[i].sc = 256;
        gm[i].x = GW * 8;
        gm[i].y = GH * 8;
        gm_shape_set(i);
    }
    song.g[G_BPM] = 104;
    song.g[G_DTIME] = 1;
    song.g[G_DFDBK] = 30;                                /* lower feedback: each repeat is well under the last */
    song.g[G_DCOLOR] = 50;
    song.g[G_DMIX] = 24;                                 /* quieter wet delay overall */
    song.g[G_RSIZE] = 115;                               /* hall: comb feedback 0.94, a long tail */
    song.g[G_RDAMP] = 30;
    song.g[G_CRATE] = 30;
    song.g[G_CDEPTH] = 35;
}

void geomode_master(void)
{
    lim_t = LIM_T;                                       /* hardware default: full MASTER range, stock limiter ceiling */
}

/* REC playback: replay the recorded keys on a one-bar clock at the SELECT bpm. */
static void gm_loop_poll(uint32_t now)
{
    uint32_t loopms = gm_loop_ms();
    if (gm_loop_state == 1u && now - gm_loop_start >= gm_loop_ref_ms()) {
        gm_loop_finish();                                /* notes still held are cut at the barline */
        gm_loop_state = gm_loop_n ? 2u : 0u;
        if (gm_loop_state == 2u) {
            gm_loop_pos = 0;
            gm_loop_next = gm_loop_start + gm_loop_at(0u);
        }
    }
    if (gm_loop_state != 2u || !gm_loop_n)
        return;
    while (now >= gm_loop_start + loopms) {
        gm_loop_start += loopms;
        gm_loop_pos = 0;
        gm_loop_next = gm_loop_start + gm_loop_at(0u);
    }
    if (gm_loop_pos < gm_loop_n)                         /* the pending event follows the SELECT bpm now */
        gm_loop_next = gm_loop_start + gm_loop_at(gm_loop_pos);
    while (gm_loop_pos < gm_loop_n && now >= gm_loop_next) {
        uint32_t at = gm_loop_at(gm_loop_pos), len = gm_loop_len_at(gm_loop_pos);
        uint32_t room = loopms > at ? loopms - at : 0u;  /* never ring past the barline */
        gm_gate_ms = len < room ? len : room;
        if (gm_ctl.arp_mode)
            gm_gate_ms = 0;                            /* the arpeggio has the loop: it works the loop's notes itself (gm_arp_step), playback rests */
        else
            gm_trigger(gm_loop[gm_loop_pos].k, 0, 0);
        gm_loop_pos++;
        gm_loop_next = gm_loop_pos < gm_loop_n ? gm_loop_start + gm_loop_at(gm_loop_pos)
                                               : gm_loop_start + loopms;
    }
}

static int gm_frame_at(uint32_t now)          /* one frame at the given ms (the splash drives it on a synthetic clock) */
{
    static uint32_t last = 0, phys = 0, pend;
    static uint8_t sc_skip;
    static uint8_t started;
    uint32_t rel, p;
    if (!geomode_on)
        return 0;                                        /* not mine: leave the button edges for the UI (main.c calls us every turn) */
    p = fm1_input_edges(&rel);
    uint32_t i, budget = 2;
    uint32_t dt = phys ? now - phys : 16u;
    if (dt > 64u) dt = 64u;                              /* a long stall must not wipe the field */
    phys = now;
    GM_PERF_ADD(6, 1);
    gm_now = now;
    if (!started) {
        started = 1;
        gm_scheme_apply(0);                              /* sheet/scope colours, precomputed once */
        gm_ctl.next_auto = now + 450u;                   /* the paper shows first, then blobs rain in */
    }
    pend |= p;                                           /* button edges accumulate until the 1 kHz pass below consumes them */
    if (dt) {                                            /* once per millisecond is plenty for hands: knobs, buttons, loop, CA grid (notes ride the audio block) */
        if (gm_ctl.freeze) {                             /* SAVE's volume step, glided ~1 level step (0.5 dB) per ms */
            int16_t want = GM_HOLD_LVL[gm_ctl.hold_level], cur = trk[4].p[P_LEVEL];
            if (cur != want)
                trk[4].p[P_LEVEL] = (int16_t)(cur + (want > cur ? 1 : -1));
        }
        gm_knobs();
        gm_buttons(pend, fm1_in.buttons, now);
        pend = 0;
        gm_loop_poll(now);
        settings_poll();
        gm_tempo_poll();
        gm_ca_tick(now);                                 /* CA rows are born on the quaver grid (4 per beat) */
    }
    gm_bpm_pub = gm_ctl.bpm ? gm_ctl.bpm : 120u;         /* fx.c's stutter steps follow SELECT */
    /* publish the next grid beat for fx.c to fire on time in the audio
       block (recomputed every frame, so a SELECT turn re-grids at
       once) — but never overwrite a due time that has fallen due and
       not been consumed yet: that would swallow a beat */
    {
        uint32_t bpm = gm_ctl.bpm ? gm_ctl.bpm : 120u;
        uint32_t want = gm_ctl.seq_on ? gm_kick_next_due(now) : 0xFFFFFFFFu;
        uint32_t cur = gm_kick_due;
        if (bpm != gm_kick_bpm_seen) {                    /* tempo changed: always skip the upcoming kick rather than
                                                             * re-grid onto a boundary that lands as a glitch retrigger */
            gm_kick_bpm_seen = bpm;
            if (gm_ctl.seq_on) {
                want = gm_kick_next_due(want + 1u);       /* the kick after the upcoming one (next_due of a floored boundary returns it again, hence +1) */
                gm_kick_hold = 1u;
                gm_kick_due = want;
                cur = want;
            } else
                gm_kick_hold = 0u;
        } else if (gm_kick_hold) {
            if (!gm_ctl.seq_on)
                gm_kick_hold = 0u;
            else if (cur == 0xFFFFFFFFu)
                gm_kick_hold = 0u;                        /* fx.c consumed the held due: resume normal publishing */
            else
                want = cur;                               /* hold the skipped-to beat against the per-frame recompute */
        }
        if (cur == 0xFFFFFFFFu || (int32_t)(cur - now) > 0)
            gm_kick_due = want;
        else if (!gm_ctl.seq_on)
            gm_kick_due = 0xFFFFFFFFu;
    }
    if (gm_word_until && now >= gm_word_until) {         /* a spent word: repaint the bottom strip clean */
        gm_word_until = 0;
        gm_word_text = 0;
        gm_word_invalidate();
    }
    if (gm_bar_until && now >= gm_bar_until) {           /* a spent intensity bar: repaint it away clean */
        gm_bar_until = 0;
        gm_word_invalidate();
    }
    if (gm_blip.on && now >= gm_blip.off) {
        if (!(gm_blip.track == 4u && gm_frozen_pitch(gm_blip.note)))   /* a frozen pitch's voice on track 4 is the layer's now; let it ring */
            gm_q_off(&trk[gm_blip.track], gm_blip.note);
        gm_blip.on = 0;
    }
    if (dt) {                                            /* no millisecond passed: nothing time-based can move, spring or spin — skip the physics pass (corners included) instead of recomputing it every main-loop spin */
        uint32_t mdt = dt;
        uint32_t orb_base = (now >> 6) & 255u, orb_n = 0, orb_used = 0;   /* carousel ring phase, ~16 s a turn */
        if (gm_ctl.mood == 0u) {
            uint32_t j;
            for (j = 0; j < NS; j++)
                if (gm[j].live)
                    orb_n++;
        }
        for (i = 0; i < NS; i++) {
            gm_shape_t *l = &gm[i];
            uint32_t drop, steps, st;
            if (!l->live)
                continue;
            if (l->tapped && now >= l->tap_off) {
                gm_tap_release(i);                       /* a silent blob's gate releases nothing; a frozen pitch on track 4 is the layer's */
                l->tapped = 0;
                l->tsnd = 0;
            }
            {
                drop = (255u << 8) * mdt / (l->life ? l->life : gm_decay_ms());
                if (drop >= l->op) l->op = 0;
                else l->op = (uint16_t)(l->op - drop);
                if (!l->op) {
                    gm_release_shape(i);
                    continue;
                }
                /* the jelly spring, calmed: a pop grows from 150 to true
                 * size with one gentle overshoot (~113%) and settles, instead
                 * of boinging between 60% and 155% of true size, which hurt
                 * to watch. Kicks elsewhere are sized for this spring. */
                steps = mdt / 16u ? mdt / 16u : 1u;
                for (st = 0; st < steps && st < 4u; st++) {
                    l->scv += (256 - l->sc) >> 4;
                    l->scv -= l->scv / 6;
                    l->sc += l->scv;
                    if (l->sc < 80) { l->sc = 80; l->scv = 0; }
                    if (l->sc > 330) { l->sc = 330; l->scv = 0; }
                }
                if (gm_ctl.mood == 0u) {                 /* carousel: evenly spaced on a slowly turning ring;
                                                           * shapes glide to their slots as the count changes */
                    if (!l->orb_ok) {                    /* first carousel frame: start from wherever it is */
                        int32_t dx = l->x - GMX / 2, dy = l->y - GMY / 2;
                        uint32_t ax = dx < 0 ? (uint32_t)-dx : (uint32_t)dx, ay = dy < 0 ? (uint32_t)-dy : (uint32_t)dy;
                        if (ax >= ay)
                            l->orb = dx >= 0 ? (dy >= 0 ? 32 : 224) : (dy >= 0 ? 96 : 160);
                        else
                            l->orb = dy >= 0 ? (dx >= 0 ? 48 : 80) : (dx >= 0 ? 208 : 176);
                        l->orb_ok = 1;
                    }
                    {
                        /* nearest free slot, so a shape glides to the gap
                         * beside it instead of crossing the whole ring
                         * (crossing neighbours was the collision chatter) */
                        uint32_t target = orb_base, bs, best_bs = 0;
                        int32_t diff, bd = 999;
                        for (bs = 0; bs < orb_n; bs++) {
                            uint32_t tg;
                            int32_t d;
                            if (orb_used & (1u << bs))
                                continue;
                            tg = (orb_base + bs * 256u / orb_n) & 255u;
                            d = (int32_t)((tg - (uint32_t)l->orb) & 255u);
                            if (d > 127)
                                d -= 256;
                            if (d < 0)
                                d = -d;
                            if (d < bd) {
                                bd = d;
                                best_bs = bs;
                                target = tg;
                            }
                        }
                        orb_used |= 1u << best_bs;
                        diff = (int32_t)((target - (uint32_t)l->orb) & 255u);
                        int32_t R = (GMX < GMY ? GMX : GMY) * 3 / 8;
                        if (diff > 127)
                            diff -= 256;
                        l->orb = (l->orb + diff / 6) & 255;
                        l->x = GMX / 2 + (gm_sin_h((l->orb >> 1) + 32) * R) / 64;
                        l->y = GMY / 2 + (gm_sin_h(l->orb >> 1) * R) / 64;
                        l->vx = 0;
                        l->vy = 0;
                    }
                } else {
                    l->orb_ok = 0;
                    if (gm_ctl.mood == 2u) {             /* none: still, at the centre */
                        l->vx = 0;
                        l->vy = 0;
                    }
                }
                { int32_t ax = l->fx + l->vx * (int32_t)mdt, ay = l->fy + l->vy * (int32_t)mdt;
                  l->x += ax / 16; l->fx = (int16_t)(ax % 16);
                  l->y += ay / 16; l->fy = (int16_t)(ay % 16); }
                {
                    int32_t er = l->rad * (256 + (l->sc - 256) / 2) >> 8;   /* halfway to the bloated size */
                    int32_t lo = er + 4, hi = GMX - er - 4, hit = 0;
                    if (l->x < lo) { l->x = lo; l->vx = -l->vx; hit = 1; }
                    else if (l->x > hi) { l->x = hi; l->vx = -l->vx; hit = 1; }
                    lo = er + 4; hi = GMY - er - 4;
                    if (l->y < lo) { l->y = lo; l->vy = -l->vy; hit = 1; }
                    else if (l->y > hi) { l->y = hi; l->vy = -l->vy; hit = 1; }
                    if (hit && !l->quiet)
                        gm_hit(l, now, &budget);
                    else if (hit)
                        l->scv += 30;
                }
                if (gm_ctl.mood != 2u)
                    l->ang = (uint8_t)(l->ang + l->spin * (int32_t)mdt / 16);
            }
            gm_corners(i);                               /* nv and tint were set at spawn (form fixed for life) */
        }
    }
    /* gentle auto rain: the toy plays by itself until a hand takes over */
    if (gm_ctl.auto_on && !gm_ctl.arp_mode && now >= gm_ctl.next_auto &&
        (!gm_ctl.last_hand || now - gm_ctl.last_hand > 8000u)) {
        uint32_t real = 0;
        for (i = 0; i < NS; i++)
            if (gm[i].live && !gm[i].quiet)
                real++;
        if (real < 6u) {
            gm_trigger(gm_rnd() % 27u, 0, 1);
            gm_ctl.next_auto = now + 800u + gm_rnd() % 900u;
        } else {
            gm_ctl.next_auto = now + 500u;
        }
    }
    if (now - last < 16u)
        return 1;
    last = now;
    gm_paint_due = now + 16u;
    if (gm_ctl.mood != 2u)
        gm_collide(now);                                 /* meetings at paint cadence, after everybody has moved (none: shapes never meet); at the main loop's spin rate the O(NS^2) scan was pure waste between paints */
    if (!(sc_skip ^= 1u)) {                            /* every other paint frame: the orbit phase steps every 32 ms anyway, and the line's cells repaint at half the wire cost */
#if GM_PERF_TRACE
        uint32_t st0 = fm1_ticks();
        gm_scope_draw();
        gm_perf[7] += fm1_ticks() - st0;
#else
        gm_scope_draw();
#endif
    }
    gm_paint();
    gm_leds();
    return 1;
}

int geomode_frame(void) { return gm_frame_at(fm1_ms); }
