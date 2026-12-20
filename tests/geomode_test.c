/* SPDX-License-Identifier: GPL-3.0-only
 * Exercise the toy through the same simulated panel and DMA as the browser. */
#include <assert.h>
#include <math.h>
#include "../web/emu/geomeusic_web.c"

static void play_ms(uint32_t ms)
{
    for (uint32_t n = ms * FS / 1000u; n; ) {
        uint32_t count = n > 128u ? 128u : n;
        web_render(count);
        n -= count;
    }
}

static void tap(uint32_t button)
{
    web_buttons(1u << button);
    play_ms(40);
    web_buttons(0);
    play_ms(40);
    assert(gm_word_nsym == 1u);
}

static void turn(uint32_t role, int32_t steps)
{
    web_enc(role, steps);
    play_ms(60);
}

static void check_rules(void)
{
    uint32_t row[GM_CA_WORDS], next[GM_CA_WORDS];
    for (uint32_t rule = 0; rule < 256; rule++) {
        for (uint32_t j = 0; j < GM_CA_WORDS; j++)
            row[j] = 0xAD311E53u * (j + 1u + rule);
        row[GM_CA_WORDS - 1] &= GM_CA_MASK;
        gm_ca_step(row, next, rule);
        for (uint32_t x = 0; x < GW; x++) {
            uint32_t bit = 4 * gm_ca_bit(row, (x + GW - 1) % GW)
                         + 2 * gm_ca_bit(row, x) + gm_ca_bit(row, (x + 1) % GW);
            assert(gm_ca_bit(next, x) == ((rule >> bit) & 1u));
        }
        assert(!(next[GM_CA_WORDS - 1] & ~GM_CA_MASK));
    }
}

static int ca_row_flat(const uint32_t *row)
{
    uint32_t fill = (row[0] & 1u) ? ~0u : 0u;
    for (uint32_t i = 0; i < GM_CA_WORDS; i++)
        if (row[i] != (i + 1u == GM_CA_WORDS ? fill & GM_CA_MASK : fill))
            return 0;
    return 1;
}

static uint32_t ca_popcount(const uint32_t *row)
{
    uint32_t n = 0;
    for (uint32_t x = 0; x < GW; x++)
        n += gm_ca_bit(row, x);
    return n;
}

static void check_rule_preview(void)
{
    uint32_t before[GH][GM_CA_WORDS], expected[GM_CA_WORDS], first[GM_CA_WORDS];
    uint32_t head = gm_ca_head, rows = gm_ca_rows, tick = gm_ca_k;
    uint32_t bottom = gm_ca_srow(GH - 1u);

    /* Item 3: biased seed produces ~25% live density (sweet spot with breathing room). */
    uint32_t live_sum = 0, seed[GM_CA_WORDS];
    for (uint32_t t = 0; t < 64u; t++) {
        gm_ca_seed_biased(seed);
        assert(!(seed[GM_CA_WORDS - 1u] & ~GM_CA_MASK));
        uint32_t c = ca_popcount(seed);
        assert(c > 0u && c < GW);
        live_sum += c;
    }
    /* Expected ~25% of 64 * GW; allow wide statistical margin 15%..35%. */
    assert(live_sum >= 64u * GW * 15u / 100u && live_sum <= 64u * GW * 35u / 100u);

    memcpy(before, gm_ca, sizeof before);
    web_enc(EN_K3, 3);
    gm_knobs();
    assert(gm_ca_rule == 33u && gm_ca_head == head && gm_ca_rows == rows && gm_ca_k == tick);
    for (uint32_t i = 0; i < GH; i++)
        if (i != bottom)
            assert(!memcmp(gm_ca[i], before[i], sizeof expected));
    assert(!ca_row_flat(gm_ca[bottom]));
    memcpy(first, gm_ca[bottom], sizeof first);

    /* A second rule change injects fresh biased randomness instead of repeating the same row. */
    web_enc(EN_K3, 1);
    gm_knobs();
    web_enc(EN_K3, -1);
    gm_knobs();
    assert(gm_ca_rule == 33u && gm_ca_rows == rows);
    assert(memcmp(gm_ca[bottom], first, sizeof first) != 0);

    gm_ca_step(gm_ca[bottom], expected, 33u);
    gm_ca_tick(gm_ca_due_ms(tick, gm_ctl.bpm * 6u));
    assert(gm_ca_rows == rows + 1 && gm_ca_srow(GH - 1u) == head);
    assert(!memcmp(gm_ca[head], expected, sizeof expected));

    /* A flat sheet recovers under every rule 1..254 without scrolling the ring. */
    for (uint32_t fill = 0; fill < 2; fill++) {
        memset(gm_ca[bottom], fill ? 255 : 0, sizeof expected);
        gm_ca[bottom][GM_CA_WORDS - 1u] &= GM_CA_MASK;
        for (uint32_t rule = 1; rule < 255; rule++) {
            web_enc(EN_K3, (int)rule - (int)gm_ca_rule);
            gm_knobs();
            assert(!ca_row_flat(gm_ca[head]));
            assert(gm_ca_rows == rows + 1);
        }
    }
}

static void check_weave(void)
{
    turn(EN_ALGO, 1);
    web_keys(1);
    play_ms(60);
    uint32_t slot = gm_slot_of[0];
    gm_shape_t *l = &gm[slot];
    int32_t x = l->x - GMX / 2, y = l->y - GMY / 2;
    assert(l->live && gm_ctl.mood == 3);
    play_ms(4000);
    /* Same point one lap later, rotated clockwise by a quarter turn.
     * web_frame() runs every 15 ms, so play_ms(4000) advances 4005 ms (+5 ms =
     * +600 weave clock), shifting up to 10 subpixels at the steepest Lissajous
     * phase (exact GM_LAP error is <= 2 across all MIDI notes). */
    assert(abs(l->x - GMX / 2 + y) < 12 && abs(l->y - GMY / 2 - x) < 12);
    int32_t width = l->xmax - l->xmin;
    play_ms(2000);
    assert(l->live && l->xmax - l->xmin < width * 2 / 3);
    web_keys(3);
    play_ms(1850);
    assert(l->live);
    play_ms(150);
    assert(!l->live && gm[gm_slot_of[1]].live && gm_key[0]);
    assert(web_gate_count(0) == 2);    /* expiring the drawing leaves the hand alone */
    uint32_t phase = gm_weave_clock;
    turn(EN_SELECT, 10);
    assert(abs((int)(gm_weave_clock - phase) - 60 * 140) < 300);
    turn(EN_SELECT, -10);
    web_keys(0);
    play_ms(60);
    turn(EN_ALGO, -1);
}

static void check_echo(void)
{
    int32_t in[CTL] = {20000}, mid[CTL];
    uint32_t gap = FS / 4u;
    for (uint32_t at = 0; at < 3u * gap; at += CTL) {
        memset(mid, 0, sizeof mid);
        memset(wet_side, 0, sizeof wet_side);
        gm_echo_block(in, mid, CTL, 12000, 16000, 30000);
        in[0] = 0;
        for (uint32_t i = 0; i < CTL; i++) {
            if (at + i < gap)
                assert(!mid[i] && !wet_side[i]);
            if (at + i == gap)
                assert(mid[i] > 0 && wet_side[i] > 0);
            if (at + i == 2u * gap)
                assert(mid[i] > 0 && wet_side[i] < 0);
        }
    }
    for (gm_bpm_pub = 40; gm_bpm_pub <= 240; gm_bpm_pub++) {
        echo_filled = echo_fade = 0;
        gm_echo_block(in, mid, CTL, 12000, 16000, 30000);
        assert(echo_gap && echo_gap * 2u <= DLY_LEN);
    }
    gm_bpm_pub = 120;
}

static void check_stereo_scope(void)
{
    /* Equal opposite signals disappear in a mono tap. The two axes
     * should instead have opposite signs and equal amplitude. */
    memset(gm_re, 0, sizeof gm_re);
    memset(gm_im, 0, sizeof gm_im);
    for (uint32_t i = 0; i < LISS_N; i++) {
        int16_t sample = GM_SIN256[i & 255u] * 48;
        liss_lr[i][0] = sample;
        liss_lr[i][1] = -sample;
    }
    liss_w += LISS_N;
    gm_scope_draw();
    assert(gm_im[0][2] > 0 && gm_im[1][2] < 0);
    assert(abs(gm_im[0][2] + gm_im[1][2]) <= 2);

    /* Worst key gain with a loud, asymmetric stereo input. */
    gm_scope_scale = 400;
    for (int i = 0; i < 3; i++)
        gm_key_hist_push(26);
    for (uint32_t i = 0; i < LISS_N; i++) {
        liss_lr[i][0] = GM_SIN256[i & 255u] * 500;
        liss_lr[i][1] = GM_SIN256[(i * 2u) & 255u] * 200;
    }
    for (int i = 0; i < 32; i++) {
        liss_w += LISS_N;
        gm_scope_draw();
        assert(gm_sc_x0 >= 14 && gm_sc_x1 <= 226);
        assert(gm_sc_y0 >= 14 && gm_sc_y1 <= 226);
    }
    assert(gm_sc_x1 - gm_sc_x0 > 150);
    assert(gm_sc_y1 - gm_sc_y0 < 100);
    uint32_t peak = gm_scope_peak;
    gm_scope_gain(0);
    assert(gm_scope_peak < peak && gm_scope_peak > peak * 9u / 10u);
    gm_scope_peak = 0;
    assert(gm_scope_gain(40) == (400 << 20) / 640);
}

static void check_neon_splash(void)
{
    /* Item 2: Neon is the default color profile AND renders the initial splash from frame 0. */
    assert(gm_scheme_idx == 0u && GM_SCHEMES[0].phr == PHR_NEON);
    assert(gm_pal_base == GM_PAL_NEON && gm_pal_use == 20u && gm_cross_idx == 2u);
    assert(gm_scheme_ready == 1u);
    assert(gm_pal_rgb[0][1][0] == GM_PAL_NEON[0][0] &&
           gm_pal_rgb[0][1][1] == GM_PAL_NEON[0][1] &&
           gm_pal_rgb[0][1][2] == GM_PAL_NEON[0][2]);

    /* web_boot() just ran geomode_splash(); web_fb still holds the splash frame before web_boot_ms clears it. */
    uint32_t neon_hits = 0, earth_only_hits = 0;
    uint16_t neon_colors[20], earth_colors[21];
    for (uint32_t i = 0; i < 20u; i++)
        neon_colors[i] = swap16(GM_RGB(GM_PAL_NEON[i][0], GM_PAL_NEON[i][1], GM_PAL_NEON[i][2]));
    for (uint32_t i = 0; i < 21u; i++)
        earth_colors[i] = swap16(GM_RGB(GM_PAL_EARTH[i][0], GM_PAL_EARTH[i][1], GM_PAL_EARTH[i][2]));
    for (uint32_t p = 0; p < 240u * 240u; p++) {
        uint16_t c = web_fb[p];
        if (!c || c == 0xFFFFu)
            continue;
        int in_neon = 0, in_earth = 0;
        for (uint32_t i = 0; i < 20u; i++)
            if (c == neon_colors[i]) { in_neon = 1; break; }
        for (uint32_t i = 0; i < 21u; i++)
            if (c == earth_colors[i]) { in_earth = 1; break; }
        if (in_neon)
            neon_hits++;
        else if (in_earth)
            earth_only_hits++;
    }
    assert(neon_hits > 100u && earth_only_hits == 0u);
}

static double filter_sine_gain(int8_t pos, double hz)
{
    const double two_pi = 6.28318530717958647692;
    const uint32_t settle = 100u, meas = 80u;
    double in_e = 0.0, out_e = 0.0;
    uint64_t sidx = 0;
    gm_fx_mode = 1u;
    gm_lfo_on = 0u;
    gm_flt_pos = pos;
    gmfx.lp_a = gmfx.hp_a = 0;
    memset(gmfx.lpz, 0, sizeof gmfx.lpz);
    memset(gmfx.hpz, 0, sizeof gmfx.hpz);
    gmfx.lp_clr = gmfx.hp_clr = 1;
    gmfx.lp_cut = 16000;
    gmfx.hp_cut = 200;
    for (uint32_t b = 0; b < settle + meas; b++) {
        gm_fx_snapshot(CTL);
        gm_fx_coef();
        for (uint32_t i = 0; i < CTL; i++, sidx++) {
            int32_t x = (int32_t)(sin(two_pi * hz * (double)sidx / (double)FS) * 40000.0);
            int32_t l = x, r = x;
            gm_fx_process(&l, &r);
            if (b >= settle) {
                in_e += (double)x * (double)x;
                out_e += (double)l * (double)l;
            }
        }
    }
    return sqrt(out_e / in_e);
}

static void check_bipolar_filter(void)
{
    /* Item 1: Bipolar filter -64..+64 (left=LP, right=HP, singing resonance, clickless cross, bipolar UI bar). */
    while (gm_fx_mode)
        tap(B_FX);
    gm_lfo_on = 0;
    gm_flt_pos = 0;
    play_ms(40);
    assert(!gm_fx_mode && !gmfx_busy());

    /* Turning Knob 1 from FX off activates mode 1 bipolar filter. */
    turn(EN_K1, -10);
    assert(gm_fx_mode == 1u && gm_flt_pos == -40 && gm_bar_bipolar == 1u && gm_bar_val == 24u);
    play_ms(30);
    /* Bipolar bar at py=233: left side filled (bx < 30), center & endpoints lit, right interior dark. */
    assert(web_fb[233u * 240u + 90u] == 0xFFFFu);
    assert(web_fb[233u * 240u + 120u] == 0xFFFFu);
    assert(web_fb[233u * 240u + 149u] == 0xFFFFu);
    assert(web_fb[233u * 240u + 108u] == 0xFFFFu);      /* bx=18 filled for LP */
    assert(web_fb[233u * 240u + 135u] != 0xFFFFu);      /* bx=45 dark on HP side */

    /* Return to exact center: neutral bypass + only center/end ticks lit. */
    turn(EN_K1, 10);
    assert(gm_flt_pos == 0 && gm_bar_bipolar == 1u && gm_bar_val == 64u);
    play_ms(40);
    assert(!gmfx_busy() && !gmfx.lp_a && !gmfx.hp_a);
    assert(web_fb[233u * 240u + 120u] == 0xFFFFu);
    assert(web_fb[233u * 240u + 108u] != 0xFFFFu);
    assert(web_fb[233u * 240u + 135u] != 0xFFFFu);

    /* Right side = HP: right side filled, left interior dark. */
    turn(EN_K1, 10);
    assert(gm_flt_pos == 40 && gm_bar_bipolar == 1u && gm_bar_val == 104u);
    play_ms(30);
    assert(web_fb[233u * 240u + 135u] == 0xFFFFu);      /* bx=45 filled for HP */
    assert(web_fb[233u * 240u + 108u] != 0xFFFFu);      /* bx=18 dark on LP side */

    /* DSP frequency response: LP passes lows, sings at cutoff, cuts highs; HP cuts lows, sings, passes highs. */
    double lp_lo = filter_sine_gain(-40, 100.0);
    double lp_res = filter_sine_gain(-40, 470.0);
    double lp_hi = filter_sine_gain(-40, 6000.0);
    assert(lp_lo > 0.85 && lp_lo < 1.25);
    assert(lp_res > 1.60);
    assert(lp_hi < 0.12);

    double hp_lo = filter_sine_gain(40, 100.0);
    double hp_res = filter_sine_gain(40, 860.0);
    double hp_hi = filter_sine_gain(40, 8000.0);
    assert(hp_lo < 0.05);
    assert(hp_res > 1.60);
    assert(hp_hi > 0.85 && hp_hi < 1.25);

    /* Clickless center crossing: sweep -32 -> 0 -> +32 -> 0 -> -32 on a continuous 220 Hz sine. */
    {
        const double two_pi = 6.28318530717958647692;
        const double hz = 220.0;
        const int8_t seq[5] = {-32, 0, 32, 0, -32};
        int32_t prev = 0, max_step = 0;
        uint64_t sidx = 0;
        gm_fx_mode = 1u;
        gm_lfo_on = 0u;
        for (uint32_t seg = 0; seg < 5u; seg++) {
            gm_flt_pos = seq[seg];
            for (uint32_t b = 0; b < 32u; b++) {
                gm_fx_snapshot(CTL);
                gm_fx_coef();
                for (uint32_t i = 0; i < CTL; i++, sidx++) {
                    int32_t x = (int32_t)(sin(two_pi * hz * (double)sidx / (double)FS) * 20000.0);
                    int32_t l = x, r = x;
                    gm_fx_process(&l, &r);
                    if (sidx > 100u) {
                        int32_t d = l - prev;
                        if (d < 0) d = -d;
                        if (d > max_step) max_step = d;
                    }
                    prev = l;
                }
            }
        }
        /* Pure 220 Hz sine slope is ~627/sample; clickless crossfade stays well below any pop (< 2500). */
        assert(max_step < 2500);
    }

    /* Mode 1 with LFO at center (gm_flt_pos == 0) sweeps across both LP and HP sides. */
    {
        int saw_lp = 0, saw_hp = 0;
        uint32_t saved_ms = fm1_ms;
        gm_fx_mode = 1u;
        gm_flt_pos = 0;
        gm_lfo_on = 1u;
        gm_bpm_pub = 120u;
        for (uint32_t t = 0; t < 2000u; t += 20u) {
            fm1_ms = saved_ms + t;
            gm_lfo_update();
            gm_fx_snapshot(CTL);
            if (gmfx.fx_eff_b < -20) saw_lp = 1;
            if (gmfx.fx_eff_b > 20) saw_hp = 1;
        }
        fm1_ms = saved_ms;
        assert(saw_lp && saw_hp);
    }

    gm_lfo_on = 0;
    gm_flt_pos = 0;
    gm_fx_mode = 0;
    play_ms(40);
}

