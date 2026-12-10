/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * GEOMEUSIC's FX-button modes (below) added by the GEOMEUSIC contributors. */
/* Effects: per-track DIST insert, then sends into three
 * shared buses (chorus, tempo delay, reverb). Mono buses, stereo dry mix. */
#define DLY_LEN 16384u           /* 0.37 s: GEOMEUSIC's delay tops out around 1/8 at 80 BPM */
#define CHO_LEN 2048u
static int16_t dly_buf[DLY_LEN] __attribute__((section(".pool")));
static int16_t cho_buf[CHO_LEN] __attribute__((section(".pool")));
static const uint16_t REV_COMB[4] = {1116, 1188, 1277, 1356};
static const uint16_t REV_AP[2] = {556, 441};
static int16_t rev_comb[1116 + 1188 + 1277 + 1356] __attribute__((section(".pool")));
static union {                          /* ROOM's allpasses; SPRING's allpass chain (int32: no clamps) */
    int16_t ap[556 + 441];
    int32_t sp[(556 + 441) / 2];
} rev_u __attribute__((section(".pool")));
#define rev_ap (rev_u.ap)
static struct {
    uint32_t dly_w, cho_w, cho_ph;
    int32_t dly_lp;
    uint16_t comb_i[4], ap_i[2];
    int32_t comb_lp[4];
    uint8_t rtype;                       /* the reverb model running (G_RTYPE: 0 ROOM, 1 SPRING) */
    uint16_t sp_w;                       /* SPRING: the loop's write index (SP_MASK) */
    int32_t sp_lp, sp_hp, sp_he, sp_size;   /* .. its loop low-pass, low cut (and its remainder), the loop
                                             * length (Q8, glides) */
    uint32_t sp_ph;                      /* .. the output tap's wobble */
} fx;

/* SPRING (G_RTYPE 1): one spring of a spring tank, mono like the other buses, in the ROOM's own buffers (no
 * RAM of its own): the input and the loop's return -> a low cut (~110 Hz: a spring carries little bass) ->
 * SP_N stretched first-order allpasses, (a + z^-4) / (1 + a z^-4) (after Valimaki, Parker and Abel: below
 * fs / 8 = 5.5 kHz the group delay rises with frequency, the chirp; each pass round the loop adds more of
 * it: the "boing", the drips) -> the loop's delay line (rev_comb, SP_LEN) -> back through a one-pole
 * low-pass (DAMP) and the decay gain (SIZE). The output: the spring's far end, half way along the loop
 * (the first sound 15 .. 30 ms after the send: the tank's own pre-delay; a slow wobble of a sample or two
 * on it), plus a second, quieter pickup at three quarters (a shorter spring beside it: denser). SIZE sets
 * the loop's length (30 .. 60 ms) and its decay; DAMP the loop's low-pass. The allpasses' states: 4
 * samples each (int32), in rev_ap's memory. Changing the model fades the old one's block out and clears both buffers. */
#define SP_LEN 4096u                     /* the loop's line in rev_comb (4937 samples) */
#define SP_MASK (SP_LEN - 1u)
#define SP_N 10u                         /* allpass stages */
#define SP_A 2867                        /* their coefficient, Q12 (0.7: Q12 keeps (x - o) * a in 32 bits up to
                                          * |x - o| < 749000, far past any peak the chain reaches) */
_Static_assert(sizeof rev_comb / 2u >= SP_LEN && sizeof rev_u.sp / 4u >= 4u * (SP_N + 1u), "SPRING in ROOM's buffers");

/* DIST: low cut -> drive (1x..8x, exponential) -> asymmetric soft clip
 * (a little bias = even harmonics) -> tone low-pass that closes with drive ->
 * make-up gain (straight into tanh over the full band, it would sound like a
 * broken digital fuzz). State per part (track_t dist_*). */
static void track_dist(track_t *t, int32_t *b, uint32_t n)
{
    int32_t d = t->p[P_DIST], i, g, k, mk, bias = 2400, b0;
    if (!d)
        return;                                         /* states kept: switching on does not click */
    g = 4096 + d * d * 2;                                /* Q12: 1x .. ~9x, gentle at first */
    k = 32000 - d * 95;                                  /* tone: transparent at low drive .. ~3 kHz, Q15 */
    mk = 30000 - d * 120;                                /* make-up */
    b0 = softclip(bias);
    for (i = 0; i < (int32_t)n; i++) {
        int32_t x = b[i], y;
        t->dist_hp += (x - t->dist_hp + 64) >> 7;           /* ~55 Hz low cut: keep the bass out of the clipper */
        x = clamp(x - t->dist_hp, -230000, 230000);         /* (x >> 2) * g fits 32 bits; the clip is flat out there */
        y = softclip((((x >> 2) * g) >> 10) + bias) - b0;   /* >> 2 first: no overflow for loud poly */
        t->dist_lp1 += mulq15(y - t->dist_lp1, k);         /* two poles: tames the fizz */
        t->dist_lp2 += mulq15(t->dist_lp1 - t->dist_lp2, k);
        b[i] = mulq15(t->dist_lp2, mk);
    }
}

/* master: peak limiter in front of the soft clipper. Fast attack (~0.2 ms:
 * slowed from ~0.1 ms, the coarser step pumped an audible tick into the
 * whole mix when a kick and notes landed together at full MASTER),
 * ~150 ms release, threshold where tanh is still nearly linear, so chords
 * get quieter instead of crushed. */
#define LIM_T 18000
static int32_t lim_env = LIM_T;
static volatile int32_t lim_t = LIM_T;     /* the threshold now: LIM_T; Rainbow mode (kid.c kid_master) lowers it */
static int32_t gm_lim_g = 32768;           /* the limiter gain (Q15) master_out just used; perf_master measures the SEQ kick through it */
/* MENU > USB LEVEL FIXED (for #42: record over USB with the speaker turned down): the mix goes to master_out at the
 * full MASTER level, USB audio takes that (audio.c uac_tap), and only then does MASTER scale what the DAC gets
 * (usb_fixed_dac). MASTER (0, the default): MASTER before master_out, as always (USB follows the knob) */
static volatile uint8_t fx_usb_fixed;
#define MASTER_FULL 4096                /* main.c: the MASTER knob's top, Q12 */
/* the MASTER pot (ADC 0..1023, smoothed in main.c) to its level, square law: 0 .. 4088 (Q12) */
static inline uint32_t master_of_pot(uint32_t k10) { return (k10 * k10) >> 8; }
static __attribute__((noinline)) void usb_fixed_dac(int32_t *out, uint32_t n)   /* audio ISR, after uac_tap */
{
    uint32_t i;
    int32_t m = (int32_t)song.master_q12;
    for (i = 0; i < 2u * n; i++)
        out[i] = (out[i] * m) >> 12;                /* (|out| <= 32767 after the soft clip: fits) */
}
static volatile uint8_t fx_lowcut;     /* settings: 1 LOWCUT 12 dB/oct ~110 Hz, 2 BASS+ (the small speaker):
                                        * 12 dB/oct ~220 Hz plus the harmonics of the bass (spk_bass) */
static int32_t lc_l1, lc_l2, lc_r1, lc_r2, dc_l, dc_r, dce_l, dce_r;

/* DC blocker (~2 Hz), always on: a leaky integrator of the input (Q6 state) subtracted from it.
 * The >> 12 step keeps its remainder (error feedback, 0..4095) and adds it to the next one, so no
 * part of the step is lost: the state follows the input exactly, down to 0 after the sound stops.
 * (A rounded step of (x - dc) / 4096 would stop moving at |x - dc| < 2048 and leave an offset of up
 * to +-31 at the output after silence.) */
static inline int32_t dc_block(int32_t x, int32_t *dc, int32_t *err)
{
    int32_t e = (x << 6) - *dc + *err, d = e >> 12;
    *err = e - (d << 12);
    *dc += d;
    return x - ((*dc + 32) >> 6);
}

/* Rainbow mode's warmth (kid.c sets fx_warm): the highs about 4 dB down above ~3.3 kHz, a one-pole shelf. The
 * FM-1's speaker and children's headphones make the 2..5 kHz band sharp, where the ear is most sensitive */
