/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * GEOMEUSIC's FX-button modes (below) added by the GEOMEUSIC contributors. */
/* Effects: per-track DIST insert, then sends into three
 * shared buses (chorus, tempo delay, reverb). Stereo returns in GeoMusic. */
#define DLY_LEN 32768u           /* two echo taps, fold an octave shorter until both fit */
static int32_t wet_side[CTL];    /* added on the left and subtracted on the right */
static uint32_t echo_gap, echo_next, echo_fade, echo_filled;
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
AUDIO_INLINE int32_t dc_block(int32_t x, int32_t *dc, int32_t *err)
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
AUDIO_INLINE int32_t warm1(int32_t x, int32_t *lp)
{
    *lp += ((x - *lp) >> 3) * 3;                  /* a 3/8: a one-pole low-pass at ~3.3 kHz (44.1 kHz) */
    return x - ((x - *lp) >> 4) * 6;              /* the rest, above it, 6/16 down: about -4 dB */
}

static int32_t lce[4];
AUDIO_INLINE int32_t lowcut1(int32_t x, int32_t *lc, int32_t *err, uint32_t sh)   /* x minus its one-pole low-pass */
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
AUDIO_INLINE int32_t spk_bass(int32_t m)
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

#ifdef __PI32V2__
static AUDIO_RAMFN void master_out(int32_t *l, int32_t *r)
#else
static inline void master_out(int32_t *l, int32_t *r)
#endif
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

#ifdef __PI32V2__
AUDIO_INLINE int32_t pf_mix(int32_t x, int32_t y, int32_t w);
AUDIO_INLINE int32_t pf_svf(int32_t x, int32_t *z, const int16_t *c, int hp);
#endif
#include "perform.c"                                 /* the FX hold layer's effects (the master) */
#include "click.c"                                   /* the metronome's click (after the master: audio.c) */

static uint32_t delay_samples(void)
{
    uint32_t s = div_samples((uint32_t)song.g[G_DTIME]);
    return s < 16u ? 16u : s >= DLY_LEN ? DLY_LEN - 1u : s;
}

/* ROOM (G_RTYPE 0): 4 damped combs + 2 allpasses (Freeverb-like, mono), added to out */
static AUDIO_RAMFN void rev_room(const int32_t *rev_in, int32_t *out, uint32_t n)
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
static AUDIO_RAMFN void rev_spring(const int32_t *rev_in, int32_t *out, uint32_t n)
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

/* One feedback loop, two taps. The first repeat leans left, the
 * quieter second one right. Crossfade the read heads on tempo changes. */
AUDIO_INLINE int32_t gm_echo_read(uint32_t back)
{
    return back <= echo_filled ? dly_buf[(fx.dly_w - back) & (DLY_LEN - 1u)] : 0;
}
AUDIO_INLINE void gm_echo_block(const int32_t *in, int32_t *mid, uint32_t n, int32_t fb, int32_t col, int32_t mix)
{
    uint32_t i, gap = (FS * 30u) / (gm_bpm_pub ? gm_bpm_pub : 120u);
    while (gap > DLY_LEN / 2u)
        gap >>= 1;
    if (!echo_filled)
        echo_gap = gap;
    if (gap != echo_gap && !echo_fade) {
        echo_next = gap;
        echo_fade = 1;
    }
    for (i = 0; i < n; i++) {
        int32_t a = gm_echo_read(echo_gap), b = gm_echo_read(2u * echo_gap);
        if (echo_fade) {
            a += ((gm_echo_read(echo_next) - a) * (int32_t)echo_fade) >> 9;
            b += ((gm_echo_read(2u * echo_next) - b) * (int32_t)echo_fade) >> 9;
            if (++echo_fade > 512u) {
                echo_fade = 0;
                echo_gap = echo_next;
            }
        }
        fx.dly_lp += mulq15(b - fx.dly_lp, col);
        dly_buf[fx.dly_w++ & (DLY_LEN - 1u)] =
            (int16_t)clamp((in[i] >> 1) + mulq15(fx.dly_lp, fb), -32768, 32767);
        if (echo_filled < DLY_LEN)
            echo_filled++;
        a = mulq15(a, mix);
        b = mulq15(b, mix * 5 / 8);
        mid[i] += a + b;
        wet_side[i] += ((a - b) * 5) >> 3;
    }
}

/* GeoMode chorus (dual opposing-phase stereo taps from cho_buf) + tempo ping-pong echo.
 * Kept out-of-line so the non-GeoMode fx_buses loop and audio ISR inlining stay compact. */
static AUDIO_RAMFN void gm_buses(const int32_t *cho_in, const int32_t *dly_in, int32_t *wet,
                                 uint32_t n, int32_t fb, int32_t col, int32_t dmix,
                                 int32_t cdepth, uint32_t cinc)
{
    static int32_t gain;
    uint32_t i;
    for (i = 0; i < n; i++) {
        int32_t s, rl, rr, yl, yr, f, c0, c1;
        uint32_t ri;
        cho_buf[fx.cho_w & (CHO_LEN - 1u)] = (int16_t)clamp(cho_in[i] >> 1, -32768, 32767);
        fx.cho_ph += cinc;
        s = osc_sine(fx.cho_ph);
        rl = (400 << 8) + (((32768 + s) * cdepth) >> 8);
        rr = (400 << 8) + (((32768 - s) * cdepth) >> 8);
        ri = (uint32_t)rl >> 8;
        f = rl & 255;
        c0 = cho_buf[(fx.cho_w - ri) & (CHO_LEN - 1u)];
        c1 = cho_buf[(fx.cho_w - ri - 1u) & (CHO_LEN - 1u)];
        yl = (c0 + (((c1 - c0) * f) >> 8)) << 1;
        ri = (uint32_t)rr >> 8;
        f = rr & 255;
        c0 = cho_buf[(fx.cho_w - ri) & (CHO_LEN - 1u)];
        c1 = cho_buf[(fx.cho_w - ri - 1u) & (CHO_LEN - 1u)];
        yr = (c0 + (((c1 - c0) * f) >> 8)) << 1;
        fx.cho_w++;
        wet[i] = (yl + yr) >> 1;
        wet_side[i] = (yl - yr) >> 1;
    }
    /* Fade the echo return at the dry detent, even during a loud repeat. */
    gain += clamp(dmix - gain, -2048, 2048);
    if (gain)
        gm_echo_block(dly_in, wet, n, fb, col, gain);
    else {
        echo_filled = echo_fade = 0;   /* old notes cannot return after crossing dry */
        fx.dly_lp = 0;
    }
}

/* GeoMode Hall stereo side: two mutually decorrelated diffuser taps ahead of
 * the write heads (all reads precede rev_room's writes since n <= CTL < 137). */
static AUDIO_RAMFN void gm_rev_side(uint32_t n)
{
    uint32_t i;
    uint32_t t0 = fx.ap_i[0] + 173u;
    uint32_t t1 = fx.ap_i[1] + 137u;
    if (t0 >= REV_AP[0])
        t0 -= REV_AP[0];
    if (t1 >= REV_AP[1])
        t1 -= REV_AP[1];
    for (i = 0; i < n; i++) {
        wet_side[i] += (((int32_t)rev_ap[t0] - (int32_t)rev_ap[REV_AP[0] + t1]) * 3) >> 2;
        if (++t0 == REV_AP[0])
            t0 = 0;
        if (++t1 == REV_AP[1])
            t1 = 0;
    }
}