static void check_ca_steady_color(void)
{
    /* Item 4: CA rows keep one steady colour across N rows (even on bright <=7-colour palettes). */
    uint32_t orig_scheme = gm_scheme_idx;
    /* Switch to CUBE (gm_pal_use == 6 <= 7, where old 12-row band cycling occurred). */
    while (GM_SCHEMES[gm_scheme_idx].phr != SIGN_CUBE)
        tap(B_GLO);
    assert(gm_pal_use <= 7u);
    while (gm_fx_mode != 1u)
        tap(B_FX);
    uint8_t col0 = gm_ca_col[gm_ca_srow(GH - 1u)];
    uint32_t rows0 = gm_ca_rows;
    for (uint32_t step = 0; step < 48u; step++) {
        gm_ca_tick(gm_ca_due_ms(gm_ca_k, gm_ctl.bpm * 6u));
        assert(gm_ca_col[gm_ca_srow(GH - 1u)] == col0);
    }
    assert(gm_ca_rows >= rows0 + 48u);
    for (uint32_t y = 0; y < GH; y++)
        assert(gm_ca_col[y] == col0);

    /* Also check Neon (scheme 0). */
    while (gm_scheme_idx != orig_scheme)
        tap(B_GLO);
    uint8_t neon_col = gm_ca_col[gm_ca_srow(GH - 1u)];
    for (uint32_t step = 0; step < 30u; step++) {
        gm_ca_tick(gm_ca_due_ms(gm_ca_k, gm_ctl.bpm * 6u));
        assert(gm_ca_col[gm_ca_srow(GH - 1u)] == neon_col);
    }
    while (gm_fx_mode)
        tap(B_FX);
}

static void check_ring_fx(void)
{
    /* Mode 8 RING (Rule 73): Knob 1 = 0 exact dry bypass (even with LFO),
     * 1..127 exponential carrier pitch sweep (~40..1523 Hz) with +/-3% wobble,
     * quadrature stereo (+3 dB unity RMS, strong L-R), LFO breathes depth 25..100%. */
    const double two_pi = 6.28318530717958647692;
    assert(GM_CA_RULE[7] == 73u);
    while (gm_fx_mode)
        tap(B_FX);
    for (uint32_t m = 1u; m <= 8u; m++) {
        tap(B_FX);
        assert(gm_fx_mode == m && gm_ca_active() && gm_ca_rule == GM_CA_RULE[m - 1u]);
    }
    assert(gm_word_syms[0] == (uint16_t)(SIGN_RING - PHR_CAROUSEL));

    /* 1) Knob 1 == 0: exact dry passthrough even with LFO active. */
    uint32_t saved_ms = fm1_ms;
    gm_lfo_on = 4u;
    gm_fx_int = 0u;
    gm_fx_snapshot(CTL);
    for (uint32_t i = 0; i < 2048u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
    }
    assert(gmfx.rm_a == 0 && !gmfx_busy());
    for (uint32_t b = 0; b < 16u; b++) {
        fm1_ms = saved_ms + b * 10u;
        gm_lfo_update();
        gm_fx_snapshot(CTL);
        assert(!gmfx_busy() && gmfx.fx_kt == 0);
        for (uint32_t i = 0; i < CTL; i++) {
            int32_t x = (int32_t)(sin(two_pi * 440.0 * (double)(b * CTL + i) / (double)FS) * 20000.0);
            int32_t l = x, r = -x;
            gm_fx_process(&l, &r);
            assert(l == x && r == -x);
        }
    }
    fm1_ms = saved_ms;

    /* 2) Exponential pitch sweep across int = 1, 32, 64, 96, 127 (~40..1523 Hz). */
    gm_lfo_on = 0u;
    static const uint8_t SWEEP_INTS[5] = {1u, 32u, 64u, 96u, 127u};
    static const double EXPECT_HZ[5] = {40.03, 98.00, 246.94, 622.24, 1523.32};
    double prev_hz = 0.0;
    for (uint32_t si = 0; si < 5u; si++) {
        gm_fx_int = SWEEP_INTS[si];
        gmfx.rm_mod = 0u;
        gm_fx_snapshot(CTL);
        double base_hz = (double)gmfx.rm_base * (double)FS / 4294967296.0;
        assert(base_hz > EXPECT_HZ[si] * 0.96 && base_hz < EXPECT_HZ[si] * 1.04);
        assert(base_hz > prev_hz);
        prev_hz = base_hz;
    }

    /* 3) Quadrature stereo ring mod at int=127: unity RMS on L & R, strong stereo L-R, ~+/-3.1% wobble. */
    gm_fx_int = 127u;
    gmfx.rm_a = 32768;
    gmfx.rm_ph = 0u;
    gmfx.rm_mod = 0u;
    double in_e = 0.0, l_e = 0.0, r_e = 0.0, diff_e = 0.0;
    uint32_t min_inc = 0xFFFFFFFFu, max_inc = 0u;
    uint64_t sidx = 0;
    for (uint32_t b = 0; b < 4000u; b++) {
        gm_fx_snapshot(CTL);
        if (gmfx.fx_rminc < min_inc) min_inc = gmfx.fx_rminc;
        if (gmfx.fx_rminc > max_inc) max_inc = gmfx.fx_rminc;
        for (uint32_t i = 0; i < CTL; i++, sidx++) {
            int32_t x = (int32_t)(sin(two_pi * 440.0 * (double)sidx / (double)FS) * 32000.0);
            int32_t l = x, r = x;
            gm_fx_process(&l, &r);
            if (b >= 50u && b < 450u) {
                in_e += (double)x * (double)x;
                l_e += (double)l * (double)l;
                r_e += (double)r * (double)r;
                diff_e += (double)(l - r) * (double)(l - r);
            }
        }
    }
    double l_rms = sqrt(l_e / in_e), r_rms = sqrt(r_e / in_e), d_rms = sqrt(diff_e / in_e);
    assert(l_rms > 0.90 && l_rms < 1.10);
    assert(r_rms > 0.90 && r_rms < 1.10);
    assert(d_rms > 1.20);                                /* quadrature sin/cos gives ~sqrt(2) = 1.414 */
    double min_hz = (double)min_inc * (double)FS / 4294967296.0;
    double max_hz = (double)max_inc * (double)FS / 4294967296.0;
    assert(min_hz > 1450.0 && min_hz < 1500.0 && max_hz > 1545.0 && max_hz < 1600.0);

    /* 4) LFO depth breathing: sweeps rm_a ~25%..100% while Knob 1 stays locked to carrier pitch. */
    gm_fx_int = 64u;
    gm_lfo_on = 4u;
    gm_fx_snapshot(CTL);
    uint32_t locked_base = gmfx.rm_base;
    int32_t min_rma = 32768, max_rma = 0;
    for (uint32_t b = 0; b < 250u; b++) {
        fm1_ms = saved_ms + b * 4u;
        gm_lfo_update();
        gm_fx_snapshot(CTL);
        assert(gmfx.rm_base == locked_base);
        for (uint32_t i = 0; i < CTL; i++) {
            int32_t l = 8000, r = 8000;
            gm_fx_process(&l, &r);
        }
        if (b >= 20u) {
            if (gmfx.rm_a < min_rma) min_rma = gmfx.rm_a;
            if (gmfx.rm_a > max_rma) max_rma = gmfx.rm_a;
        }
    }
    assert(min_rma <= 9200 && max_rma >= 31500);
    fm1_ms = saved_ms;
    gm_lfo_on = 0u;

    /* Taps 9..11 advance through FOLD, JET, LOFI; 12th tap turns FX off. */
    tap(B_FX);
    assert(gm_fx_mode == 9u && gm_ca_rule == 105u && gm_word_syms[0] == (uint16_t)(SIGN_FOLD - PHR_CAROUSEL));
    tap(B_FX);
    assert(gm_fx_mode == 10u && gm_ca_rule == 60u && gm_word_syms[0] == (uint16_t)(SIGN_JET - PHR_CAROUSEL));
    tap(B_FX);
    assert(gm_fx_mode == 11u && gm_ca_rule == 22u && gm_word_syms[0] == (uint16_t)(SIGN_LOFI - PHR_CAROUSEL));
    tap(B_FX);
    assert(!gm_fx_mode && !gm_ca_active());
    gm_fx_int = 96;
    play_ms(40);
}

static void render_family_sig(uint8_t sign, uint32_t key, float *buf, uint32_t n)
{
    int32_t guard = 0;
    while (GM_FAMILIES[gm_ctl.family].sign != sign) {
        turn(EN_PRESET, 1);
        assert(++guard <= GM_FAMILY_COUNT);
    }
    tap(B_HOME);
    play_ms(120);
    web_keys(1u << key);
    uint32_t pos = 0;
    while (pos < n) {
        uint32_t step = n - pos > 128u ? 128u : n - pos;
        web_render(step);
        for (uint32_t i = 0; i < step; i++)
            buf[pos + i] = out_l[i] + out_r[i];
        pos += step;
    }
    web_keys(0);
    play_ms(120);
}

static void check_new_presets(void)
{
    /* Item 6: 3 distinct new presets (SIGN_ACID, SIGN_BRASS, SIGN_WIND) + distinct non-empty glyphs. */
    const uint16_t new_signs[4] = {SIGN_RING, SIGN_ACID, SIGN_BRASS, SIGN_WIND};
    for (uint32_t i = 0; i < 4u; i++) {
        uint16_t gi = (uint16_t)(new_signs[i] - PHR_CAROUSEL);
        uint32_t bits = 0;
        for (uint32_t r = 0; r < 9u; r++)
            bits |= GM_GLYPHS[gi][r];
        assert(bits != 0u);
        for (uint32_t j = i + 1u; j < 4u; j++) {
            uint16_t gj = (uint16_t)(new_signs[j] - PHR_CAROUSEL);
            assert(memcmp(GM_GLYPHS[gi], GM_GLYPHS[gj], sizeof GM_GLYPHS[0]) != 0);
        }
    }

    /* Reset space/FX/env so we measure the raw presets cleanly. */
    while (gm_ctl.space > 0) turn(EN_K2, -1);
    while (gm_ctl.space < 0) turn(EN_K2, 1);
    while (gm_ctl.env_mode) tap(B_ENV);
    while (gm_fx_mode) tap(B_FX);
    gm_lfo_on = 0;

    enum { PN = 6000 };
    static float s_acid[PN], s_brass[PN], s_wind[PN], s_wind_hi[PN];
    render_family_sig(SIGN_ACID, 9u, s_acid, PN);
    assert(trk[0].engine == 0u && trk[0].p[P_E5] == 88);

    render_family_sig(SIGN_BRASS, 9u, s_brass, PN);
    assert(trk[0].engine == ENGI_FM6);

    render_family_sig(SIGN_WIND, 9u, s_wind, PN);
    assert(trk[0].engine == 0u && trk[0].p[P_E7] == 127 && trk[0].p[P_E5] == 82);
    render_family_sig(SIGN_WIND, 21u, s_wind_hi, PN);

    const float *sigs[3] = {s_acid, s_brass, s_wind};
    double rms[3] = {0.0, 0.0, 0.0};
    for (uint32_t k = 0; k < 3u; k++) {
        double e = 0.0;
        for (uint32_t i = 0; i < PN; i++)
            e += (double)sigs[k][i] * (double)sigs[k][i];
        rms[k] = sqrt(e / (double)PN);
        assert(rms[k] > 0.005);
    }
    /* Pairwise normalized waveform difference confirms all 3 presets sound genuinely distinct. */
    for (uint32_t a = 0; a < 3u; a++) {
        for (uint32_t b = a + 1u; b < 3u; b++) {
            double diff = 0.0;
            for (uint32_t i = 0; i < PN; i++) {
                double da = (double)sigs[a][i] / rms[a];
                double db = (double)sigs[b][i] / rms[b];
                diff += (da - db) * (da - db);
            }
            assert(sqrt(diff / (double)PN) > 0.50);
        }
    }
    /* SIGN_WIND with P_E7=127 tracks pitch: higher key produces higher zero-crossing rate. */
    uint32_t zc_lo = 0, zc_hi = 0;
    for (uint32_t i = 1000u; i < PN; i++) {
        if ((s_wind[i - 1u] <= 0.0f) != (s_wind[i] <= 0.0f)) zc_lo++;
        if ((s_wind_hi[i - 1u] <= 0.0f) != (s_wind_hi[i] <= 0.0f)) zc_hi++;
    }
    assert(zc_hi > zc_lo * 13u / 10u);
    tap(B_HOME);
    play_ms(80);
}