static volatile uint8_t fx_warm;
static int32_t wm_l, wm_r;
static inline int32_t warm1(int32_t x, int32_t *lp)
{
    *lp += ((x - *lp) >> 3) * 3;                  /* a 3/8: a one-pole low-pass at ~3.3 kHz (44.1 kHz) */
    return x - ((x - *lp) >> 4) * 6;              /* the rest, above it, 6/16 down: about -4 dB */
}

static int32_t lce[4];
static inline int32_t lowcut1(int32_t x, int32_t *lc, int32_t *err, uint32_t sh)   /* x minus its one-pole low-pass */
{
    int32_t e = x - *lc + *err, d = e >> sh;
    *err = e - (d << sh);
    *lc += d;
    return x - *lc;
}

/* BASS+: what the speaker cannot play, heard through its harmonics. The bass below ~150 Hz is clipped at its
 * own envelope (a level-following trapezoid: odd harmonics), then band-passed ~220 Hz..1 kHz and added.
 * The low-pass has 4 poles (#42: with 2, the trapezoid rebuilt the 300 .. 600 Hz of the mix itself, late,
 * and cancelled up to 6 dB of it; now under 0.5 dB) */
static int32_t sb_lp1, sb_lp2, sb_lp3, sb_lp4, sb_env, sb_h1, sb_h2, sb_hl;
static inline int32_t spk_bass(int32_t m)
{
    int32_t a, t, u;
    sb_lp1 += ((m - sb_lp1) * 692) >> 15;
    sb_lp2 += ((sb_lp1 - sb_lp2) * 692) >> 15;
    sb_lp3 += ((sb_lp2 - sb_lp3) * 692) >> 15;
    sb_lp4 += ((sb_lp3 - sb_lp4) * 692) >> 15;
    a = sb_lp4 < 0 ? -sb_lp4 : sb_lp4;
    if (a > sb_env)
        sb_env += (a - sb_env) >> 2;
    else if (sb_env > 0)
        sb_env -= (sb_env >> 11) + 1;
    t = clamp(sb_lp4 * 8, -sb_env, sb_env);
    sb_h1 += (t - sb_h1) >> 5;
    u = t - sb_h1;
    sb_h2 += (u - sb_h2) >> 5;
    u -= sb_h2;
    sb_hl += (u - sb_hl) >> 3;
    return sb_hl * 3;
}

static inline void master_out(int32_t *l, int32_t *r)
{
    int32_t al, ar, a, lt = lim_t;
    *l = dc_block(*l, &dc_l, &dce_l);
    *r = dc_block(*r, &dc_r, &dce_r);
    if (fx_warm) {
        *l = warm1(*l, &wm_l);
        *r = warm1(*r, &wm_r);
    }
    if (fx_lowcut) {                  /* two one-pole high-passes, error feedback as dc_block (the */
        uint32_t sh = fx_lowcut == 2u ? 5u : 6u;    /* rounded step stopped at |x - lc| < 32: an offset) */
        int32_t b = fx_lowcut == 2u ? spk_bass((*l + *r) >> 1) : 0;
        *l = lowcut1(*l, &lc_l1, &lce[0], sh);
        *l = lowcut1(*l, &lc_l2, &lce[1], sh) + b;
        *r = lowcut1(*r, &lc_r1, &lce[2], sh);
        *r = lowcut1(*r, &lc_r2, &lce[3], sh) + b;
    }
    al = *l < 0 ? -*l : *l;
    ar = *r < 0 ? -*r : *r;
    a = al > ar ? al : ar;
    if (a > lim_env)                  /* (Rainbow mode's lowered ceiling: at once, so no drum hit gets over it) */
        lim_env = lt < LIM_T ? a : lim_env + ((a - lim_env) >> 3);
    else if (lim_env > lt)
        lim_env -= ((lim_env - lt) >> 12) + 1;
    if (lim_env > lt) {
        int32_t g = (int32_t)(((uint32_t)lt << 15) / (uint32_t)lim_env);   /* < 32768 */
        gm_lim_g = g;
        *l = ((*l >> 4) * g) >> 11;                      /* >> 4 first: |l| may be far above Q15 */
        *r = ((*r >> 4) * g) >> 11;
    } else
        gm_lim_g = 32768;
    *l = softclip(*l);
    *r = softclip(*r);
    *l = clamp(*l, -23170, 23170);   /* hard ceiling at -3 dBFS: the limiter above holds steady peaks near
    *r = clamp(*r, -23170, 23170);   * -6 dBFS; this caps attack-lag overshoot that slips past it */
}

/* length of one division (N_DIV order) in samples at the song tempo */
static const uint8_t DIV_DEN[6] = {1, 2, 4, 8, 3, 6};    /* original IDs stay fixed; slow rates append */
static uint32_t midi_beat_samples;                    /* zero until an external clock has a measured tempo */
static uint32_t beat_samples(void)
{
    return song.g[G_CLOCK] && midi_beat_samples ? midi_beat_samples : (uint32_t)FS * 60u / (uint32_t)song.g[G_BPM];
}
static uint32_t div_samples(uint32_t div)
{
    uint32_t quarter = beat_samples();
    return div < 6u ? quarter / DIV_DEN[div] : div < 10u ? quarter << (div - 5u) : quarter / DIV_DEN[div % 6u];
}

#include "perform.c"                                 /* the FX hold layer's effects (the master) */
#include "click.c"                                   /* the metronome's click (after the master: audio.c) */

static uint32_t delay_samples(void)
{
    uint32_t s = div_samples((uint32_t)song.g[G_DTIME]);
    return s < 16u ? 16u : s >= DLY_LEN ? DLY_LEN - 1u : s;
}

/* ROOM (G_RTYPE 0): 4 damped combs + 2 allpasses (Freeverb-like, mono), added to out */
static __attribute__((noinline)) void rev_room(const int32_t *rev_in, int32_t *out, uint32_t n)
{
    uint32_t i, k;
    int32_t size = 25000 + song.g[G_RSIZE] * 50, damp = 32767 - song.g[G_RDAMP] * 200;
    for (i = 0; i < n; i++) {
        int32_t a = 0;
        int16_t *c = rev_comb;
        int32_t in = mulq15(rev_in[i], 2580);           /* 1/8 at -4 dB: level as before the allpass fix */
        for (k = 0; k < 4u; k++) {
            int32_t o = c[fx.comb_i[k]];
            fx.comb_lp[k] = o + mulq15(fx.comb_lp[k] - o, 32767 - damp);
            c[fx.comb_i[k]] = (int16_t)clamp(in + mulq15(fx.comb_lp[k], size), -32768, 32767);
            if (++fx.comb_i[k] >= REV_COMB[k])
                fx.comb_i[k] = 0;
            a += o;
            c += REV_COMB[k];
        }
        c = rev_ap;
        for (k = 0; k < 2u; k++) {
            int32_t o = c[fx.ap_i[k]];
            int32_t v = a + (o >> 1);
            c[fx.ap_i[k]] = (int16_t)clamp(v, -32768, 32767);
            a = o - a;                                  /* Freeverb: out = buf - in (o - v is a notch comb) */
            if (++fx.ap_i[k] >= REV_AP[k])
                fx.ap_i[k] = 0;
            c += REV_AP[k];
        }
        out[i] += a;
    }
}

