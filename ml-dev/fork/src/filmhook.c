/* The film OS as a module (build_fork.sh --module): all that stays in
 * autoexec.bin. The film OS itself (filmroll.c, fos_*.c) is ML/modules/filmos.mo,
 * loaded after boot into Canon's memory, so it doesn't count against what the
 * camera can spare at power on (MEMORY.md).
 *
 * These are the three calls ML's core makes into the film OS. Each goes to
 * the module once it is loaded; without it (missing, failed to load, or ML
 * skipped loading modules after a crash) they answer as if there were no
 * film OS, so the camera still has Magic Lantern's own menu. */

#include <dryos.h>
#include <gui.h>
#include <bmp.h>
#ifdef FEATURE_FILMOS_MODULE
#include <module.h>
#endif
#include <property.h>
#include <fio-ml.h>
#include <notify_box.h>
#include <tasks.h>
#include <mem.h>
#include <propvalues.h>
#include "filmroll.h"

#ifdef CONFIG_EOSM
static inline int filmhook_battery_dead(void)
{
    return (battery_level_bars == 3) || (CURRENT_GUI_MODE == 35);
}
#else
static inline int filmhook_battery_dead(void) { return 0; }
#endif

volatile int filmroll_lv_af_result = -1;
volatile int filmroll_lv_af_result_ms = 0;
volatile int filmroll_lv_af_seq = 0;
volatile int filmroll_lv_af_len = 0;

PROP_HANDLER(PROP_LV_AF_RESULT)
{
    filmroll_lv_af_result = buf[0];
    filmroll_lv_af_len = (int) len;
    filmroll_lv_af_result_ms = get_ms_clock();
    filmroll_lv_af_seq++;
}

volatile unsigned int filmroll_afframe[32];
volatile int filmroll_afframe_len = 0;
volatile int filmroll_afframe_seq = 0;

volatile unsigned int filmroll_other_ev[16];
volatile int filmroll_other_n = 0;

volatile int filmroll_icu_keys_active = 0;
volatile int filmroll_icu_swallow_0_until = 0;
volatile int filmroll_lv_stop_seen = 0;
volatile int filmroll_boot_stage = 0;
volatile int filmroll_boot_curtain_done = 0;
volatile int filmroll_boot_curtain_stopped = 0;
volatile int filmroll_boot_t_disp = 0;
volatile int filmroll_boot_t_init = 0;
volatile int filmroll_boot_t_draw = 0;
volatile int filmroll_boot_init_flags = 0;
volatile int filmroll_boot_wipes = 0;
volatile int filmroll_boot_wipe_ms = 0;

#ifdef CONFIG_EOSM
extern thunk ErrCardForLVApp_handler;
#endif

int filmroll_is_lv_err_dialog(void)
{
#ifdef CONFIG_EOSM
    struct gui_task *current = gui_task_list.current;
    if (!current || !current->priv) return 0;
    struct dialog *dialog = current->priv;
    return (uintptr_t) dialog->handler == (uintptr_t) &ErrCardForLVApp_handler;
#else
    return 0;
#endif
}

PROP_HANDLER(PROP_LV_AFFRAME)
{
    int n = (int) len;
    if (n > (int) sizeof(filmroll_afframe)) n = (int) sizeof(filmroll_afframe);
    if (n > 0)
    {
        memcpy((void *) filmroll_afframe, buf, n);
        filmroll_afframe_len = n;
        filmroll_afframe_seq++;
    }
}

#ifdef FEATURE_FILMOS_MODULE
/* defined in the module (filmroll.c); 0 until it is loaded */
static int (*filmos_key_used)(struct event *event) = MODULE_FUNCTION(filmos_key_used);
static int (*filmos_menu_open)(void)               = MODULE_FUNCTION(filmos_menu_open);
static int (*filmos_overlays)(void)                = MODULE_FUNCTION(filmos_overlays);

int handle_filmroll_keys(struct event *event)
{
    return filmos_key_used(event) ? 0 : 1;
}

int filmroll_menu_requested()
{
    return filmos_menu_open();
}

int filmroll_overlays_active()
{
    if (!filmroll_boot_curtain_done)
        return 1;
    return filmos_overlays();
}
#endif