static void check_oct_isolation(void)
{
    /* Item 7: OCT-/OCT+ affect ONLY newly pressed user keys, NOT held/saved/looping/arp notes, zero stuck notes. */
    tap(B_HOME);
    while (gm_ctl.trans > 0) tap(B_OCTDN);
    while (gm_ctl.trans < 0) tap(B_OCTUP);
    assert(gm_ctl.trans == 0);

    /* 1) Held key stays at original pitch while new key gets transposed; releasing both leaves 0 stuck notes. */
    uint32_t n0 = gm_note_key(0u);
    web_keys(1u << 0);
    play_ms(60);
    assert(gm_key[0] == n0 && web_gate_count(0) == 1u);
    tap(B_OCTUP);
    tap(B_OCTUP);
    tap(B_OCTUP);
    assert(gm_ctl.trans == 6);
    assert(gm_key[0] == n0 && web_gate_count(0) == 1u);
    web_keys((1u << 0) | (1u << 1));
    play_ms(60);
    assert(gm_key[0] == n0 && gm_key[1] == gm_note_key_at(1u, 6) && web_gate_count(0) == 2u);
    web_keys(0);
    play_ms(60);
    assert(!gm_key[0] && !gm_key[1] && web_gate_count(0) == 0u);

    /* 2) Saved (frozen) chord stays at original pitch across OCT changes; pressing same key at new OCT
     *    and unfreezing leaves 0 stuck notes. */
    while (gm_ctl.trans > 0) tap(B_OCTDN);
    web_keys(1u << 0);
    play_ms(60);
    tap(B_SAVE);                                         /* hold_level = 0 (ORIGINAL on trk[0]) */
    web_keys(0);
    play_ms(60);
    assert(gm_hold_note[0] == n0 && !gm_key[0] && web_gate_count(0) == 1u);
    tap(B_OCTUP);
    tap(B_OCTUP);
    tap(B_OCTUP);                                        /* trans = +6 */
    assert(gm_hold_note[0] == n0 && web_gate_count(0) == 1u);
    web_keys(1u << 0);                                   /* press same key 0 at trans +6 */
    play_ms(60);
    assert(gm_key[0] == gm_note_key_at(0u, 6) && gm_key[0] != gm_hold_note[0]);
    assert(web_gate_count(0) == 2u);
    web_keys(0);                                         /* release hand key: frozen note stays, new key releases */
    play_ms(60);
    assert(!gm_key[0] && gm_hold_note[0] == n0 && web_gate_count(0) == 1u);
    tap(B_SAVE);                                         /* hold_level = 1 (moves frozen note to trk[4]) */
    assert(web_gate_count(0) == 0u && web_gate_count(4) == 1u);
    tap(B_SAVE);
    tap(B_SAVE);
    tap(B_SAVE);                                         /* unfreeze */
    play_ms(60);
    assert(!gm_ctl.freeze && !gm_hold_note[0] && web_gate_count(0) == 0u && web_gate_count(4) == 0u);

    /* 3) Recorded loop preserves its recorded transpose across OCT changes; arp over loop also stays isolated. */
    while (gm_ctl.trans > 0) tap(B_OCTDN);
    tap(B_REC);
    web_keys(1u << 0);
    play_ms(100);
    web_keys(0);
    play_ms(50);
    tap(B_REC);
    assert(gm_loop_state == 2u && gm_loop_n == 1u && gm_loop[0].trans == 0);
    for (int i = 0; i < 6; i++)
        tap(B_OCTUP);                                    /* trans = +12 */
    assert(gm_ctl.trans == 12 && gm_loop[0].trans == 0);
    /* Step across one full 2-bar loop (gm_loop_ms() = 4000 ms at 120 BPM) and check the triggered pitch. */
    int saw_orig_loop_pitch = 0, saw_shifted_loop_pitch = 0;
    uint32_t span = gm_loop_ms() + 120u;
    for (uint32_t elapsed = 0; elapsed < span; elapsed += 30u) {
        play_ms(30u);
        for (uint32_t s = 0; s < NS; s++) {
            if (gm[s].live && gm[s].tapped) {
                if (gm[s].note == n0) saw_orig_loop_pitch = 1;
                if (gm[s].note == n0 + 12u) saw_shifted_loop_pitch = 1;
            }
        }
    }
    assert(saw_orig_loop_pitch && !saw_shifted_loop_pitch);
    /* Arp over the loop also uses the loop's original pitch, not gm_ctl.trans. */
    tap(B_ARP);
    assert(gm_arp_prev == n0 && gm_arp_last == n0);
    play_ms(300);
    assert(gm_arp_last == n0);
    /* Meanwhile a newly pressed user key plays at trans = +12. */
    web_keys(1u << 0);
    play_ms(50);
    assert(gm_key[0] == n0 + 12u);
    web_keys(0);
    play_ms(50);
    tap(B_HOME);
    play_ms(60);
    for (uint32_t t = 0; t < NPART; t++)
        assert(web_gate_count(t) == 0u);
    while (gm_ctl.trans > 0) tap(B_OCTDN);
}

static void check_drums(void)
{
    /* Item 8A: Kick 125 ms retrigger continuity (GM_KICKS[4] rapid double-hit without pop). */
    tap(B_HOME);
    play_ms(120);
    gm_kick_due = 0xFFFFFFFFu;
    gm_snare_due = 0xFFFFFFFFu;
    gm_kick_on = gm_snare_on = 0;
    gm_kick_xfade = gm_snare_xfade = 0;
    gm_kick_trig = 1;
    int32_t prev = 0, norm_max = 0, retrig_step = 0;
    uint32_t hit2 = FS / 8u;                             /* 125 ms = sixteenth at 120 BPM */
    for (uint32_t i = 0; i < hit2 + 256u; i++) {
        if (i == hit2) {
            assert(gm_kick_on);                          /* still decaying at 125 ms */
            gm_kick_trig = 1;
        }
        int32_t s = gm_drum_sample(MASTER_FULL);
        int32_t d = s - prev;
        if (d < 0) d = -d;
        if (i > 0u && i < hit2 && d > norm_max)
            norm_max = d;
        if (i == hit2)
            retrig_step = d;
        prev = s;
    }
    assert(norm_max > 100);
    assert(retrig_step <= norm_max * 2);                 /* clickless xfade: no discontinuity spike */
    /* Let kick decay completely and verify xfade + on return cleanly to 0. */
    for (uint32_t i = 0; i < FS; i++)
        (void)gm_drum_sample(MASTER_FULL);
    assert(!gm_kick_on && !gm_kick_xfade);

    /* Item 8B: Synthesized snare audio output + ZERO leak onto the Lissajous scope. */
    /* Wait until any previous preset release tail decays to full silence before triggering snare. */
    for (uint32_t w = 0; w < 100u; w++) {
        float tail = 0.0f;
        web_render(128u);
        for (uint32_t i = 0; i < 128u; i++) {
            float a = fabsf(out_l[i]) + fabsf(out_r[i]);
            if (a > tail) tail = a;
        }
        if (tail < 1e-6f)
            break;
    }
    for (uint32_t i = 0; i < LISS_N; i++)
        liss_lr[i][0] = liss_lr[i][1] = 0;
    gm_level_smooth = 0;
    gm_scope_lum = 0;
    uint32_t liss_before = liss_w;
    gm_snare_trig = 1;
    float snare_peak = 0.0f;
    for (uint32_t b = 0; b < 40u; b++) {
        web_render(128u);
        for (uint32_t i = 0; i < 128u; i++) {
            float a = fabsf(out_l[i]);
            if (a > snare_peak) snare_peak = a;
        }
    }
    gm_scope_draw();
    assert(snare_peak > 0.05f);                          /* audible synthesized snare */
    assert(liss_w > liss_before);
    int32_t liss_peak = 0;
    for (uint32_t i = 0; i < LISS_N; i++) {
        int32_t a = abs((int)liss_lr[i][0]);
        int32_t b = abs((int)liss_lr[i][1]);
        if (a > liss_peak) liss_peak = a;
        if (b > liss_peak) liss_peak = b;
    }
    assert(liss_peak < 64 && gm_scope_lum == 0u);        /* >44 dB rejection (only dc_block tail), Lissajous stays dark */

    /* Item 8B: Snare scheduling on beats 2+4 (patterns 1, 3) and beat 3 (patterns 2, 4). */
    assert(gm_ctl.bpm == 120u);
    assert(GM_SNARES[0] == 0u && GM_SNARES[1] == 0x10101010u && GM_SNARES[2] == 0x01000100u &&
           GM_SNARES[3] == 0x10101010u && GM_SNARES[4] == 0x01000100u);
    tap(B_SEQ);                                          /* pattern 1: PHR_BEAT (snare beats 2+4 -> +500ms) */
    uint32_t origin = gm_kick_origin;
    assert(gm_ctl.seq_on == 1u && gm_snare_due == origin + 500u);
    tap(B_SEQ);                                          /* pattern 2: PHR_BOSSA (snare beat 3 -> +1000ms) */
    assert(gm_ctl.seq_on == 2u && gm_snare_due == origin + 1000u);
    tap(B_SEQ);                                          /* pattern 3: SIGN_SKIP (snare beats 2+4 -> +500ms) */
    assert(gm_ctl.seq_on == 3u && gm_snare_due == origin + 500u);
    tap(B_SEQ);                                          /* pattern 4: SIGN_HEART (snare beat 3 -> +1000ms) */
    assert(gm_ctl.seq_on == 4u && gm_snare_due == origin + 1000u);
    tap(B_SEQ);                                          /* off */
    assert(gm_ctl.seq_on == 0u && gm_snare_due == 0xFFFFFFFFu && gm_kick_due == 0xFFFFFFFFu);
    tap(B_HOME);
}

static void check_knob2_ghosting(void)
{
    /* Item 9: Knob 2 upper half (Hall) mirrors text ghosting to bottom-right, no clipping & clean clear. */
    tap(B_HOME);
    while (gm_fx_mode) tap(B_FX);
    while (gm_ctl.space > 0) turn(EN_K2, -1);
    while (gm_ctl.space < 0) turn(EN_K2, 1);
    /* Wait for any active word/blobs to clear so the bottom strip is clean black. */
    play_ms(1800);

    /* Lower half (Echo): down-left ghosting. */
    turn(EN_K2, -16);
    assert(gm_ctl.space == -16 && gm_word_echo == -1 && gm_echo_copies == 4u);
    play_ms(40);
    uint32_t left_ghost = 0;
    for (int32_t y = gm_word_y0 + 3; y < 240; y++)
        for (int32_t x = gm_word_x0 - 24; x < gm_word_x0 - 2; x++)
            if (x >= 0 && web_fb[(uint32_t)y * 240u + (uint32_t)x] != 0u)
                left_ghost++;
    assert(left_ghost > 10u);

    /* Upper half (Hall): bottom-right ghosting extending all the way into copy 4 (no right-edge clipping). */
    turn(EN_K2, 32);
    assert(gm_ctl.space == 16 && gm_word_echo == 1 && gm_echo_copies == 4u);
    assert(gm_word_syms[0] == (uint16_t)(SIGN_HALL - PHR_CAROUSEL));
    play_ms(40);
    int32_t gx1 = gm_word_x0 + (int32_t)gm_word_w;
    uint32_t right_ghost = 0, far_right_ghost = 0, stray_left = 0;
    for (int32_t y = gm_word_y0 + 3; y < 240; y++) {
        for (int32_t x = gx1 + 3; x <= gx1 + 24 && x < 240; x++) {
            uint16_t px = web_fb[(uint32_t)y * 240u + (uint32_t)x];
            if (px != 0u && px != 0xFFFFu) {
                right_ghost++;
                if (x >= gx1 + 18)
                    far_right_ghost++;
            }
        }
        for (int32_t x = gm_word_x0 - 24; x < gm_word_x0 - 3; x++) {
            if (x >= 0 && y < 236 && y != 233 && web_fb[(uint32_t)y * 240u + (uint32_t)x] != 0u)
                stray_left++;
        }
    }
    assert(right_ghost > 20u && far_right_ghost > 0u);
    assert(stray_left == 0u);

    /* Wait past 1500 ms expiry: verify gm_word_echo cleared and zero stale ghost pixels remain. */
    play_ms(1700);
    assert(gm_word_echo == 0 && !gm_word_text);
    for (uint32_t y = 196u; y < 236u; y++)               /* exclude bottom ticker row 236..239 */
        for (uint32_t x = 0u; x < 240u; x++)
            assert(web_fb[y * 240u + x] == 0u);

    /* Return space knob to center. */
    turn(EN_K2, -16);
    assert(gm_ctl.space == 0 && gm_word_echo == 0);
}

static void check_lfo_speeds(void)
{
    /* Item 10: B_LFO cycles 1, 2, 4, 8, 16, 32 cycles/bar -> off, with bar-locked DSP, bar & LED pulse. */
    static const uint32_t EXPECT_CYC[6] = {1u, 2u, 4u, 8u, 16u, 32u};
    while (gm_fx_mode) tap(B_FX);
    gm_lfo_on = 0;
    assert(gm_ctl.bpm == 120u);

    uint32_t prev_bar = 0;
    for (uint32_t s = 1u; s <= 6u; s++) {
        tap(B_LFO);
        assert(gm_lfo_on == s);
        assert(gm_word_syms[0] == (uint16_t)(PHR_LFO - PHR_CAROUSEL));
        assert(gm_bar_bipolar == 0u && gm_bar_val == s * 127u / 6u && gm_bar_val > prev_bar);
        prev_bar = gm_bar_val;
    }
    tap(B_LFO);
    assert(gm_lfo_on == 0u && gm_word_syms[0] == (uint16_t)(PHR_OFF - PHR_CAROUSEL));

    /* Exact bar-locked DSP cycle count & LED pulse count across one 2000 ms bar at 120 BPM. */
    uint32_t saved_ms = fm1_ms;
    uint8_t q = led_pos[panel.btn[B_LFO]];
    assert(q != 0xFFu);
    gm_bpm_pub = 120u;
    for (uint32_t s = 1u; s <= 6u; s++) {
        gm_lfo_on = (uint8_t)s;
        uint32_t dsp_rises = 0, led_rises = 0;
        int prev_hi = -1, prev_led_full = -1;
        for (uint32_t t = 0u; t < 2000u; t++) {
            fm1_ms = t;
            gm_lfo_update();
            int hi = gmfx.lfo_t >= 16384;
            if (prev_hi == 0 && hi == 1)
                dsp_rises++;
            prev_hi = hi;

            gm_leds();
            int full = (fm1_led[q >> 3] >> (q & 7u)) & 1;
            int mid = (fm1_led_mid[q >> 3] >> (q & 7u)) & 1;
            assert(full ^ mid);                          /* always lit (full or mid), never off */
            if (prev_led_full == 0 && full == 1)
                led_rises++;
            prev_led_full = full;
        }
        /* t=0 starts in first half (full=1, hi=0 -> rises on 1st cycle); count rising edges across bar. */
        assert(dsp_rises == EXPECT_CYC[s - 1u]);
        /* LED starts full at t=0, drops to mid, then rises (EXPECT_CYC - 1) times inside 1..1999 (+ wrap at 0). */
        assert(led_rises + 1u == EXPECT_CYC[s - 1u]);
    }
    fm1_ms = saved_ms;
    gm_lfo_on = 0;
    while (gm_fx_mode) tap(B_FX);
    play_ms(40);
}