/* process the three buses for one block */
static void fx_buses(const int32_t *cho_in, const int32_t *dly_in, const int32_t *rev_in, int32_t *wet,
                     uint32_t n)
{
    int geo = GEO_ON();
    uint32_t i, dl = geo ? 0u : delay_samples();
    int32_t fb = song.g[G_DFDBK] * 230, col = 2000 + song.g[G_DCOLOR] * 240;
    int32_t dmix = song.g[G_DMIX] * 258;
    int32_t cdepth = song.g[G_CDEPTH] * 6, rt;
    uint32_t cinc = LFO_INC[song.g[G_CRATE] & 127] / CTL;
    if (geo) {
        AUDIO_FAR(gm_buses)(cho_in, dly_in, wet, n, fb, col, dmix, cdepth, cinc);
    } else {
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
            x = dly_buf[(fx.dly_w - dl) & (DLY_LEN - 1u)];
            fx.dly_lp += mulq15(x - fx.dly_lp, col);
            dly_buf[fx.dly_w++ & (DLY_LEN - 1u)] =
                (int16_t)clamp((dly_in[i] >> 1) + mulq15(fx.dly_lp, fb), -32768, 32767);
            y += mulq15(x << 1, dmix);
            wet[i] = y;
            wet_side[i] = 0;
        }
    }
    rt = song.g[G_RTYPE] == 1;
    /* All five parts share the send. Run out six seconds of decay
     * after crossing centre, then retire the room until needed. */
    static uint32_t room_tail;
    if (geo && !rt && !fx.rtype) {
        if (trk[0].p[P_REV])
            room_tail = 6u * FS;
        else if (room_tail)
            room_tail = room_tail > n ? room_tail - n : 0u;
        else
            return;
    }
    if (rt != fx.rtype) {                               /* the model changed: the old one's block fades out, */
        int32_t *t = part_buf, g = 65536, d = 65536 / (int32_t)n;   /* its buffers are cleared, the new */
        for (i = 0; i < n; i++)                                     /* one starts from silence */
            t[i] = 0;
        if (fx.rtype)
            AUDIO_FAR(rev_spring)(rev_in, t, n);
        else
            AUDIO_FAR(rev_room)(rev_in, t, n);
        for (i = 0; i < n; i++, g -= d)
            wet[i] += mulq16(t[i], (uint32_t)g);
        rev_clear();
        fx.rtype = (uint8_t)rt;
        return;
    }
    if (rt)
        AUDIO_FAR(rev_spring)(rev_in, wet, n);
    else {
        if (geo)
            AUDIO_FAR(gm_rev_side)(n);
        AUDIO_FAR(rev_room)(rev_in, wet, n);
    }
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

/* One intensity/parameter control across all eleven effects (mode 1 uses bipolar
 * gm_flt_pos for LP/HP; modes 7/8 use Knob 1 for rate/pitch). Each effect owns its
 * timbre and speed. A short glide keeps mode changes click-free. */
volatile uint8_t gm_fx_mode;
volatile uint8_t gm_lfo_on;                              /* LFO button: 0 off, 1..6 = 1,2,4,8,16,32 cycles/bar */
volatile uint32_t gm_bpm_pub = 120u;                     /* geomode.c publishes SELECT's bpm here each frame */
volatile uint8_t gm_fx_int = 96;
volatile int8_t gm_flt_pos;                              /* mode 1 bipolar LP/HP filter: -64..+64 (0 = neutral center) */
volatile uint8_t gm_kick_trig;                           /* SEQ's downbeat kick (geomode.c sets it) */
volatile uint8_t gm_snare_trig;                          /* SEQ's snare hit (geomode.c sets it) */
static int32_t gm_kick_liss[CTL];
static uint32_t gm_kick_mask;
_Static_assert(CTL <= 64 && !(CTL & 1), "one bit per stereo scope sample");
static uint32_t gm_kick_ph;
static int32_t gm_kick_amp, gm_kick_penv, gm_kick_last, gm_kick_xfade;
static int gm_kick_on;
static uint32_t gm_snare_ph;
static int32_t gm_snare_tamp, gm_snare_namp, gm_snare_penv;
static int32_t gm_snare_nz = 0x2468ACE1;
static int32_t gm_snare_lp1, gm_snare_lp2, gm_snare_last, gm_snare_xfade;
static int gm_snare_on;
static int16_t GM_LP35[3], GM_LP35A[3];                  /* mode 1 LP per-block coefficients: resonant stage, damping stage */
static int16_t GM_HP35[3], GM_HP35A[3];                  /* mode 1 HP per-block coefficients: resonant stage, damping stage */
static int16_t GM_VF1[3], GM_VF2[3], GM_VF3[3];          /* vowel F1 (center) and F2/F3 L band-passes (gm_fx_coef) */
static int16_t gm_vb_buf[2][1024] __attribute__((section(".pool")));
static int16_t gm_fl_buf[2][512] __attribute__((section(".pool")));
static struct {
    int32_t lp_a, hp_a, ph_a, vb_a, di_a, cb_a, cr_a, st_a, rm_a, wf_a, fl_a, lf_a;  /* shares, Q15 */
    int32_t lfo_t;                                       /* LFO triangle position, Q15 0..32767 (gm_lfo_update) */
    uint32_t st_cnt, st_step;                            /* stutter saw: samples into the step, its length */
    uint32_t st_g16, st_dec;                             /* .. the saw gain (Q16 of Q15) and its per-sample fall */
    int32_t st_env;                                      /* .. slew-limited stutter envelope gain (Q15, clickless) */
    int32_t lp_cut, hp_cut, flt_kk;                      /* bipolar filter cutoffs (Q8), resonant HP k (Q14) */
    int32_t lpz[8], hpz[8];                              /* two cascaded stages per channel, LP and HP */
    uint8_t lp_clr, hp_clr, ph_clr, di_clr, wf_clr, fl_clr, lf_clr;   /* 1 = states zeroed while share is 0 */
    int32_t di_lp[2];                                    /* dirty post-drive warm cabinet LPF states (L, R) */
    int32_t wf_lp[2];                                    /* wavefold post-fold ~5.8 kHz anti-fizz LPF states (L, R) */
    int32_t vfz[6][4];                                   /* vowel band-passes: L/R x F1/F2/F3, two cascaded stages each (ic1 ic2 x2) */
    int16_t vf2r[3], vf3r[3];                            /* vowel F2/F3 R stereo-spread band-passes (gm_fx_coef) */
    int32_t xp[2][6], yp[2][6];                          /* the phaser's 6-stage allpass states */
    uint32_t ph_ph, vb_ph, vb_w;                         /* .. phases; the flutter's write index */
    uint32_t fl_ph, fl_w;                                /* jet flanger quadrature LFO phase & write index */
    uint32_t lf_ph;                                      /* lo-fi slow vinyl wow LFO phase */
    int32_t lf_hp[2][2], lf_lp[2][2];                    /* lo-fi 2-pole HPF (~320 Hz) + 2-pole LPF (~2.8 kHz) states */
    int32_t lf_nz, lf_pop[2];                            /* lo-fi vinyl dust PRNG & damped stereo tick states */
    uint32_t cr_n;                                       /* the crush: samples in the current hold... */
    int32_t cr_l, cr_r;                                  /* .. and the held, quantized pair */
    uint32_t rm_ph, rm_mod, rm_base;                     /* ring mod quadrature carrier, wobble phase & base inc */
    int32_t sn_nz2, sn_slp1, sn_slp2;                    /* snare stereo wire noise PRNG & band-pass states */
    int32_t sn_last_s, sn_xfade_s, sn_side;              /* snare stereo wire M/S de-click & per-sample side out */
    /* per-block snapshot of the volatile panel inputs (gm_fx_snapshot, taken in perf_master) */
    uint32_t fx_mode_s, fx_step, fx_bar_ms, fx_rminc;
    int32_t fx_kt, fx_bs, fx_eff_b;
} gmfx = {.st_env = 32768, .lp_cut = 16000, .hp_cut = 200, .flt_kk = 16384, .lp_clr = 1, .hp_clr = 1, .ph_clr = 1, .di_clr = 1, .wf_clr = 1, .fl_clr = 1, .lf_clr = 1, .lf_nz = 0x13579BDF, .sn_nz2 = 0x517CC1B7};
AUDIO_INLINE void gmfx_glide_to(int32_t *a, int32_t t)
{
    *a += clamp(t - *a, -SL_SLOPE, SL_SLOPE);
}
/* Resonant-safe ZDF SVF helpers for mode 1 (clamped integrator states prevent high-Q int32 overflow;
 * gm_svf_hp uses the exact k*v1 term instead of perform.c's k=1 shortcut). */
