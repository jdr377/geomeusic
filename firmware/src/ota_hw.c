/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* The firmware side of ota.c (GEOMEUSIC_OTA): clock and watchdog, erases and writes only inside the
 * OTA area, the progress screen, the commit (record into RAM, core reset). The host test
 * (ota_test.c) provides its own. */
static uint32_t ota_now_ms(void) { return fm1_ms; }
static void ota_idle(void) { fm1_wdt_feed(); }
static int ota_in_area(uint32_t off, uint32_t n) { return FL_IN(off, n, OTA_AREA, OTA_AREA + OTA_AREA_LEN); }
static int ota_erase(uint32_t off)
{
    uint32_t took;
    if (!ota_in_area(off, 0x1000u) || (off & 0xFFFu))
        return -8;
    audio_silence();
    return fl_erase4k(off, &took);
}
static int ota_prog(uint32_t off, const void *p, uint32_t n)
{
    if (!ota_in_area(off, n))
        return -8;
    return fl_write(off, p, n);
}
static int ota_fread(uint32_t off, void *p, uint32_t n) { return st_read(off, p, n); }
static void ota_show(uint32_t step, int32_t code)
{
#if BOARD_SMK37   /* step 5 stays on screen while the loader writes the flash: say so */
    static const uint8_t STEP_PHRASE[] = {PHR_PACKAGE, PHR_PACKAGE, PHR_CHECK_HEAD, PHR_LOADER, PHR_CONFIRM, PHR_UPDATING___};
#else
    static const uint8_t STEP_PHRASE[] = {PHR_PACKAGE, PHR_PACKAGE, PHR_CHECK_HEAD, PHR_LOADER, PHR_CONFIRM, PHR_RESTART};
#endif
    char b[24];
    lcd_fill(0, 0, 240, 240, T_BG);
    geomode_stamp_phrase(PHR_UPDATE, 120, 104, 3u, T_TEXT);
    if (step < 9u) {
        if (step)
            geomode_stamp_phrase(STEP_PHRASE[step < 6u ? step : 0], 120, 158, 3u, T_THEME);
        return;
    }
    if (code == 1) {
        geomode_stamp_phrase(PHR_DRY_RUN_OK, 120, 158, 3u, T_THEME);
    } else {
        uint32_t k = 0, v = (uint32_t)-code;
        geomode_stamp_phrase(PHR_FAILED, 92, 158, 3u, T_THEME);
        str_cpy(b, "-", sizeof b);
        while (b[k])
            k++;
        if (v >= 10u)
            b[k++] = (char)('0' + v / 10u);
        b[k++] = (char)('0' + v % 10u);
        b[k] = 0;
        draw_text_box(128, 150, 80, &AF_S, b, T_THEME, 1);   /* the code stays a number: it is a value, not a word */
    }
    fm1_delay_ms(1500);
}

static void ota_commit(const uint8_t *parm)
{
    bootguard.pending = 0;                              /* intentional reset */
    usb_detach();
    fm1_delay_ms(30);
    fm1_enter_update(parm);                             /* record into RAM, core reset (fm1_sys.h) */
}