static void check_stereo_arp_and_speed(void)
{
    /* Stereo arp continuous pan (-39..+39), short-tap vs 350 ms hold B_ARP state machine,
     * 8 vs 16 steps/bar, ~60% gate, HUD bar (64 vs 127), LED steady vs 16th pulse, B_HOME reset. */
    tap(B_HOME);
    while (gm_fx_mode) tap(B_FX);
    while (gm_ctl.space > 0) turn(EN_K2, -1);
    while (gm_ctl.space < 0) turn(EN_K2, 1);
    assert(gm_ctl.bpm == 120u && !gm_ctl.arp_mode && !gm_ctl.arp_fast && trk[3].p[P_PAN] == 0);

    /* 1) Hold a 3-zone chord (keys 0, 13, 26) and verify no flicker on B_ARP press edge. */
    web_keys((1u << 0) | (1u << 13) | (1u << 26));
    play_ms(40);
    web_buttons(1u << B_ARP);
    play_ms(40);
    assert(gm_arp_btn_down == 1u && gm_arp_btn_held == 0u);
    assert(gm_ctl.arp_mode == 0u && gm_ctl.arp_fast == 0u);   /* no flicker on press */
    play_ms(240);                                            /* 280 ms < 350 ms */
    assert(gm_ctl.arp_mode == 0u && gm_ctl.arp_fast == 0u);

    /* Short release (< 350 ms): cycles OFF -> UP (8th mode), HUD bar = 64, gm_word_nsym == 1u. */
    web_buttons(0);
    play_ms(30);
    assert(!gm_arp_btn_down && !gm_arp_btn_held);
    assert(gm_ctl.arp_mode == 1u && gm_ctl.arp_fast == 0u);
    assert(gm_word_nsym == 1u && gm_word_syms[0] == (uint16_t)(PHR_UP - PHR_CAROUSEL));
    assert(gm_bar_bipolar == 0u && gm_bar_val == 64u && gm_bar_until > gm_now);
    assert(trk[3].p[P_PAN] == -39);                          /* first UP note is key 0 -> -39 */

    /* Cycle remaining modes DN, UPDN, RND, OFF via short taps; verify OFF resets pan & clears bar. */
    static const uint8_t EXPECT_PHR[4] = {PHR_DN, PHR_UPDN, PHR_RND, PHR_OFF};
    for (uint32_t m = 0; m < 4u; m++) {
        tap(B_ARP);
        assert(gm_ctl.arp_mode == ((m + 2u) % 5u));
        assert(gm_word_nsym == 1u && gm_word_syms[0] == (uint16_t)(EXPECT_PHR[m] - PHR_CAROUSEL));
        if (gm_ctl.arp_mode)
            assert(gm_bar_bipolar == 0u && gm_bar_val == 64u && gm_bar_until > gm_now);
        else
            assert(gm_bar_until == 0u && trk[3].p[P_PAN] == 0);
    }

    /* 2) Continuous stereo pan (-39..+39) across keys 0..26 + dry L/R RMS bias check. */
    static const uint32_t TEST_KEYS[3] = {0u, 13u, 26u};
    static const int16_t EXPECT_PAN[3] = {-39, 0, 39};
    for (uint32_t i = 0; i < 3u; i++) {
        /* Silence chorus/sends temporarily to verify pure track 3 dry stereo pan. */
        int16_t saved_chor = trk[3].p[P_CHOR];
        web_keys(0);
        tap(B_HOME);
        play_ms(120);
        trk[3].p[P_CHOR] = 0;
        web_keys(1u << TEST_KEYS[i]);
        play_ms(20);
        tap(B_ARP);                                          /* UP on single held key */
        assert(trk[3].p[P_PAN] == EXPECT_PAN[i]);
        /* Silence the held hand key's track briefly and render track 3 arp voice alone. */
        int16_t saved_lvl = trk[TEST_KEYS[i] / 9u].p[P_LEVEL];
        trk[TEST_KEYS[i] / 9u].p[P_LEVEL] = 0;
        double sl = 0.0, sr = 0.0;
        for (uint32_t b = 0; b < 16u; b++) {
            web_render(128u);
            for (uint32_t j = 0; j < 128u; j++) {
                sl += (double)out_l[j] * (double)out_l[j];
                sr += (double)out_r[j] * (double)out_r[j];
            }
        }
        double rl = sqrt(sl), rr = sqrt(sr);
        assert(rl > 0.01 && rr > 0.01);
        if (EXPECT_PAN[i] < 0)
            assert(rl > rr * 1.8);                           /* -39 pan: ~+8 dB left bias */
        else if (EXPECT_PAN[i] > 0)
            assert(rr > rl * 1.8);                           /* +39 pan: ~+8 dB right bias */
        else
            assert(fabs(rl - rr) < (rl + rr) * 0.05);        /* center key 13: balanced */
        trk[TEST_KEYS[i] / 9u].p[P_LEVEL] = saved_lvl;
        trk[3].p[P_CHOR] = saved_chor;
    }

    /* 3) Hold-from-OFF (>= 350 ms): wakes arp in UP + 16th speed, no auto-repeat, release suppressed. */
    web_keys(0);
    tap(B_HOME);
    play_ms(40);
    web_keys((1u << 0) | (1u << 13) | (1u << 26));
    play_ms(40);
    assert(gm_ctl.arp_mode == 0u && gm_ctl.arp_fast == 0u);
    web_buttons(1u << B_ARP);
    play_ms(300);
    assert(gm_ctl.arp_mode == 0u && gm_ctl.arp_fast == 0u && !gm_arp_btn_held);
    play_ms(70);                                             /* 370 ms >= 350 ms: hold fires once */
    assert(gm_arp_btn_held == 1u && gm_ctl.arp_mode == 1u && gm_ctl.arp_fast == 1u);
    assert(gm_arp_prev != 0u && (trk[3].p[P_PAN] == -39 || trk[3].p[P_PAN] == 0));
    assert(gm_word_nsym == 1u && gm_word_syms[0] == (uint16_t)(PHR_UP - PHR_CAROUSEL));
    assert(gm_bar_bipolar == 0u && gm_bar_val == 127u && gm_bar_until > gm_now);
    play_ms(500);                                            /* keep holding: no auto-repeat */
    assert(gm_ctl.arp_mode == 1u && gm_ctl.arp_fast == 1u && gm_arp_btn_held == 1u);
    web_buttons(0);                                          /* release after hold: suppressed */
    play_ms(40);
    assert(gm_ctl.arp_mode == 1u && gm_ctl.arp_fast == 1u && !gm_arp_btn_down && !gm_arp_btn_held);

    /* Short tap -> DN (preserves 16th speed), then long-press -> toggles to 8th while preserving DN. */
    tap(B_ARP);
    assert(gm_ctl.arp_mode == 2u && gm_ctl.arp_fast == 1u && gm_bar_val == 127u);
    web_buttons(1u << B_ARP);
    play_ms(400);
    assert(gm_ctl.arp_mode == 2u && gm_ctl.arp_fast == 0u && gm_arp_btn_held == 1u);
    assert(gm_word_nsym == 1u && gm_word_syms[0] == (uint16_t)(PHR_DN - PHR_CAROUSEL));
    assert(gm_bar_bipolar == 0u && gm_bar_val == 64u);
    web_buttons(0);
    play_ms(40);
    assert(gm_ctl.arp_mode == 2u && gm_ctl.arp_fast == 0u);  /* release suppressed */

    /* 4) Exact 8 vs 16 steps/bar, ~60% gate length, and continuous pan sweep across chord. */
    uint32_t saved_ms = fm1_ms, saved_now = gm_now;
    gm_ctl.arp_mode = 1u;                                    /* UP over keys 0, 13, 26 */
    for (uint32_t fast = 0u; fast <= 1u; fast++) {
        gm_ctl.arp_fast = (uint8_t)fast;
        gm_arp_last = 0;
        /* Prime sub_last at t = 0 so the sweep starts cleanly on bar boundary. */
        fm1_ms = gm_now = 0u;
        gm_tempo_poll();
        uint32_t steps = 0, saw_l = 0, saw_c = 0, saw_r = 0;
        uint32_t expect_gate = fast ? 75u : 150u;            /* 60% of 125 ms / 250 ms at 120 BPM */
        for (uint32_t t = 1u; t <= 2000u; t++) {
            uint32_t prev_off = gm_arp_off;
            fm1_ms = gm_now = t;
            gm_tempo_poll();
            if (gm_arp_off != prev_off) {
                steps++;
                assert(gm_arp_off - t == expect_gate);
                if (trk[3].p[P_PAN] == -39) saw_l = 1;
                if (trk[3].p[P_PAN] == 0)   saw_c = 1;
                if (trk[3].p[P_PAN] == 39)  saw_r = 1;
            }
            if (gm_arp_prev && (int32_t)(t - gm_arp_off) >= 0)
                gm_arp_release();
        }
        assert(steps == (fast ? 16u : 8u));
        assert(saw_l && saw_c && saw_r);
    }

    /* 5) B_ARP LED: steady full in 8th mode vs 16th-grid full/mid pulse (8 rises/bar) in 16th mode. */
    uint8_t q = led_pos[panel.btn[B_ARP]];
    assert(q != 0xFFu);
    gm_ctl.arp_mode = 1u;
    gm_ctl.arp_fast = 0u;
    for (uint32_t t = 0u; t < 2000u; t++) {
        fm1_ms = t;
        gm_leds();
        int full = (fm1_led[q >> 3] >> (q & 7u)) & 1;
        int mid = (fm1_led_mid[q >> 3] >> (q & 7u)) & 1;
        assert(full == 1 && mid == 0);                       /* steady full in 8th mode */
    }
    gm_ctl.arp_fast = 1u;
    uint32_t led_rises = 0;
    int prev_full = -1;
    for (uint32_t t = 0u; t < 2000u; t++) {
        fm1_ms = t;
        gm_leds();
        int full = (fm1_led[q >> 3] >> (q & 7u)) & 1;
        int mid = (fm1_led_mid[q >> 3] >> (q & 7u)) & 1;
        assert(full ^ mid);                                  /* always lit, alternates full/mid */
        if (prev_full == 0 && full == 1)
            led_rises++;
        prev_full = full;
    }
    assert(led_rises + 1u == 8u);                            /* 8 full pulses per bar on 16th grid */

    fm1_ms = saved_ms;
    gm_now = saved_now;
    web_keys(0);

    /* 6) B_HOME resets arp_mode, arp_fast, button hold state, and trk[3]/trk[4] pan cleanly. */
    trk[3].p[P_PAN] = 39;
    trk[4].p[P_PAN] = -40;
    tap(B_HOME);
    assert(gm_ctl.arp_mode == 0u && gm_ctl.arp_fast == 0u);
    assert(!gm_arp_prev && !gm_arp_btn_down && !gm_arp_btn_held);
    assert(trk[3].p[P_PAN] == 0 && trk[4].p[P_PAN] == 0);
}

static void check_spatial_panning(void)
{
    /* 1) Wider -36/0/+36 keyboard zone pan in gm_apply_family. */
    tap(B_HOME);
    assert(trk[0].p[P_PAN] == -36 && trk[1].p[P_PAN] == 0 && trk[2].p[P_PAN] == 36);
    assert(trk[3].p[P_PAN] == 0 && trk[4].p[P_PAN] == 0);
    turn(EN_PRESET, 1);
    assert(trk[0].p[P_PAN] == -36 && trk[1].p[P_PAN] == 0 && trk[2].p[P_PAN] == 36);
    turn(EN_PRESET, -1);

    /* 2) Spatial gm_hit X-pan on left/center/right walls (use live slot gm[0] so B_HOME releases cleanly). */
    gm_shape_t *blob = &gm[0];
    memset(blob, 0, sizeof *blob);
    blob->live = 1;
    blob->note = 60;
    blob->vel = 100;
    blob->op = 255u << 8;
    blob->pvoice = 0;
    uint32_t now = fm1_ms + 1000u, budget;

    blob->x = 0;
    blob->hit = 0;
    gm_next_hit = 0;
    budget = 2;
    gm_hit(blob, now, &budget);
    assert(budget == 1u && trk[4].p[P_PAN] == -40);

    blob->x = GMX;
    blob->vel = 100;
    blob->hit = 0;
    gm_next_hit = 0;
    budget = 2;
    gm_hit(blob, now + 600u, &budget);
    assert(budget == 1u && trk[4].p[P_PAN] == 40);

    blob->x = GMX / 2;
    blob->vel = 100;
    blob->hit = 0;
    gm_next_hit = 0;
    budget = 2;
    gm_hit(blob, now + 1200u, &budget);
    assert(budget == 1u && trk[4].p[P_PAN] == 0);
    tap(B_HOME);

    /* Centered guard when SAVE hold_level >= 1 owns track 4. */
    trk[4].p[P_PAN] = -40;
    web_keys(1u << 0);
    play_ms(40);
    tap(B_SAVE);                                             /* hold_level 0 */
    tap(B_SAVE);                                             /* hold_level 1: centers trk[4] */
    assert(gm_ctl.hold_level == 1u && trk[4].p[P_PAN] == 0);
    web_keys(0);
    play_ms(40);
    blob = &gm[NS - 1u];
    memset(blob, 0, sizeof *blob);
    blob->live = 1;
    blob->x = 0;
    blob->note = 72;                                         /* distinct from frozen note */
    blob->vel = 100;
    blob->op = 255u << 8;
    blob->pvoice = 0;
    blob->hit = 0;
    gm_next_hit = 0;
    budget = 2;
    gm_hit(blob, fm1_ms + 1000u, &budget);
    assert(budget == 1u && trk[4].p[P_PAN] == 0);            /* guarded: stays centered */
    tap(B_HOME);

    /* 3) Spatial gm_collide X-pan for mixed-blob chords (+ arp_mode guard). */
    uint8_t saved_mood = gm_ctl.mood;
    gm_ctl.mood = 1u;                                        /* BOUNCE */
    for (uint32_t i = 0; i < NS; i++)
        gm[i].live = 0;
    uint32_t cnow = fm1_ms + 2000u;
    /* Left edge merge -> pan -36. */
    gm[0].live = 1; gm[0].paint = 0; gm[0].note = 60; gm[0].vel0 = 100; gm[0].rad = 220; gm[0].sc = 256; gm[0].op = 255u << 8; gm[0].life = 2000; gm[0].x = 0; gm[0].y = GMY / 2; gm[0].touch = 0;
    gm[1].live = 1; gm[1].paint = 1; gm[1].note = 64; gm[1].vel0 = 100; gm[1].rad = 220; gm[1].sc = 256; gm[1].op = 255u << 8; gm[1].life = 2000; gm[1].x = 0; gm[1].y = GMY / 2; gm[1].touch = 0;
    gm_collide(cnow);
    assert(trk[3].p[P_PAN] == -36);

    /* Right edge merge -> pan +36. */
    for (uint32_t i = 0; i < NS; i++)
        gm[i].live = 0;
    gm[0].live = 1; gm[0].paint = 0; gm[0].note = 60; gm[0].vel0 = 100; gm[0].rad = 220; gm[0].sc = 256; gm[0].op = 255u << 8; gm[0].life = 2000; gm[0].x = GMX; gm[0].y = GMY / 2; gm[0].touch = 0;
    gm[1].live = 1; gm[1].paint = 2; gm[1].note = 67; gm[1].vel0 = 100; gm[1].rad = 220; gm[1].sc = 256; gm[1].op = 255u << 8; gm[1].life = 2000; gm[1].x = GMX; gm[1].y = GMY / 2; gm[1].touch = 0;
    gm_collide(cnow);
    assert(trk[3].p[P_PAN] == 36);

    /* When arp_mode != 0, gm_collide must NOT overwrite trk[3].p[P_PAN]. */
    for (uint32_t i = 0; i < NS; i++)
        gm[i].live = 0;
    gm_ctl.arp_mode = 1u;
    trk[3].p[P_PAN] = -39;
    gm[0].live = 1; gm[0].paint = 1; gm[0].note = 62; gm[0].vel0 = 100; gm[0].rad = 220; gm[0].sc = 256; gm[0].op = 255u << 8; gm[0].life = 2000; gm[0].x = GMX; gm[0].y = GMY / 2; gm[0].touch = 0;
    gm[1].live = 1; gm[1].paint = 2; gm[1].note = 69; gm[1].vel0 = 100; gm[1].rad = 220; gm[1].sc = 256; gm[1].op = 255u << 8; gm[1].life = 2000; gm[1].x = GMX; gm[1].y = GMY / 2; gm[1].touch = 0;
    gm_collide(cnow);
    assert(trk[3].p[P_PAN] == -39);
    gm_ctl.mood = saved_mood;
    tap(B_HOME);
}