/* Without the module the camera would just show Magic Lantern's own menu,
 * and nothing says why (#46). Once ML has had time to load its modules, say
 * so on the screen, and in ML/FILMROLL.LOG. ML's module task (module.c):
 * with "Disable all modules" on, it only lists the modules; after a power
 * off that wasn't clean (LOADING.LCK left on the card) it skips them, and
 * the list stays empty; otherwise it writes LOADING.LCK, which stays until
 * a clean shutdown, and loads them. So the lock file can't tell these apart,
 * the list can. ML's notify box holds 99 characters. */
extern int module_autoload_disabled;    /* module.c */
extern int ml_started;                  /* boot-hack.c */

static void filmhook_note(const char *why)
{
    NotifyBox(15000, "M-Film didn't start: %s", why);
    FILE *f = FIO_CreateFileOrAppend("ML/FILMROLL.LOG");
    if (f)
    {
        char line[160];
        snprintf(line, sizeof(line), "filmhook: the film OS module isn't loaded: %s\n", why);
        FIO_WriteFile(f, line, strlen(line));
        FIO_CloseFile(f);
    }
}

#ifdef CONFIG_EOSM
/* Use Canon's native COLOR_BLACK for the boot background so even if Canon
 * reloads its default palette right at boot, the background stays pure black
 * (never flashing beige from Canon's default index 240). Private high indices
 * 241..246 are reserved exclusively for our boot screen foreground UI so ALL
 * Canon native UI indices (0..240, 247..254) stay hardware-locked to black. */
#define BOOT_COL_BLACK   COLOR_BLACK
#define BOOT_COL_WHITE   241
#define BOOT_COL_ORANGE  242
#define BOOT_COL_G15     243
#define BOOT_COL_G35     244
#define BOOT_COL_G45     245
#define BOOT_COL_G65     246
#else
#define BOOT_COL_BLACK   COLOR_BLACK
#define BOOT_COL_WHITE   COLOR_WHITE
#define BOOT_COL_ORANGE  COLOR_ORANGE
#define BOOT_COL_G15     COLOR_GRAY(15)
#define BOOT_COL_G35     COLOR_GRAY(35)
#define BOOT_COL_G45     COLOR_GRAY(45)
#define BOOT_COL_G65     COLOR_GRAY(65)
#endif

static const char *const filmhook_stage_labels[] = {
    "BOOTING SYSTEM",
    "LOADING MODULE",
    "LOADING FONTS",
    "LOADING 79 FILMS",
    "STARTING VIEWFINDER",
    "READY"
};

static void filmhook_boot_draw_all(int full_clear, int pct, int stage)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    if (stage < 0) stage = 0;
    if (stage > 5) stage = 5;
    int fill_w = (320 * pct) / 100;

    BMP_LOCK(
        if (full_clear)
            bmp_fill(BOOT_COL_BLACK, BMP_W_MINUS, BMP_H_MINUS, BMP_TOTAL_WIDTH, BMP_TOTAL_HEIGHT);

        /* Subtle rangefinder corner brackets */
        int c = BOOT_COL_G35;
        bmp_fill(c,  48,  40, 26,  2); bmp_fill(c,  48,  40,  2, 26);
        bmp_fill(c, 646,  40, 26,  2); bmp_fill(c, 670,  40,  2, 26);
        bmp_fill(c,  48, 438, 26,  2); bmp_fill(c,  48, 414,  2, 26);
        bmp_fill(c, 646, 438, 26,  2); bmp_fill(c, 670, 414,  2, 26);

        /* Brand mark & subtitle */
        bmp_printf(FONT(FONT_LARGE, BOOT_COL_WHITE, BOOT_COL_BLACK) | FONT_ALIGN_CENTER,
                   360, 152, "M - F I L M");
        bmp_fill(BOOT_COL_ORANGE, 304, 198, 112, 2);
        bmp_printf(FONT(FONT_MED, BOOT_COL_G65, BOOT_COL_BLACK) | FONT_ALIGN_CENTER,
                   360, 212, "EOS M  //  FILM OS");

        /* Progress bar frame, filled track, and status label atomically */
        bmp_draw_rect(BOOT_COL_G45, 196, 274, 328, 16);
        if (fill_w > 0)
            bmp_fill(BOOT_COL_WHITE, 200, 278, fill_w, 8);
        if (fill_w < 320)
            bmp_fill(BOOT_COL_G15, 200 + fill_w, 278, 320 - fill_w, 8);
        bmp_printf(FONT(FONT_SMALL, BOOT_COL_G65, BOOT_COL_BLACK),
                   200, 306, "%-20s", filmhook_stage_labels[stage]);
        bmp_printf(FONT(FONT_SMALL, BOOT_COL_G65, BOOT_COL_BLACK),
                   488, 306, "%3d%%", pct);
    )
}