AUDIO_INLINE int32_t gm_svf_lp(int32_t x, int32_t *z, const int16_t *c)
{
    int32_t v3 = x - z[1], v1 = (c[0] * z[0] + c[1] * v3) >> 14, v2 = z[1] + ((c[1] * z[0] + c[2] * v3) >> 14);
    z[0] = clamp(2 * v1 - z[0], -65536, 65536);
    z[1] = clamp(2 * v2 - z[1], -65536, 65536);
    return v2;
}
AUDIO_INLINE int32_t gm_svf_hp(int32_t x, int32_t *z, const int16_t *c, int32_t kk)
{
    int32_t v3 = x - z[1], v1 = (c[0] * z[0] + c[1] * v3) >> 14, v2 = z[1] + ((c[1] * z[0] + c[2] * v3) >> 14);
    z[0] = clamp(2 * v1 - z[0], -65536, 65536);
    z[1] = clamp(2 * v2 - z[1], -65536, 65536);
    return x - ((kk * v1) >> 14) - v2;
}
/* The LFO's elected dry/wet ends per FX mode (Q15 share; mode 0 = none): filters keep a floor so the
 * trough still colours, the rest sweep full. */
static const int16_t GM_LFO_LO[12] = {0, 8192, 0, 0, 8192, 9830, 0, 8192, 8192, 0, 0, 8192};
static const int16_t GM_LFO_HI[12] = {0, 32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767};
static void gm_lfo_update(void)                        /* once per block: bar-locked triangle, 1..32 cycles/bar */
{
    uint32_t bpm = gm_bpm_pub ? gm_bpm_pub : 120u, bar, mult, ph;
    if (bpm < 20u)
        bpm = 20u;
    bar = 240000u / bpm;
    if (!bar) {
        gmfx.lfo_t = 32767;
        return;
    }
    mult = (gm_lfo_on >= 1u && gm_lfo_on <= 6u) ? (1u << (gm_lfo_on - 1u)) : 1u;
    ph = ((fm1_ms % bar) * mult) % bar;
    gmfx.lfo_t = (int32_t)(ph * 2u < bar ? (ph * 65534u / bar) : ((bar - ph) * 65534u / bar));
}
static int gmfx_busy(void)
{
    return (GEO_ON() && gm_fx_mode >= 1u && gm_fx_mode <= 11u &&
            (gm_fx_mode == 1u ? (gm_flt_pos != 0 || gm_lfo_on != 0) : gm_fx_int != 0)) ||
           gmfx.lp_a || gmfx.hp_a || gmfx.ph_a || gmfx.vb_a ||
           gmfx.di_a || gmfx.cb_a || gmfx.cr_a || gmfx.st_a || gmfx.rm_a ||
           gmfx.wf_a || gmfx.fl_a || gmfx.lf_a;
}
static inline int gm_drums_busy(void)
{
    return gm_kick_trig || gm_kick_on || gm_kick_xfade ||
           gm_snare_trig || gm_snare_on || gm_snare_xfade || gmfx.sn_xfade_s ||
           (gm_kick_due != 0xFFFFFFFFu && (int32_t)(gm_kick_due - fm1_ms) <= 1) ||
           (gm_snare_due != 0xFFFFFFFFu && (int32_t)(gm_snare_due - fm1_ms) <= 1);
}
AUDIO_INLINE int32_t gmfx_ph_chan(int32_t in, int32_t a, uint32_t ch)
{
    /* 6-stage resonant allpass phaser: positive feedback (~0.64, Q14) around the chain with
     * feedback-node summation (u + y) gives true deep zero notches and lush resonant peaks.
     * Truncating every Q14 shift toward 0 guarantees exact decay to 0 on silence (no limit cycles). */
    int32_t x = clamp(in >> 1, -32767, 32767);
    int32_t f = 10486 * gmfx.yp[ch][5];
    int32_t u = clamp(x + ((f + ((f >> 31) & 16383)) >> 14), -49152, 49152);
    int32_t y = u;
    uint32_t s;
    for (s = 0; s < 6u; s++) {                           /* 6 one-pole allpasses (a + z^-1) / (1 + a z^-1), single-multiply */
        int32_t v = a * (y - gmfx.yp[ch][s]);            /* |a| <= 16080, |y - yp| <= 131070 -> always fits int32 */
        int32_t ny = clamp(gmfx.xp[ch][s] + ((v + ((v >> 31) & 16383)) >> 14), -65535, 65535);
        gmfx.xp[ch][s] = y;
        gmfx.yp[ch][s] = ny;
        y = ny;
    }
    return u + y;                                        /* unity makeup: x was in >> 1, so u + y = 0.5*(1+A)/(1-kA)*in */
}
AUDIO_INLINE int32_t gmfx_dirty_chan(int32_t in, int32_t bs, int32_t *lp)
{
    /* 2-stage asymmetric overdrive (12x pre-drive + biased 2nd softclip for odd+even harmonics)
     * into a 1-pole warm cabinet LPF (~3.4 kHz, truncating toward 0 for exact decay to 0). */
    int32_t x = clamp(in >> 1, -32767, 32767);
    int32_t y1 = softclip(x * 24);
    int32_t y2 = softclip(((y1 * 3) >> 1) + 14000) - bs;
    int32_t wet = mulq15(y2, 9500);
    int32_t v = wet * 3 + *lp * 5;
    *lp = (v + ((v >> 31) & 7)) >> 3;
    return *lp;
}
AUDIO_INLINE int32_t gmfx_wf_chan(int32_t in, int32_t gain_q12, int32_t *lp)
{
    /* West-Coast / Buchla wavefolder: branchless multi-fold mirror across +/-16384,
     * softly rounded via tanh and tamed by a ~5.8 kHz 1-pole anti-fizz LPF (truncating toward 0). */
    int32_t x = clamp(in, -32767, 32767);
    int32_t z = (x * gain_q12) >> 12;
    uint32_t u = (uint32_t)(z + 16384) & 65535u;
    int32_t f = u < 32768u ? ((int32_t)u - 16384) : (49152 - (int32_t)u);
    int32_t wet = mulq15(softclip(f + (f >> 1)), 19000);
    int32_t v = wet * 9 + *lp * 7;
    *lp = (v + ((v >> 31) & 15)) >> 4;
    return *lp;
}
AUDIO_INLINE int32_t gmfx_fl_chan(int32_t in, int32_t del, uint32_t w, uint32_t ch)
{
    /* Stereo jet flanger / comb resonator: fractional linear read (0.5..7.5 ms),
     * resonant +0.67 feedback (truncating toward 0 for exact decay to 0 on silence),
     * feedback-node sum (u + d) gives true zero comb notches and metallic jet peaks. */
    int32_t x = clamp(in >> 1, -32767, 32767);
    uint32_t ri = (uint32_t)del >> 8;
    int32_t frac = del & 255;
    int32_t d0 = gm_fl_buf[ch][(w - ri) & 511u];
    int32_t d1 = gm_fl_buf[ch][(w - ri - 1u) & 511u];
    int32_t d = d0 + (((d1 - d0) * frac) >> 8);
    int32_t f = d * 21955;                               /* +0.67 feedback, Q15 */
    int32_t u = softclip(x + ((f + ((f >> 31) & 32767)) >> 15));
    gm_fl_buf[ch][w & 511u] = (int16_t)u;
    return mulq15(u + d, 30000);                         /* unity-ish RMS across the sweep */
}
AUDIO_INLINE int32_t gmfx_lf_chan(int32_t in, uint32_t ch)
{
    /* Tight warm AM/telephone bandpass: 2-pole ~320 Hz HPF + 2-pole ~2.8 kHz LPF
     * (every stage truncating toward 0 for exact decay to 0 on silence) + gentle warmth. */
    int32_t x = clamp(in, -65536, 65536), v;
    v = x + gmfx.lf_hp[ch][0] * 31;
    gmfx.lf_hp[ch][0] = (v + ((v >> 31) & 31)) >> 5;
    x -= gmfx.lf_hp[ch][0];
    v = x + gmfx.lf_hp[ch][1] * 31;
    gmfx.lf_hp[ch][1] = (v + ((v >> 31) & 31)) >> 5;
    x -= gmfx.lf_hp[ch][1];
    v = x * 7 + gmfx.lf_lp[ch][0] * 9;
    gmfx.lf_lp[ch][0] = (v + ((v >> 31) & 15)) >> 4;
    v = gmfx.lf_lp[ch][0] * 7 + gmfx.lf_lp[ch][1] * 9;
    gmfx.lf_lp[ch][1] = (v + ((v >> 31) & 15)) >> 4;
    return softclip(gmfx.lf_lp[ch][1] + (gmfx.lf_lp[ch][1] >> 2));
}
static void gm_fx_snapshot(uint32_t n)   /* once per block, after gm_lfo_update: snapshot volatile panel inputs */
{
    uint32_t mode = GEO_ON() ? gm_fx_mode : 0u;
    uint32_t bpm = gm_bpm_pub ? gm_bpm_pub : 120u;
    uint32_t fx_int = gm_fx_int;
    if (bpm < 20u)
        bpm = 20u;
    if (mode > 11u)
        mode = 0;
    gmfx.fx_mode_s = mode;
    if (mode == 7u) {
        if (!fx_int) {
            gmfx.fx_kt = 0;
        } else if (gm_lfo_on) {
            gmfx.fx_kt = 8192 + ((24576 * gmfx.lfo_t) >> 15);
        } else {
            gmfx.fx_kt = 32768;
        }
        gmfx.fx_bar_ms = 240000u / bpm;
        if (fx_int) {
            uint32_t step;
            if (fx_int <= 21u)
                step = (uint32_t)FS * 240u / bpm;        /* Tier 0 (1..21): 1 cycle/bar */
            else if (fx_int <= 42u)
                step = (uint32_t)FS * 120u / bpm;        /* Tier 1 (22..42): 2 cycles/bar */
            else if (fx_int <= 63u)
                step = (uint32_t)FS * 60u / bpm;         /* Tier 2 (43..63): 4 cycles/bar */
            else if (fx_int <= 85u)
                step = (uint32_t)FS * 30u / bpm;         /* Tier 3 (64..85): 8 cycles/bar */
            else if (fx_int <= 106u)
                step = (uint32_t)FS * 15u / bpm;         /* Tier 4 (86..106): 16 cycles/bar */
            else
                step = (uint32_t)FS * 15u / (bpm * 2u);  /* Tier 5 (107..127): 32 cycles/bar */
            if (step < 64u)
                step = 64u;
            gmfx.fx_step = step;
        } else if (!gmfx.fx_step) {
            gmfx.fx_step = (uint32_t)FS * 30u / bpm;
        }
    } else if (mode == 8u) {
        if (!fx_int) {
            gmfx.fx_kt = 0;
        } else if (gm_lfo_on) {
            gmfx.fx_kt = 8192 + ((24576 * gmfx.lfo_t) >> 15);
        } else {
            gmfx.fx_kt = 32768;
        }
    } else {
        gmfx.fx_kt = (int32_t)fx_int * 258;
        if (gm_lfo_on && mode) {
            int32_t sweep = GM_LFO_LO[mode] + ((GM_LFO_HI[mode] - GM_LFO_LO[mode]) * gmfx.lfo_t >> 15);
            gmfx.fx_kt = (gmfx.fx_kt * sweep) >> 15;
        }
    }
    if (mode == 1u) {
        int32_t eff_b = gm_flt_pos;
        if (gm_lfo_on) {
            if (!eff_b)
                eff_b = ((gmfx.lfo_t - 16384) * 48) >> 14;
            else
                eff_b = (eff_b * (8192 + ((24577 * gmfx.lfo_t) >> 15))) >> 15;
        }
        gmfx.fx_eff_b = clamp(eff_b, -64, 64);
    } else {
        gmfx.fx_eff_b = 0;
    }
    if (mode == 4u || gmfx.di_a)
        gmfx.fx_bs = softclip(14000);
    if (mode == 8u || gmfx.rm_a) {
        uint32_t base;
        if (mode == 8u && fx_int)
            gmfx.rm_base = pitch_inc(440u + (fx_int - 1u) * 8u);   /* exponential ~40 Hz (1) .. ~1523 Hz (127) */
        base = gmfx.rm_base ? gmfx.rm_base : pitch_inc(944u);
        gmfx.rm_mod += 35000u * n;                       /* ~0.36 Hz slow carrier wobble (~+/-3.1%) */
        gmfx.fx_rminc = (uint32_t)((int32_t)base + ((int32_t)(base >> 15) * (osc_sine(gmfx.rm_mod) >> 5)));
    }
}