/* SPRING (see the top), added to out */
static __attribute__((noinline)) void rev_spring(const int32_t *rev_in, int32_t *out, uint32_t n)
{
    uint32_t i, k, s = (uint32_t)song.g[G_RSIZE];
    int32_t g = 19661 + (int32_t)s * 85;                /* the loop's gain: 0.6 .. 0.93 */
    int32_t kl = 26000 - song.g[G_RDAMP] * 160;         /* its low-pass: ~9 kHz .. ~1.3 kHz */
    int32_t len = (int32_t)(1323u + ((s * 1323u) >> 7)) << 8, L, L2, L3, f, w;
    int16_t *ln = rev_comb;
    int32_t *ap = rev_u.sp;
    if (!fx.sp_size)
        fx.sp_size = len;
    fx.sp_size += clamp(len - fx.sp_size, -256, 256);   /* SIZE glides (a sample a block at most) */
    L = fx.sp_size >> 8;
    fx.sp_ph += 2u * LFO_INC[24];                       /* the wobble: a slow sine, 1.5 samples deep */
    w = (fx.sp_size >> 1) + ((osc_sine(fx.sp_ph) * 3) >> 8);   /* the far end, Q8 */
    L2 = w >> 8;
    f = w & 255;
    L3 = (L * 3) >> 2;
    for (i = 0; i < n; i++) {
        uint32_t wp = fx.sp_w, j = (wp & 3u) * (SP_N + 1u);
        int32_t x = mulq15(rev_in[i], 2580), r = ln[(wp - (uint32_t)L) & SP_MASK], p, o;
        int32_t t0 = ln[(wp - (uint32_t)L2) & SP_MASK], t1 = ln[(wp - (uint32_t)L2 - 1u) & SP_MASK];
        fx.sp_lp += mulq15(r - fx.sp_lp, kl);
        o = fx.sp_lp * g;
        x += (o + ((o >> 31) & 32767)) >> 15;           /* towards 0: a loop of floors would hold an offset */
        o = x - fx.sp_hp + fx.sp_he;                    /* the low cut, its step's remainder kept (as */
        fx.sp_he = o & 63;                              /* dc_block): no dead band to hold an offset in the loop */
        fx.sp_hp += o >> 6;
        x -= fx.sp_hp;
        p = ap[j];                                      /* the chain: ap[j + k], stage k's output 4 samples ago */
        ap[j] = x;
        for (k = 1; k <= SP_N; k++) {                   /* (lossless: bounded by the loop's input, no clamp) */
            int32_t v = (x - ap[j + k]) * SP_A;         /* towards 0, as the loop's gain: floors would feed */
            o = ap[j + k];                              /* the loop a little offset and noise for ever */
            x = ((v + ((v >> 31) & 4095)) >> 12) + p;
            p = o;
            ap[j + k] = x;
        }
        ln[wp & SP_MASK] = (int16_t)clamp(x, -32768, 32767);
        fx.sp_w = (uint16_t)(wp + 1u);
        out[i] += (t0 + (((t1 - t0) * f) >> 8)) * 4 + ln[(wp - (uint32_t)L3) & SP_MASK] * 2;
    }
}

/* the reverb's buffers and states to silence (the model changed) */
static void rev_clear(void)
{
    uint32_t i;
    for (i = 0; i < sizeof rev_comb / 2u; i++)
        rev_comb[i] = 0;
    for (i = 0; i < sizeof rev_u.ap / 2u; i++)          /* (int16: 997 of them, an odd count the int32 view misses one of) */
        rev_u.ap[i] = 0;
    for (i = 0; i < 4u; i++)
        fx.comb_lp[i] = 0;
    fx.sp_lp = fx.sp_hp = fx.sp_he = 0;
}

static int32_t part_buf[CTL];                            /* a part's block (mix_part); the fade of a model change */

/* process the three buses for one block; sends in, wet stereo-equal out */
static void fx_buses(const int32_t *cho_in, const int32_t *dly_in, const int32_t *rev_in, int32_t *wet,
                     uint32_t n)
{
    uint32_t i, dl = delay_samples();
    int32_t fb = song.g[G_DFDBK] * 230, col = 2000 + song.g[G_DCOLOR] * 240;
    int32_t dmix = song.g[G_DMIX] * 258;
    int32_t cdepth = song.g[G_CDEPTH] * 6, rt;
    uint32_t cinc = LFO_INC[song.g[G_CRATE] & 127] / CTL;
    for (i = 0; i < n; i++) {
        int32_t y = 0, x, r;
        /* chorus: modulated short delay, 5..15 ms */
        cho_buf[fx.cho_w & (CHO_LEN - 1u)] = (int16_t)clamp(cho_in[i] >> 1, -32768, 32767);
        fx.cho_ph += cinc;
        r = (400 << 8) + ((osc_sine(fx.cho_ph) + 32768) * cdepth >> 8);   /* Q8 delay: read between samples */
        {
            uint32_t ri = (uint32_t)r >> 8;
            int32_t f = r & 255, c0 = cho_buf[(fx.cho_w - ri) & (CHO_LEN - 1u)];
            int32_t c1 = cho_buf[(fx.cho_w - ri - 1u) & (CHO_LEN - 1u)];
            y += (c0 + (((c1 - c0) * f) >> 8)) << 1;
        }
        fx.cho_w++;
        /* delay with a low-passed feedback */
        x = dly_buf[(fx.dly_w - dl) & (DLY_LEN - 1u)];
        fx.dly_lp += mulq15(x - fx.dly_lp, col);
        dly_buf[fx.dly_w & (DLY_LEN - 1u)] =
            (int16_t)clamp((dly_in[i] >> 1) + mulq15(fx.dly_lp, fb), -32768, 32767);
        fx.dly_w++;
        y += mulq15(x << 1, dmix);
        wet[i] = y;
    }
    rt = song.g[G_RTYPE] == 1;
    if (rt != fx.rtype) {                               /* the model changed: the old one's block fades out, */
        int32_t *t = part_buf, g = 65536, d = 65536 / (int32_t)n;   /* its buffers are cleared, the new */
        for (i = 0; i < n; i++)                                     /* one starts from silence */
            t[i] = 0;
        if (fx.rtype)
            rev_spring(rev_in, t, n);
        else
            rev_room(rev_in, t, n);
        for (i = 0; i < n; i++, g -= d)
            wet[i] += mulq16(t[i], (uint32_t)g);
        rev_clear();
        fx.rtype = (uint8_t)rt;
        return;
    }
    if (rt)
        rev_spring(rev_in, wet, n);
    else
        rev_room(rev_in, wet, n);
}

/* one block of the whole mix (shared with hostsim.c): events -> each part (with its modulation matrix)
 * -> dist -> SLICER -> level / pan / sends -> buses -> master; out: stereo Q15 */
static void events_block(uint32_t n);                    /* seq.c */
static int32_t send_c[CTL], send_d[CTL], send_r[CTL], wet[CTL], mix_l[CTL], mix_r[CTL];

/* Rainbow mode's top row changes the friend's sound only (kid.c sets fx_fr: a bit a track, the friend's). While the
 * FX layer is at work, those tracks' dry sound goes to fr_l / fr_r instead of the mix; the FX layer's effects run on
 * that (perf_block), and then it joins the mix, with its sends taken from what the effect made, at the friend's own
 * send levels (the first of its tracks that sounded): the echo of a backwards note is backwards too. The beat's
 * tracks never pass through it. fx_fr 0 (the full Felucca): the FX layer on the whole master, as always */
static volatile uint8_t fx_fr;
static int32_t fr_l[CTL], fr_r[CTL];
static int32_t fr_c, fr_d, fr_v;                         /* the friend's sends, as mix_part's c, d, r */
static uint8_t fr_on, fr_got;                            /* this block: the friend's tracks into fr_l / fr_r; its sends seen */

/* one synth part into the dry mix and the sends; a part with no voice sounding costs
 * the LFO tick and a cleared buffer only (after the DIST tail has run out) */
