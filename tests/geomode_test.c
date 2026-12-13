/* SPDX-License-Identifier: GPL-3.0-only
 * Exercise the toy through the same simulated panel and DMA as the browser. */
#include <assert.h>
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

static void check_rule_preview(void)
{
    uint32_t before[GH][GM_CA_WORDS], expected[GM_CA_WORDS];
    uint32_t head = gm_ca_head, rows = gm_ca_rows, tick = gm_ca_k;
    uint32_t bottom = gm_ca_srow(GH - 1u), parent = gm_ca_srow(GH - 2u);
    memcpy(before, gm_ca, sizeof before);
    gm_ca_step(before[parent], expected, 33u);
    web_enc(EN_K3, 3);
    gm_knobs();
    assert(gm_ca_rule == 33u && gm_ca_head == head && gm_ca_rows == rows && gm_ca_k == tick);
    for (uint32_t i = 0; i < GH; i++)
        assert(!memcmp(gm_ca[i], i == bottom ? expected : before[i], sizeof expected));

    gm_ca_step(gm_ca[bottom], expected, 33u);
    gm_ca_tick(gm_ca_due_ms(tick, gm_ctl.bpm * 6u));
    assert(gm_ca_rows == rows + 1 && gm_ca_srow(GH - 1u) == head);
    assert(!memcmp(gm_ca[head], expected, sizeof expected));

    /* A flat sheet can recover without flooding the ring with random rows. */
    for (uint32_t fill = 0; fill < 2; fill++) {
        memset(gm_ca[bottom], fill ? 255 : 0, sizeof expected);
        gm_ca[bottom][GM_CA_WORDS - 1u] &= GM_CA_MASK;
        for (uint32_t rule = 1; rule < 255; rule++) {
            web_enc(EN_K3, (int)rule - (int)gm_ca_rule);
            gm_knobs();
            assert(gm_ca[head][0] && gm_ca[head][0] != ~0u);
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
    /* Same point one lap later, rotated clockwise by a quarter turn. */
    assert(abs(l->x - GMX / 2 + y) < 6 && abs(l->y - GMY / 2 - x) < 6);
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

int main(void)
{
    check_rules();
    check_echo();
    web_nor_erase();
    web_boot();
    play_ms(600);
    assert(gm_ctl.mood == 2 && !gm_ca_active() && gm_ctl.space == 0);
    assert(trk[0].p[P_PAN] < 0 && trk[1].p[P_PAN] == 0 && trk[2].p[P_PAN] > 0);
    check_weave();
    for (int i = 0; i < 8; i++) {
        tap(B_GLO);
        assert(gm_scheme_idx == (uint32_t)((i+1) % 8));
    }
    for (int i = 0; i < 7; i++) {
        tap(B_FX);
        assert(gm_ca_active() && gm_ca_rule == GM_CA_RULE[i]);
    }
    tap(B_FX);
    assert(!gm_ca_active());
    tap(B_LFO);
    assert(gm_lfo_on && gm_fx_mode == 2);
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
    assert(gm_note_key(0) == GM_PBASE - 1);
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
    assert(origin - start <= 15 && gm_kick_on && gm_kick_due == origin + 500);
    for (unsigned i = 2; i <= 5; i++) {
        tap(B_SEQ);
        assert(gm_ctl.seq_on == i % 5 && gm_kick_origin == origin);
        if (i == 2) assert(gm_kick_due == origin + 750);
        if (i == 3) assert(gm_kick_due == origin + 375);
    }
    assert(gm_kick_due == 0xFFFFFFFFu && gm_loop_start == loop_start);
    play_ms(133);
    tap(B_SEQ);
    assert(gm_kick_origin != origin && gm_kick_on && gm_kick_due == gm_kick_origin + 500);
    tap(B_HOME);
    tap(B_PLAY);
    assert(gm_ctl.auto_on);
    tap(B_HOME);
    assert(!gm_ctl.auto_on && !gm_loop_n && !gm_ctl.seq_on);
    check_stereo_scope();
    puts("GeoMusic panel, Weave, stereo scope, echo and 256 cellular rules passed");
    return 0;
}