static void filmhook_boot_draw_progress(int pct, int stage, int prev_fill_w, int stage_changed)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    if (stage < 0) stage = 0;
    if (stage > 5) stage = 5;

    int fill_w = (320 * pct) / 100;
    BMP_LOCK(
        if (prev_fill_w < 0 || fill_w < prev_fill_w)
        {
            if (fill_w > 0)
                bmp_fill(BOOT_COL_WHITE, 200, 278, fill_w, 8);
            if (fill_w < 320)
                bmp_fill(BOOT_COL_G15, 200 + fill_w, 278, 320 - fill_w, 8);
        }
        else if (fill_w > prev_fill_w)
        {
            bmp_fill(BOOT_COL_WHITE, 200 + prev_fill_w, 278, fill_w - prev_fill_w, 8);
        }
        /* Only redraw stage label when stage actually changes (5 times total) so
         * the status text never self-flickers on every percentage tick. */
        if (stage_changed)
        {
            bmp_printf(FONT(FONT_SMALL, BOOT_COL_G65, BOOT_COL_BLACK),
                       200, 306, "%-20s", filmhook_stage_labels[stage]);
        }
        bmp_printf(FONT(FONT_SMALL, BOOT_COL_G65, BOOT_COL_BLACK),
                   488, 306, "%3d%%", pct);
    )
}

static int filmhook_vram_wiped(const uint8_t *vram)
{
    /* All Canon indices (0..240, 247..254) are hardware-locked to pure opaque
     * black in LCD_Palette, so a blank margin changing from BOOT_COL_BLACK (2)
     * to 0 is 100% invisible and MUST NOT trigger a redraw. Only check our
     * visible foreground UI anchors (orange bar, progress bar frame/track, and
     * all four corner brackets). */
    uint8_t bar_px = vram[200 + 280 * BMPPITCH];
    if (vram[304 + 198 * BMPPITCH] != BOOT_COL_ORANGE ||
        vram[360 + 198 * BMPPITCH] != BOOT_COL_ORANGE ||
        vram[415 + 198 * BMPPITCH] != BOOT_COL_ORANGE ||
        vram[196 + 274 * BMPPITCH] != BOOT_COL_G45 ||
        vram[360 + 274 * BMPPITCH] != BOOT_COL_G45 ||
        (bar_px != BOOT_COL_WHITE && bar_px != BOOT_COL_G15) ||
        vram[48 + 40 * BMPPITCH] != BOOT_COL_G35 ||
        vram[670 + 40 * BMPPITCH] != BOOT_COL_G35 ||
        vram[48 + 438 * BMPPITCH] != BOOT_COL_G35 ||
        vram[670 + 438 * BMPPITCH] != BOOT_COL_G35)
        return 1;
    return 0;
}

static void filmhook_copy_vram_rows(uint8_t *dst, const uint8_t *src, int y0, int y1)
{
    if (y0 < BMP_H_MINUS) y0 = BMP_H_MINUS;
    if (y1 > BMP_H_PLUS) y1 = BMP_H_PLUS;
    for (int y = y0; y < y1; y++)
        memcpy(dst + BMP_W_MINUS + y * BMPPITCH,
               src + BMP_W_MINUS + y * BMPPITCH,
               BMP_TOTAL_WIDTH);
}

static void filmhook_copy_full_vram(uint8_t *dst, const uint8_t *src)
{
    filmhook_copy_vram_rows(dst, src, BMP_H_MINUS, BMP_H_PLUS);
}

static void filmhook_copy_vram_rect(uint8_t *dst, const uint8_t *src, int x0, int y0, int w, int h)
{
    for (int y = y0; y < y0 + h; y++)
        memcpy(dst + x0 + y * BMPPITCH,
               src + x0 + y * BMPPITCH,
               w);
}

static void filmhook_restore_ui_fast(uint8_t *dst, const uint8_t *src)
{
    /* Restore only the visible UI bounding boxes first (< 0.5 ms total):
     * 1) M-FILM title + orange bar + subtitle (30.7 KB)
     * 2) Progress bar + status text + percentage (19.3 KB)
     * 3) Four corner brackets (2.8 KB) */
    filmhook_copy_vram_rect(dst, src, 200, 148, 320, 96);
    filmhook_copy_vram_rect(dst, src, 192, 272, 344, 56);
    filmhook_copy_vram_rect(dst, src,  48,  40,  28, 26);
    filmhook_copy_vram_rect(dst, src, 644,  40,  28, 26);
    filmhook_copy_vram_rect(dst, src,  48, 414,  28, 26);
    filmhook_copy_vram_rect(dst, src, 644, 414,  28, 26);
}