static void mix_part(track_t *t, uint32_t n)
{
    int32_t *b = part_buf;
    uint32_t i;
    mod_begin(t);                                       /* the matrix's per-block values into t->p (mod.c) */
    if (track_render(t, b, n))
        t->tail = 16;                                   /* blocks of DIST state to run out after the last voice */
    else if ((!t->tail || !t->p[P_DIST] || !--t->tail) && !slicer_busy(t)) {
        slicer_track(t, 0, n);                          /* (the SLICER's step clock runs on) */
        if (mod.on)
            mod_end(t);
        return;
    }
    {
        int32_t lvl = LEVEL_Q12[t->p[P_LEVEL] & 127], pan = t->p[P_PAN];
        int32_t gl = 4096 - (pan > 0 ? pan * 64 : 0), gr = 4096 + (pan < 0 ? pan * 64 : 0);
        int32_t c = t->p[P_CHOR] * 258, d = t->p[P_DLY] * 258, r = t->p[P_REV] * 258, pk = t->peak;
        int32_t xmax = c > d ? c : d;
        xmax = 0x7FFFFFFF / ((xmax > r ? xmax : r) | 1);   /* sends: loud chords at a high LEVEL */
        track_dist(t, b, n);
        slicer_track(t, b, n);                          /* slicer.c: before the level, pan and sends */
        if ((pf.mute >> (t - trk)) & 1u)
            perf_mute((uint32_t)(t - trk), b, n);       /* perform.c: a black key in the FX layer */
        if (fr_on && ((fx_fr >> (t - trk)) & 1u)) {     /* the friend's: dry into fr_l / fr_r, sends after its effect */
            if (!fr_got) {
                fr_got = 1;
                fr_c = c;
                fr_d = d;
                fr_v = r;
            }
            for (i = 0; i < n; i++) {
                int32_t x = ((b[i] >> 2) * lvl) >> 10, a = x < 0 ? -x : x;
                if (a > pk)
                    pk = a;
                fr_l[i] += (x * gl) >> 12;
                fr_r[i] += (x * gr) >> 12;
            }
            t->peak = pk;
            if (mod.on)
                mod_end(t);
            return;
        }
        for (i = 0; i < n; i++) {
            int32_t x = ((b[i] >> 2) * lvl) >> 10, a = x < 0 ? -x : x;   /* pre-shift: 8 loud voices */
            int32_t xs = clamp(x, -xmax, xmax);         /* sends: mulq15 would overflow */
            if (a > pk)
                pk = a;
            if (c)
                send_c[i] += mulq15(xs, c);
            if (d)
                send_d[i] += mulq15(xs, d);
            if (r)
                send_r[i] += mulq15(xs, r);
            mix_l[i] += (x * gl) >> 12;
            mix_r[i] += (x * gr) >> 12;
        }
        t->peak = pk;
    }
    if (mod.on)
        mod_end(t);                                     /* the stored values back */
}

/* the friend's sound, through the FX layer: into the mix, and its sends (see fx_fr) */
static __attribute__((noinline)) void fr_mix(uint32_t n)
{
    uint32_t i;
    int32_t xmax = fr_c > fr_d ? fr_c : fr_d;
    xmax = 0x7FFFFFFF / ((xmax > fr_v ? xmax : fr_v) | 1);
    perf_block(fr_l, fr_r, n);
    perf_pre(fr_l, fr_r, send_d, send_r, n);             /* (THROW: the friend's, Rainbow mode's CAVE) */
    for (i = 0; i < n; i++) {
        int32_t xs = (fr_c | fr_d | fr_v) ? clamp((fr_l[i] + fr_r[i]) >> 1, -xmax, xmax) : 0;   /* unused when no send takes it */
        mix_l[i] += fr_l[i];
        mix_r[i] += fr_r[i];
        if (fr_c)
            send_c[i] += mulq15(xs, fr_c);
        if (fr_d)
            send_d[i] += mulq15(xs, fr_d);
        if (fr_v)
            send_r[i] += mulq15(xs, fr_v);
    }
}

/* Rainbow mode's night (kid.c sets fx_dark 0 .. 100, KNOB 2): the whole mix low-passed, the filter and its glide the
 * FX layer's LPF (perform.c), which night used to borrow; on the master now, so the top row's effects (on the
 * friend's sound alone: fx_fr) and night can both be on */
static volatile uint8_t fx_dark;
static struct {
    int32_t c, a, z[4];                                  /* the cutoff (Q8 index), its share (Q15), the states */
    int16_t k[3];
    uint8_t z_clr;                                       /* states already zeroed at share 0 (once, not per sample) */
} dk = {.c = PF_TOP};
static int dark_on(void) { return fx_dark || dk.a || dk.c < PF_TOP; }
static __attribute__((noinline)) void dark_block(int32_t *bl, int32_t *br, uint32_t n)
{
    uint32_t i, k;
    int32_t t = PF_TOP - (int32_t)fx_dark * (PF_TOP - PF_LOW) / 100, j, f;
    dk.c += clamp(t - dk.c, -192, 192);                  /* ~45 ms over the range, as the FX layer's */
    j = dk.c >> 8;
    f = dk.c & 255;
    for (k = 0; k < 3u; k++)
        dk.k[k] = (int16_t)(PF_SVF[j][k] + (((PF_SVF[j < 63 ? j + 1 : 63][k] - PF_SVF[j][k]) * f) >> 8));
    for (i = 0; i < n; i++) {
        int32_t l = bl[i], r = br[i], g = fx_dark || dk.c < PF_TOP ? 32768 : 0;
        dk.a += clamp(g - dk.a, -SL_SLOPE, SL_SLOPE);
        if (dk.a) {
            int32_t fl = pf_svf(clamp(l >> 2, -32767, 32767), &dk.z[0], dk.k, 0) << 2;
            int32_t fr = pf_svf(clamp(r >> 2, -32767, 32767), &dk.z[2], dk.k, 0) << 2;
            dk.z_clr = 0;
            bl[i] = pf_mix(l, fl, dk.a);
            br[i] = pf_mix(r, fr, dk.a);
        } else if (!dk.z_clr) {
            dk.z[0] = dk.z[1] = dk.z[2] = dk.z[3] = 0;
            dk.z_clr = 1;
        }
    }
}

/* GEOMEUSIC's FX-button modes (geomode.c cycles gm_fx_mode 1..7 with its
 * cellular sheet): one fixed master
 * effect per mode, shares gliding over ~55 ms so switching modes never
 * clicks. KNOB 1 (gm_fx_int, designed at 96) drives the parameters
 * themselves: the filters always ride at full share across their whole
 * cutoff range with resonance linked inversely below 70%; the rest fade
 * to still at 0 and push past their designed points at 127.
 * 1: a resonant 4-pole low-pass (two cascaded SVFs), cutoff linear in
 * Hz under KNOB 1 from 66 Hz to 15 kHz, coefficients glided per block.
 * 2: a phaser
 * (four allpasses sweeping together at 0.57 Hz with 0.375 feedback
 * around the chain for resonant peaks, dry and wet half and
 * half). 3: tape flutter (a 12 ms modulated delay, +-1.0 ms at 4.5 Hz:
 * a third less warble than the first form, +-1.5 ms, which was too much;
 * the pitch wobbles). 4: mild distortion (1.3x into the soft clip, 0.85
 * make-up). 5: a formant (vowel) filter: three keen resonant
 * band-passes in parallel at F1/F2/F3, no dry, swept by KNOB 1
 * through the vowels i-e-a-o-u so a synth note talks.
 * 6: a gentle crush (the sound held every 2 samples and quantized to
 * 8 bits, half dry: grit, not a blender; an earlier form,
 * every 5 samples at 6 bits full wet, was far too hectic). 7: a
 * stutter (a descending sawtooth velocity each tempo step — full at
 * the head, silent at the tail, reset smoothed; KNOB 1 picks the step:
 * quarter, eighth, semiquaver, 32nd — a slice-repeat form, a square
 * gate and the compressor before it are all gone).
 * Runs in the
 * >>2 domain the perform layer's
 * filters use. */