static void check_stereo_dsp(void)
{
    /* Stereo DSP in GeoMode (GEO_ON()): dual-tap chorus, ping-pong echo preserving chorus,
     * Hall decorrelated stereo, SPIN/SLOP/VOWEL/CRUNCH spread, kick mono, snare stereo wire air. */
    const double two_pi = 6.28318530717958647692;
    tap(B_HOME);
    while (gm_fx_mode) tap(B_FX);
    while (gm_ctl.space > 0) turn(EN_K2, -1);
    while (gm_ctl.space < 0) turn(EN_K2, 1);
    assert(GEO_ON());

    /* 1) Dual-tap chorus (gm_buses): stereo width + balanced L/R + mono-safe sum. */
    memset(cho_buf, 0, sizeof cho_buf);
    fx.cho_ph = 0;
    song.g[G_DMIX] = 0;
    song.g[G_CDEPTH] = 35;
    song.g[G_CRATE] = 30;
    trk[0].p[P_REV] = 0;
    double in_e = 0.0, mid_e = 0.0, side_e = 0.0, l_e = 0.0, r_e = 0.0;
    int32_t cho_in[CTL], zero[CTL] = {0}, wbuf[CTL];
    for (uint32_t blk = 0; blk < 1200u; blk++) {
        for (uint32_t i = 0; i < CTL; i++) {
            double t = (double)(blk * CTL + i) / (double)FS;
            double v = 0.40 * sin(two_pi * 220.0 * t) + 0.30 * sin(two_pi * 493.0 * t)
                     + 0.25 * sin(two_pi * 1175.0 * t) + 0.20 * sin(two_pi * 2630.0 * t);
            cho_in[i] = (int32_t)(v * 16000.0);
        }
        fx_buses(cho_in, zero, zero, wbuf, CTL);
        if (blk >= 60u) {
            for (uint32_t i = 0; i < CTL; i++) {
                double m = (double)wbuf[i], s = (double)wet_side[i];
                double l = m + s, r = m - s;
                in_e += (double)cho_in[i] * (double)cho_in[i];
                mid_e += m * m;
                side_e += s * s;
                l_e += l * l;
                r_e += r * r;
            }
        }
    }
    assert(sqrt(side_e / mid_e) > 0.25);                     /* genuine stereo width */
    assert(sqrt(mid_e / in_e) > 0.55);                       /* mono-safe sum (~1/sqrt(2), no inversion) */
    assert(sqrt(l_e / r_e) > 0.90 && sqrt(l_e / r_e) < 1.12);

    /* 2) Echo ping-pong: preserves underlying chorus side & widens L/R to ~4.33:1 (13:3). */
    memset(dly_buf, 0, sizeof dly_buf);
    echo_filled = echo_fade = 0;
    fx.dly_lp = 0;
    gm_bpm_pub = 120u;
    uint32_t gap = FS / 4u;
    int32_t imp[CTL] = {24000}, emid[CTL];
    for (uint32_t at = 0; at < 2u * gap + CTL; at += CTL) {
        memset(emid, 0, sizeof emid);
        for (uint32_t i = 0; i < CTL; i++)
            wet_side[i] = 100;                               /* pre-existing chorus side */
        gm_echo_block(imp, emid, CTL, 12000, 16000, 30000);
        imp[0] = 0;
        for (uint32_t i = 0; i < CTL; i++) {
            if (at + i == gap) {
                int32_t eside = wet_side[i] - 100;           /* chorus side preserved (+= not =) */
                int32_t el = emid[i] + eside, er = emid[i] - eside;
                assert(emid[i] > 0 && eside > 0 && el > er * 3);
                assert(abs((el + er) - 2 * emid[i]) <= 1);   /* exact mono sum */
            }
            if (at + i == 2u * gap) {
                int32_t eside = wet_side[i] - 100;
                int32_t el = emid[i] + eside, er = emid[i] - eside;
                assert(emid[i] > 0 && eside < 0 && er > el * 3);
            }
        }
    }

    /* 3) Hall decorrelated stereo (gm_rev_side + rev_room via fx_buses). */
    rev_clear();
    memset(cho_buf, 0, sizeof cho_buf);
    song.g[G_RTYPE] = 0;
    song.g[G_RSIZE] = 119;
    song.g[G_RDAMP] = 38;
    song.g[G_DMIX] = 0;
    trk[0].p[P_REV] = 127;
    mid_e = side_e = l_e = r_e = 0.0;
    double lr_dot = 0.0;
    int32_t rev_in[CTL];
    for (uint32_t blk = 0; blk < 400u; blk++) {
        for (uint32_t i = 0; i < CTL; i++) {
            double t = (double)(blk * CTL + i) / (double)FS;
            rev_in[i] = blk < 30u ? (int32_t)(24000.0 * (0.6 * sin(two_pi * 440.0 * t)
                                                       + 0.4 * sin(two_pi * 1318.0 * t))) : 0;
        }
        fx_buses(zero, zero, rev_in, wbuf, CTL);
        if (blk >= 60u) {
            for (uint32_t i = 0; i < CTL; i++) {
                double m = (double)wbuf[i], s = (double)wet_side[i];
                double l = m + s, r = m - s;
                mid_e += m * m;
                side_e += s * s;
                l_e += l * l;
                r_e += r * r;
                lr_dot += l * r;
            }
        }
    }
    double iacc = lr_dot / sqrt(l_e * r_e + 1.0);
    assert(mid_e > 1e6 && sqrt(side_e / mid_e) > 0.35);      /* wide stereo hall */
    assert(fabs(iacc) < 0.75);                               /* decorrelated L/R */
    assert(sqrt(l_e / r_e) > 0.80 && sqrt(l_e / r_e) < 1.25);
    trk[0].p[P_REV] = 0;
    rev_clear();

    /* 4) FX Modes stereo spread: SPIN (2), SLOP (3), VOWEL (5), CRUNCH (6). */
    static const uint8_t FX_MODES[4] = {2u, 3u, 5u, 6u};
    static const double MIN_SM[4] = {0.40, 0.25, 0.15, 0.08};
    gm_lfo_on = 0;
    gm_fx_int = 127;
    uint32_t saved_ms = fm1_ms;
    for (uint32_t mi = 0; mi < 4u; mi++) {
        gm_fx_mode = FX_MODES[mi];
        /* Settle FX share glide (~20 ms) with live input. */
        in_e = mid_e = side_e = l_e = r_e = 0.0;
        for (uint32_t blk = 0; blk < 280u; blk++) {
            fm1_ms = saved_ms + blk * 14u;                   /* walk across a full ~4 s vowel / LFO span */
            gm_fx_snapshot(CTL);
            if (gm_fx_mode == 5u)
                gm_fx_coef();
            for (uint32_t i = 0; i < CTL; i++) {
                uint32_t idx = blk * CTL + i;
                /* Rich harmonic saw pair (172 Hz + 258 Hz): smooth broadband coverage of F1/F2/F3. */
                double s1 = fmod((double)idx * (172.0 / (double)FS), 1.0) * 2.0 - 1.0;
                double s2 = fmod((double)idx * (258.0 / (double)FS), 1.0) * 2.0 - 1.0;
                int32_t x = (int32_t)((0.6 * s1 + 0.4 * s2) * 32000.0);
                int32_t l = x, r = x;
                gm_fx_process(&l, &r);
                if (blk >= 60u) {
                    double m = 0.5 * ((double)l + (double)r);
                    double s = 0.5 * ((double)l - (double)r);
                    in_e += (double)x * (double)x;
                    mid_e += m * m;
                    side_e += s * s;
                    l_e += (double)l * (double)l;
                    r_e += (double)r * (double)r;
                }
            }
        }
        if (gm_fx_mode == 5u)
            assert(memcmp(GM_VF2, gmfx.vf2r, sizeof GM_VF2) != 0 &&
                   memcmp(GM_VF3, gmfx.vf3r, sizeof GM_VF3) != 0);
        assert(sqrt(side_e / (mid_e + 1.0)) > MIN_SM[mi]);
        assert(sqrt(l_e / (r_e + 1.0)) > 0.70 && sqrt(l_e / (r_e + 1.0)) < 1.45);
        if (gm_fx_mode == 2u || gm_fx_mode == 6u)
            assert(sqrt(mid_e / in_e) > 0.50);               /* mono-compatible SPIN & CRUNCH */
    }
    /* Glide all FX shares cleanly back to 0. */
    gm_fx_mode = 0;
    gm_fx_snapshot(CTL);
    for (uint32_t i = 0; i < 2048u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
    }
    fm1_ms = saved_ms;

    /* 5) Kick dead-center mono + Snare centered body & stereo wire air + 0 Lissajous leak. */
    gm_kick_due = gm_snare_due = 0xFFFFFFFFu;
    gm_kick_on = gm_snare_on = 0;
    gm_kick_xfade = gm_snare_xfade = gmfx.sn_xfade_s = 0;
    gm_kick_trig = 1;
    int32_t kick_peak = 0;
    for (uint32_t i = 0; i < 3000u; i++) {
        int32_t k = gm_drum_sample(MASTER_FULL);
        if (abs(k) > kick_peak) kick_peak = abs(k);
        assert(gmfx.sn_side == 0);                           /* kick 100% dead-center mono */
    }
    assert(kick_peak > 4000);
    for (uint32_t i = 0; i < FS; i++)
        (void)gm_drum_sample(MASTER_FULL);

    gm_snare_trig = 1;
    mid_e = side_e = l_e = r_e = 0.0;
    double lp_m = 0.0, lp_s = 0.0, lp_me = 0.0, lp_se = 0.0;
    const double lp_a = 0.05;                                /* ~350 Hz lowpass to isolate snare body */
    int32_t sn_peak = 0;
    static double sn_mid_buf[4000];
    for (uint32_t i = 0; i < 4000u; i++) {
        int32_t m = gm_drum_sample(MASTER_FULL);
        int32_t s = gmfx.sn_side;
        int32_t l = m + s, r = m - s;
        assert(l + r == 2 * m);                              /* wire air cancels identically in mono */
        if (abs(l) > sn_peak) sn_peak = abs(l);
        sn_mid_buf[i] = (double)m;
        mid_e += (double)m * (double)m;
        side_e += (double)s * (double)s;
        l_e += (double)l * (double)l;
        r_e += (double)r * (double)r;
        lp_m += lp_a * ((double)m - lp_m);
        lp_s += lp_a * ((double)s - lp_s);
        lp_me += lp_m * lp_m;
        lp_se += lp_s * lp_s;
    }
    /* Snare -6 dB gain cut & >4 kHz hiss suppression (3.5 kHz wire LPF): peak ~23k (<30k), RMS ~4.8k (<7.5k). */
    double sn_rms = sqrt(mid_e / 4000.0);
    assert(sn_peak > 12000 && sn_peak < 30000);
    assert(sn_rms > 2500.0 && sn_rms < 7500.0);
    {
        /* Measure >4 kHz hiss fraction via 2nd-order Butterworth-ish HPF (2 cascaded 1-pole HPFs @ ~4 kHz). */
        double hp1 = 0.0, hp2 = 0.0, hi_e = 0.0;
        const double hp_a = 0.56;                            /* ~4 kHz 1-pole cutoff at 44.1 kHz */
        for (uint32_t i = 0; i < 4000u; i++) {
            double x = sn_mid_buf[i];
            hp1 += hp_a * (x - hp1);
            double u = x - hp1;
            hp2 += hp_a * (u - hp2);
            double h = u - hp2;
            hi_e += h * h;
        }
        assert(hi_e / mid_e < 0.08);                         /* >4 kHz hiss suppressed (< 8% energy, ~2.9% actual) */
    }
    assert(sqrt(side_e / mid_e) > 0.08);                     /* audible stereo wire air */
    assert(sqrt(l_e / r_e) > 0.85 && sqrt(l_e / r_e) < 1.18);
    assert(sqrt(lp_se / (lp_me + 1.0)) < 0.12);              /* low snare body stays centered */
    for (uint32_t i = 0; i < FS; i++)
        (void)gm_drum_sample(MASTER_FULL);
    assert(!gm_snare_on && !gm_snare_xfade && !gmfx.sn_xfade_s);

    /* Full mix_block snare stereo output + 0 Lissajous leak. */
    for (uint32_t w = 0; w < 100u; w++) {
        float tail = 0.0f;
        web_render(128u);
        for (uint32_t i = 0; i < 128u; i++) {
            float a = fabsf(out_l[i]) + fabsf(out_r[i]);
            if (a > tail) tail = a;
        }
        if (tail < 1e-6f)
            break;
    }
    for (uint32_t i = 0; i < LISS_N; i++)
        liss_lr[i][0] = liss_lr[i][1] = 0;
    gm_level_smooth = 0;
    gm_scope_lum = 0;
    gm_snare_trig = 1;
    double sn_diff_e = 0.0, sn_sum_e = 0.0;
    for (uint32_t b = 0; b < 40u; b++) {
        web_render(128u);
        for (uint32_t i = 0; i < 128u; i++) {
            double d = (double)out_l[i] - (double)out_r[i];
            double u = (double)out_l[i] + (double)out_r[i];
            sn_diff_e += d * d;
            sn_sum_e += u * u;
        }
    }
    gm_scope_draw();
    assert(sn_sum_e > 0.1 && sqrt(sn_diff_e / sn_sum_e) > 0.08);
    int32_t liss_peak = 0;
    for (uint32_t i = 0; i < LISS_N; i++) {
        int32_t a = abs((int)liss_lr[i][0]);
        int32_t b = abs((int)liss_lr[i][1]);
        if (a > liss_peak) liss_peak = a;
        if (b > liss_peak) liss_peak = b;
    }
    assert(liss_peak < 64 && gm_scope_lum == 0u);            /* 0 Lissajous leak from stereo snare */
    tap(B_HOME);
}