static int filmhook_idle_valid(const uint8_t *idle)
{
    return !filmhook_vram_wiped(idle);
}

static void filmhook_fill_full_vram(uint8_t *dst, uint8_t color)
{
    for (int y = BMP_H_MINUS; y < BMP_H_PLUS; y++)
        memset(dst + BMP_W_MINUS + y * BMPPITCH, color, BMP_TOTAL_WIDTH);
}

static void filmhook_sync_idle(int copy_frame)
{
    uint8_t *real = bmp_vram_real();
    uint8_t *idle = bmp_vram_idle();
    if (!idle || !real || idle == real) return;
    if (copy_frame)
    {
        /* Mirror only the UI boxes into idle (< 0.5 ms) if idle's UI was wiped,
         * avoiding 345 KB full-VRAM stalls under BMP_LOCK. */
        if (!filmhook_idle_valid(idle))
        {
            BMP_LOCK( filmhook_restore_ui_fast(idle, real); )
        }
    }
    else if (idle[0] != BOOT_COL_BLACK || idle[100 + 440 * BMPPITCH] != BOOT_COL_BLACK ||
             idle[360 + 460 * BMPPITCH] != BOOT_COL_BLACK)
    {
        BMP_LOCK( filmhook_fill_full_vram(idle, BOOT_COL_BLACK); )
    }
}

#ifdef CONFIG_EOSM
static inline void filmhook_write_boot_colors(void)
{
    const uint32_t blk = 0x3F000000u;
    const uint32_t wht = 0x3FEB0000u;
    const uint32_t org = 0x3F8FD048u;
    const uint32_t g15 = 0x3F240000u;
    const uint32_t g35 = 0x3F520000u;
    const uint32_t g45 = 0x3F6A0000u;
    const uint32_t g65 = 0x3F9A0000u;

    /* Lock transparent index 0 AND our boot background + 6 private foreground
     * entries first (< 2 us) so Canon's LiveView can NEVER bleed through index 0
     * when Canon directly reloads hardware LUT (bypassing shamem) at ~1.58 s! */
    EngDrvOut(LCD_Palette[0], blk);
    EngDrvOut(LCD_Palette[0x300], blk);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_BLACK], blk);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_BLACK + 0x300], blk);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_WHITE], wht);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_WHITE + 0x300], wht);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_ORANGE], org);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_ORANGE + 0x300], org);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_G15], g15);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_G15 + 0x300], g15);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_G35], g35);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_G35 + 0x300], g35);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_G45], g45);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_G45 + 0x300], g45);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_G65], g65);
    EngDrvOut(LCD_Palette[3 * BOOT_COL_G65 + 0x300], g65);
}

/* Hardware-lock ALL 255 palette entries to 100% opaque (0x3F) fixed YUV colors
 * while the boot progress screen is active: ONLY private indices 241..246 used
 * by our boot screen are visible; EVERY Canon index (0..240 and 247..254,
 * including COLOR_WHITE=1, COLOR_BLACK=2, COLOR_BG=3, and all Canon native HUD
 * and mode-banner colors) is forced to pure opaque black (0x3F000000).
 * mode: 0 = shamem-guarded full check; 1 = force full 255-entry lock;
 *       2 = lightweight 7-entry refresh (catches Canon direct HW palette load
 *           at LCD power-on without causing DIGIC 5 LUT bus contention). */