volatile uint8_t gm_fx_mode;
volatile uint8_t gm_lfo_on;                              /* LFO button: tempo-locked dry/wet sweep over the active FX share */
volatile uint32_t gm_bpm_pub = 120u;                     /* geomode.c publishes SELECT's bpm here each frame */
volatile uint8_t gm_fx_int = 96;                         /* KNOB 1: intensity (96 = as designed, 127 = extreme, 0 = off) */
volatile uint8_t gm_kick_trig;                           /* SEQ's downbeat kick (geomode.c sets it) */
int32_t gm_kick_liss[CTL];                               /* the SEQ kick's emerged size this block, per sample: */
/* audio.c subtracts it from the Lissajous tap, so the kick stays out of */
/* the figure (measured through the limiter gain + soft clip, below).   */
static uint32_t gm_kick_ph;
static int32_t gm_kick_amp, gm_kick_penv;
static int gm_kick_on;
static int16_t GM_LP35[3], GM_LP35A[3];                  /* LOW's per-block coefficients: resonant stage, damping stage (gm_fx_coef) */
static int16_t GM_LP35P[3], GM_LP35AP[3];                /* .. and last block's, for the per-sample ramp between blocks */
static int16_t GM_VF1[3], GM_VF2[3], GM_VF3[3];          /* the vowel filter's F1/F2/F3 band-passes (gm_fx_coef) */
static int16_t gm_vb_buf[2][1024] __attribute__((section(".pool")));
static struct {
    int32_t lp_a, ph_a, vb_a, di_a, cb_a, cr_a, st_a;  /* shares, Q15 */
    int32_t lfo_t;                                       /* LFO triangle position, Q15 0..32767, half a bar per sweep (gm_lfo_update) */
    uint32_t st_cnt, st_step;                          /* stutter saw: samples into the step, its length */
    uint32_t st_g16, st_dec;                           /* .. the saw gain (Q16 of Q15) and its per-sample fall */
    int32_t lpz[12];                                     /* LOW 4-pole states: dry L/R and wet (mono), each two cascaded SVFs (damping, resonant) ic1 ic2 */
    int32_t lp_idx, lp_kk;                               /* LOW's glided cutoff index (Q8) and damping: coefficient moves ramp per block, never step */
    uint32_t lp_primed;                                  /* LOW's previous-block coefficients are valid (first block copies end to prev) */
    int32_t vfz[6][4];                                   /* vowel band-passes: L/R x F1/F2/F3, two cascaded stages each (ic1 ic2 x2) */
    int32_t xp[2][4], yp[2][4];                          /* the phaser's allpass states */
    uint32_t ph_ph, vb_ph, vb_w;                         /* .. phases; the flutter's write index */
    uint32_t cr_n;                                       /* the crush: samples in the current hold... */
    int32_t cr_l, cr_r;                                  /* .. and the held, quantized pair */
    /* per-block snapshot of the volatile panel inputs (gm_fx_snapshot, taken in perf_master after the
     * coefficient/LFO updates): gm_fx_process used to re-read and re-divide them every sample */
    uint32_t fx_mode_s, fx_over, fx_step;
    int32_t fx_lt, fx_kt, fx_phdep, fx_vbdep, fx_bg, fx_bs;
    int16_t lp_ca[3], lp_cb[3];                          /* LOW's ramped coefficients for the current sample, shared by the dry and wet paths */
    uint32_t lp_fr;                                      /* .. and which ramp position they hold (reset per block) */
} gmfx;
static void gmfx_glide_to(int32_t *a, int32_t t)
{
    *a += clamp(t - *a, -SL_SLOPE, SL_SLOPE);
}
/* The LFO's elected dry/wet ends per FX mode (Q15 share; mode 0 = none): filters keep a floor so the
 * trough still colours, the rest sweep full. */