static void check_circle_of_fifths(void)
{
    static const int8_t CW_ROOTS[12]  = {-5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5, 0};
    static const int8_t CCW_ROOTS[12] = {5, -2, 3, -4, 1, 6, -1, 4, -3, 2, -5, 0};
    tap(B_HOME);
    gm_ctl.root = 0;
    gm_ctl.trans = 0;

    /* 12-step CW Circle of Fifths on EN_K4 in Major (scale 3): exact root & PHR_*_MAJ phrase. */
    gm_ctl.scale = 3u;
    for (uint32_t step = 0; step < 12u; step++) {
        turn(EN_K4, 1);
        assert(gm_ctl.root == CW_ROOTS[step]);
        uint32_t pc = (uint32_t)((gm_ctl.root + 12) % 12);
        uint32_t expect_phr = (uint32_t)PHR_C_MAJ + pc * 2u;
        assert(gm_word_nsym == 1u && gm_word_symbuf[0] == (uint16_t)(expect_phr - PHR_CAROUSEL));
    }
    assert(gm_ctl.root == 0);

    /* 12-step CCW Circle of Fifths on EN_K4 in Minor (scale 2): exact root & PHR_*_MIN phrase. */
    gm_ctl.scale = 2u;
    for (uint32_t step = 0; step < 12u; step++) {
        turn(EN_K4, -1);
        assert(gm_ctl.root == CCW_ROOTS[step]);
        uint32_t pc = (uint32_t)((gm_ctl.root + 12) % 12);
        uint32_t expect_phr = (uint32_t)PHR_C_MAJ + pc * 2u + 1u;
        assert(gm_word_nsym == 1u && gm_word_symbuf[0] == (uint16_t)(expect_phr - PHR_CAROUSEL));
    }
    assert(gm_ctl.root == 0);

    /* Multi-click jumps fold cleanly into -5..+6. */
    turn(EN_K4, 2);
    assert(gm_ctl.root == 2);                                /* C -> G -> D (+2) */
    turn(EN_K4, -3);
    assert(gm_ctl.root == 5);                                /* D -> G -> C -> F (+5) */
    turn(EN_K4, 1);
    assert(gm_ctl.root == 0);                                /* F -> C (0) */

    /* gm_retune_held(): 0 stuck notes across 3 held zone tracks + SAVE-frozen (hold_level 0 & 1). */
    gm_ctl.scale = 0u;
    uint32_t chord_mask = (1u << 0) | (1u << 10) | (1u << 20);
    web_keys(chord_mask);
    play_ms(60);
    assert(web_gate_count(0) == 1u && web_gate_count(1) == 1u && web_gate_count(2) == 1u);
    for (int i = 0; i < 6; i++) {
        turn(EN_K4, 1);
        assert(gm_key[0] == gm_note_key(0) && gm_key[10] == gm_note_key(10) && gm_key[20] == gm_note_key(20));
        assert(web_gate_count(0) == 1u && web_gate_count(1) == 1u && web_gate_count(2) == 1u);
    }
    /* Freeze into SAVE hold_level 0 (zone tracks), retune CW/CCW, then advance to hold_level 1 (track 4). */
    tap(B_SAVE);
    assert(gm_ctl.freeze && gm_ctl.hold_level == 0u);
    turn(EN_K4, 1);
    assert(gm_hold_note[0] == gm_note_key(0) && gm_hold_note[10] == gm_note_key(10) && gm_hold_note[20] == gm_note_key(20));
    assert(web_gate_count(0) == 1u && web_gate_count(1) == 1u && web_gate_count(2) == 1u && web_gate_count(4) == 0u);
    tap(B_SAVE);                                             /* hold_level 1: frozen chord moves to track 4 */
    web_keys(0);
    play_ms(60);
    assert(web_gate_count(0) == 0u && web_gate_count(1) == 0u && web_gate_count(2) == 0u && web_gate_count(4) == 3u);
    /* Hold a fresh hand key on zone 0 while track 4 holds the 3-note frozen chord, and retune both. */
    web_keys(1u << 2);
    play_ms(60);
    assert(web_gate_count(0) == 1u && web_gate_count(4) == 3u);
    for (int i = 0; i < 7; i++) {
        turn(EN_K4, -1);
        assert(gm_key[2] == gm_note_key(2));
        assert(gm_hold_note[0] == gm_note_key(0) && gm_hold_note[10] == gm_note_key(10) && gm_hold_note[20] == gm_note_key(20));
        assert(web_gate_count(0) == 1u && web_gate_count(1) == 0u && web_gate_count(2) == 0u && web_gate_count(4) == 3u);
    }
    assert(gm_ctl.root == 0);
    web_keys(0);
    play_ms(60);
    tap(B_HOME);
    play_ms(60);
    for (uint32_t t = 0; t < 5u; t++)
        assert(web_gate_count(t) == 0u);
}

static void check_scale_centering(void)
{
    tap(B_HOME);
    gm_ctl.root = 0;
    gm_ctl.trans = 0;
    uint32_t prev_mid = 0u;
    for (uint32_t sc = 0; sc < GM_NSCALE; sc++) {
        uint32_t len = GM_SCALE_LEN[sc];
        assert(len >= 5u && len <= 12u);
        assert(GM_SCALES[sc][0] == 0u);
        for (uint32_t j = 1u; j < len; j++)
            assert(GM_SCALES[sc][j] > GM_SCALES[sc][j - 1u] && GM_SCALES[sc][j] < 12u);

        gm_ctl.scale = (uint8_t)sc;
        uint32_t prev = 0u;
        for (uint32_t k = 0; k < 27u; k++) {
            uint32_t n = gm_note_key(k);
            if (k > 0u)
                assert(n > prev);                            /* strictly monotonic ascending */
            if (k % len == 0u)
                assert((n % 12u) == 0u);                     /* exact tonic root in C */
            prev = n;
        }
        uint32_t n0 = gm_note_key(0u), n13 = gm_note_key(13u), n26 = gm_note_key(26u);
        assert(n0 >= 24u && n0 <= 48u);
        assert(n13 >= 55u && n13 <= 63u);                    /* tight midrange centering around Middle C */
        assert(n26 <= 89u);                                  /* no shrill octave-7 top keys */
        if (sc > 0u)
            assert(abs((int)n13 - (int)prev_mid) <= 6);      /* smooth adjacent SCL transitions */
        prev_mid = n13;
    }
    /* Verify tonic invariance across non-zero root too (e.g. G = -5 -> pitch class 7). */
    gm_ctl.root = -5;
    for (uint32_t sc = 0; sc < GM_NSCALE; sc++) {
        gm_ctl.scale = (uint8_t)sc;
        uint32_t len = GM_SCALE_LEN[sc];
        for (uint32_t k = 0; k < 27u; k += len)
            assert((gm_note_key(k) % 12u) == 7u);
    }
    gm_ctl.scale = 0u;
    gm_ctl.root = 0;
    tap(B_HOME);
}

static double spin_sine_gain_db(int32_t a, int32_t share, double hz)
{
    const double two_pi = 6.28318530717958647692;
    const uint32_t warmup = 2048u, meas = 4096u;
    for (uint32_t s = 0; s < 6u; s++)
        gmfx.xp[0][s] = gmfx.yp[0][s] = 0;
    double in_e = 0.0, out_e = 0.0;
    for (uint32_t i = 0; i < warmup + meas; i++) {
        int32_t x = (int32_t)(sin(two_pi * hz * (double)i / (double)FS) * 16000.0);
        int32_t wet = gmfx_ph_chan(x, a, 0u);
        int32_t y = pf_mix(x, wet, share);
        if (i >= warmup) {
            in_e += (double)x * (double)x;
            out_e += (double)y * (double)y;
        }
    }
    return 10.0 * log10((out_e + 1e-9) / (in_e + 1e-9));
}

static void check_spin_phaser(void)
{
    const int32_t coefs[4] = {-16080, -14800, -13000, -10300};
    /* 1) Midrange notch contrast (130..3200 Hz) at default int=96 (>= 15 dB) & max int=127 (>= 35 dB). */
    const int32_t share_96 = 96 * 258, share_127 = 127 * 258;
    double prev_notch_hz = 0.0;
    for (uint32_t ci = 0; ci < 4u; ci++) {
        double max96 = -100.0, min96 = 100.0;
        double max127 = -100.0, min127 = 100.0, notch_hz = 0.0;
        for (uint32_t k = 0; k <= 160u; k++) {
            double hz = 130.0 * pow(3200.0 / 130.0, (double)k / 160.0);
            double g96 = spin_sine_gain_db(coefs[ci], share_96, hz);
            double g127 = spin_sine_gain_db(coefs[ci], share_127, hz);
            if (g96 > max96) max96 = g96;
            if (g96 < min96) min96 = g96;
            if (g127 > max127) max127 = g127;
            if (g127 < min127) {
                min127 = g127;
                notch_hz = hz;
            }
        }
        assert(max96 - min96 >= 15.0);
        assert(max127 - min127 >= 35.0);
        /* First notch (sweeping up from 110 Hz) moves monotonically upward across 130..900 Hz. */
        double first_hz = 0.0;
        for (uint32_t k = 0; k <= 120u; k++) {
            double hz = 110.0 * pow(1000.0 / 110.0, (double)k / 120.0);
            if (spin_sine_gain_db(coefs[ci], share_127, hz) < -10.0) {
                first_hz = hz;
                break;
            }
        }
        assert(first_hz > prev_notch_hz && notch_hz >= 130.0 && notch_hz <= 3200.0);
        prev_notch_hz = first_hz;
    }

    /* 2) Quadrature stereo spread (S/M >= 0.44), L/R balance, unity-ish loudness, mono safety. */
    static const uint8_t INTS[2] = {96u, 127u};
    gm_lfo_on = 0;
    gm_fx_mode = 2u;
    for (uint32_t ii = 0; ii < 2u; ii++) {
        gm_fx_int = INTS[ii];
        gmfx.ph_ph = 0u;
        double in_e = 0.0, mid_e = 0.0, side_e = 0.0, l_e = 0.0, r_e = 0.0;
        for (uint32_t blk = 0; blk < 2100u; blk++) {          /* ~3 s broadband saw pair (~2 full LFO cycles) */
            gm_fx_snapshot(CTL);
            for (uint32_t i = 0; i < CTL; i++) {
                uint32_t idx = blk * CTL + i;
                double s1 = fmod((double)idx * (172.0 / (double)FS), 1.0) * 2.0 - 1.0;
                double s2 = fmod((double)idx * (258.0 / (double)FS), 1.0) * 2.0 - 1.0;
                int32_t x = (int32_t)((0.6 * s1 + 0.4 * s2) * 24000.0);
                int32_t l = x, r = x;
                gm_fx_process(&l, &r);
                if (blk >= 60u) {
                    double m = 0.5 * ((double)l + (double)r);
                    double s = 0.5 * ((double)l - (double)r);
                    in_e += (double)x * (double)x;
                    mid_e += m * m;
                    side_e += s * s;
                    l_e += (double)l * (double)l;
                    r_e += (double)r * (double)r;
                }
            }
        }
        double sm = sqrt(side_e / (mid_e + 1.0));
        double lr = sqrt(l_e / (r_e + 1.0));
        double rms = sqrt(0.5 * (l_e + r_e) / (in_e + 1.0));
        double mono = sqrt(mid_e / (in_e + 1.0));
        assert(sm >= 0.44);
        assert(lr > 0.90 && lr < 1.12);
        assert(rms > 0.75 && rms < 1.25);
        assert(mono > 0.55);
    }

    /* 3) Exact decay to 0 on silence (no limit cycles) under full-scale impulse, square & DC. */
    for (uint32_t ci = 0; ci < 4u; ci++) {
        for (uint32_t pat = 0; pat < 3u; pat++) {
            for (uint32_t s = 0; s < 6u; s++)
                gmfx.xp[0][s] = gmfx.yp[0][s] = gmfx.xp[1][s] = gmfx.yp[1][s] = 0;
            for (uint32_t i = 0; i < 512u; i++) {
                int32_t x = (pat == 0u) ? (i == 0u ? 65534 : 0)
                          : (pat == 1u) ? ((i & 16u) ? 65534 : -65534)
                          : 65534;
                (void)gmfx_ph_chan(x, coefs[ci], 0u);
                (void)gmfx_ph_chan(-x, coefs[ci], 1u);
            }
            int32_t tail_l = 1, tail_r = 1;
            for (uint32_t i = 0; i < 40000u; i++) {
                tail_l = gmfx_ph_chan(0, coefs[ci], 0u);
                tail_r = gmfx_ph_chan(0, coefs[ci], 1u);
            }
            assert(tail_l == 0 && tail_r == 0);
            for (uint32_t s = 0; s < 6u; s++)
                assert(gmfx.xp[0][s] == 0 && gmfx.yp[0][s] == 0 &&
                       gmfx.xp[1][s] == 0 && gmfx.yp[1][s] == 0);
        }
    }

    /* 4) Fade-out clears allpass states via ph_clr, and LFO modulates ph_a cleanly. */
    gm_fx_mode = 2u;
    gm_fx_int = 96u;
    gm_lfo_on = 2u;
    uint32_t saved_ms = fm1_ms;
    int32_t min_pha = 32768, max_pha = 0;
    for (uint32_t blk = 0; blk < 200u; blk++) {
        fm1_ms = saved_ms + blk * 10u;
        gm_lfo_update();
        gm_fx_snapshot(CTL);
        for (uint32_t i = 0; i < CTL; i++) {
            int32_t l = 12000, r = 12000;
            gm_fx_process(&l, &r);
        }
        if (blk >= 30u) {
            if (gmfx.ph_a < min_pha) min_pha = gmfx.ph_a;
            if (gmfx.ph_a > max_pha) max_pha = gmfx.ph_a;
        }
    }
    assert(max_pha - min_pha > 16000);
    fm1_ms = saved_ms;
    gm_lfo_on = 0u;
    gm_fx_mode = 0u;
    gm_fx_snapshot(CTL);
    for (uint32_t i = 0; i < 2048u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
    }
    assert(gmfx.ph_a == 0 && gmfx.ph_clr == 1u);
    for (uint32_t s = 0; s < 6u; s++)
        assert(gmfx.xp[0][s] == 0 && gmfx.yp[0][s] == 0 &&
               gmfx.xp[1][s] == 0 && gmfx.yp[1][s] == 0);
}