static void filmhook_mask_boot_palette(int active, int mode)
{
    if (!active)
    {
        for (int i = 0; i < 255; i++)
        {
            uint32_t v = LCD_Palette[3 * i + 2];
            EngDrvOut(LCD_Palette[3 * i], v);
            EngDrvOut(LCD_Palette[3 * i + 0x300], v);
        }
        return;
    }
    const uint32_t blk = 0x3F000000u;
    const uint32_t wht = 0x3FEB0000u;
    const uint32_t g65 = 0x3F9A0000u;

    int drifted = (shamem_read(LCD_Palette[0]) != blk ||
                   shamem_read(LCD_Palette[0x300]) != blk ||
                   shamem_read(LCD_Palette[3 * BOOT_COL_BLACK]) != blk ||
                   shamem_read(LCD_Palette[3 * COLOR_WHITE]) != blk ||
                   shamem_read(LCD_Palette[3 * BOOT_COL_WHITE]) != wht ||
                   shamem_read(LCD_Palette[3 * BOOT_COL_G65]) != g65);

    if (mode != 1 && !drifted)
    {
        if (mode == 2)
            filmhook_write_boot_colors();
        return;
    }

    filmhook_write_boot_colors();

    /* Lock every Canon native palette index (including 240) to opaque pure black */
    for (int i = 0; i < 255; i++)
    {
        if (i == BOOT_COL_BLACK || (i >= BOOT_COL_WHITE && i <= BOOT_COL_G65))
            continue;
        EngDrvOut(LCD_Palette[3 * i], blk);
        EngDrvOut(LCD_Palette[3 * i + 0x300], blk);
    }
}
#endif