static const int16_t GM_LFO_LO[8] = {0, 8192, 0, 0, 8192, 9830, 0, 6554};
static const int16_t GM_LFO_HI[8] = {0, 32767, 32767, 32767, 32767, 32767, 32767, 32767};
static void gm_lfo_update(void)                        /* once per block: triangle on the tempo grid, two sweeps a bar */
{
    uint32_t bpm = gm_bpm_pub ? gm_bpm_pub : 120u, bar = 120000u / bpm, ph;
    if (!bar) { gmfx.lfo_t = 32767; return; }
    ph = fm1_ms % bar;
    gmfx.lfo_t = (int32_t)(ph * 2u < bar ? (ph * 65534u / bar) : ((bar - ph) * 65534u / bar));
}
static int gmfx_busy(void)
{
    return (GEO_ON() && gm_fx_mode >= 1u && gm_fx_mode <= 7u) || gmfx.lp_a || gmfx.ph_a || gmfx.vb_a ||
           gmfx.di_a || gmfx.cb_a || gmfx.cr_a || gmfx.st_a;
}
static inline int32_t gmfx_ph_chan(int32_t in, int32_t a, uint32_t ch)
{
    /* feedback around the chain (last stage's previous output, 0.25): resonant peaks at the notches, the beef a plain feedforward sweep lacks */
    int32_t x = clamp(in >> 2, -32767, 32767), y = clamp(x + ((8192 * gmfx.yp[ch][3]) >> 15), -32767, 32767);
    uint32_t s;
    for (s = 0; s < 4u; s++) {                           /* one-pole allpasses (a + z^-1) / (1 + a z^-1) */
        int32_t ny = ((a * y) >> 15) + gmfx.xp[ch][s] - ((a * gmfx.yp[ch][s]) >> 15);
        gmfx.xp[ch][s] = y;
        gmfx.yp[ch][s] = ny;
        y = ny;
    }
    return (x + y) >> 1;                                 /* dry and wet, half and half */
}
static void gm_fx_snapshot(void)   /* once per block, after gm_fx_coef/gm_lfo_update: the volatile inputs gm_fx_process divided by, every sample */
{
    int32_t gi = gm_fx_int;
    uint32_t mode = GEO_ON() ? gm_fx_mode : 0u, bpm, div;
    if (mode > 7u)
        mode = 0;
    gmfx.fx_mode_s = mode;
    gmfx.fx_kt = clamp(gi * 341, 0, 32768);
    gmfx.fx_lt = 0;
    if (gm_lfo_on && mode >= 1u && mode <= 7u)
        gmfx.fx_lt = GM_LFO_LO[mode] + (((int32_t)GM_LFO_HI[mode] - GM_LFO_LO[mode]) * gmfx.lfo_t >> 15);
    gmfx.fx_over = gi > 96 ? (uint32_t)(gi - 96) : 0u;
    gmfx.fx_phdep = gi <= 96 ? 28672 * gi / 96 : 28672 + (gi - 96) * 320;
    if (gmfx.fx_phdep > 30000)
        gmfx.fx_phdep = 30000;                    /* allpass coefficient stays inside the unit circle */
    gmfx.fx_vbdep = gi <= 96 ? 11267 * gi / 96 : 11267 + (gi - 96) * 180;
    gmfx.fx_bg = gi > 96 ? 24576 - (gi - 96) * 384 : 18432 + gi * 64;
    gmfx.fx_bs = softclip(8192);
    bpm = gm_bpm_pub ? gm_bpm_pub : 120u;
    div = gi > 96 ? 8u : gi > 64u ? 4u : gi > 32u ? 2u : 1u;
    gmfx.fx_step = (FS * 60u / bpm) / div;         /* samples per stutter step: quarter, 8th, 16th, 32nd */
    if (!gmfx.fx_step)
        gmfx.fx_step = 1;
    gmfx.lp_fr = 0xFFFFFFFFu;                      /* the LOW ramp cache starts empty this block */
}
static void gmfx_lp_ramp(uint32_t frac)   /* LOW's coefficients at this sample's ramp position, computed once and shared by both paths */
{
    uint32_t kk2;
    if (frac == gmfx.lp_fr)
        return;
    gmfx.lp_fr = frac;
    for (kk2 = 0; kk2 < 3u; kk2++) {
        gmfx.lp_ca[kk2] = (int16_t)(GM_LP35AP[kk2] + (((int32_t)GM_LP35A[kk2] - GM_LP35AP[kk2]) * (int32_t)frac >> 8));
        gmfx.lp_cb[kk2] = (int16_t)(GM_LP35P[kk2] + (((int32_t)GM_LP35[kk2] - GM_LP35P[kk2]) * (int32_t)frac >> 8));
    }
}
static void gm_fx_process(int32_t *l0, int32_t *r0, uint32_t frac)   /* frac: 0..256 through the block, for LOW's coefficient ramp */
{
    uint32_t mode = gmfx.fx_mode_s, w;
    int32_t l = *l0, r = *r0;
    {   /* share targets: filters (LOW, vowel) ride at full share (KNOB 1 moves their cutoff/resonance
         * instead), the rest fade in with KNOB 1 from off at 0 to designed at 96 — unless the LFO is on,
         * when the active mode's share sweeps between its elected ends (GM_LFO_LO/HI) on the tempo grid */
        int32_t lt = gmfx.fx_lt, kt = gmfx.fx_kt;
        gmfx_glide_to(&gmfx.lp_a, mode == 1u ? (gm_lfo_on ? lt : 32768) : 0);
        gmfx_glide_to(&gmfx.ph_a, mode == 2u ? (gm_lfo_on ? lt : kt) : 0);
        gmfx_glide_to(&gmfx.vb_a, mode == 3u ? (gm_lfo_on ? lt : kt) : 0);
        gmfx_glide_to(&gmfx.di_a, mode == 4u ? (gm_lfo_on ? lt : kt) : 0);
        gmfx_glide_to(&gmfx.cb_a, mode == 5u ? (gm_lfo_on ? lt : 32768) : 0);
        gmfx_glide_to(&gmfx.cr_a, mode == 6u ? (gm_lfo_on ? lt : kt) : 0);
        gmfx_glide_to(&gmfx.st_a, mode == 7u ? (gm_lfo_on ? lt : kt) : 0);
    }
    w = gmfx.vb_w;                                       /* the flutter's line always takes the sound, */
    gm_vb_buf[0][w & 1023u] = (int16_t)clamp(l >> 2, -32767, 32767);   /* so it is primed when its mode */
    gm_vb_buf[1][w & 1023u] = (int16_t)clamp(r >> 2, -32767, 32767);   /* comes round again */
    if (gmfx.lp_a) {   /* LOW: two cascaded SVFs per channel (4-pole): damping stage into the resonant stage,
                          coefficients ramped per sample from last block's set to this block's (no zipper) */
        gmfx_lp_ramp(frac);
        int32_t fl = pf_svf(pf_svf(clamp(l >> 2, -32767, 32767), &gmfx.lpz[0], gmfx.lp_ca, 0), &gmfx.lpz[2], gmfx.lp_cb, 0) << 2;
        int32_t fr = pf_svf(pf_svf(clamp(r >> 2, -32767, 32767), &gmfx.lpz[4], gmfx.lp_ca, 0), &gmfx.lpz[6], gmfx.lp_cb, 0) << 2;
        l = pf_mix(l, fl, gmfx.lp_a);
        r = pf_mix(r, fr, gmfx.lp_a);
    }
    if (gmfx.ph_a || mode == 2u) {
        int32_t dep = gmfx.fx_phdep;
        int32_t a;
        a = (osc_sine(gmfx.ph_ph) * dep) >> 15;          /* depth: still at 0, wide at the top */
        gmfx.ph_ph += 56000u + gmfx.fx_over * 2400u;   /* 0.57 Hz, up to ~1.3 Hz at the top */
        l = pf_mix(l, gmfx_ph_chan(l, a, 0u) << 2, gmfx.ph_a);
        r = pf_mix(r, gmfx_ph_chan(r, a, 1u) << 2, gmfx.ph_a);
    }
    if (gmfx.vb_a || mode == 3u) {
        int32_t dep = gmfx.fx_vbdep;
        int32_t dly = (530 << 8) + ((osc_sine(gmfx.vb_ph) * dep) >> 15);   /* 12 ms, +-1.0 ms at 96, still at 0 */
        uint32_t ri = (uint32_t)dly >> 8, f = (uint32_t)dly & 255u;
        int32_t c0, c1;
        gmfx.vb_ph += 438260u;                              /* 4.5 Hz */
        c0 = gm_vb_buf[0][(w - ri) & 1023u];
        c1 = gm_vb_buf[0][(w - ri - 1u) & 1023u];
        l = pf_mix(l, (c0 + (((c1 - c0) * (int32_t)f) >> 8)) << 2, gmfx.vb_a);
        c0 = gm_vb_buf[1][(w - ri) & 1023u];
        c1 = gm_vb_buf[1][(w - ri - 1u) & 1023u];
        r = pf_mix(r, (c0 + (((c1 - c0) * (int32_t)f) >> 8)) << 2, gmfx.vb_a);
    }
    if (gmfx.di_a || mode == 4u) {   /* DIRTY: harder drive into the tanh than the old 1.3x, with a slight
                                        * bias so the saturation leans asymmetric (even harmonics, more grit);
                                        * the bias's own softclip level is subtracted back out (no DC) */
        int32_t x = clamp(l >> 2, -32767, 32767), dd, bs = gmfx.fx_bs;
        dd = x + (x >> 1) + (x >> 3) + (x >> 4) + (gmfx.fx_over ? (x * (int32_t)gmfx.fx_over) >> 4 : 0);
        l = pf_mix(l, mulq15(softclip(dd + 8192) - bs, 27853) << 2, gmfx.di_a);
        x = clamp(r >> 2, -32767, 32767);
        dd = x + (x >> 1) + (x >> 3) + (x >> 4) + (gmfx.fx_over ? (x * (int32_t)gmfx.fx_over) >> 4 : 0);
        r = pf_mix(r, mulq15(softclip(dd + 8192) - bs, 27853) << 2, gmfx.di_a);
    }
    if (gmfx.cb_a) {                                     /* VOWEL: F1/F2/F3 in parallel, no dry — a talking filter. */
        int32_t xl = clamp(l >> 2, -32767, 32767), xr = clamp(r >> 2, -32767, 32767);   /* Gains 0.75 : 0.5 : 0.25 (>>17 below), */
        /* each formant cascades through a second identical band-pass stage: 4-pole skirts, keener throat */
        int32_t b1l = pf_svf(pf_svf(xl, gmfx.vfz[0], GM_VF1, 2), &gmfx.vfz[0][2], GM_VF1, 2), b1r = pf_svf(pf_svf(xr, gmfx.vfz[1], GM_VF1, 2), &gmfx.vfz[1][2], GM_VF1, 2);   /* scaled by bg: three-quarter at 0, */
        int32_t b2l = pf_svf(pf_svf(xl, gmfx.vfz[2], GM_VF2, 2), &gmfx.vfz[2][2], GM_VF2, 2), b2r = pf_svf(pf_svf(xr, gmfx.vfz[3], GM_VF2, 2), &gmfx.vfz[3][2], GM_VF2, 2);   /* full at 96, hands off past it. */
        int32_t b3l = pf_svf(pf_svf(xl, gmfx.vfz[4], GM_VF3, 2), &gmfx.vfz[4][2], GM_VF3, 2), b3r = pf_svf(pf_svf(xr, gmfx.vfz[5], GM_VF3, 2), &gmfx.vfz[5][2], GM_VF3, 2);
        int32_t bg = gmfx.fx_bg;   /* cascaded stages peak harder: gain eased with the damping */
        l = pf_mix(l, clamp((int32_t)(((int64_t)(3 * b1l + 2 * b2l + b3l) * bg) >> 17), -32767, 32767) << 2, gmfx.cb_a);
        r = pf_mix(r, clamp((int32_t)(((int64_t)(3 * b1r + 2 * b2r + b3r) * bg) >> 17), -32767, 32767) << 2, gmfx.cb_a);
    }
    if (gmfx.cr_a || mode == 6u) {                       /* CRUSH, kept gentle: held every 2 samples, 8 bits at
                                                            the designed point; above it the quantizer depth eases
                                                            gradually to 7 bits (no cliff at 97) and the wet is trimmed,
                                                            so the top end stays gritty without going OTT */
        int32_t x = clamp(l >> 2, -32767, 32767), y = clamp(r >> 2, -32767, 32767);
        uint32_t over = gmfx.fx_over;   /* 0..31 past the designed point */
        if (++gmfx.cr_n >= 2u) {                         /* half dry: a little grit, not a blender */
            int32_t q8l = ((x >> 8) << 8) + 128, q7l = ((x >> 9) << 9) + 256;
            int32_t q8r = ((y >> 8) << 8) + 128, q7r = ((y >> 9) << 9) + 256;
            gmfx.cr_n = 0;
            gmfx.cr_l = q8l + ((q7l - q8l) * (int32_t)over >> 5);
            gmfx.cr_r = q8r + ((q7r - q8r) * (int32_t)over >> 5);
        }
        {   int32_t wl = (x + gmfx.cr_l) >> 1, wr = (y + gmfx.cr_r) >> 1;
            if (over) { wl -= (wl * (int32_t)over) >> 7; wr -= (wr * (int32_t)over) >> 7; }
            l = pf_mix(l, wl << 2, gmfx.cr_a);
            r = pf_mix(r, wr << 2, gmfx.cr_a);
        }
    }
    if (gmfx.st_a || mode == 7u) {                      /* STUTTER: a descending sawtooth velocity per tempo
                                                           * step — full at the step's head, falling to silence
                                                           * at its tail (the reset is smoothed over ~1.5 ms so
                                                           * it snaps without clicking; a square gate bent nothing
                                                           * but chopped hard, a slice-repeat bent pitch). */
        int32_t x = clamp(l >> 2, -32767, 32767), y = clamp(r >> 2, -32767, 32767);
        uint32_t step = gmfx.fx_step;         /* samples per step: quarter, 8th, 16th, 32nd */
        uint32_t g;
        if (step != gmfx.st_step) {                     /* tempo or division changed: resync to the grid */
            uint32_t step_ms = step * 1000u / FS;
            gmfx.st_step = step;
            gmfx.st_cnt = step_ms ? (fm1_ms % step_ms) * FS / 1000u : 0u;
            if (gmfx.st_cnt >= step)
                gmfx.st_cnt = step - 1u;
            gmfx.st_dec = (32768u << 16) / step;        /* fall per sample, Q16 of Q15 */
        }
        if (gmfx.st_cnt == 0)
            gmfx.st_g16 = 32768u << 16;                 /* the saw resets each step */
        g = gmfx.st_g16 >> 16;
        if (gmfx.st_cnt < 64u)
            g = (g * gmfx.st_cnt) >> 6;                 /* attack smoothing at the reset */
        l = pf_mix(l, (int32_t)((x * (int32_t)g) >> 15) << 2, gmfx.st_a);   /* |x| <= 32767 and g <= 32768: the product fits in 32 bits, no int64 needed */
        r = pf_mix(r, (int32_t)((y * (int32_t)g) >> 15) << 2, gmfx.st_a);
        gmfx.st_g16 = gmfx.st_g16 > gmfx.st_dec ? gmfx.st_g16 - gmfx.st_dec : 0;
        if (++gmfx.st_cnt >= step)
            gmfx.st_cnt = 0;
    }
    gmfx.vb_w = w + 1u;
    *l0 = l;
    *r0 = r;
}