static void check_dirty_and_stutter(void)
{
    const double two_pi = 6.28318530717958647692;
    uint32_t saved_ms = fm1_ms;

    /* 1) Beefy DIRTY (Mode 4): THD >= 20% on l=8000 441 Hz sine, 0 DC on silence, clean di_lp reset. */
    gm_lfo_on = 0u;
    gm_fx_mode = 4u;
    gm_fx_int = 127u;
    gm_fx_snapshot(CTL);
    for (uint32_t i = 0; i < 2048u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
        if (i >= 1024u)
            assert(l == 0 && r == 0);                        /* exact 0 DC on silence */
    }
    assert(gmfx.di_a == 32766 || gmfx.di_a == 32767 || gmfx.di_a == 32768);
    assert(gmfx.di_lp[0] == 0 && gmfx.di_lp[1] == 0);

    /* Exact 100-sample period (441 Hz at 44100 Hz) for zero-leakage harmonic DFT. */
    enum { DI_WARM = 1000, DI_N = 2000 };
    static double di_out[DI_N];
    int32_t di_pk = 0;
    for (uint32_t i = 0; i < DI_WARM + DI_N; i++) {
        if ((i % CTL) == 0u)
            gm_fx_snapshot(CTL);
        int32_t x = (int32_t)(sin(two_pi * 441.0 * (double)i / (double)FS) * 8000.0);
        int32_t l = x, r = x;
        gm_fx_process(&l, &r);
        assert(l == r);
        if (i >= DI_WARM) {
            di_out[i - DI_WARM] = (double)l;
            if (abs(l) > di_pk) di_pk = abs(l);
        }
    }
    assert(di_pk > 5000 && di_pk < LIM_T);
    double hmag[16] = {0.0};
    for (uint32_t h = 1u; h <= 15u; h++) {
        double re = 0.0, im = 0.0;
        for (uint32_t i = 0; i < DI_N; i++) {
            double ang = two_pi * (double)h * (double)i / 100.0;
            re += di_out[i] * cos(ang);
            im += di_out[i] * sin(ang);
        }
        hmag[h] = sqrt(re * re + im * im) * 2.0 / (double)DI_N;
    }
    double harm_e = 0.0;
    for (uint32_t h = 2u; h <= 15u; h++)
        harm_e += hmag[h] * hmag[h];
    double thd = sqrt(harm_e) / (hmag[1] + 1e-9);
    assert(thd >= 0.20);                                     /* beefy overdrive: ~30% THD */
    assert(hmag[2] / hmag[1] >= 0.04 && hmag[3] / hmag[1] >= 0.15);   /* asymmetric even + odd harmonics */

    /* Fade out DIRTY -> clean di_lp reset & di_clr == 1. */
    gm_fx_mode = 0u;
    gm_fx_snapshot(CTL);
    for (uint32_t i = 0; i < 2048u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
    }
    assert(gmfx.di_a == 0 && gmfx.di_clr == 1u && gmfx.di_lp[0] == 0 && gmfx.di_lp[1] == 0);

    /* 2) 6-speed quantized STUTTER (Mode 7): 0 = exact dry even with LFO, 6 bar-locked tiers,
     *    clickless tier switching, and LFO depth breathing. */
    gm_fx_mode = 7u;
    gm_fx_int = 0u;
    gm_lfo_on = 4u;
    gm_bpm_pub = 120u;
    gm_fx_snapshot(CTL);
    for (uint32_t i = 0; i < 2048u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
    }
    assert(gmfx.st_a == 0 && !gmfx_busy());
    for (uint32_t b = 0; b < 16u; b++) {
        fm1_ms = saved_ms + b * 10u;
        gm_lfo_update();
        gm_fx_snapshot(CTL);
        assert(!gmfx_busy() && gmfx.fx_kt == 0);
        for (uint32_t i = 0; i < CTL; i++) {
            int32_t x = (int32_t)(sin(two_pi * 330.0 * (double)(b * CTL + i) / (double)FS) * 18000.0);
            int32_t l = x, r = -x;
            gm_fx_process(&l, &r);
            assert(l == x && r == -x);                       /* exact dry passthrough */
        }
    }

    /* Verify all 6 bar-locked speed tiers (1, 2, 4, 8, 16, 32 cyc/bar) at 120, 40, and 240 BPM. */
    gm_lfo_on = 0u;
    static const uint8_t TIER_LO[6] = {1u, 22u, 43u, 64u, 86u, 107u};
    static const uint8_t TIER_HI[6] = {21u, 42u, 63u, 85u, 106u, 127u};
    static const uint32_t STEP_120[6] = {88200u, 44100u, 22050u, 11025u, 5512u, 2756u};
    static const uint32_t STEP_40[6]  = {264600u, 132300u, 66150u, 33075u, 16537u, 8268u};
    static const uint32_t STEP_240[6] = {44100u, 22050u, 11025u, 5512u, 2756u, 1378u};
    for (uint32_t t = 0; t < 6u; t++) {
        gm_bpm_pub = 120u;
        gm_fx_int = TIER_LO[t]; gm_fx_snapshot(CTL);
        assert(gmfx.fx_kt == 32768 && gmfx.fx_step == STEP_120[t]);
        gm_fx_int = TIER_HI[t]; gm_fx_snapshot(CTL);
        assert(gmfx.fx_kt == 32768 && gmfx.fx_step == STEP_120[t]);

        gm_bpm_pub = 40u;
        gm_fx_int = TIER_LO[t]; gm_fx_snapshot(CTL);
        assert(gmfx.fx_step == STEP_40[t]);

        gm_bpm_pub = 240u;
        gm_fx_int = TIER_HI[t]; gm_fx_snapshot(CTL);
        assert(gmfx.fx_step == STEP_240[t] && gmfx.fx_step >= 64u);
    }
    gm_bpm_pub = 120u;

    /* Clickless rapid switching across all 6 tiers on a continuous 220 Hz sine (natural slope ~502). */
    int32_t prev = 0, max_step = 0;
    uint64_t sidx = 0;
    for (uint32_t t = 0; t < 12u; t++) {
        gm_fx_int = TIER_LO[t % 6u];
        for (uint32_t b = 0; b < 40u; b++) {
            fm1_ms = saved_ms + (uint32_t)(sidx * 1000u / FS);
            gm_fx_snapshot(CTL);
            for (uint32_t i = 0; i < CTL; i++, sidx++) {
                int32_t x = (int32_t)(sin(two_pi * 220.0 * (double)sidx / (double)FS) * 16000.0);
                int32_t l = x, r = x;
                gm_fx_process(&l, &r);
                if (sidx > 200u) {
                    int32_t d = abs(l - prev);
                    if (d > max_step) max_step = d;
                }
                prev = l;
            }
        }
    }
    assert(max_step < 1200);

    /* LFO depth breathing: st_a sweeps ~25%..100% while fx_step stays locked to Knob 1's tier. */
    gm_fx_int = 64u;
    gm_lfo_on = 4u;
    int32_t min_sta = 32768, max_sta = 0;
    for (uint32_t b = 0; b < 250u; b++) {
        fm1_ms = saved_ms + b * 4u;
        gm_lfo_update();
        gm_fx_snapshot(CTL);
        assert(gmfx.fx_step == STEP_120[3]);
        for (uint32_t i = 0; i < CTL; i++) {
            int32_t l = 8000, r = 8000;
            gm_fx_process(&l, &r);
        }
        if (b >= 20u) {
            if (gmfx.st_a < min_sta) min_sta = gmfx.st_a;
            if (gmfx.st_a > max_sta) max_sta = gmfx.st_a;
        }
    }
    assert(min_sta <= 9200 && max_sta >= 31500);

    fm1_ms = saved_ms;
    gm_lfo_on = 0u;
    gm_fx_mode = 0u;
    gm_fx_int = 96u;
    gm_fx_snapshot(CTL);
    for (uint32_t i = 0; i < 2048u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
    }
    assert(gmfx.st_a == 0 && gmfx.st_step == 0u && gmfx.st_env == 32768 && !gmfx_busy());
}

static void check_new_fx_modes(void)
{
    const double two_pi = 6.28318530717958647692;
    uint32_t saved_ms = fm1_ms;

    /* 1) New FX glyphs (SIGN_FOLD, SIGN_JET, SIGN_LOFI), CA Rules 105/60/22, and lengthened ENV SHORT. */
    assert(GM_CA_RULE[8] == 105u && GM_CA_RULE[9] == 60u && GM_CA_RULE[10] == 22u);
    {
        const uint16_t signs[4] = {SIGN_RING, SIGN_FOLD, SIGN_JET, SIGN_LOFI};
        for (uint32_t i = 0; i < 4u; i++) {
            uint16_t gi = (uint16_t)(signs[i] - PHR_CAROUSEL);
            uint32_t bits = 0;
            for (uint32_t r = 0; r < 9u; r++)
                bits |= GM_GLYPHS[gi][r];
            assert(bits != 0u);
            for (uint32_t j = i + 1u; j < 4u; j++) {
                uint16_t gj = (uint16_t)(signs[j] - PHR_CAROUSEL);
                assert(memcmp(GM_GLYPHS[gi], GM_GLYPHS[gj], sizeof GM_GLYPHS[0]) != 0);
            }
        }
    }
    /* Slightly lengthened ENV SHORT: Analog brief DEC/REL bumped +4, FM6 GM_ENV_MEG[1] == -60. */
    assert(GM_ENV_MEG[1] == -60);
    assert(GM_FAMILIES[0].brief[0] == 28u && GM_FAMILIES[0].brief[2] == 44u);   /* ROUND */
    assert(GM_FAMILIES[1].brief[0] == 59u && GM_FAMILIES[1].brief[2] == 59u);   /* PLUCK */
    tap(B_HOME);
    while (gm_ctl.env_mode) tap(B_ENV);
    tap(B_ENV);                                              /* ENV SHORT (mode 1) */
    assert(gm_ctl.env_mode == 1u);
    assert(trk[0].p[P_DEC] == GM_FAMILIES[gm_ctl.family].brief[0] &&
           trk[0].p[P_REL] == GM_FAMILIES[gm_ctl.family].brief[2]);
    while (GM_FAMILIES[gm_ctl.family].engine != ENGI_FM6)
        turn(EN_PRESET, 1);
    assert(trk[0].p[P_E4] == -60);
    tap(B_HOME);

    /* 2) Mode 9 WAVEFOLD: pure odd Buchla harmonics, 0 DC, clean wf_lp reset. */
    gm_lfo_on = 0u;
    gm_fx_mode = 9u;
    gm_fx_int = 127u;
    gm_fx_snapshot(CTL);
    for (uint32_t i = 0; i < 2048u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
        if (i >= 1024u)
            assert(l == 0 && r == 0);
    }
    assert(gmfx.wf_lp[0] == 0 && gmfx.wf_lp[1] == 0);

    enum { WF_WARM = 1000, WF_N = 2000 };
    static double wf_out[WF_N];
    double wf_sum = 0.0;
    int32_t wf_pk = 0;
    for (uint32_t i = 0; i < WF_WARM + WF_N; i++) {
        if ((i % CTL) == 0u)
            gm_fx_snapshot(CTL);
        int32_t x = (int32_t)(sin(two_pi * 441.0 * (double)i / (double)FS) * 8000.0);
        int32_t l = x, r = x;
        gm_fx_process(&l, &r);
        if (i >= WF_WARM) {
            wf_out[i - WF_WARM] = (double)l;
            wf_sum += (double)l;
            if (abs(l) > wf_pk) wf_pk = abs(l);
        }
    }
    assert(wf_pk > 4000 && wf_pk < LIM_T);
    assert(fabs(wf_sum / (double)WF_N) < 5.0);               /* 0 DC */
    double wh[10] = {0.0};
    for (uint32_t h = 1u; h <= 9u; h++) {
        double re = 0.0, im = 0.0;
        for (uint32_t i = 0; i < WF_N; i++) {
            double ang = two_pi * (double)h * (double)i / 100.0;
            re += wf_out[i] * cos(ang);
            im += wf_out[i] * sin(ang);
        }
        wh[h] = sqrt(re * re + im * im) * 2.0 / (double)WF_N;
    }
    assert(wh[3] / wh[1] > 0.50 && wh[5] / wh[1] > 0.20);    /* rich odd Buchla harmonics */
    assert(wh[2] / wh[1] < 0.01 && wh[4] / wh[1] < 0.01);    /* symmetric: negligible even harmonics */
    /* Decay to exact 0 on silence while still active, then fade out. */
    for (uint32_t i = 0; i < 256u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
    }
    assert(gmfx.wf_lp[0] == 0 && gmfx.wf_lp[1] == 0);
    gm_fx_mode = 0u;
    gm_fx_snapshot(CTL);
    for (uint32_t i = 0; i < 2048u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
    }
    assert(gmfx.wf_a == 0 && gmfx.wf_clr == 1u && gmfx.wf_lp[0] == 0 && gmfx.wf_lp[1] == 0);

    /* 3) Mode 10 JET stereo flanger: deep comb contrast, wide stereo S/M, exact 0 decay. */
    memset(gm_fl_buf, 0, sizeof gm_fl_buf);
    {
        /* Fixed 1.0 ms (44 smp) comb: peak @ 1 kHz vs deep notch @ 500 Hz -> >= 40 dB contrast. */
        double pk_e = 0.0, nt_e = 0.0;
        uint32_t fw = 0u;
        for (uint32_t i = 0; i < 6000u; i++, fw++) {
            int32_t x = (int32_t)(sin(two_pi * 1000.0 * (double)i / (double)FS) * 12000.0);
            int32_t y = gmfx_fl_chan(x, 44 << 8, fw, 0u);
            if (i >= 2000u) pk_e += (double)y * (double)y;
        }
        memset(gm_fl_buf, 0, sizeof gm_fl_buf);
        fw = 0u;
        for (uint32_t i = 0; i < 6000u; i++, fw++) {
            int32_t x = (int32_t)(sin(two_pi * 500.0 * (double)i / (double)FS) * 12000.0);
            int32_t y = gmfx_fl_chan(x, 44 << 8, fw, 0u);
            if (i >= 2000u) nt_e += (double)y * (double)y;
        }
        double contrast_db = 10.0 * log10((pk_e + 1e-9) / (nt_e + 1e-9));
        assert(contrast_db >= 40.0);
    }
    /* Live quadrature stereo jet sweep on broadband signal (~3 s). */
    memset(gm_fl_buf, 0, sizeof gm_fl_buf);
    gmfx.fl_ph = 0u;
    gmfx.fl_w = 0u;
    gm_fx_mode = 10u;
    gm_fx_int = 127u;
    {
        double in_e = 0.0, mid_e = 0.0, side_e = 0.0, l_e = 0.0, r_e = 0.0;
        int32_t nz = 0x12345679;
        for (uint32_t b = 0; b < 2100u; b++) {
            gm_fx_snapshot(CTL);
            for (uint32_t i = 0; i < CTL; i++) {
                int32_t x = ((int32_t)(noise32(&nz) >> 17) - 16384);
                int32_t l = x, r = x;
                gm_fx_process(&l, &r);
                if (b >= 60u) {
                    double m = 0.5 * ((double)l + (double)r);
                    double s = 0.5 * ((double)l - (double)r);
                    in_e += (double)x * (double)x;
                    mid_e += m * m;
                    side_e += s * s;
                    l_e += (double)l * (double)l;
                    r_e += (double)r * (double)r;
                }
            }
        }
        double sm = sqrt(side_e / (mid_e + 1.0));
        double lr = sqrt(l_e / (r_e + 1.0));
        double rms = sqrt(0.5 * (l_e + r_e) / (in_e + 1.0));
        assert(sm > 0.45 && lr > 0.85 && lr < 1.18 && rms > 0.65 && rms < 1.35);
    }
    /* Exact 0 decay on silence while active (no limit cycle), then clean fade-out. */
    for (uint32_t i = 0; i < 40000u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
        if (i == 39999u)
            assert(l == 0 && r == 0);
    }
    for (uint32_t k = 0; k < 512u; k++)
        assert(gm_fl_buf[0][k] == 0 && gm_fl_buf[1][k] == 0);
    gm_fx_mode = 0u;
    gm_fx_snapshot(CTL);
    for (uint32_t i = 0; i < 2048u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
    }
    assert(gmfx.fl_a == 0 && gmfx.fl_clr == 1u && gmfx.fl_w == 0u && !gmfx_busy());

    /* 4) Mode 11 LOFI: exact 0 when dry, AM bandpass, turntable wow, subtle stereo crackle. */
    gm_fx_mode = 11u;
    gm_fx_int = 0u;
    gm_fx_snapshot(CTL);
    assert(!gmfx_busy() && gmfx.lf_a == 0);
    for (uint32_t i = 0; i < 1024u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
        assert(l == 0 && r == 0);                            /* exact 0 when dry (no dust ticks) */
    }
    /* Bandpass frequency response via gmfx_lf_chan: 1 kHz passes, 100 Hz & 8 kHz attenuated >= 8-10 dB. */
    {
        static const double FREQS[3] = {100.0, 1000.0, 8000.0};
        double gain_db[3];
        for (uint32_t fi = 0; fi < 3u; fi++) {
            gmfx.lf_hp[0][0] = gmfx.lf_hp[0][1] = gmfx.lf_lp[0][0] = gmfx.lf_lp[0][1] = 0;
            double in_e = 0.0, out_e = 0.0;
            for (uint32_t i = 0; i < 6000u; i++) {
                int32_t x = (int32_t)(sin(two_pi * FREQS[fi] * (double)i / (double)FS) * 10000.0);
                int32_t y = gmfx_lf_chan(x, 0u);
                if (i >= 2000u) {
                    in_e += (double)x * (double)x;
                    out_e += (double)y * (double)y;
                }
            }
            gain_db[fi] = 10.0 * log10((out_e + 1e-9) / (in_e + 1e-9));
        }
        assert(gain_db[1] > -2.0 && gain_db[1] < 3.0);       /* 1 kHz passband */
        assert(gain_db[0] < gain_db[1] - 10.0);              /* 100 Hz HPF rolloff (~-14 dB) */
        assert(gain_db[2] < gain_db[1] - 8.0);               /* 8 kHz LPF rolloff (~-11 dB) */
    }
    /* Turntable wow: 1 kHz sine through active LOFI shows smooth pitch wobble (~+/-2.2 Hz). */
    gm_fx_int = 127u;
    gmfx.lf_ph = 0u;
    gm_fx_snapshot(CTL);
    {
        double min_hz = 1e9, max_hz = 0.0;
        int32_t prev_s = 0;
        double last_zc = -1.0;
        double sum_p = 0.0;
        uint32_t cnt_p = 0u;
        for (uint32_t i = 0; i < (uint32_t)(FS * 2u); i++) {
            if ((i % CTL) == 0u)
                gm_fx_snapshot(CTL);
            int32_t x = (int32_t)(sin(two_pi * 1000.0 * (double)i / (double)FS) * 12000.0);
            int32_t l = x, r = x;
            gm_fx_process(&l, &r);
            if (i > 4000u && prev_s <= 0 && l > 0) {
                double frac = (double)(-prev_s) / (double)(l - prev_s);
                double zc = (double)(i - 1u) + frac;
                if (last_zc > 0.0) {
                    sum_p += (zc - last_zc);
                    cnt_p++;
                    if (cnt_p == 40u) {                      /* 40 ms window (~40 cycles of 1 kHz) */
                        double hz = (double)FS / (sum_p / (double)cnt_p);
                        if (hz < min_hz) min_hz = hz;
                        if (hz > max_hz) max_hz = hz;
                        sum_p = 0.0;
                        cnt_p = 0u;
                    }
                }
                last_zc = zc;
            }
            prev_s = l;
        }
        assert(min_hz > 990.0 && max_hz < 1010.0);
        assert(max_hz - min_hz >= 2.0);                      /* measurable turntable wow (~4.5 Hz) */
    }
    /* Subtle stereo vinyl crackle on silence (active LOFI): sparse ticks, subtle peak, ~0 DC. */
    memset(gm_vb_buf, 0, sizeof gm_vb_buf);
    gmfx.lf_hp[0][0] = gmfx.lf_hp[0][1] = gmfx.lf_hp[1][0] = gmfx.lf_hp[1][1] = 0;
    gmfx.lf_lp[0][0] = gmfx.lf_lp[0][1] = gmfx.lf_lp[1][0] = gmfx.lf_lp[1][1] = 0;
    gmfx.lf_pop[0] = gmfx.lf_pop[1] = 0;
    {
        int32_t cr_pk = 0;
        double sum_l = 0.0, side_e = 0.0;
        uint32_t ticks = 0u, cool = 0u;
        const uint32_t N = (uint32_t)(FS * 2u);
        for (uint32_t i = 0; i < N; i++) {
            if ((i % CTL) == 0u)
                gm_fx_snapshot(CTL);
            int32_t l = 0, r = 0;
            gm_fx_process(&l, &r);
            int32_t al = abs(l), ar = abs(r), a = al > ar ? al : ar;
            if (a > cr_pk) cr_pk = a;
            sum_l += (double)l;
            side_e += (double)(l - r) * (double)(l - r);
            if (a > 120 && !cool) {
                ticks++;
                cool = 64u;
            } else if (cool) {
                cool--;
            }
        }
        assert(ticks >= 4u && ticks <= 80u);                 /* sparse (~21 expected in 2 s) */
        assert(cr_pk >= 150 && cr_pk <= 1200);               /* subtle dust ticks (~-36 dBFS) */
        assert(fabs(sum_l / (double)N) < 2.0);               /* dipole ticks carry ~0 DC */
        assert(side_e > 1e5);                                /* stereo L/R crackle */
    }
    /* Fade out LOFI -> lf_clr == 1 and all filter/pop states zeroed. */
    gm_fx_mode = 0u;
    gm_fx_int = 96u;
    gm_fx_snapshot(CTL);
    for (uint32_t i = 0; i < 2048u; i++) {
        int32_t l = 0, r = 0;
        gm_fx_process(&l, &r);
    }
    assert(gmfx.lf_a == 0 && gmfx.lf_clr == 1u && !gmfx_busy());
    assert(!gmfx.lf_hp[0][0] && !gmfx.lf_hp[0][1] && !gmfx.lf_hp[1][0] && !gmfx.lf_hp[1][1]);
    assert(!gmfx.lf_lp[0][0] && !gmfx.lf_lp[0][1] && !gmfx.lf_lp[1][0] && !gmfx.lf_lp[1][1]);
    assert(!gmfx.lf_pop[0] && !gmfx.lf_pop[1]);
    fm1_ms = saved_ms;
}