static AUDIO_RAMFN void gm_fx_process(int32_t *l0, int32_t *r0)
{
    uint32_t mode = gmfx.fx_mode_s, w;
    int32_t l = *l0, r = *r0;
    int32_t kt = gmfx.fx_kt;
    /* Only the current effect and fading tails need a gain ramp. */
    w = gmfx.vb_w;                                       /* the flutter's line always takes the sound, */
    gm_vb_buf[0][w & 1023u] = (int16_t)clamp(l >> 2, -32767, 32767);   /* so it is primed when its mode */
    gm_vb_buf[1][w & 1023u] = (int16_t)clamp(r >> 2, -32767, 32767);   /* comes round again */
    if (gmfx.lp_a || (mode == 1u && gmfx.fx_eff_b < 0)) {
        gmfx_glide_to(&gmfx.lp_a, (mode == 1u && gmfx.fx_eff_b < 0) ? 32768 : 0);
        if (gmfx.lp_a) {
            int32_t fl = gm_svf_lp(gm_svf_lp(clamp(l >> 2, -32767, 32767), &gmfx.lpz[0], GM_LP35A), &gmfx.lpz[2], GM_LP35) * 4;
            int32_t fr = gm_svf_lp(gm_svf_lp(clamp(r >> 2, -32767, 32767), &gmfx.lpz[4], GM_LP35A), &gmfx.lpz[6], GM_LP35) * 4;
            gmfx.lp_clr = 0;
            l = pf_mix(l, fl, gmfx.lp_a);
            r = pf_mix(r, fr, gmfx.lp_a);
        } else if (!gmfx.lp_clr) {
            uint32_t k;
            for (k = 0; k < 8u; k++)
                gmfx.lpz[k] = 0;
            gmfx.lp_clr = 1;
        }
    }
    if (gmfx.hp_a || (mode == 1u && gmfx.fx_eff_b > 0)) {
        gmfx_glide_to(&gmfx.hp_a, (mode == 1u && gmfx.fx_eff_b > 0) ? 32768 : 0);
        if (gmfx.hp_a) {
            int32_t fl = gm_svf_hp(gm_svf_hp(clamp(l >> 2, -32767, 32767), &gmfx.hpz[0], GM_HP35A, 22000), &gmfx.hpz[2], GM_HP35, gmfx.flt_kk) * 4;
            int32_t fr = gm_svf_hp(gm_svf_hp(clamp(r >> 2, -32767, 32767), &gmfx.hpz[4], GM_HP35A, 22000), &gmfx.hpz[6], GM_HP35, gmfx.flt_kk) * 4;
            gmfx.hp_clr = 0;
            l = pf_mix(l, fl, gmfx.hp_a);
            r = pf_mix(r, fr, gmfx.hp_a);
        } else if (!gmfx.hp_clr) {
            uint32_t k;
            for (k = 0; k < 8u; k++)
                gmfx.hpz[k] = 0;
            gmfx.hp_clr = 1;
        }
    }
    if (gmfx.ph_a || mode == 2u) {
        gmfx_glide_to(&gmfx.ph_a, mode == 2u ? kt : 0);
        if (gmfx.ph_a) {
            /* Squared quadrature LFO lingers across musical lows/mids: Q14 a in -16080 (~131 Hz) .. -10300 (~3.14 kHz) */
            int32_t tl = (osc_sine(gmfx.ph_ph) + 32768) >> 1;
            int32_t tr = (osc_sine(gmfx.ph_ph + 0x40000000u) + 32768) >> 1;   /* 90 deg quadrature stereo swirl */
            int32_t al = -16080 + ((((tl * tl) >> 15) * 5780) >> 15);
            int32_t ar = -16080 + ((((tr * tr) >> 15) * 5780) >> 15);
            gmfx.ph_ph += 65000u;                                              /* ~0.67 Hz lush stereo sweep */
            gmfx.ph_clr = 0;
            l = pf_mix(l, gmfx_ph_chan(l, al, 0u), gmfx.ph_a);
            r = pf_mix(r, gmfx_ph_chan(r, ar, 1u), gmfx.ph_a);
        } else if (!gmfx.ph_clr) {
            uint32_t s;
            for (s = 0; s < 6u; s++)
                gmfx.xp[0][s] = gmfx.yp[0][s] = gmfx.xp[1][s] = gmfx.yp[1][s] = 0;
            gmfx.ph_clr = 1;
        }
    }
    if (gmfx.vb_a || mode == 3u) {
        gmfx_glide_to(&gmfx.vb_a, mode == 3u ? kt : 0);
        int32_t dep = 14200;
        int32_t dl = (530 << 8) + ((osc_sine(gmfx.vb_ph) * dep) >> 15);               /* 12 ms, +/-1.26 ms */
        int32_t dr = (530 << 8) + ((osc_sine(gmfx.vb_ph + 0x40000000u) * dep) >> 15); /* 90 deg stereo tape wobble */
        uint32_t ril = (uint32_t)dl >> 8, fl = (uint32_t)dl & 255u;
        uint32_t rir = (uint32_t)dr >> 8, fr = (uint32_t)dr & 255u;
        int32_t c0, c1;
        gmfx.vb_ph += 438260u;                              /* 4.5 Hz */
        c0 = gm_vb_buf[0][(w - ril) & 1023u];
        c1 = gm_vb_buf[0][(w - ril - 1u) & 1023u];
        l = pf_mix(l, (c0 + (((c1 - c0) * (int32_t)fl) >> 8)) << 2, gmfx.vb_a);
        c0 = gm_vb_buf[1][(w - rir) & 1023u];
        c1 = gm_vb_buf[1][(w - rir - 1u) & 1023u];
        r = pf_mix(r, (c0 + (((c1 - c0) * (int32_t)fr) >> 8)) << 2, gmfx.vb_a);
    }
    if (gmfx.di_a || mode == 4u) {   /* DIRTY: 2-stage asymmetric overdrive + warm ~3.4 kHz cabinet LPF;
                                      * bias's own softclip level is subtracted back out (0 DC on silence) */
        gmfx_glide_to(&gmfx.di_a, mode == 4u ? kt : 0);
        if (gmfx.di_a) {
            int32_t bs = gmfx.fx_bs;
            gmfx.di_clr = 0;
            l = pf_mix(l, gmfx_dirty_chan(l, bs, &gmfx.di_lp[0]), gmfx.di_a);
            r = pf_mix(r, gmfx_dirty_chan(r, bs, &gmfx.di_lp[1]), gmfx.di_a);
        } else if (!gmfx.di_clr) {
            gmfx.di_lp[0] = gmfx.di_lp[1] = 0;
            gmfx.di_clr = 1;
        }
    }
    if (gmfx.cb_a || mode == 5u) {                                     /* VOWEL: F1/F2/F3 in parallel, no dry — a talking filter. */
        gmfx_glide_to(&gmfx.cb_a, mode == 5u ? kt : 0);
        int32_t xl = clamp(l >> 2, -32767, 32767), xr = clamp(r >> 2, -32767, 32767);   /* Gains 0.75 : 0.5 : 0.25 (>>17 below), */
        /* each formant cascades through a second identical band-pass stage: 4-pole skirts, keener throat;
         * F1 stays dead-center while F2/F3 carry complementary L/R spread for balanced stereo vocal space */
        int32_t b1l = pf_svf(pf_svf(xl, gmfx.vfz[0], GM_VF1, 2), &gmfx.vfz[0][2], GM_VF1, 2), b1r = pf_svf(pf_svf(xr, gmfx.vfz[1], GM_VF1, 2), &gmfx.vfz[1][2], GM_VF1, 2);
        int32_t b2l = pf_svf(pf_svf(xl, gmfx.vfz[2], GM_VF2, 2), &gmfx.vfz[2][2], GM_VF2, 2), b2r = pf_svf(pf_svf(xr, gmfx.vfz[3], gmfx.vf2r, 2), &gmfx.vfz[3][2], gmfx.vf2r, 2);
        int32_t b3l = pf_svf(pf_svf(xl, gmfx.vfz[4], GM_VF3, 2), &gmfx.vfz[4][2], GM_VF3, 2), b3r = pf_svf(pf_svf(xr, gmfx.vfz[5], gmfx.vf3r, 2), &gmfx.vfz[5][2], gmfx.vf3r, 2);
        int32_t bg = 24576;
        l = pf_mix(l, clamp((int32_t)(((int64_t)(3 * b1l + 2 * b2l + b3l) * bg) >> 17), -32767, 32767) << 2, gmfx.cb_a);
        r = pf_mix(r, clamp((int32_t)(((int64_t)(3 * b1r + 2 * b2r + b3r) * bg) >> 17), -32767, 32767) << 2, gmfx.cb_a);
    }
    if (gmfx.cr_a || mode == 6u) {   /* four-sample hold (L/R staggered by 2 samples for stereo aliasing air), round to 8 bits */
        gmfx_glide_to(&gmfx.cr_a, mode == 6u ? kt : 0);
        if (++gmfx.cr_n >= 4u)
            gmfx.cr_n = 0;
        if (gmfx.cr_n == 0u)
            gmfx.cr_l = (clamp(l, -131072, 131071) + 512) & ~1023;
        else if (gmfx.cr_n == 2u)
            gmfx.cr_r = (clamp(r, -131072, 131071) + 512) & ~1023;
        l = pf_mix(l, gmfx.cr_l, gmfx.cr_a);
        r = pf_mix(r, gmfx.cr_r, gmfx.cr_a);
    }
    if (gmfx.st_a || (mode == 7u && kt)) {              /* STUTTER: bar-locked descending sawtooth volume env;
                                                         * Knob 1 selects 6 quantized speeds (1..32 cyc/bar),
                                                         * 0 = dry bypass; LFO breathes wet depth 25%..100%. */
        gmfx_glide_to(&gmfx.st_a, mode == 7u ? kt : 0);
        if (gmfx.st_a) {
            int32_t x = clamp(l >> 2, -32767, 32767), y = clamp(r >> 2, -32767, 32767);
            uint32_t step = gmfx.fx_step >= 64u ? gmfx.fx_step : 64u;
            int32_t saw_g;
            if (step != gmfx.st_step) {                 /* tempo or speed tier changed: resync to the bar grid */
                uint32_t bar_ms = gmfx.fx_bar_ms;
                gmfx.st_step = step;
                gmfx.st_cnt = bar_ms ? ((fm1_ms % bar_ms) * FS / 1000u) % step : 0u;
                gmfx.st_dec = (32768u << 16) / step;    /* fall per sample, Q16 of Q15 */
                gmfx.st_g16 = gmfx.st_cnt ? (step - gmfx.st_cnt) * gmfx.st_dec : (32768u << 16);
            }
            if (gmfx.st_cnt == 0u)
                gmfx.st_g16 = 32768u << 16;             /* the saw resets each step */
            saw_g = (int32_t)(gmfx.st_g16 >> 16);
            gmfx.st_env += clamp(saw_g - gmfx.st_env, -512, 512);   /* ~1.45 ms clickless slew on resets & tier changes */
            l = pf_mix(l, (int32_t)((x * gmfx.st_env) >> 15) << 2, gmfx.st_a);   /* |x| <= 32767, st_env <= 32768: fits int32 */
            r = pf_mix(r, (int32_t)((y * gmfx.st_env) >> 15) << 2, gmfx.st_a);
            gmfx.st_g16 = gmfx.st_g16 > gmfx.st_dec ? gmfx.st_g16 - gmfx.st_dec : 0u;
            if (++gmfx.st_cnt >= step)
                gmfx.st_cnt = 0u;
        } else {
            gmfx.st_step = 0u;
            gmfx.st_env = 32768;
        }
    }
    if (gmfx.rm_a || (mode == 8u && kt)) {              /* RING: quadrature stereo ring modulator (+3 dB makeup);
                                                         * Knob 1 sweeps carrier ~40..1500 Hz, 0 = dry bypass;
                                                         * LFO breathes wet depth 25%..100%. */
        gmfx_glide_to(&gmfx.rm_a, mode == 8u ? kt : 0);
        if (gmfx.rm_a) {
            int32_t sn = osc_sine(gmfx.rm_ph);
            int32_t cs = osc_sine(gmfx.rm_ph + 0x40000000u);
            int32_t wl = (int32_t)(((int64_t)l * sn * 46341) >> 30);
            int32_t wr = (int32_t)(((int64_t)r * cs * 46341) >> 30);
            gmfx.rm_ph += gmfx.fx_rminc;
            l = pf_mix(l, wl, gmfx.rm_a);
            r = pf_mix(r, wr, gmfx.rm_a);
        }
    }
    if (gmfx.wf_a || mode == 9u) {                      /* WAVEFOLD: West-Coast / Buchla multi-fold mirror folder */
        gmfx_glide_to(&gmfx.wf_a, mode == 9u ? kt : 0);
        if (gmfx.wf_a) {
            int32_t gain_q12 = 4096 + ((gmfx.wf_a * 20480) >> 15);   /* 1.0x .. 6.0x fold drive */
            int32_t mix = gmfx.wf_a < 16384 ? (gmfx.wf_a << 1) : 32768;
            gmfx.wf_clr = 0;
            l = pf_mix(l, gmfx_wf_chan(l, gain_q12, &gmfx.wf_lp[0]), mix);
            r = pf_mix(r, gmfx_wf_chan(r, gain_q12, &gmfx.wf_lp[1]), mix);
        } else if (!gmfx.wf_clr) {
            gmfx.wf_lp[0] = gmfx.wf_lp[1] = 0;
            gmfx.wf_clr = 1;
        }
    }
    if (gmfx.fl_a || mode == 10u) {                     /* JET: stereo quadrature jet flanger / comb resonator */
        gmfx_glide_to(&gmfx.fl_a, mode == 10u ? kt : 0);
        if (gmfx.fl_a) {
            int32_t tl = (osc_sine(gmfx.fl_ph) + 32768) >> 1;
            int32_t tr = (osc_sine(gmfx.fl_ph + 0x40000000u) + 32768) >> 1;   /* 90 deg stereo jet sweep */
            int32_t sl = (tl * tl) >> 15;
            int32_t sr = (tr * tr) >> 15;
            int32_t dl = (22 << 8) + ((sl * 39424) >> 14);                     /* ~0.5 .. 7.5 ms (22..330 smp) */
            int32_t dr = (22 << 8) + ((sr * 39424) >> 14);
            uint32_t fw = gmfx.fl_w;
            gmfx.fl_ph += 34087u;                                              /* ~0.35 Hz classic jet sweep */
            gmfx.fl_clr = 0;
            l = pf_mix(l, gmfx_fl_chan(l, dl, fw, 0u), gmfx.fl_a);
            r = pf_mix(r, gmfx_fl_chan(r, dr, fw, 1u), gmfx.fl_a);
            gmfx.fl_w = fw + 1u;
        } else if (!gmfx.fl_clr) {
            uint32_t k;
            for (k = 0; k < 512u; k++)
                gm_fl_buf[0][k] = gm_fl_buf[1][k] = 0;
            gmfx.fl_w = 0u;
            gmfx.fl_clr = 1;
        }
    }
    if (gmfx.lf_a || mode == 11u) {                     /* LOFI: AM radio bandpass + vinyl wow + subtle dust ticks */
        gmfx_glide_to(&gmfx.lf_a, mode == 11u ? kt : 0);
        if (gmfx.lf_a) {
            int32_t dl = (40 << 8) + ((osc_sine(gmfx.lf_ph) * 6784) >> 15);               /* ~0.9 ms +/-0.6 ms */
            int32_t dr = (40 << 8) + ((osc_sine(gmfx.lf_ph + 0x10000000u) * 6784) >> 15); /* subtle azimuth drift */
            uint32_t ril = (uint32_t)dl >> 8, fl = (uint32_t)dl & 255u;
            uint32_t rir = (uint32_t)dr >> 8, fr = (uint32_t)dr & 255u;
            int32_t c0, c1, wl, wr, pl0, pr0;
            gmfx.lf_ph += 58435u;                                              /* ~0.60 Hz turntable wow */
            gmfx.lf_clr = 0;
            c0 = gm_vb_buf[0][(w - ril) & 1023u];
            c1 = gm_vb_buf[0][(w - ril - 1u) & 1023u];
            wl = gmfx_lf_chan((c0 + (((c1 - c0) * (int32_t)fl) >> 8)) << 2, 0u);
            c0 = gm_vb_buf[1][(w - rir) & 1023u];
            c1 = gm_vb_buf[1][(w - rir - 1u) & 1023u];
            wr = gmfx_lf_chan((c0 + (((c1 - c0) * (int32_t)fr) >> 8)) << 2, 1u);
            pl0 = gmfx.lf_pop[0];
            pr0 = gmfx.lf_pop[1];
            if (mode == 11u && kt) {
                uint32_t rn = noise32(&gmfx.lf_nz);
                if ((rn & 4095u) == 0u) {               /* ~10.8 sparse vinyl dust micro-ticks/sec */
                    int32_t amp = 320 + (int32_t)((rn >> 16) & 511u);
                    if (rn & 8192u)
                        amp = -amp;
                    if (rn & 4096u) {
                        gmfx.lf_pop[0] += amp;
                        gmfx.lf_pop[1] += amp >> 2;
                    } else {
                        gmfx.lf_pop[1] += amp;
                        gmfx.lf_pop[0] += amp >> 2;
                    }
                }
            }
            gmfx.lf_pop[0] = (gmfx.lf_pop[0] * 10 + ((gmfx.lf_pop[0] >> 31) & 15)) >> 4;
            gmfx.lf_pop[1] = (gmfx.lf_pop[1] * 10 + ((gmfx.lf_pop[1] >> 31) & 15)) >> 4;
            wl += gmfx.lf_pop[0] - pl0;
            wr += gmfx.lf_pop[1] - pr0;
            l = pf_mix(l, wl, gmfx.lf_a);
            r = pf_mix(r, wr, gmfx.lf_a);
        } else if (!gmfx.lf_clr) {
            gmfx.lf_hp[0][0] = gmfx.lf_hp[0][1] = gmfx.lf_hp[1][0] = gmfx.lf_hp[1][1] = 0;
            gmfx.lf_lp[0][0] = gmfx.lf_lp[0][1] = gmfx.lf_lp[1][0] = gmfx.lf_lp[1][1] = 0;
            gmfx.lf_pop[0] = gmfx.lf_pop[1] = 0;
            gmfx.lf_clr = 1;
        }
    }
    gmfx.vb_w = w + 1u;
    *l0 = l;
    *r0 = r;
}