/* KNOB 1 drives LOW across its whole range, exponential in Hz at a
 * constant ratio per unit: 66 Hz at 0, 400 Hz near 42, 15 kHz at 127, so
 * the low hundreds keep most of the knob's travel and the sweet spot
 * stays wide. Through a 4-pole cascade: a fixed-damping SVF (Q 0.54)
 * into the resonant SVF, whose damping stays linked to the intensity as
 * before (least damped at 0, drier at the top). The cutoff index and
 * damping glide toward their targets per block (gmfx.lp_idx/lp_kk) and
 * the coefficients themselves ramp per sample between blocks
 * (GM_LP35P/AP, gm_fx_process's frac), so a turn sweeps zipper-free.
 * Coefficients are recomputed here from the table's g so resonance can
 * move: a1 = 1/(1+g(g+k)), a2 = g*a1, a3 = g*a2 (all Q14).
 * VOWEL (mode 5) gets its formants here too: KNOB 1 walks (F1,F2,F3)
 * through the vowels i-e-a-o-u (waypoints below, PF_SVF row indices
 * Q8; row = 7*log2(f/30)) — "ee" at 0 (270/2300/3000 Hz), the
 * designed point at 96 is "oh" (570/840/2410), "oo" at 127
 * (300/870/2240). Damping broadens past 96 so F1 and F2, converging
 * there, do not stack hot. */
static void gm_svf_set(int32_t idx, int32_t kk, int16_t *out)
{
    int32_t i0 = idx >> 8, f = idx & 255, g, den, a1, a2, p1, p2;
    p1 = PF_SVF[i0][0] + (((PF_SVF[i0 < 63 ? i0 + 1 : 63][0] - PF_SVF[i0][0]) * f) >> 8);
    p2 = PF_SVF[i0][1] + (((PF_SVF[i0 < 63 ? i0 + 1 : 63][1] - PF_SVF[i0][1]) * f) >> 8);
    g = (p2 << 14) / p1;
    den = 16384 + ((g * (g + kk)) >> 14);
    a1 = (int32_t)(((int64_t)16384 * 16384) / den);
    a2 = (a1 * g) >> 14;
    out[0] = (int16_t)a1;
    out[1] = (int16_t)a2;
    out[2] = (int16_t)((a2 * g) >> 14);
}
static void gm_fx_coef(void)
{
    int32_t iv = gm_fx_int, kk, want, k2;
    kk = iv < 89 ? 3000 + iv * 56 : 7984 + (iv - 89) * 56;
    want = 2038 + (iv * 14029 + 63) / 127;                 /* exponential (constant ratio per unit): 66 Hz at 0, 400 Hz near 42, 15 kHz at 127 */
    if (want > 16067) want = 16067;
    for (k2 = 0; k2 < 3; k2++) { GM_LP35P[k2] = GM_LP35[k2]; GM_LP35AP[k2] = GM_LP35A[k2]; }   /* last block's set becomes the ramp start */
    gmfx.lp_idx += clamp(want - gmfx.lp_idx, -512, 512);   /* glide target a few blocks per detent; gm_fx_process ramps the coefficients per sample between blocks */
    gmfx.lp_kk += clamp(kk - gmfx.lp_kk, -256, 256);
    gm_svf_set(gmfx.lp_idx, gmfx.lp_kk, GM_LP35);    /* resonant stage (damped like the target: less edge, less ringing) */
    gm_svf_set(gmfx.lp_idx, 30280, GM_LP35A);                /* damping stage: Q 0.54, no peak of its own */
    if (!gmfx.lp_primed) {
        gmfx.lp_primed = 1;
        for (k2 = 0; k2 < 3; k2++) { GM_LP35P[k2] = GM_LP35[k2]; GM_LP35AP[k2] = GM_LP35A[k2]; }
    }
    /* cyclic vowel movement: the formant position drifts +-32 around the knob's vowel on a
       tempo-locked triangle, two bars a full there-and-back (i-e-a-o-u and back by itself);
       KNOB 1 still sets the centre (and the gain, in gm_fx_process) */
    int32_t bpm_v = gm_bpm_pub ? (int32_t)gm_bpm_pub : 120, period = 480000 / bpm_v, half = period / 2, ph = (int32_t)(fm1_ms % (uint32_t)period);
    int32_t tri = ph < half ? ph * 255 / half : 255 - ((ph - half) * 255) / half;
    int32_t ivv = clamp(iv + (tri - 127) * 32 / 127, 0, 127);
    kk = 4096 + (ivv > 96 ? (ivv - 96) * 64 : 0);        /* vowel damping for the cascaded stages: k 0.25 (Q ~2 a stage, ~2.8 cascaded;
                                                           a step calmer than the 3584 setting's ~21x cascade peak) */
    /* the vowel walk: PF_SVF row indices (Q8) at iv = 0, 32, 64, 96, 127 */
        static const int32_t VF_WP[5][3] = {
            {5696, 11238, 11878},   /* i: 270 / 2300 / 3000 Hz */
            {7424, 10650, 11418},   /* e: 530 / 1840 / 2480 */
            {8269, 9293, 11366},    /* a: 730 / 1090 / 2440 */
            {7629, 8602, 11341},    /* o: 570 / 840 / 2410 */
            {5965, 8680, 11136},    /* u: 300 / 870 / 2240 */
        };
        static const int32_t VF_IV[5] = {0, 32, 64, 96, 127};
        int32_t seg = 0, f, span, t;
        int16_t *vf[3] = {GM_VF1, GM_VF2, GM_VF3};
        while (seg < 3 && ivv > VF_IV[seg + 1])
            seg++;
        span = VF_IV[seg + 1] - VF_IV[seg];
        t = ivv - VF_IV[seg];
        for (f = 0; f < 3; f++)
            gm_svf_set(VF_WP[seg][f] + (VF_WP[seg + 1][f] - VF_WP[seg][f]) * t / span, kk, vf[f]);
}