static void check_paint_row_pruning(void)
{
    /* Verify gm_paint() row_shapes pruning + gm_was_any + gap=0 blits leave 0 stale pixels
     * when shapes move out of a row or disappear, both with CA OFF and CA ON. */
    static uint16_t ref_fb[240u * 232u];
    tap(B_HOME);
    while (gm_fx_mode) tap(B_FX);
    play_ms(1800);                                           /* let word/bar/scope expire */
    gm_scope_lum = 0u;
    gm_scope_prev_lum = 0u;
    gm_sc_y1 = gm_sc_p_y1 = -1;
    gm_dirty_all = 1u;
    gm_paint();

    for (uint32_t mode = 0u; mode < 2u; mode++) {
        if (mode == 1u) {
            gm_fx_mode = 1u;
            gm_ca_fill(1u);
            gm_word_until = 0u;
            gm_bar_until = 0u;
            gm_dirty_all = 1u;
            gm_paint();
        }
        /* Capture clean background across rows 0..231 (above bottom bar/ticker). */
        memcpy(ref_fb, web_fb, sizeof ref_fb);

        /* Spawn a live square shape in upper rows (y_px ~ 32..64 -> rows 8..16). */
        gm_shape_t *sh = &gm[0];
        memset(sh, 0, sizeof *sh);
        sh->live = 1u;
        sh->nv = 4u;
        sh->x = 120 * (int32_t)UPS;
        sh->y = 48 * (int32_t)UPS;
        sh->v[0][0] = -16 * (int32_t)UPS; sh->v[0][1] = -16 * (int32_t)UPS;
        sh->v[1][0] =  16 * (int32_t)UPS; sh->v[1][1] = -16 * (int32_t)UPS;
        sh->v[2][0] =  16 * (int32_t)UPS; sh->v[2][1] =  16 * (int32_t)UPS;
        sh->v[3][0] = -16 * (int32_t)UPS; sh->v[3][1] =  16 * (int32_t)UPS;
        sh->xmin = sh->x - 16 * (int32_t)UPS; sh->xmax = sh->x + 16 * (int32_t)UPS;
        sh->ymin = sh->y - 16 * (int32_t)UPS; sh->ymax = sh->y + 16 * (int32_t)UPS;
        sh->disp565 = 0xF800u;                               /* bright solid color */
        gm_tint[0] = (1u << 12) | (1u << 8) | 4u;
        gm_sigA[0] = 0x11111111u; gm_sigB[0] = 0x22222222u; gm_sigC[0] = 0x33333333u;
        gm_paint();

        uint32_t top_diff = 0u;
        for (uint32_t py = 28u; py < 68u; py++)
            for (uint32_t px = 96u; px < 144u; px++)
                if (web_fb[py * 240u + px] != ref_fb[py * 240u + px])
                    top_diff++;
        assert(top_diff > 400u);

        /* Move shape cleanly to disjoint lower rows (y_px ~ 152..184); departed upper rows must match ref_fb identically. */
        sh->y = 168 * (int32_t)UPS;
        sh->ymin = sh->y - 16 * (int32_t)UPS; sh->ymax = sh->y + 16 * (int32_t)UPS;
        gm_paint();

        for (uint32_t py = 0u; py < 120u; py++)
            for (uint32_t px = 0u; px < 240u; px++)
                assert(web_fb[py * 240u + px] == ref_fb[py * 240u + px]);

        uint32_t bot_diff = 0u;
        for (uint32_t py = 148u; py < 188u; py++)
            for (uint32_t px = 96u; px < 144u; px++)
                if (web_fb[py * 240u + px] != ref_fb[py * 240u + px])
                    bot_diff++;
        assert(bot_diff > 400u);

        /* Kill shape: entire 0..231 canvas must match ref_fb identically with 0 stale pixels. */
        sh->live = 0u;
        gm_paint();
        assert(memcmp(web_fb, ref_fb, sizeof ref_fb) == 0);
        assert(!gm_was_any);
    }
    gm_fx_mode = 0u;
    gm_ca_on = 0u;
    memset(gm_sig, 0, sizeof gm_sig);
    gm_dirty_all = 1u;
    tap(B_HOME);
}

int main(void)
{
    check_rules();
    check_echo();
    web_nor_erase();
    web_boot();
    check_neon_splash();
    play_ms(600);
    assert(gm_ctl.mood == 2 && !gm_ca_active() && gm_ctl.space == 0);
    assert(trk[0].p[P_PAN] < 0 && trk[1].p[P_PAN] == 0 && trk[2].p[P_PAN] > 0);
    check_weave();
    for (int i = 0; i < 8; i++) {
        tap(B_GLO);
        assert(gm_scheme_idx == (uint32_t)((i+1) % 8));
    }
    for (int i = 0; i < 11; i++) {
        tap(B_FX);
        assert(gm_ca_active() && gm_ca_rule == GM_CA_RULE[i]);
    }
    tap(B_FX);
    assert(!gm_ca_active());
    tap(B_LFO);
    assert(gm_lfo_on == 1u && gm_fx_mode == 2);
    turn(EN_K1, -40);
    assert(!gm_fx_int && !gmfx.ph_a);
    check_rule_preview();
    turn(EN_K2, -16);
    assert(trk[1].p[P_DLY] && !trk[1].p[P_REV]);
    turn(EN_K2, 16);
    assert(!trk[1].p[P_DLY] && !trk[1].p[P_REV]);
    turn(EN_K2, 16);
    assert(!trk[1].p[P_DLY] && trk[1].p[P_REV] == 127);
    turn(EN_ALGO, 1);
    assert(gm_ctl.mood == 3);
    turn(EN_K4, -1);
    assert(gm_ctl.root == 5 && gm_note_key(0) == GM_PBASE - 12 + 5);
    turn(EN_SELECT, 10);
    assert(gm_bpm_pub == 140);
    web_keys(3);
    play_ms(60);
    tap(B_OCTUP);
    assert(web_gate_count(0) == 2);
    tap(B_OCTDN);
    tap(B_SCL);
    tap(B_ENV);
    assert(gm_ctl.env_mode == 1 && gm_ctl.scale == 1);
    tap(B_ENV);
    tap(B_ENV);   /* Open, so even the marimba rings past the test's 60 ms wait. */
    for (int i = 0; i < GM_FAMILY_COUNT; i++) {
        turn(EN_PRESET, 1);
        assert(trk[0].engine == GM_FAMILIES[gm_ctl.family].engine);
        assert(trk[0].p[P_REV] == 127);
        assert(web_gate_count(0) == 2);
    }
    tap(B_SAVE);
    web_keys(0);
    play_ms(50);
    assert(web_gate_count(0) == 2 && !web_gate_count(4));
    turn(EN_K4, 1);
    assert(web_gate_count(0) == 2);
    tap(B_SAVE);
    assert(!web_gate_count(0) && trk[4].p[P_LEVEL] == 100);
    tap(B_SAVE);
    play_ms(210);  /* browser panel polls every 15 ms, 12 glide steps */
    assert(trk[4].p[P_LEVEL] == 88);
    tap(B_SAVE);
    play_ms(210);
    assert(trk[4].p[P_LEVEL] == 76);
    tap(B_SAVE);
    assert(!gm_ctl.freeze && !web_gate_count(4));
    web_keys(3);
    play_ms(60);
    tap(B_SAVE);
    tap(B_SAVE);
    web_keys(0);
    play_ms(50);
    assert(web_gate_count(4) == 2);
    tap(B_ARP);
    assert(gm_arp_prev && web_gate_count(3) && web_gate_count(4) == 2);
    tap(B_HOME);
    assert(!gm_arp_prev && !web_gate_count(4) && !web_gate_count(3));
    tap(B_REC);
    web_keys(1);
    play_ms(100);
    web_keys(0);
    play_ms(50);
    tap(B_REC);
    assert(gm_loop_state == 2 && gm_loop_n == 1);
    tap(B_PLAY);
    assert(gm_loop_state == 3);
    tap(B_EDIT);
    assert(gm_loop_state == 2 && gm_loop_n >= 9);
    turn(EN_SELECT, -10);
    play_ms(137);
    uint32_t loop_start = gm_loop_start, start = fm1_ms;
    tap(B_SEQ);
    uint32_t origin = gm_kick_origin;
    assert(origin - start <= 15 && gm_kick_on && gm_kick_due == origin + 500 && gm_snare_due == origin + 500);
    for (unsigned i = 2; i <= 5; i++) {
        tap(B_SEQ);
        assert(gm_ctl.seq_on == i % 5 && gm_kick_origin == origin);
        if (i == 2) assert(gm_kick_due == origin + 750 && gm_snare_due == origin + 1000);
        if (i == 3) assert(gm_kick_due == origin + 375 && gm_snare_due == origin + 500);
        if (i == 4) assert(gm_snare_due == origin + 1000);
    }
    assert(gm_kick_due == 0xFFFFFFFFu && gm_snare_due == 0xFFFFFFFFu && gm_loop_start == loop_start);
    play_ms(133);
    tap(B_SEQ);
    assert(gm_kick_origin != origin && gm_kick_on && gm_kick_due == gm_kick_origin + 500 && gm_snare_due == gm_kick_origin + 500);
    tap(B_HOME);
    tap(B_PLAY);
    assert(gm_ctl.auto_on);
    tap(B_HOME);
    assert(!gm_ctl.auto_on && !gm_loop_n && !gm_ctl.seq_on);
    check_bipolar_filter();
    check_ca_steady_color();
    check_ring_fx();
    check_new_presets();
    check_oct_isolation();
    check_drums();
    check_knob2_ghosting();
    check_lfo_speeds();
    check_stereo_arp_and_speed();
    check_spatial_panning();
    check_stereo_dsp();
    check_circle_of_fifths();
    check_scale_centering();
    check_spin_phaser();
    check_dirty_and_stutter();
    check_new_fx_modes();
    check_paint_row_pruning();
    check_stereo_scope();
    puts("GeoMusic panel, Weave, stereo scope, echo, 256 CA rules, bipolar filter, 12-mode FX (Ring sweep, Dirty, 6-speed Stutter, Wavefold, Jet, Lo-Fi), presets, OCT, drums, Hall ghosting, LFO speeds, stereo arp/speed, spatial pan, stereo DSP, Circle of Fifths, scale centering, 6-stage SPIN phaser and row-pruning paint passed");
    return 0;
}