/* Per-sample SEQ drums (kick + snare), kept out-of-line for perf_master's static loop budget.
 * Returns the mono-compatible mid sum (kick + snare body + center wires) and writes subtle
 * decorrelated stereo snare wire air to gmfx.sn_side (cancels cleanly in mono). Both voices
 * accumulate any interrupted sample into an exponential de-click tail (*_xfade) on retrigger. */
static AUDIO_RAMFN int32_t gm_drum_sample(int32_t mg)
{
    int32_t out = 0;
    gmfx.sn_side = 0;
    if (gm_kick_due != 0xFFFFFFFFu && (int32_t)(fm1_ms - gm_kick_due) >= 0) {
        gm_kick_due = 0xFFFFFFFFu;
        gm_kick_trig = 1;
    }
    if (gm_kick_trig) {
        gm_kick_trig = 0;
        if (gm_kick_on)
            gm_kick_xfade += gm_kick_last;
        gm_kick_ph = 0;
        gm_kick_on = 1;
        gm_kick_amp = 32767;
        gm_kick_penv = 32767;
    }
    if (gm_kick_on || gm_kick_xfade) {
        int32_t x = 0;
        if (gm_kick_on) {
            x = (osc_sine(gm_kick_ph) * gm_kick_amp) >> 15;
            if (gm_kick_amp < 3000)                      /* smooth tail taper without divide */
                x = (x * gm_kick_amp * 11) >> 15;
            gm_kick_ph += 5355505u + (uint32_t)(gm_kick_penv >> 4) * 3650u;   /* 55 Hz + a dropping 76 Hz */
            gm_kick_amp -= (gm_kick_amp >> 11) + 1;      /* ~46 ms amp decay */
            if (gm_kick_penv > 0) {
                gm_kick_penv -= (gm_kick_penv >> 9) + 1;
                if (gm_kick_penv < 0)
                    gm_kick_penv = 0;
            }
            if (gm_kick_amp < 64) {
                gm_kick_on = 0;
                gm_kick_amp = 0;
                gm_kick_last = 0;
            } else {
                gm_kick_last = x;
            }
        }
        if (gm_kick_xfade > 0)
            gm_kick_xfade -= (gm_kick_xfade >> 5) + 1;
        else if (gm_kick_xfade < 0)
            gm_kick_xfade += ((-gm_kick_xfade) >> 5) + 1;
        out += ((((x + gm_kick_xfade) * 115) >> 8) * mg) >> 10;   /* ~0.45 * MASTER, dead-center mono */
    }
    if (gm_snare_due != 0xFFFFFFFFu && (int32_t)(fm1_ms - gm_snare_due) >= 0) {
        gm_snare_due = 0xFFFFFFFFu;
        gm_snare_trig = 1;
    }
    if (gm_snare_trig) {
        gm_snare_trig = 0;
        if (gm_snare_on) {
            gm_snare_xfade += gm_snare_last;
            gmfx.sn_xfade_s += gmfx.sn_last_s;
        }
        gm_snare_ph = 0;
        gm_snare_on = 1;
        gm_snare_tamp = 32767;
        gm_snare_namp = 32767;
        gm_snare_penv = 32767;
    }
    if (gm_snare_on || gm_snare_xfade || gmfx.sn_xfade_s) {
        int32_t sm = 0, ss = 0;
        if (gm_snare_on) {
            int32_t body = (osc_sine(gm_snare_ph) * gm_snare_tamp) >> 15;
            int32_t nz = (int32_t)(noise32(&gm_snare_nz) >> 16) - 32768;
            int32_t nz2 = (int32_t)(noise32(&gmfx.sn_nz2) >> 16) - 32768;
            int32_t hp, wires, shp, swires;
            gm_snare_lp1 += (nz - gm_snare_lp1) >> 3;    /* ~1.2 kHz HPF (center wires) */
            hp = nz - gm_snare_lp1;
            gm_snare_lp2 += (hp - gm_snare_lp2) >> 2;    /* ~3.5 kHz LPF */
            wires = (gm_snare_lp2 * gm_snare_namp) >> 15;
            gmfx.sn_slp1 += (nz2 - gmfx.sn_slp1) >> 3;   /* ~1.2 kHz HPF (stereo wire air) */
            shp = nz2 - gmfx.sn_slp1;
            gmfx.sn_slp2 += (shp - gmfx.sn_slp2) >> 2;   /* ~3.5 kHz LPF */
            swires = (gmfx.sn_slp2 * gm_snare_namp) >> 15;
            if (gm_snare_tamp < 3000)
                body = (body * gm_snare_tamp * 11) >> 15;
            if (gm_snare_namp < 3000) {
                wires = (wires * gm_snare_namp * 11) >> 15;
                swires = (swires * gm_snare_namp * 11) >> 15;
            }
            sm = (body * 6 + wires * 5) >> 3;            /* dead-center body + softer wire core */
            ss = (swires * 2) >> 3;                      /* stereo wire air; cancels cleanly in mono */
            gm_snare_ph += 18020000u + (uint32_t)(gm_snare_penv >> 4) * 7000u;   /* 185 Hz + 145 Hz fast drop */
            if (gm_snare_penv > 0) {
                gm_snare_penv -= (gm_snare_penv >> 7) + 1;
                if (gm_snare_penv < 0)
                    gm_snare_penv = 0;
            }
            if (gm_snare_tamp > 0) {
                gm_snare_tamp -= (gm_snare_tamp >> 10) + 1;   /* ~23 ms body decay */
                if (gm_snare_tamp < 0)
                    gm_snare_tamp = 0;
            }
            if (gm_snare_namp > 0) {
                gm_snare_namp -= (gm_snare_namp >> 11) + 1;   /* ~46 ms wire decay */
                if (gm_snare_namp < 0)
                    gm_snare_namp = 0;
            }
            if (gm_snare_tamp < 64 && gm_snare_namp < 64) {
                gm_snare_on = 0;
                gm_snare_tamp = 0;
                gm_snare_namp = 0;
                gm_snare_last = 0;
                gmfx.sn_last_s = 0;
            } else {
                gm_snare_last = sm;
                gmfx.sn_last_s = ss;
            }
        }
        if (gm_snare_xfade > 0)
            gm_snare_xfade -= (gm_snare_xfade >> 5) + 1;
        else if (gm_snare_xfade < 0)
            gm_snare_xfade += ((-gm_snare_xfade) >> 5) + 1;
        if (gmfx.sn_xfade_s > 0)
            gmfx.sn_xfade_s -= (gmfx.sn_xfade_s >> 5) + 1;
        else if (gmfx.sn_xfade_s < 0)
            gmfx.sn_xfade_s += ((-gmfx.sn_xfade_s) >> 5) + 1;
        out += ((((sm + gm_snare_xfade) * 48) >> 8) * mg) >> 10;   /* ~0.19 * MASTER (-6 dB) */
        gmfx.sn_side = ((((ss + gmfx.sn_xfade_s) * 48) >> 8) * mg) >> 10;
    }
    return out;
}