/* the master with the FX layer's effects between its level and master_out (perform.c; not when they are on the
 * friend's sound: fx_fr), and Rainbow mode's night */
static __attribute__((noinline)) void perf_master(int32_t *out, uint32_t n, int perf)
{
    uint32_t i;
    int32_t mg = fx_usb_fixed ? MASTER_FULL : (int32_t)song.master_q12;   /* (USB LEVEL FIXED: MASTER after) */
    int postwet = GEO_ON();                              /* GEOMEUSIC: echo (delay+reverb sends) sums AFTER the
                                                           * FX layer, so the stutter gate chops the dry sound
                                                           * while its echoes ring out through the cuts */
    for (i = 0; i < n; i++) {
        if (postwet) {
            mix_l[i] = ((mix_l[i] >> 2) * mg) >> 10;
            mix_r[i] = ((mix_r[i] >> 2) * mg) >> 10;
        } else {
            mix_l[i] = (((mix_l[i] + wet[i]) >> 2) * mg) >> 10;
            mix_r[i] = (((mix_r[i] + wet[i]) >> 2) * mg) >> 10;
        }
    }
    if (perf)
        perf_block(mix_l, mix_r, n);
    if (dark_on())
        dark_block(mix_l, mix_r, n);
    if (GEO_ON() && (gm_fx_mode == 1u || gm_fx_mode == 5u))
        gm_fx_coef();                                    /* KNOB 1's filter/vowel positions for this block */
    if (GEO_ON() && gm_lfo_on)
        gm_lfo_update();                                 /* the dry/wet sweep position for this block */
    gm_fx_snapshot();                                    /* the panel inputs for gm_fx_process (once per block, not per sample) */
    for (i = 0; i < n && i < CTL; i++)
        gm_kick_liss[i] = 0;                             /* fresh measurement every block (audio.c reads it after) */
    {   uint32_t fr = 0, frstep = n ? 256u / n : 256u;   /* LOW coefficient ramp position through this block */
    for (i = 0; i < n; i++) {
        int32_t l = mix_l[i], r = mix_r[i];
        int32_t pre_l = l, kick_pre = 0;
        if (gmfx_busy())
            gm_fx_process(&l, &r, fr);                   /* GEOMEUSIC's FX modes (above) */
        if (postwet) {                                   /* echo tails ring out past the FX layer (the stutter's point); in LOW mode the wet signal takes the same low-pass first, or full-band echoes leak straight past a buried dry signal */
            int32_t wl = wet[i], wr = wet[i];
            if (gmfx.fx_mode_s == 1u && gmfx.lp_a) {
                gmfx_lp_ramp(fr);   /* the same ramp the dry path computed this sample */
                int32_t wf = pf_svf(pf_svf(clamp(wet[i] >> 2, -32767, 32767), &gmfx.lpz[8], gmfx.lp_ca, 0), &gmfx.lpz[10], gmfx.lp_cb, 0) << 2;
                wl = pf_mix(wet[i], wf, gmfx.lp_a);
                wr = wl;
            }
            l += ((wl >> 2) * mg) >> 10;
            r += ((wr >> 2) * mg) >> 10;
        }
        pre_l = l;
        if (gm_kick_due != 0xFFFFFFFFu && (int32_t)(fm1_ms - gm_kick_due) >= 0) {   /* the grid beat falls due here, this sample */
            gm_kick_due = 0xFFFFFFFFu;                   /* consumed (geomode.c publishes the next beat) */
            gm_kick_trig = 1;
        }
        if (gm_kick_trig) {                              /* SEQ's kick: a pitch-dropping sine thump */
            gm_kick_trig = 0;
            if (!gm_kick_on)
                gm_kick_ph = 0;                          /* retrigger mid-decay (fast tempos): keep the phase, */
            gm_kick_on = 1;                              /* so the waveform value does not jump (a tick) */
            gm_kick_amp = 32767;
            gm_kick_penv = 32767;
        }
        if (gm_kick_on) {
            int32_t x = (osc_sine(gm_kick_ph) * gm_kick_amp) >> 15;
            if (gm_kick_amp < 3000)                      /* fade the tail out instead of cutting it: no end click */
                x = x * gm_kick_amp / 3000;
            kick_pre = (x * 45 / 100) << 2;
            l += kick_pre;                               /* kept modest: a full-level sub thump blows out */
            r += kick_pre;                               /* the master; measured below for the Lissajous tap */
            gm_kick_ph += 5355505u + (uint32_t)(gm_kick_penv >> 4) * 3650u;   /* 55 Hz + a dropping 76 Hz */
            gm_kick_amp -= (gm_kick_amp >> 11) + 1;       /* ~46 ms amp decay (the +1: a plain shift stalls) */
            gm_kick_penv -= (gm_kick_penv >> 9) + 1;      /* the pitch falls faster than the thump */
            if (gm_kick_amp < 240) {
                gm_kick_on = 0;
                gm_kick_amp = 0;
            }
        }
        master_out(&l, &r);
        if (kick_pre && i < CTL) {                       /* how much of this sample is kick, after the limiter */
            int32_t g = gm_lim_g;                        /* gain and soft clip: the same steps master_out took */
            int32_t wk = softclip((int32_t)(((int64_t)((pre_l + kick_pre) >> 4) * g) >> 11));
            int32_t wo = softclip((int32_t)(((int64_t)(pre_l >> 4) * g) >> 11));
            gm_kick_liss[i] = wk - wo;
        }
        out[2u * i] = l;
        out[2u * i + 1u] = r;
        fr += frstep;
        if (fr > 256u) fr = 256u;
    }
    }
}

static void mix_block(int32_t *out, uint32_t n)
{
    uint32_t i;
    int perf;
    int32_t mg = fx_usb_fixed ? MASTER_FULL : (int32_t)song.master_q12;   /* (USB LEVEL FIXED: MASTER after) */
    for (i = 0; i < n; i++)
        send_c[i] = send_d[i] = send_r[i] = mix_l[i] = mix_r[i] = 0;
    events_block(n);
    gm_drain_events();                                  /* GEOMEUSIC: frame-thread notes, applied here (audio thread) */
    perf = perf_begin(n);                               /* the FX hold layer at work (perform.c) */
    fr_on = (uint8_t)(perf && fx_fr);                   /* (Rainbow mode: on the friend's sound only) */
    if (fr_on) {
        fr_got = 0;
        for (i = 0; i < n; i++)
            fr_l[i] = fr_r[i] = 0;
    }
    for (i = 0; i < NPART; i++)
        mix_part(&trk[i], n);
    if (fr_on)
        fr_mix(n);
    else if (perf)
        perf_pre(mix_l, mix_r, send_d, send_r, n);
    fx_buses(send_c, send_d, send_r, wet, n);
    if ((perf && !fr_on) || dark_on() || gmfx_busy() || gm_kick_trig || gm_kick_on ||
        (gm_kick_due != 0xFFFFFFFFu && (int32_t)(gm_kick_due - fm1_ms) <= 1)) {   /* a beat falls due this block: take the perf path to fire it on the sample */
        perf_master(out, n, perf && !fr_on);
        return;
    }
    for (i = 0; i < n; i++) {
        int32_t l = (((mix_l[i] + wet[i]) >> 2) * mg) >> 10;
        int32_t r = (((mix_r[i] + wet[i]) >> 2) * mg) >> 10;
        if (i < CTL)
            gm_kick_liss[i] = 0;                         /* fast path: no kick this block, nothing to subtract */
        master_out(&l, &r);
        out[2u * i] = l;
        out[2u * i + 1u] = r;
    }
}