static void filmhook_task()
{
#ifdef CONFIG_EOSM
    /* Phase 1: wait silently (zero display/palette/VRAM touches) until Canon's
     * DispDev turns the LCD on and bmp_vram() is valid. */
    while (!(DISPLAY_STATEOBJ && DISPLAY_IS_ON && bmp_vram()) &&
           !filmroll_boot_curtain_done && !ml_shutdown_requested &&
           !is_movie_mode() && !filmhook_battery_dead() && get_ms_clock() < 3000)
    {
        msleep(2);
    }
    filmroll_boot_t_disp = get_ms_clock();

    /* Phase 2: Two-stage separation to eliminate BOTH the light gray-blue screen
     * AND Canon's native "Av" LiveView flash:
     *   - Stage A (immediately once DISPLAY_IS_ON && bmp_vram()): RAM-only
     *     canon_gui_disable_front_buffer() (sets WINSYS_BMP_DIRTY_BIT_NEG = 1,
     *     ZERO LCD_Palette / DispDev MMIO writes) to block Canon's GUI task from
     *     flushing the native "Av" banner even when t_disp is late (~437+ ms).
     *   - Stage B (now >= 720 ms && now - t_disp >= 350 ms): ONLY AFTER Canon's
     *     DispDev LCD power-on init (~670-700 ms) has fully settled (verified 0/4
     *     light gray-blue at 714 ms vs 8/9 at 634-644 ms), engage LCD_Palette
     *     locking and draw the M-Film boot screen. */
    int stage_a_held = 0;
    while (!filmroll_boot_curtain_done && !ml_shutdown_requested && !is_movie_mode() && !filmhook_battery_dead())
    {
        int now_p2 = get_ms_clock();
        uint8_t *vram_a = bmp_vram();
        if (!stage_a_held && DISPLAY_STATEOBJ && DISPLAY_IS_ON && vram_a)
        {
            canon_gui_disable_front_buffer();
            /* Pure-RAM fill with BOOT_COL_BLACK (COLOR_BLACK = 2, 100% opaque
             * black even in Canon's default LUT) with ZERO LCD_Palette/DispDev
             * MMIO writes: blocks native LV YUV & icons from frame 0 without
             * triggering the DispDev light gray-blue flash. */
            BMP_LOCK( filmhook_fill_full_vram(vram_a, BOOT_COL_BLACK); )
            uint8_t *idle_a = bmp_vram_idle();
            if (idle_a && idle_a != vram_a)
                BMP_LOCK( filmhook_fill_full_vram(idle_a, BOOT_COL_BLACK); )
            stage_a_held = 1;
        }
        else if (stage_a_held)
        {
            if (!canon_gui_front_buffer_disabled())
                canon_gui_disable_front_buffer();
            if (vram_a && vram_a[360 + 198 * BMPPITCH] != BOOT_COL_BLACK)
                BMP_LOCK( filmhook_fill_full_vram(vram_a, BOOT_COL_BLACK); )
        }
        if (now_p2 >= 3000 ||
            (now_p2 >= 720 && (now_p2 - filmroll_boot_t_disp) >= 350) ||
            (now_p2 >= 750 && (now_p2 - filmroll_boot_t_disp) >= 220) ||
            (filmroll_boot_t_disp >= 700 && (now_p2 - filmroll_boot_t_disp) >= 30))
            break;
        msleep(2);
    }
    if (stage_a_held && (ml_shutdown_requested || is_movie_mode() || filmhook_battery_dead()))
    {
        if (filmhook_battery_dead())
        {
            clrscr();
            uint8_t *idle_d = bmp_vram_idle();
            uint8_t *real_d = bmp_vram_real();
            if (idle_d && idle_d != real_d)
                BMP_LOCK( filmhook_fill_full_vram(idle_d, 0); )
            canon_gui_enable_front_buffer(1);
        }
        else
            canon_gui_enable_front_buffer(0);
        stage_a_held = 0;
    }
    filmroll_boot_t_init = get_ms_clock();
    filmroll_boot_init_flags = ((DISPLAY_STATEOBJ && DISPLAY_IS_ON) ? 1 : 0) |
                               (bmp_vram() ? 2 : 0) |
                               (ml_started ? 4 : 0) |
                               (lv ? 8 : 0) |
                               (stage_a_held ? 16 : 0);

    /* Boot progress screen:
     * 1) Silent pure-black hold (Stage B ~720 ms -> ~1605 ms): fill BOTH front
     *    and idle VRAM with BOOT_COL_BLACK (= COLOR_BLACK = 2, which is 100%
     *    opaque black even in Canon's own default LUT!) and hardware-lock all
     *    255 palette entries to opaque black. Because VRAM is 2 (not 0), even
     *    if Canon directly reloads its default LUT between 720-1600 ms, the
     *    screen stays 100% opaque black with ZERO LiveView bleed-through.
     *    Detect Canon's single ~1550-1620 ms VRAM zero-clear via pixel (360,198)
     *    flipping from 2 to 0, immediately re-lock + re-fill with 2, wait 30 ms.
     * 2) Clean single-pass M-Film progress screen (~1605 ms -> ~2.7 s HUD
     *    handoff): drawn only AFTER Canon's wipe settles, so the user sees
     *    zero black blinks and a smooth 15% -> 100% progress animation. */
    int held = stage_a_held, black_filled = 0, frame_drawn = 0, last_disp_on = 0;
    int pct = 15, last_pct = -1, last_stage = -1, last_fill_w = -1;
    uint8_t *last_vram = 0;
    int t_start = get_ms_clock();
    int t_stage4 = 0;
    int t_draw_start = 0;
    int canon_wipe_seen_ms = 0;
    int last_pct_ms = t_start;
    int last_full_pal_ms = t_start;
    while (!filmroll_boot_curtain_done && !ml_shutdown_requested && !is_movie_mode() &&
           !filmhook_battery_dead() && get_ms_clock() < 8000)
    {
        int now = get_ms_clock();
        int disp_on = (DISPLAY_STATEOBJ && DISPLAY_IS_ON);
        int st = filmroll_boot_stage;
        int stage4_entered = 0;
        if (st >= 4 && !t_stage4)
        {
            t_stage4 = now;
            stage4_entered = 1;
        }
        uint8_t *vram = bmp_vram();
        if (vram && (disp_on || held))
        {
            int vram_switched = (vram != last_vram);
            int front_released = !canon_gui_front_buffer_disabled();
            int disp_turned_on = (disp_on && !last_disp_on);
            if (front_released)
                canon_gui_disable_front_buffer();

            int elapsed = now - t_start;
            if (elapsed < 0) elapsed = 0;

            if (!frame_drawn)
            {
                int wipe_just_seen = 0;
                if (black_filled)
                    filmhook_write_boot_colors();
                if (!black_filled)
                {
                    filmhook_mask_boot_palette(1, 1);
                    last_full_pal_ms = now;
                    BMP_LOCK( filmhook_fill_full_vram(vram, BOOT_COL_BLACK); )
                    uint8_t *idle = bmp_vram_idle();
                    if (idle && idle != vram)
                        BMP_LOCK( filmhook_fill_full_vram(idle, BOOT_COL_BLACK); )
                    black_filled = 1;
                }
                else if (vram_switched)
                {
                    filmhook_mask_boot_palette(1, 1);
                    last_full_pal_ms = now;
                    BMP_LOCK( filmhook_fill_full_vram(vram, BOOT_COL_BLACK); )
                }
                else if (now < 1350)
                {
                    if (vram[360 + 198 * BMPPITCH] != BOOT_COL_BLACK)
                        BMP_LOCK( filmhook_fill_full_vram(vram, BOOT_COL_BLACK); )
                }
                else if (!canon_wipe_seen_ms)
                {
                    if (vram[360 + 198 * BMPPITCH] != BOOT_COL_BLACK)
                    {
                        canon_wipe_seen_ms = now;
                        if (!filmroll_boot_wipe_ms) filmroll_boot_wipe_ms = now;
                        wipe_just_seen = 1;
                        filmhook_mask_boot_palette(1, 1);
                        last_full_pal_ms = now;
                        BMP_LOCK( filmhook_fill_full_vram(vram, BOOT_COL_BLACK); )
                    }
                }
                else if (vram[360 + 198 * BMPPITCH] != BOOT_COL_BLACK)
                {
                    BMP_LOCK( filmhook_fill_full_vram(vram, BOOT_COL_BLACK); )
                }

                int ready_to_draw = (canon_wipe_seen_ms && (now - canon_wipe_seen_ms >= 30)) ||
                                    now >= 1680 || st >= 5;

                /* Canon directly reloads hardware LUT during LiveView startup,
                 * bypassing shamem_read(); periodic full lock + index-0 lock
                 * + BOOT_COL_BLACK (2) VRAM fill prevents any LiveView bleed. */
                if (!wipe_just_seen)
                {
                    int pal_mode = 2;
                    if (vram_switched || front_released || disp_turned_on || stage4_entered ||
                        ready_to_draw ||
                        (elapsed < 1500 && now - last_full_pal_ms >= 150))
                    {
                        pal_mode = 1;
                        last_full_pal_ms = now;
                    }
                    filmhook_mask_boot_palette(1, pal_mode);
                }

                if (ready_to_draw)
                {
                    t_draw_start = now;
                    pct = (st >= 5) ? 100 : 15;
                    last_pct_ms = now;
                    filmhook_boot_draw_all(1, pct, st);
                    frame_drawn = 1;
                    filmroll_boot_t_draw = get_ms_clock();
                    last_fill_w = (320 * pct) / 100;
                    last_pct = pct;
                    last_stage = st;
                    uint8_t *idle = bmp_vram_idle();
                    if (idle && idle != vram)
                        BMP_LOCK( filmhook_copy_full_vram(idle, vram); )
                }
                else
                {
                    filmhook_sync_idle(0);
                }

                /* NEVER call bmp_on() inside the boot curtain loop: ML's bmp_on()
                 * calls palette_disable(0), which overwrites ALL 256 LCD_Palette
                 * registers back to Canon's default palette. */
                last_vram = vram;
                last_disp_on = disp_on;
                held = 1;
            }
            else
            {
                if (st >= 5)
                {
                    pct = 100;
                }
                else
                {
                    int dt_draw = now - t_draw_start;
                    if (dt_draw < 0) dt_draw = 0;
                    int target = 15 + (dt_draw * 81) / 1050;
                    if (target > 96) target = 96;
                    if (pct < target && (now - last_pct_ms >= 20))
                    {
                        int step = (target - pct + 2) / 3;
                        if (step < 1) step = 1;
                        if (step > 4) step = 4;
                        pct += step;
                        if (pct > target) pct = target;
                        last_pct_ms = now;
                    }
                }

                /* Safety-net recovery if a late VRAM wipe ever occurs after draw */
                int wiped = filmhook_vram_wiped(vram);
                if (wiped)
                {
                    filmroll_boot_wipes++;
                    if (!filmroll_boot_wipe_ms) filmroll_boot_wipe_ms = now;
                    filmhook_write_boot_colors();
                    uint8_t *idle = bmp_vram_idle();
                    uint8_t *src = (vram_switched && last_vram && last_vram != vram && filmhook_idle_valid(last_vram))
                                 ? last_vram
                                 : (idle && idle != vram && filmhook_idle_valid(idle)) ? idle : 0;
                    if (src)
                    {
                        BMP_LOCK( filmhook_restore_ui_fast(vram, src); )
                        filmhook_mask_boot_palette(1, 1);
                        last_full_pal_ms = now;
                    }
                    else
                    {
                        /* Never full_clear (1) on live VRAM recovery: all Canon indices
                         * are already hardware-black in LCD_Palette, so black-filling
                         * 345 KB first only creates a visible text blink. */
                        filmhook_boot_draw_all(0, pct, st);
                        last_fill_w = (320 * pct) / 100;
                        last_pct = pct;
                        last_stage = st;
                        filmhook_mask_boot_palette(1, 1);
                        last_full_pal_ms = now;
                        if (idle && idle != vram)
                            BMP_LOCK( filmhook_restore_ui_fast(idle, vram); )
                    }
                }
                else
                {
                    int pal_mode = 2;
                    if (vram_switched || front_released || disp_turned_on || stage4_entered ||
                        (elapsed < 1500 && now - last_full_pal_ms >= 150))
                    {
                        pal_mode = 1;
                        last_full_pal_ms = now;
                    }
                    filmhook_mask_boot_palette(1, pal_mode);
                }

                last_vram = vram;
                last_disp_on = disp_on;
                held = 1;

                if (pct != last_pct || st != last_stage)
                {
                    int stage_changed = (st != last_stage);
                    filmhook_boot_draw_progress(pct, st, last_fill_w, stage_changed);
                    last_fill_w = (320 * pct) / 100;
                    last_pct = pct;
                    last_stage = st;
                    /* Mirror only the updated progress bar + label band into idle (~41 KB) */
                    uint8_t *idle = bmp_vram_idle();
                    if (idle && idle != vram)
                        BMP_LOCK( filmhook_copy_vram_rows(idle, vram, 272, 330); )
                }
                else
                {
                    filmhook_sync_idle(1);
                }
            }
        }
        else
        {
            if (held)
                filmhook_mask_boot_palette(1, 0);
            last_disp_on = disp_on;
        }
        msleep((!frame_drawn && now >= 1450 && now < 1680) ? 1 : 2);
    }
    if (held && ml_shutdown_requested)
    {
        /* Keep both front & idle buffers black on power-off during boot (never flash Canon UI). */
        filmhook_mask_boot_palette(1, 0);
        canon_gui_disable_front_buffer();
        uint8_t *vram = bmp_vram();
        if (vram)
            BMP_LOCK( bmp_fill(BOOT_COL_BLACK, BMP_W_MINUS, BMP_H_MINUS, BMP_TOTAL_WIDTH, BMP_TOTAL_HEIGHT); )
        filmhook_sync_idle(0);
    }
    else if (held && filmroll_boot_curtain_done && !is_movie_mode())
    {
        /* Hand off cleanly to filmos.mo without extra VRAM/bmp_on writes */
        filmhook_mask_boot_palette(1, 0);
    }
    else if (held && !filmroll_boot_curtain_done)
    {
        /* Clear front & idle VRAM to 0 while index 0 is still locked opaque black
         * so hidden Canon mode banners cannot bleed through when palette restores. */
        clrscr();
        uint8_t *real = bmp_vram_real();
        uint8_t *idle = bmp_vram_idle();
        if (idle && idle != real)
            BMP_LOCK( filmhook_fill_full_vram(idle, 0); )
        bmp_off();
        filmhook_mask_boot_palette(0, 1);
        canon_gui_enable_front_buffer(1);
        if (DISPLAY_STATEOBJ && DISPLAY_IS_ON) bmp_on();
    }
    filmroll_boot_curtain_stopped = 1;
#else
    filmroll_boot_curtain_stopped = 1;
#endif
#ifdef FEATURE_FILMOS_MODULE
    for (int i = 0; i < 30 && filmos_menu_open == (void *) ret_0; i++)
        msleep(500);                    /* ML loads modules a few seconds after start-up */
    if (filmos_menu_open != (void *) ret_0) return;
    uint32_t size;
    if (module_autoload_disabled)
        filmhook_note("'Disable all modules' is on: MENU > Debug > Modules debug.");
    else if (FIO_GetFileSize(MODULE_PATH "FILMOS.MO", &size) != 0)
        filmhook_note("ML/modules/filmos.mo isn't on the card. Copy the zip again.");
    else if (module_get_number("filmos") < 0)
        filmhook_note("ML skipped its modules (battery pulled?). Switch off, then on.");
    else
        filmhook_note("its module didn't load. MENU > Modules says why.");
#endif
}

static void filmhook_curtain_init(void *unused)
{
    (void) unused;
    /* Only spawn filmhook_task here — NEVER touch LCD_Palette, bmp_vram,
     * bmp_on, or canon_gui_disable_front_buffer() inside INIT_FUNC (~343 ms),
     * otherwise Canon's DispDev LCD power-on produces a 0.67s light gray-blue screen. */
    task_create("filmhook_task", 0x15, 0x1000, filmhook_task, 0);
}

INIT_FUNC("filmhook.curtain", filmhook_curtain_init);