/* ZDF SVF coefficients at cutoff index idx (Q8) and damping kk (Q14). */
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
    if (gmfx.fx_mode_s == 1u) {
        int32_t eff_b = gmfx.fx_eff_b;
        if (eff_b < 0) {
            int32_t mag = -eff_b;
            int32_t tgt = 16000 - mag * 222;
            int32_t kk_res = mag < 8 ? 16384 - mag * 1348 : 5600;
            gmfx.lp_cut += clamp(tgt - gmfx.lp_cut, -640, 640);
            gm_svf_set(gmfx.lp_cut, 22000, GM_LP35A);
            gm_svf_set(gmfx.lp_cut, kk_res, GM_LP35);
            if (!gmfx.hp_a)
                gmfx.hp_cut = 200;
        } else if (eff_b > 0) {
            int32_t mag = eff_b;
            int32_t tgt = 200 + mag * 212;
            int32_t kk_res = mag < 8 ? 16384 - mag * 1348 : 5600;
            gmfx.hp_cut += clamp(tgt - gmfx.hp_cut, -640, 640);
            gm_svf_set(gmfx.hp_cut, 22000, GM_HP35A);
            gm_svf_set(gmfx.hp_cut, kk_res, GM_HP35);
            gmfx.flt_kk = kk_res;
            if (!gmfx.lp_a)
                gmfx.lp_cut = 16000;
        } else {
            if (!gmfx.lp_a)
                gmfx.lp_cut = 16000;
            if (!gmfx.hp_a)
                gmfx.hp_cut = 200;
        }
    }
    if (gmfx.fx_mode_s == 5u) {
        /* The vowel walks from i through a to u and back over two bars. */
        uint32_t period = 480000u / (gm_bpm_pub ? gm_bpm_pub : 120u);
        uint32_t ph = fm1_ms % period;
        int32_t ivv = (int32_t)((ph < period / 2u ? ph : period - ph) * 254u / period);
        int32_t kk = 4096 + (ivv > 96 ? (ivv - 96) * 64 : 0);   /* vowel damping for the cascaded stages */
        /* the vowel walk: PF_SVF row indices (Q8) at iv = 0, 32, 64, 96, 127 */
        static const int32_t VF_WP[5][3] = {
            {5696, 11238, 11878},   /* i: 270 / 2300 / 3000 Hz */
            {7424, 10650, 11418},   /* e: 530 / 1840 / 2480 */
            {8269, 9293, 11366},    /* a: 730 / 1090 / 2440 */
            {7629, 8602, 11341},    /* o: 570 / 840 / 2410 */
            {5965, 8680, 11136},    /* u: 300 / 870 / 2240 */
        };
        static const int32_t VF_IV[5] = {0, 32, 64, 96, 127};
        int32_t seg = 0, span, t, f1, f2, f3;
        while (seg < 3 && ivv > VF_IV[seg + 1])
            seg++;
        span = VF_IV[seg + 1] - VF_IV[seg];
        t = ivv - VF_IV[seg];
        f1 = VF_WP[seg][0] + (VF_WP[seg + 1][0] - VF_WP[seg][0]) * t / span;
        f2 = VF_WP[seg][1] + (VF_WP[seg + 1][1] - VF_WP[seg][1]) * t / span;
        f3 = VF_WP[seg][2] + (VF_WP[seg + 1][2] - VF_WP[seg][2]) * t / span;
        gm_svf_set(f1, kk, GM_VF1);                      /* F1 stays centered; F2/F3 spread complementarily */
        gm_svf_set(f2 - 260, kk, GM_VF2);
        gm_svf_set(f2 + 260, kk, gmfx.vf2r);
        gm_svf_set(f3 + 260, kk, GM_VF3);
        gm_svf_set(f3 - 260, kk, gmfx.vf3r);
    }
}

/* the master with the FX layer's effects between its level and master_out (perform.c; not when they are on the
 * friend's sound: fx_fr), and Rainbow mode's night */
static __attribute__((noinline)) void perf_master(int32_t *out, uint32_t n, int perf)
{
    uint32_t i;
    int32_t mg = fx_usb_fixed ? MASTER_FULL : (int32_t)song.master_q12;   /* (USB LEVEL FIXED: MASTER after) */
    /* LOW/HP filters the full stereo mix once. Other effects let tails ring past the gate. */
    int postwet = GEO_ON() && gm_fx_mode != 1u;
    int fx_active = gmfx_busy();
    int drums_active = gm_drums_busy();
    for (i = 0; i < n; i++) {
        if (postwet) {
            mix_l[i] = ((mix_l[i] >> 2) * mg) >> 10;
            mix_r[i] = ((mix_r[i] >> 2) * mg) >> 10;
        } else {
            mix_l[i] = (((mix_l[i] + wet[i] + wet_side[i]) >> 2) * mg) >> 10;
            mix_r[i] = (((mix_r[i] + wet[i] - wet_side[i]) >> 2) * mg) >> 10;
        }
    }
    if (perf)
        perf_block(mix_l, mix_r, n);
    if (dark_on())
        dark_block(mix_l, mix_r, n);
    if (GEO_ON() && gm_lfo_on)
        gm_lfo_update();                                 /* the bar-locked LFO sweep position for this block */
    gm_fx_snapshot(n);                                   /* snapshot panel inputs once per block */
    if (GEO_ON() && (gmfx.fx_mode_s == 1u || gmfx.fx_mode_s == 5u || gmfx.lp_a || gmfx.hp_a))
        gm_fx_coef();                                    /* bipolar cutoff or automatic vowel walk */
#ifdef __PI32V2__
    void (*const fx_fn)(int32_t *, int32_t *) = AUDIO_FAR(gm_fx_process);
    int32_t (*const drum_fn)(int32_t) = AUDIO_FAR(gm_drum_sample);
    void (*const mout_fn)(int32_t *, int32_t *) = AUDIO_FAR(master_out);
#endif
    for (i = 0; i < n; i++) {
        int32_t l = mix_l[i], r = mix_r[i];
        int32_t pre_l, pre_r, drum_pre = 0, drum_side = 0;
        if (fx_active)
#ifdef __PI32V2__
            fx_fn(&l, &r);
#else
            gm_fx_process(&l, &r);
#endif
        if (postwet) {
            l += (((wet[i] + wet_side[i]) >> 2) * mg) >> 10;
            r += (((wet[i] - wet_side[i]) >> 2) * mg) >> 10;
        }
        pre_l = l;
        pre_r = r;
        if (drums_active) {
#ifdef __PI32V2__
            drum_pre = drum_fn(mg);
#else
            drum_pre = gm_drum_sample(mg);
#endif
            drum_side = gmfx.sn_side;
            l += drum_pre + drum_side;
            r += drum_pre - drum_side;
        }
#ifdef __PI32V2__
        mout_fn(&l, &r);
#else
        master_out(&l, &r);
#endif
        if (drums_active && (i & 1u)) {
            /* Store the drum-free pair at the same limiter gain for the display. */
            gm_kick_liss[i - 1u] = softclip((int32_t)(((int64_t)(pre_l >> 4) * gm_lim_g) >> 11));
            gm_kick_liss[i] = softclip((int32_t)(((int64_t)(pre_r >> 4) * gm_lim_g) >> 11));
            gm_kick_mask |= 1u << (i >> 1);
        }
        out[2u * i] = l;
        out[2u * i + 1u] = r;
    }
}

static void mix_block(int32_t *out, uint32_t n)
{
    uint32_t i;
    int perf;
    int32_t mg = fx_usb_fixed ? MASTER_FULL : (int32_t)song.master_q12;   /* (USB LEVEL FIXED: MASTER after) */
    for (i = 0; i < n; i++)
        send_c[i] = send_d[i] = send_r[i] = mix_l[i] = mix_r[i] = 0;
    gm_kick_mask = 0;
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
    if ((perf && !fr_on) || dark_on() || gmfx_busy() || gm_drums_busy()) {
        perf_master(out, n, perf && !fr_on);
        return;
    }
#ifdef __PI32V2__
    void (*const mout_fn)(int32_t *, int32_t *) = AUDIO_FAR(master_out);
#endif
    for (i = 0; i < n; i++) {
        int32_t l = (((mix_l[i] + wet[i] + wet_side[i]) >> 2) * mg) >> 10;
        int32_t r = (((mix_r[i] + wet[i] - wet_side[i]) >> 2) * mg) >> 10;
#ifdef __PI32V2__
        mout_fn(&l, &r);
#else
        master_out(&l, &r);
#endif
        out[2u * i] = l;
        out[2u * i + 1u] = r;
    }
}
