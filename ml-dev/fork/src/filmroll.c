/* filmroll: a Canon camera as a film camera (built into this ML fork).
 * Made on the EOS M; 100D, 650D, 700D and others build from the same code.
 *
 * The camera side of the film OS (ml-dev/filmos): rolls, the roll log the
 * PC lab reads, film settings, the viewfinder HUD, and the fos_port_*
 * functions through which the film OS takes the screen and the buttons.
 *
 *  - the film OS is the camera's own interface: the film shelf at start
 *    up, home and its settings pages instead of the Magic Lantern menu.
 *    The ML menu is gone: what used to open it (two-finger tap, long
 *    press on DOWN, modules) opens home.
 *  - an SLR-viewfinder HUD in LiveView: a bar under the picture with the meter's needle,
 *    red LED readout that lights on half-shutter, frame counter, wind
 *  - PLAY opens the prints the camera has developed, never Canon's
 *    playback of undeveloped frames
 *  - a finished roll is developed in the camera (fos_dev.c): its RAWs
 *    become prints in ML/DARKROOM, shown on their own palettes
 *  - manual lenses: the f-stop is dialled in and logged for the lab
 *
 * Loading a roll sets picture style, contrast / saturation / colour tone,
 * white balance and ISO for that stock, and starts a roll log next to the
 * images (DCIM/xxxCANON/ROLL_nnn.TXT) that the PC film lab reads
 * (the desktop darkroom, Darkrooms). Film keys must match films/films.py.
 *
 * Shots are detected by watching the file number, so every frame is
 * logged even in burst mode.
 */

#ifdef MODULE
/* ML/modules/filmos.mo is built for one camera (fork/module/Makefile), so it
 * takes that camera's definitions, as autoexec.bin does */
#include "internals.h"
#include "internals-common.h"
#include "features.h"
#include "consts.h"
#include "gui.h"        /* ahead of dryos.h's gui-common.h, as in autoexec.bin */
#endif
#include <dryos.h>
#include <module.h>
#include <property.h>
#include <menu.h>
#include <config.h>
#include <lens.h>
#include <picstyle.h>
#include <beep.h>
#include <bmp.h>
#include <fio-ml.h>
#include <fileprefix.h>
#include <notify_box.h>
#include <zebra.h>
#include <vram.h>
#include <shoot.h>
#include <propvalues.h>
#include <gui-common.h>
#include <shoot.h>
#include <focus.h>
#include <tasks.h>
#include <mem.h>
#include <powersave.h>
#include <shoot.h>      /* set_flash_firing */
#ifdef CONFIG_BATTERY_INFO
#include <battery.h>
#endif
#ifdef MODULE
/* built as ML/modules/filmos.mo (build_fork.sh --module): the core keeps
 * these three names for its shim (filmhook.c), the module's own go by others */
#define handle_filmroll_keys     fr_handle_keys
#define filmroll_menu_requested  fr_menu_requested
#define filmroll_overlays_active fr_overlays_active
#endif
#include "filmroll.h"
#include "fos.h"
#include "fos_dev.h"
#include "fos_wcopy.h"

#include <stdarg.h>

extern int ml_started;
extern void set_backlight_level(int level);
extern void CancelDateTimer();

/* user settings */
static CONFIG_INT("filmroll.film",      film_sel,         0);
static CONFIG_INT("filmroll.exp",       exp_sel,          0);
static CONFIG_INT("filmroll.hud",       hud_enabled,      1);
static CONFIG_INT("filmroll.leds",      leds_on_half,     1);
static CONFIG_INT("filmroll.wind",      wind_mode,        1);   /* 0 off, 1 reminder (2, from before 0.2: locked the shutter; a reminder now) */
static CONFIG_INT("filmroll.playlock",  play_lock,        1);
static CONFIG_INT("filmroll.startup",   startup_picker,   2);   /* 0 off, 1 when no film, 2 always */
static CONFIG_INT("filmroll.low_batt_warn", low_batt_warn_en, 1);
static CONFIG_INT("filmroll.debug",     debug_log,        1);
static CONFIG_INT("filmroll.mode",      film_mode,        0);   /* 0 Basic, 1 Realistic (FS_MODE) */
static CONFIG_INT("filmroll.lens_wide", lens_widest,      6);   /* index into fos_fstops: f/1.8 */
static CONFIG_INT("filmroll.fstop",     manual_fstop,     6);
static CONFIG_INT("filmroll.ap_keys",   aperture_keys,    0);   /* 0 wheel in Av, 1 up/down, 2 menu only */
static CONFIG_INT("filmroll.scr_std",   scr_std,          0);   /* screen colour: 0 Canon, 1 Rec.709 */
static CONFIG_INT("filmroll.scr_sat",   scr_sat,          0);   /* -6..6 */
static CONFIG_INT("filmroll.scr_warm",  scr_warm,         0);
static CONFIG_INT("filmroll.scr_bright", scr_bright,      0);
static CONFIG_INT("filmroll.scr_flip",  scr_flip,         0);   /* 0 Canon's hinge, 1 normal, 2 upside down, 3 mirrored */
static CONFIG_INT("filmroll.expsim",    expsim_set,      -1);   /* LiveView's exposure simulation: 1 on, 0 off, -1 as Canon has it */
static CONFIG_INT("filmroll.hud_style", hud_style,        0);   /* FOS_HUD_*: classic, minimal, rangefinder, clean */
static CONFIG_INT("filmroll.hud_batt",  hud_batt,         1);   /* the battery on the HUD */
static CONFIG_INT("filmroll.hud_batt_pct", hud_batt_pct,  1);   /* approximate battery % text on HUD */
static CONFIG_INT("filmroll.size",      print_size,       1);   /* FOS_SIZE_*: the darkroom's prints (S, M, L) */
static CONFIG_INT("filmroll.stamp",     date_stamp,       0);   /* the date in the corner of each print */
static CONFIG_INT("filmroll.recent",    recent_films,     0);   /* the films loaded last (FS_RECENT) */
static CONFIG_INT("filmroll.iso_lock",  iso_lock,         0);   /* 0 = Free, 1 = Locked to film, 2 = Auto ISO (FS_ISO_LOCK) */
static CONFIG_INT("filmroll.fav",       fav_films,        0);   /* the starred films: the first four (FS_FAV) */
static CONFIG_INT("filmroll.fav_fifth", fav_fifth,        0);   /* and the fifth (FS_FAV2) */
static CONFIG_INT("filmroll.fade",      page_fade,        1);   /* the short fade between screens */
static CONFIG_INT("filmroll.canon_off", canon_hidden,     1);   /* Canon's LiveView graphics always hidden in film mode */
static CONFIG_INT("filmroll.lang",      lang_set,         0);   /* the language: 0 Auto, a FOS_LANG_ + 1 (FS_LANG) */
static CONFIG_INT("filmroll.shootmode", shoot_mode_pref,  0);   /* 0 = Av, 1 = M (only Av and M supported) */
static CONFIG_INT("filmroll.metering",  metering_pref,    0);   /* 0 = Evaluative, 1 = Partial, 2 = Spot, 3 = Center-wtd */
static CONFIG_INT("filmroll.focus_mode", focus_mode_pref, 0);   /* 0 = AF, 1 = MF, 2 = AF+MF */
static CONFIG_INT("filmroll.peaking",   peaking_mode,     0);   /* 0 = Off, 1 = MF (incl. AF+MF ring), 2 = Always */
static CONFIG_INT("filmroll.peak_style", peaking_style,   0);   /* 0 = Crisp colour, 1 = Leica B&W */
static CONFIG_INT("filmroll.peak_col",  peaking_color,    0);   /* 0 = Red, 1 = Yellow, 2 = Green, 3 = White */
static CONFIG_INT("filmroll.peak_sens", peaking_sens,     1);   /* 0 = Low, 1 = Medium, 2 = High */
static CONFIG_INT("filmroll.peak_width", peaking_width,   1);   /* 0 = Thin (1px), 1 = Med (2x2), 2 = Thick (3x3) */
static CONFIG_INT("filmroll.af_size",   af_box_size,      2);   /* 0=XS, 1=S, 2=M (default), 3=L, 4=XL */

/* roll state, kept across power cycles */
static CONFIG_INT("filmroll.loaded",    roll_loaded,      0);
static CONFIG_INT("filmroll.roll",      roll_number,      0);
static CONFIG_INT("filmroll.roll_film", roll_film,        0);
static CONFIG_INT("filmroll.roll_exp",  roll_exposures,   36);
static CONFIG_INT("filmroll.shot",      frames_shot,      0);
static CONFIG_INT("filmroll.lastfile",  last_file_number, -1);
static CONFIG_INT("filmroll.logdir",    roll_folder,      0);
static CONFIG_INT("filmroll.needwind",  need_wind,        0);

static char log_path[64];

static volatile int leds_until = 0;     /* keep LEDs lit until this ms clock */
static volatile int hud_dirty = 1;      /* full HUD redraw required */
static volatile int hud_fast_dirty = 0; /* incremental band-masked HUD update */

#define ROLL_FINISHED (roll_loaded && frames_shot >= roll_exposures)
#define ROLL_IN_PROGRESS (roll_loaded && frames_shot < roll_exposures)

static volatile int end_due = 0;        /* the roll was just finished: ms when to ask about it */
static volatile int dev_busy = 0;       /* developing: keep the camera awake */

/* the last frames, for the roll page (also read back from the log) */
static struct { int no; char time[6]; char fstop[6]; } recent[FOS_RECENT];
static int nrecent = 0;
static char loaded_at[20];
static int recent_valid = 0;
static int last_shot_ms = -100000;      /* when poll_frames last saw a new frame */
static volatile int last_key_ms = 0;    /* when a button other than the shutter was last pressed (handle_filmroll_keys) */

/* Strict Canon UI lockdown: Canon's native menu is ONLY permitted when explicitly
 * entered via Settings > Canon menu (FA_CANON_MENU), and automatically re-locks
 * as soon as the user exits back to LiveView. */
static volatile int canon_menu_allowed = 0;
static int canon_menu_opened_ms = 0;
static int canon_menu_seen = 0;
static volatile int canon_menu_exiting = 0;
static volatile int canon_menu_to_prints = 0;

/* Viewfinder single-point AF adjustment (toggled by INFO) & async control queue
 * executed safely on filmroll_task (never blocking gui_main_task). */
static volatile int af_adjust_mode = 0;
static volatile int af_box_x = 360;
static volatile int af_box_y = 240;
static volatile int af_box_dirty = 1;       /* push initial centered AF box to Canon once LV is idle */
static volatile int af_touch_active = 0;    /* 1 while a single finger is down on LiveView */
static volatile int af_touch_last_ms = 0;
static volatile int pending_av_steps = 0;
static volatile int pending_tv_steps = 0;
static volatile int pending_ev_steps = 0;
static volatile int pending_iso_steps = 0;
static volatile int shoot_mode_due = 1;
static volatile int shoot_mode_urgent = 0;
static volatile int shoot_mode_fire_ms = 0;
static volatile int shoot_mode_last_ms = -100000;
static volatile int metering_due = 0;
static volatile int focus_mode_due = 0;
static volatile int iso_mode_due = 0;
static volatile int qmenu_open = 0;
static volatile int qmenu_sel = 0;
static volatile int half_press_ms = 0;
static volatile int af_half_was_down = 0;
static volatile int af_saw_focusing = 0;
static volatile int af_locked_by_status = 0;
static volatile int pal_fast_guard_until = 0;
static volatile int wake_from_sleep = 0;
static volatile int wake_shutter_req_ms = 0;
static volatile int rec54_ignore_until = 0;
static volatile int pending_rec54_ms = 0;
static volatile int pending_rec54_ui = 0;
static volatile int filmroll_af_mode_val = -1;
static volatile int last_focus_write_ms = 0;
static volatile int af_switch_log_mf = -1;
static volatile int hw_switch_mf = -1;
static volatile int lens_hw_switch_seen_id = 0;
static volatile int icu_unlock_after_ms = 0;
static int icu_unlock_last_req_ms = 0;

static const char *const af_size_names[5] = {
    "AF BOX: XS",
    "AF BOX: SMALL",
    "AF BOX: MEDIUM",
    "AF BOX: LARGE",
    "AF BOX: XL",
};

static const uint8_t af_box_w_px[5] = { 56, 74,  94, 118, 148 };
static const uint8_t af_box_h_px[5] = { 40, 54,  68,  86, 106 };

static void af_box_clamp(int *x, int *y)
{
    int sz = COERCE(af_box_size, 0, 4);
    int hw = af_box_w_px[sz] / 2 + 14;
    int hh = af_box_h_px[sz] / 2 + 14;
    int max_x = (roll_loaded && hud_style == FOS_HUD_CLASSIC) ? (FOS_W - 64) : FOS_W;
    int max_y = (roll_loaded && hud_style == FOS_HUD_CLASSIC) ? (FOS_H - 44) : (FOS_H - 40);
    *x = COERCE(*x, hw, max_x - hw);
    *y = COERCE(*y, hh, max_y - hh);
}

static char hud_banner_msg[96];
static volatile int hud_banner_until = 0;
static volatile int hud_banner_seq = 0;

static void hud_set_banner(const char *msg, int duration_ms)
{
    if (!msg)
    {
        hud_banner_msg[0] = 0;
        hud_banner_until = 0;
        hud_banner_seq++;
        hud_fast_dirty = 1;
        return;
    }
    snprintf(hud_banner_msg, sizeof(hud_banner_msg), "%s", msg);
    int until = get_ms_clock() + duration_ms;
    hud_banner_until = until ? until : 1;
    hud_banner_seq++;
    hud_fast_dirty = 1;
}

/* Lock-free RAM ring buffer for zero-latency key-event tracing from gui_main_task,
 * flushed lazily on filmroll_task only when camera is idle. Traces BOTH LiveView (L/A)
 * and M-Film UI (U) / Canon menu (C) while collapsing 0x54 (COM_SW_SOMETHING) spam
 * into a counter so real button codes are never crowded out. */
#define KEY_TRACE_N 64
struct key_trace_entry { int16_t param; uint8_t key; uint8_t flags; };
static volatile struct key_trace_entry key_trace_buf[KEY_TRACE_N];
static volatile int key_trace_in = 0, key_trace_out = 0, key_trace_total = 0;
static volatile int key_trace_54 = 0;

static void key_trace_push(int param, int key, int flags)
{
#ifdef GMT_GUICMD_PRESS_BUTTON_SOMETHING
    if (param == GMT_GUICMD_PRESS_BUTTON_SOMETHING)
    {
        key_trace_54++;
        return;
    }
#endif
    if (key_trace_total >= 200) return;
    int next = (key_trace_in + 1) % KEY_TRACE_N;
    if (next == key_trace_out) return;
    key_trace_buf[key_trace_in].param = (int16_t) param;
    key_trace_buf[key_trace_in].key = (uint8_t) key;
    key_trace_buf[key_trace_in].flags = (uint8_t) flags;
    key_trace_in = next;
    key_trace_total++;
}

/* ---------------------------------------------------------------- debug log */

/* field-test trace in ML/FILMROLL.LOG; turn off in System once things work */
static void dbg(const char *fmt, ...)
{
    if (!debug_log)
        return;

    char buf[192];
    int n = snprintf(buf, sizeof(buf), "%7d  ", get_ms_clock());
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
    va_end(ap);

    FILE *f = FIO_CreateFileOrAppend("ML/FILMROLL.LOG");
    if (!f)
        return;
    my_fprintf(f, "%s\n", buf);
    FIO_CloseFile(f);
}

/* The camera waiting for a picture, the screen the film OS opens from.
 * On the EOS M that is LiveView; a DSLR (100D, 650D, 700D ...) is mostly
 * shot through its optical viewfinder, so there it is also Canon's shooting
 * screen with LiveView off. */
#if defined(CONFIG_EOSM) || defined(CONFIG_EOSM2)
#define FOS_LV_ONLY 1
#else
#define FOS_LV_ONLY 0
#endif
/* Movie mode as the film OS sees it. On the 50D the movie switch is a menu
 * setting (Live View function settings -> Movie display): once it is on,
 * is_movie_mode() is true for every LiveView frame, recording or not, so the
 * HUD never drew there (#211). Only a recording keeps the screen from the film
 * OS on the 50D. Canon's settings (expsim_step) still follow is_movie_mode(). */
static int film_movie_mode()
{
#ifdef CONFIG_50D
    return RECORDING ? 1 : 0;
#else
    return is_movie_mode();
#endif
}

static volatile int lens_retract_icu_detected = 0;
static volatile int boot_black_locked = 0;

static int shooting_screen()
{
    return (lv || !FOS_LV_ONLY) && display_idle() && !film_movie_mode() &&
           !lens_retract_icu_detected && !filmroll_is_lv_err_dialog();
}

/* Canon's screen is always held while the HUD or the plate is up (hud_step),
 * so Canon's native LiveView UI never appears over M-Film's viewfinder. */
#define HUD_HOLDS 1

/* Cameras with a dial on top and another on the back: on the film shelf the
 * top one changes shelves and the back one goes along the films (#17). The
 * others have one, which goes along the films. */
#if defined(CONFIG_50D) || defined(CONFIG_60D) || defined(CONFIG_70D) || defined(CONFIG_5D2) || defined(CONFIG_5D3) || defined(CONFIG_6D)
#define FOS_TWO_DIALS 1
#else
#define FOS_TWO_DIALS 0
#endif

#define DBG_STATE(what) dbg("%s: ml=%d lv=%d idle=%d movie=%d/%d mode=%d gui=%d", what, \
                            ml_started, lv, display_idle(), film_movie_mode(), is_movie_mode(), shooting_mode, CURRENT_GUI_MODE)

/* ---------------------------------------------------------------- log file */

static void update_log_path()
{
    snprintf(log_path, sizeof(log_path), "%s:/DCIM/%03d%s/ROLL_%03d.TXT",
             get_shooting_card()->drive_letter, roll_folder, get_dcim_dir_suffix(),
             roll_number);
}

static void log_append(const char *text)
{
    /* At start-up, filmroll_init runs before the settings are loaded (it logs
     * "roll 0 loaded 0"), so the path wasn't set, and frames shot after a
     * restart before any film OS page was opened had nowhere to go (#17). */
    if (!log_path[0] && roll_loaded)
        update_log_path();
    FILE *f = FIO_CreateFileOrAppend(log_path);
    if (!f)
    {
        NotifyBox(3000, "filmroll: can't write %s", log_path);
        return;
    }
    my_fprintf(f, "%s", text);
    FIO_CloseFile(f);
}

static void format_now(char *buf, int size)
{
    struct tm now;
    LoadCalendarFromRTC(&now);
    snprintf(buf, size, "%04d-%02d-%02d %02d:%02d:%02d",
             now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
             now.tm_hour, now.tm_min, now.tm_sec);
}

static void write_header(const char *note)
{
    char when[32];
    char header[320];
    format_now(when, sizeof(when));
    snprintf(header, sizeof(header),
             "# ML film mode roll log (filmroll module)%s\n"
             "roll = %03d\nfilm = %s\nexposures = %d\nloaded = %s\n\n",
             note, roll_number, fos_films[COERCE(roll_film, 0, fos_nfilms - 1)].key, roll_exposures, when);
    log_append(header);
}

/* the roll page wants the loading time and the last frames: after a power
 * cycle they only exist in the log, so read them back once */
static void read_back_log()
{
    recent_valid = 1;
    nrecent = 0;
    loaded_at[0] = 0;
    int size = 0;
    char *buf = (char *) read_entire_file(log_path, &size);
    if (!buf && log_path[1] == ':')
    {
        char alt[64];
        snprintf(alt, sizeof(alt), "%s", log_path);
        if (alt[0] == 'A') alt[0] = 'B';
        else if (alt[0] == 'B') alt[0] = 'A';
        if (alt[0] != log_path[0])
        {
            buf = (char *) read_entire_file(alt, &size);
            if (buf)
            {
                snprintf(log_path, sizeof(log_path), "%s", alt);
            }
        }
    }
    if (!buf)
        return;
    for (char *line = buf; line && *line; )
    {
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (!strncmp(line, "loaded = ", 9))
            fos_copy(loaded_at, sizeof(loaded_at), line + 9, 16);
        else if (line[0] >= '0' && line[0] <= '9')
        {
            /* "12  IMG_0012.CR2  2026-08-08 09:15:15  f/2.8" */
            char *tok[5];
            int n = 0;
            for (char *p = line; *p && n < 5; )
            {
                while (*p == ' ') p++;
                if (!*p) break;
                tok[n++] = p;
                while (*p && *p != ' ') p++;
                if (*p) *p++ = 0;
            }
            if (n >= 4)
            {
                /* newest first, keep FOS_RECENT */
                for (int i = MIN(nrecent, FOS_RECENT - 1); i > 0; i--)
                    recent[i] = recent[i - 1];
                recent[0].no = atoi(tok[0]);
                fos_copy(recent[0].time, sizeof(recent[0].time), tok[3], 5);
                snprintf(recent[0].fstop, sizeof(recent[0].fstop), "%s",
                         n >= 5 && !strncmp(tok[4], "f/", 2) ? tok[4] + 2 : "?");
                nrecent = MIN(nrecent + 1, FOS_RECENT);
            }
        }
        line = next;
    }
    fio_free(buf);
}

/* ---------------------------------------------------------------- camera settings */

static int iso_to_raw(int iso)
{
    int raw = 72;                       /* ISO 100 */
    for (int i = 100; i < iso; i *= 2)
        raw += 8;                       /* one stop */
    return raw;
}

static void apply_film(int index)
{
    const struct fos_film *f = &fos_films[COERCE(index, 0, fos_nfilms - 1)];

#ifndef CONFIG_PROP_REQUEST_CHANGE
    /* Magic Lantern can't change Canon's settings on this camera (the 1300D: off in its features.h),
     * so the roll keeps the camera's ISO, white balance and picture style: the look comes when the
     * roll is developed. Asking anyway would only wait a second for an answer that never comes. */
    (void)f;
    return;
#endif

    int ps = f->picstyle;
    prop_request_change_wait(PROP_PICTURE_STYLE, &ps, 4, 1000);
    msleep(100);

    /* these change the current picture style, so it must be selected first */
    lens_set_contrast(f->contrast);
    msleep(50);
    lens_set_sharpness(f->sharpness);
    msleep(50);
    if (f->picstyle != PS_MONO)
    {
        lens_set_saturation(f->saturation);
        msleep(50);
        lens_set_color_tone(f->color_tone);
        msleep(50);
    }

    lens_set_kelvin(f->kelvin);
    lens_set_wbs_gm(f->wbs_gm);
    lens_set_wbs_ba(f->wbs_ba);
    if (iso_lock == 2)
        lens_set_rawiso(0);                     /* Auto ISO */
    else
        lens_set_rawiso(iso_to_raw(f->iso));
}

/* Exposure simulation (Viewfinder > Exposure simulation, #66). On, LiveView
 * shows the exposure the frame will get: at a slow film's ISO (loading a roll
 * sets it) and with a manual lens stopped down, too dark to focus. Off, Canon
 * shows LiveView at a brightness you can focus by, whatever the exposure. It
 * is Canon's own setting (PROP_LIVE_VIEW_VIEWTYPE), which Magic Lantern's
 * ExpSim item sets; that menu is gone (see the top), so it is here. Until it
 * is set here Canon's is left as it is; once it is, it goes back in when it
 * changes, when LiveView starts and after a roll is loaded. The HUD's meter
 * is Canon's reading of the exposure (get_ae_value), not of the picture on
 * the screen; that Canon keeps metering with it off wants checking on a
 * camera (the log has the reading each time it is set). Magic Lantern can't
 * set it on the 600D, 1100D and 1300D (no CONFIG_EXPSIM): there the item isn't shown. */
static volatile int expsim_due = 0;     /* set it at the next chance */

static int expsim_get()
{
#ifdef CONFIG_EXPSIM
    return expsim_set >= 0 ? expsim_set : get_expsim() != 0;
#else
    return -1;
#endif
}

/* ---- flash
 * Canon's Flash firing, from its Flash control menu: whether a flash that is raised or on the hot
 * shoe fires. Magic Lantern reads it (strobo_firing: 0 it fires, 1 it doesn't, 2 the camera decides,
 * in its automatic modes) and sets it with set_flash_firing, as its own Flash / No flash and its
 * Lua API do. It is asked for only when the Flash item is turned in Settings, never by itself, and
 * Canon keeps it: M-Film has no copy. Whether a flash is raised or charged Magic Lantern doesn't
 * know, so the viewfinder says nothing of it. Not tried on a camera yet (the EOS M has no flash of
 * its own). No CONFIG_PROP_REQUEST_CHANGE (the 1300D): the item isn't shown. */
static volatile int flash_due = -1;     /* what to ask for at the next chance: 1 fires, 0 doesn't, -1 nothing */

static int flash_get()
{
#ifdef CONFIG_PROP_REQUEST_CHANGE
    return flash_due >= 0 ? flash_due : strobo_firing != 1;
#else
    return -1;
#endif
}

/* called from the main loop: between pictures, and not on a half-press, as the exposure simulation is */
static void flash_step()
{
#ifdef CONFIG_PROP_REQUEST_CHANGE
    int want = flash_due;
    if (want < 0 || get_halfshutter_pressed() || !job_state_ready_to_take_pic()) return;
    flash_due = -1;
    if ((strobo_firing != 1) == want) return;
    if (strobo_firing == 2)
    {
        dbg("flash: the camera decides in this mode, left as it is");
        return;
    }
    dbg("flash: firing %s asked, Canon's was %d", want ? "on" : "off", strobo_firing);
    set_flash_firing(want ? 0 : 1);
#endif
}

/* called from the main loop */
static void expsim_step()
{
#ifdef CONFIG_EXPSIM
    static int was_lv = 0, tries = 0, wait_until = 0;
    int now = get_ms_clock();
    if (lv && !was_lv)
    {
        expsim_due = 1;
        wait_until = now + 1000;        /* LiveView started: once it has settled */
    }
    was_lv = lv;
    if (!expsim_due) return;
    if (expsim_set < 0)
    {
        expsim_due = 0;
        return;
    }
    /* photo LiveView only (the 5D Mark II's movie display is its own), between pictures,
     * and not on a half-press: not while Canon focuses and meters (a roll just loaded,
     * the first thing done is often to half-press) */
    if (!lv || is_movie_mode() || get_halfshutter_pressed() || !job_state_ready_to_take_pic() || now - wait_until < 0)
        return;
    int want = expsim_set ? 1 : 0;
    if (get_expsim() != want && tries < 5)
    {
        tries++;
        set_expsim(want);
        dbg("expsim: %s, Canon's now %d (try %d), meter %d", want ? "on" : "off", get_expsim(), tries, get_ae_value());
        if (get_expsim() != want)
        {
            wait_until = get_ms_clock() + 1000;
            return;
        }
    }
    expsim_due = 0;
    tries = 0;
#endif
}

/* each frame is saved with a full-size RAW (RAW, or RAW+JPEG), so the
 * darkroom can develop it; a JPEG, mRAW or sRAW alone it can't */
static int saves_raw()
{
    return (pic_quality & 0x60000) && !(pic_quality & 0xF);     /* raw bits, raw size 0 */
}

/* Film is shot blind: the darkroom develops the RAWs, and there is no
 * image review to peek at. ML doesn't change these Canon settings itself
 * (writing the picture quality property can upset Canon's firmware), so
 * it asks for them. RAW+JPEG is fine: the darkroom uses the RAW. */
static void film_capture_check()
{
    if (!roll_loaded) return;
    int raw = saves_raw();
    int review_off = image_review_time == 0;
    if (raw && review_off) return;
    dbg("capture: quality %x, review %d", pic_quality, image_review_time);
    NotifyBox(6000, "Film: in Canon's menu set %s%s%s", raw ? "" : "Image quality RAW",
              !raw && !review_off ? " and " : "", review_off ? "" : "Image review Off");
}

/* ---------------------------------------------------------------- aperture */

/* manual (adapted) lenses report no aperture; the user dials it in instead */
static int lens_is_manual()
{
    return !lens_info.raw_aperture;
}

/* index into fos_fstops for the aperture in use */
static int current_fstop()
{
    if (lens_is_manual())
        return COERCE(manual_fstop, lens_widest, fos_nfstops - 1);

    int f100 = lens_info.aperture * 10;         /* lens_info.aperture is f x10 */
    int best = 0;
    for (int i = 1; i < fos_nfstops; i++)
        if (ABS(fos_fstops[i] - f100) < ABS(fos_fstops[best] - f100))
            best = i;
    return best;
}

static void step_manual_fstop(int dir)
{
    manual_fstop = COERCE(current_fstop() + dir, lens_widest, fos_nfstops - 1);
}

/* ---------------------------------------------------------------- rolls */

/* start a roll: state and log now, camera settings once the film OS has
 * let go of the screen (apply_film blocks for a while) */
static void load_roll(int film, int exposures)
{
    roll_film = COERCE(film, 0, fos_nfilms - 1);
    roll_exposures = exposures;
    roll_folder = get_shooting_card()->folder_number;

    /* next roll number whose log doesn't exist yet, so a reset counter
     * (new settings file, card from another camera) never mixes two rolls */
    for (int tries = 0; tries < 999; tries++)
    {
        roll_number = roll_number % 999 + 1;
        update_log_path();
        if (!is_file(log_path))
        {
            if (log_path[1] == ':')
            {
                char alt[64];
                snprintf(alt, sizeof(alt), "%s", log_path);
                if (alt[0] == 'A') alt[0] = 'B';
                else if (alt[0] == 'B') alt[0] = 'A';
                if (is_file(alt))
                    continue;
            }
            break;
        }
    }
    frames_shot = 0;
    need_wind = 0;
    last_file_number = get_shooting_card()->file_number;
    roll_loaded = 1;
    update_log_path();
    write_header("");

    char when[32];
    format_now(when, sizeof(when));
    fos_copy(loaded_at, sizeof(loaded_at), when, 16);
    nrecent = 0;
    recent_valid = 1;

    hud_dirty = 1;
    dbg("roll %03d loaded: %s, %d exp", roll_number, fos_films[COERCE(roll_film, 0, fos_nfilms - 1)].key, roll_exposures);
}

static void rewind_roll()
{
    if (!roll_loaded) return;
    char when[32], line[80];
    format_now(when, sizeof(when));
    snprintf(line, sizeof(line), "\n# rewound %s after %d of %d frames\n", when, frames_shot, roll_exposures);
    log_append(line);
    roll_loaded = 0;
    need_wind = 0;
    hud_dirty = 1;
    dbg("roll %03d rewound at %d/%d", roll_number, frames_shot, roll_exposures);
}

static void record_frame(int file_number)
{
    if (frames_shot >= roll_exposures)
    {
        beep();
        return;
    }

    frames_shot++;

    char when[32];
    char aperture[8];
    char line[112];
    format_now(when, sizeof(when));
    fos_format_fstop(aperture, sizeof(aperture), current_fstop());
    snprintf(line, sizeof(line), "%d  %s%04d.CR2  %s  f/%s\n",
             frames_shot, get_file_prefix(), file_number, when, aperture);
    log_append(line);

    /* the warning at loading is easy to miss, and then a whole roll can't
     * be developed: say it with each frame */
    if (!saves_raw())
    {
        dbg("frame %d: quality %x, no RAW", frames_shot, pic_quality);
        beep();
        NotifyBox(5000, "Frame %d is a JPEG: the darkroom can't develop it. Set Image quality RAW", frames_shot);
    }

    for (int i = MIN(nrecent, FOS_RECENT - 1); i > 0; i--)
        recent[i] = recent[i - 1];
    recent[0].no = frames_shot;
    fos_copy(recent[0].time, sizeof(recent[0].time), when + 11, 5);
    snprintf(recent[0].fstop, sizeof(recent[0].fstop), "%s", aperture);
    nrecent = MIN(nrecent + 1, FOS_RECENT);

    leds_until = get_ms_clock() + 2500;
    hud_dirty = 1;

    if (frames_shot == roll_exposures)
    {
        need_wind = 0;
        beep_times(2);
        end_due = get_ms_clock() + 1500;        /* then ask: develop it now? */
        return;
    }

    if (wind_mode)
        need_wind = 1;
}

/* log every new file number since the last poll */
static void poll_frames()
{
    if (!roll_loaded)
        return;

    int now = get_shooting_card()->file_number;
    if (now == last_file_number)
        return;

    int prev = last_file_number;
    last_file_number = now;

    int count = now - prev;
    if (count < 0)
        count += 9999;                  /* IMG_9999 -> IMG_0001 */
    if (prev < 0 || count > 50)
        return;                         /* card swap or counter reset: just resync */

    /* Canon started a new folder; start a log there too so each folder
     * develops on its own (frame numbers keep counting). It does that when
     * the file number goes past 9999, so the files up to IMG_9999 of this
     * batch are still in the old folder, and go in its log (#17). */
    int folder = get_shooting_card()->folder_number;
    int first_new = folder == roll_folder ? count + 1   /* none */
                  : now < prev ? 9999 - prev + 1        /* the first after IMG_9999 */
                  : 1;

    last_shot_ms = get_ms_clock();
    dbg("frames: file %d -> %d, logging %d", prev, now, count);
    for (int i = 1; i <= count; i++)
    {
        if (i == first_new)
        {
            roll_folder = folder;
            update_log_path();
            write_header(" - continued from the previous DCIM folder");
        }
        record_frame((prev + i - 1) % 9999 + 1);
    }
}

/* ---------------------------------------------------------------- the film OS host */

static volatile int ui_running = 0;     /* the film OS owns the screen and the buttons */
static volatile int hud_in_tick = 0;    /* 1 while hud_step() is actively touching VRAM/palette */
static volatile int ui_is_lens_wait = 0;/* 1 while showing M-Film's retracted-lens prompt (keeps Canon GUI mode 0) */
static volatile int ui_chain_open = -1; /* >=0: seamlessly chain to another FOS_OPEN_* screen under solid black */
static volatile int ui_lens_wait_start_ms = 0;
static volatile int ui_abort = 0;
static volatile int shutdown_cleaned = 0;
static void fill_both_vram_black(void);
static void clear_both_vram_empty(void);
static void hud_prerender_for_lv(void);
static int peaking_drawn = 0;
static int peak_dirty_num = 0;
static uint8_t peak_dirty_col_hi = 0;
static uint8_t peak_dirty_col_lo = 0;

static inline uint8_t lens_wait_bg_ix(void)
{
    return fos_ix(FC(RAMP_GRAY, 11));
}

static int lens_retracted_now(void)
{
    int gs_ok = (gui_state == GUISTATE_IDLE);
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
    if (filmroll_icu_keys_active && gui_state == 6)
        gs_ok = 1;
#endif
    int blocked = filmroll_is_lv_err_dialog() || !display_idle() || lens_retract_icu_detected;
    return ml_started && lv && !lv_paused && DISPLAY_IS_ON && CURRENT_GUI_MODE == 0 &&
           gs_ok && blocked && !film_movie_mode() && job_state_ready_to_take_pic() &&
           !get_halfshutter_pressed() && !ml_shutdown_requested;
}
static volatile int canon_handover = 0; /* the film OS closed with Canon's screen still held, for the HUD or the plate (hud_step) */
/* the bitmap buffer on the screen as we last drew in it (vram_moved); 0 once
 * Canon has its screen back, when its own flips are none of ours */
static const uint8_t *vram_shown = 0;
static int ui_after = 0;                /* what to do once it has let go */
static const char *ui_left_for = 0;     /* why fos_port_abort had it leave, for the log; 0 if it left by itself */
static int ui_last_mode_poke = 0;
static int ui_last_palette = 0;

enum { AFTER_APPLY = 1, AFTER_CANON_MENU = 2 };

/* buttons, from the GUI task to the film OS task */
#define KEYQ 32
static volatile int keyq[KEYQ];
static volatile int keyq_in = 0, keyq_out = 0;

static void keyq_push(int k)
{
    int next = (keyq_in + 1) % KEYQ;
    if (next != keyq_out)
    {
        keyq[keyq_in] = k;
        keyq_in = next;
    }
}

/* Our palette is fos_pal (RGB); the bitmap overlay wants Y, Cb, Cr and
 * an opacity code, which we copy from Canon's own white. One entry is
 * remembered so we notice when other code puts Canon's palette back. */
#define PALETTE_PROBE 200
static uint32_t palette_probe = 0;

/* a photograph on the screen: its colours in 1..photo_n, at photo_k/256;
 * ui_fade_k scales the UI palette (0 = black, 256 = full) for Prints-style fades. */
static int photo_mode = 0, photo_n = 0, photo_k = 256, ui_fade_k = 256;
static uint8_t photo_pal[FOS_PRINT_COLOURS][3];

static void delay_us_20bit(uint32_t us)
{
    uint32_t t0 = GET_DIGIC_TIMER();
    while (((GET_DIGIC_TIMER() - t0) & 0xFFFFFu) < us)
    {
        for (int i = 0; i < 32; i++) asm volatile("nop");
    }
}

#ifdef CONFIG_EOSM
/* EOS M (DIGIC 5, 2.0.2) native DispDev hardware double-buffering & dual-bank
 * palette registers, verified from ROM1.BIN (0xFF129FBC / 0xFF12A038 / 0xFFAA7D78):
 * - 0xC0F140D0 / 0xC0F140D4: BMP VRAM Even/Odd physical address (bmp_vram_info[0/1])
 * - 0xC0F14400 / 0xC0F14800: Hardware Palette Bank 0 / Bank 1
 * - 0xC0F143F8 (bit 0):      Hardware Palette Bank Select (0 = Bank 0, 1 = Bank 1)
 * - 0xC0F14078 (write 1):    Hardware VSync latch trigger (atomically commits both) */
#define DIGIC5_BMP_ADDR_EVEN  0xC0F140D0u
#define DIGIC5_BMP_ADDR_ODD   0xC0F140D4u
#define DIGIC5_PAL_BANK_SEL   0xC0F143F8u
#define DIGIC5_DISP_LATCH     0xC0F14078u
#define DIGIC5_DISP_STATUS    0xC0F1400Cu
#define DIGIC5_VBLANK_BIT     0x200u

static int hw_vram_slot = 0;
static int hw_vram_active = 0;
static int hw_pal_all_black = 0;

/* Wait until any pending DIGIC 5 DispDev register latch (0xC0F14078 bit 0)
 * has completed at VBlank. Verified on EOS M 2.0.2 hardware & ROM1.BIN
 * (0xFF129FBC..0xFF12A09C):
 * - 0xC0F140D0/D4 (BMP VRAM address) is shadow-latched by 0xC0F14078 at VBlank.
 * - 0xC0F143F8 (Palette Bank Select) takes effect IMMEDIATELY on the bus, so
 *   Canon's VdInterruptHandler writes it strictly INSIDE VBlank.
 * Arming 0xC0F14078 = 1 and waiting for bit 0 to self-clear wakes us at the
 * start of VBlank, so writing 0xC0F143F8 right after hw_wait_latch_done()
 * flips the palette bank cleanly inside VBlank AND in exact lockstep with any
 * pending BMP VRAM flip from fos_port_present() (zero mid-scanout tearing). */
static uint32_t hw_last_vblank_us = 0;
static int hw_vblank_valid = 0;

static void hw_wait_latch_done(void)
{
    static int vsync_logged = 0;
    if (!DISPLAY_IS_ON || ml_shutdown_requested || shutdown_cleaned) return;
    if (!((*(volatile uint32_t *) DIGIC5_DISP_LATCH) & 1u)) return;
    uint32_t t0 = GET_DIGIC_TIMER();
    while (((*(volatile uint32_t *) DIGIC5_DISP_LATCH) & 1u) &&
           ((GET_DIGIC_TIMER() - t0) & 0xFFFFFu) < 40000u)
    {
    }
    if (!((*(volatile uint32_t *) DIGIC5_DISP_LATCH) & 1u))
    {
        hw_last_vblank_us = GET_DIGIC_TIMER();
        hw_vblank_valid = 1;
    }
    if (!vsync_logged)
    {
        vsync_logged = 1;
        dbg("vsync: latch-done dt=%d us", (int) ((GET_DIGIC_TIMER() - t0) & 0xFFFFFu));
    }
}

static int hw_pal_active_bank(void)
{
    return (int) ((*(volatile uint32_t *) DIGIC5_PAL_BANK_SEL) & 1u);
}

static int hw_pal_begin_inactive(void)
{
    /* Calibrate 60 Hz VBlank phase if stale (and no BMP flip is already armed)
     * so even the first frame of a transition hits the CLI VBlank window cleanly. */
    if (DISPLAY_IS_ON && !ml_shutdown_requested && !shutdown_cleaned &&
        !((*(volatile uint32_t *) DIGIC5_DISP_LATCH) & 1u))
    {
        uint32_t since = (GET_DIGIC_TIMER() - hw_last_vblank_us) & 0xFFFFFu;
        if (!hw_vblank_valid || since >= 25000u)
        {
            *(volatile uint32_t *) DIGIC5_DISP_LATCH = 1u;
            hw_wait_latch_done();
        }
    }
    return (hw_pal_active_bank() ^ 1) ? 0x300 : 0;
}

static void hw_pal_commit_bank(int off)
{
    if (!DISPLAY_IS_ON || ml_shutdown_requested || shutdown_cleaned)
    {
        *(volatile uint32_t *) DIGIC5_PAL_BANK_SEL = off ? 1u : 0u;
        return;
    }
    if (!((*(volatile uint32_t *) DIGIC5_DISP_LATCH) & 1u))
        *(volatile uint32_t *) DIGIC5_DISP_LATCH = 1u;

    /* Spin with IRQs enabled until ~1.6 ms before expected VBlank, then hold
     * a short (<= 2.5 ms) CLI critical section so Canon's VdInterruptHandler
     * / GUI tasks cannot preempt ui_task between 0xC0F14078 clearing and
     * 0xC0F143F8 flipping (zero mid-scanout tearing). */
    uint32_t now = GET_DIGIC_TIMER();
    uint32_t since = (now - hw_last_vblank_us) & 0xFFFFFu;
    if (hw_vblank_valid && since < 25000u)
    {
        uint32_t t0 = now;
        while (((*(volatile uint32_t *) DIGIC5_DISP_LATCH) & 1u) &&
               ((GET_DIGIC_TIMER() - t0) & 0xFFFFFu) < 40000u)
        {
            uint32_t el = (GET_DIGIC_TIMER() - hw_last_vblank_us) & 0xFFFFFu;
            if (el >= 15000u)
            {
                uint32_t old = cli();
                uint32_t c0 = GET_DIGIC_TIMER();
                while (((*(volatile uint32_t *) DIGIC5_DISP_LATCH) & 1u) &&
                       ((GET_DIGIC_TIMER() - c0) & 0xFFFFFu) < 2500u)
                {
                }
                if (!((*(volatile uint32_t *) DIGIC5_DISP_LATCH) & 1u))
                {
                    *(volatile uint32_t *) DIGIC5_PAL_BANK_SEL = off ? 1u : 0u;
                    hw_last_vblank_us = GET_DIGIC_TIMER();
                    hw_vblank_valid = 1;
                    sei(old);
                    return;
                }
                sei(old);
                break;
            }
        }
    }
    hw_wait_latch_done();
    uint32_t old = cli();
    *(volatile uint32_t *) DIGIC5_PAL_BANK_SEL = off ? 1u : 0u;
    hw_last_vblank_us = GET_DIGIC_TIMER();
    hw_vblank_valid = 1;
    sei(old);
}

static uint8_t *hw_vram_front(void)
{
    uint8_t *real = bmp_vram_real();
    if (!hw_vram_active || !hw_vram_slot) return real;
    uint8_t *idle = bmp_vram_idle();
    return (idle && idle != real) ? idle : real;
}

static void hw_vram_restore(void)
{
    uint8_t *real = bmp_vram_real();
    if (hw_vram_active && real && DISPLAY_IS_ON)
    {
        uint32_t phys = ((uint32_t) (uintptr_t) real) & ~0x40000000u;
        *(volatile uint32_t *) DIGIC5_BMP_ADDR_EVEN = phys;
        *(volatile uint32_t *) DIGIC5_BMP_ADDR_ODD  = phys;
        *(volatile uint32_t *) DIGIC5_DISP_LATCH    = 1u;
    }
    hw_vram_slot = 0;
    hw_vram_active = 0;
}
#endif

#ifdef CONFIG_EOSM
static uint32_t canon_pal_saved[256];
static int canon_pal_ready = 0;

static void canon_pal_ensure_saved(void)
{
    if (canon_pal_ready) return;
    for (int i = 0; i < 256; i++)
        canon_pal_saved[i] = LCD_Palette[3 * i + 2];
    canon_pal_ready = 1;
}

/* Commit a 255-entry palette via Canon's native VBlank ISR (0xFF129FBC in ROM1.BIN):
 * writing entries into LCD_Palette[3*i + 2] and arming dirty flag LCD_Palette[1] = 1
 * causes Canon's VdInterruptHandler to copy all 256 entries into the inactive hardware
 * bank and flip 0xC0F143F8 atomically INSIDE the real hardware VBlank IRQ. */
static void hw_pal_commit_table(const uint32_t *entries)
{
    static int isr_logged = 0;
    if (!DISPLAY_IS_ON || ml_shutdown_requested || shutdown_cleaned) return;
    volatile uint32_t *pal = (volatile uint32_t *) LCD_Palette;
    uint32_t t0 = GET_DIGIC_TIMER();
    while (pal[1] && ((GET_DIGIC_TIMER() - t0) & 0xFFFFFu) < 40000u)
        msleep(1);
    for (int i = 0; i < 255; i++)
        pal[3 * i + 2] = entries[i];
    pal[1] = 1u;
    uint32_t t1 = GET_DIGIC_TIMER();
    while (pal[1] && ((GET_DIGIC_TIMER() - t1) & 0xFFFFFu) < 40000u)
    {
    }
    int done_by_isr = (pal[1] == 0u);
    if (!isr_logged)
    {
        isr_logged = 1;
        dbg("vsync: canon-isr=%d dt=%d us", done_by_isr, (int) ((GET_DIGIC_TIMER() - t1) & 0xFFFFFu));
    }
    if (!done_by_isr)
    {
        pal[1] = 0u;
        int bank_off = (hw_pal_active_bank() ^ 1) ? 0x300 : 0;
        for (int i = 0; i < 255; i++)
            EngDrvOut(LCD_Palette[3 * i + bank_off], entries[i]);
        hw_pal_commit_bank(bank_off);
    }
}
#endif

static void palette_ours()
{
    if (!DISPLAY_IS_ON || ml_shutdown_requested || shutdown_cleaned || ui_abort || (ui_is_lens_wait && (!lv || filmroll_lv_stop_seen))) return;
#ifdef CONFIG_EOSM
    canon_pal_ensure_saved();
    uint32_t white = canon_pal_saved[COLOR_WHITE];
    uint32_t blk   = canon_pal_saved[COLOR_BLACK];
#else
    uint32_t white = LCD_Palette[3 * COLOR_WHITE + 2];
    uint32_t blk   = LCD_Palette[3 * COLOR_BLACK + 2];
#endif
    /* Canon's white tells the opacity and where white sits in luma
     * (its own conversion puts it at 235, not 255) */
    uint32_t opaque = white & 0xFF000000;
    if ((opaque >> 24) < 2) opaque = 0x03000000;
    int white_y = (white >> 16) & 0xFF;
    if (white_y < 180) white_y = 235;
    uint8_t bg_ix = ui_is_lens_wait ? lens_wait_bg_ix() : 0;
#ifdef CONFIG_EOSM
    int use_dual = !ui_is_lens_wait;
    hw_pal_all_black = 0;
    uint32_t tbl[255];
    tbl[0] = blk;
#else
    EngDrvOut(LCD_Palette[0], blk);
    EngDrvOut(LCD_Palette[0x300], blk);
#endif
    for (int i = 1; i < 255; i++)
    {
        int si = i;
        if (ui_is_lens_wait && !photo_mode && bg_ix && bg_ix != COLOR_BLACK)
        {
            /* 2-way swap bg_ix <-> COLOR_BLACK (2) so EXTEND LENS background sits
             * in VRAM as Canon's COLOR_BLACK (0x3F000000): even if Canon reloads
             * its default palette mid-scanout on power-off, background stays black
             * instead of flashing bright green! */
            if (i == COLOR_BLACK) si = bg_ix;
            else if (i == bg_ix) si = COLOR_BLACK;
        }
        uint32_t entry;
        if (!photo_mode)
        {
            if (ui_fade_k >= 256)
                entry = opaque | fos_screen_yuv(si, white_y, scr_std, scr_sat, scr_warm, scr_bright);
            else
            {
                uint32_t c = fos_pal[si];
                uint32_t rgb = (uint32_t) ((((c >> 16) & 0xFF) * ui_fade_k) >> 8) << 16 |
                               (uint32_t) ((((c >> 8) & 0xFF) * ui_fade_k) >> 8) << 8 |
                               (uint32_t) (((c & 0xFF) * ui_fade_k) >> 8);
                entry = opaque | fos_screen_yuv_rgb(rgb, white_y, scr_std, scr_sat, scr_warm, scr_bright);
            }
        }
        else
        {
            const uint8_t *c = i <= photo_n ? photo_pal[i - 1] :
                               i >= FOS_FIXED_BASE && i < FOS_FIXED_BASE + FOS_FIXED_N ? fos_fixed_rgb[i - FOS_FIXED_BASE] : 0;
            uint32_t rgb = c ? (uint32_t) (c[0] * photo_k >> 8) << 16 | (uint32_t) (c[1] * photo_k >> 8) << 8 | (uint32_t) (c[2] * photo_k >> 8) : 0;
            entry = opaque | fos_screen_yuv_rgb(rgb, white_y, scr_std, scr_sat, scr_warm, scr_bright);
        }
        if (i == PALETTE_PROBE) palette_probe = entry;
#ifdef CONFIG_EOSM
        if (use_dual)
            tbl[i] = entry;
        else
#endif
        {
            EngDrvOut(LCD_Palette[3 * i], entry);
            EngDrvOut(LCD_Palette[3 * i + 0x300], entry);
        }
    }
#ifdef CONFIG_EOSM
    if (use_dual)
        hw_pal_commit_table(tbl);
    else
    {
        EngDrvOut(LCD_Palette[0], blk);
        EngDrvOut(LCD_Palette[0x300], blk);
    }
#endif
}

/* Hardware-lock ALL palette indices 0..254 (including transparent index 0) to
 * opaque black so GUI mode transitions can NEVER flash garbled colours or LiveView. */
static void palette_black()
{
#ifdef CONFIG_EOSM
    canon_pal_ensure_saved();
    uint32_t blk = canon_pal_saved[COLOR_BLACK];
    if (hw_pal_all_black)
    {
        if (LCD_Palette[2] == blk && LCD_Palette[3 * COLOR_WHITE + 2] == blk)
            return;
        hw_pal_all_black = 0;
    }
    uint32_t tbl[255];
    for (int i = 0; i < 255; i++)
        tbl[i] = blk;
    hw_pal_commit_table(tbl);
    int other_off = hw_pal_active_bank() ? 0 : 0x300;
    for (int i = 0; i < 255; i++)
        EngDrvOut(LCD_Palette[3 * i + other_off], blk);
    hw_pal_all_black = 1;
    return;
#else
    uint32_t blk = LCD_Palette[3 * COLOR_BLACK + 2];
    for (int i = 0; i < 255; i++)
    {
        EngDrvOut(LCD_Palette[3 * i], blk);
        EngDrvOut(LCD_Palette[3 * i + 0x300], blk);
    }
#endif
}

static void palette_canon()
{
#ifdef CONFIG_EOSM
    canon_pal_ensure_saved();
    hw_pal_all_black = 0;
    hw_pal_commit_table(canon_pal_saved);
    int other_off = hw_pal_active_bank() ? 0 : 0x300;
    for (int i = 0; i < 255; i++)
        EngDrvOut(LCD_Palette[3 * i + other_off], canon_pal_saved[i]);
#else
    for (int i = 0; i < 255; i++)
    {
        EngDrvOut(LCD_Palette[3 * i], LCD_Palette[3 * i + 2]);
        EngDrvOut(LCD_Palette[3 * i + 0x300], LCD_Palette[3 * i + 2]);
    }
#endif
}

/* Blend Canon's hardware palette (0..254) smoothly toward 100% opaque pure black
 * using DIGIC 5's native 6-bit hardware opacity (0x00..0x3F).
 * p = 0: exact Canon palette (index 0 transparent -> LiveView);
 * p = 63: 100% opaque pure black (identical to palette_black()). */
static void palette_blend_black(int p)
{
    if (p <= 0)
    {
        palette_canon();
        return;
    }
    if (p >= 63)
    {
        palette_black();
        return;
    }
    int inv = 63 - p;
    uint32_t v0 = (uint32_t) p << 24;   /* index 0: pure black Y=0, Cb=0, Cr=0 at opacity p */
#ifdef CONFIG_EOSM
    canon_pal_ensure_saved();
    hw_pal_all_black = 0;
    uint32_t tbl[255];
    tbl[0] = v0;
#else
    EngDrvOut(LCD_Palette[0], v0);
    EngDrvOut(LCD_Palette[0x300], v0);
#endif
    for (int i = 1; i < 255; i++)
    {
#ifdef CONFIG_EOSM
        uint32_t c = canon_pal_saved[i];
#else
        uint32_t c = LCD_Palette[3 * i + 2];
#endif
        int a0 = (int) ((c >> 24) & 0x3F);
        int y0 = (int) ((c >> 16) & 0xFF);
        int cb0 = (int) (int8_t) ((c >> 8) & 0xFF);
        int cr0 = (int) (int8_t) (c & 0xFF);
        int a = a0 + ((63 - a0) * p) / 63;
        int y = (y0 * inv) / 63;
        int cb = (cb0 * inv) / 63;
        int cr = (cr0 * inv) / 63;
        uint32_t v = ((uint32_t) a << 24) | ((uint32_t) y << 16) |
                     ((uint32_t) (uint8_t) cb << 8) | (uint32_t) (uint8_t) cr;
#ifdef CONFIG_EOSM
        tbl[i] = v;
#else
        EngDrvOut(LCD_Palette[3 * i], v);
        EngDrvOut(LCD_Palette[3 * i + 0x300], v);
#endif
    }
#ifdef CONFIG_EOSM
    hw_pal_commit_table(tbl);
#endif
}

/* Hardware-synced dual-bank palette fade from LiveView + HUD to opaque black.
 * On EOS M (DIGIC 5), each step writes the inactive palette bank and latches
 * atomically at 60 Hz VSync (zero tearing). With Fade OFF, a single atomic
 * VSync bank flip switches cleanly in 1 frame with zero ramp. */
static void palette_fade_to_black(void)
{
#ifdef CONFIG_EOSM
    if (!page_fade)
    {
        if (DISPLAY_IS_ON && !ml_shutdown_requested) palette_black();
        return;
    }
    for (int p = 13; p < 63; p += 13)
    {
        if (!DISPLAY_IS_ON || ml_shutdown_requested) return;
        palette_blend_black(p);
    }
    if (DISPLAY_IS_ON && !ml_shutdown_requested)
        palette_black();
#else
    if (!page_fade)
    {
        for (int p = 3; p <= 63; p += 3)
        {
            if (!DISPLAY_IS_ON || ml_shutdown_requested) return;
            palette_blend_black(p);
            if (p < 63) delay_us_20bit(900u);
        }
        return;
    }
    for (int p = 3; p <= 63; p += 3)
    {
        if (!DISPLAY_IS_ON || ml_shutdown_requested) return;
        palette_blend_black(p);
        if (p < 63)
            delay_us_20bit(3500u);
    }
#endif
}

/* Ensure HUD key palette indices remain 100% opaque (0x3F) in hardware and
 * index 0 remains fully transparent (0x00000000). On EOS M 2.0.2, Canon's
 * LiveView / PROP_GUI_STATE=6 transitions can reload translucent (<0x3F)
 * hardware palette entries, making the AF box appear semi-transparent. */
static void hud_palette_ensure_opaque(int log_drift)
{
    static const uint8_t key_ix[8] = {
        COLOR_WHITE, COLOR_BLACK, COLOR_GREEN2, COLOR_GREEN1,
        COLOR_RED, COLOR_DARK_RED, COLOR_YELLOW, COLOR_ORANGE
    };
    static int drift_logs = 0;
    if (!DISPLAY_IS_ON || ml_shutdown_requested || shutdown_cleaned) return;
    int drifted = 0;
    int drift_idx = -1;
    uint32_t drift_hw = 0;
#ifdef CONFIG_EOSM
    int act_off = hw_pal_active_bank() ? 0x300 : 0;
#else
    int act_off = 0;
#endif
    uint32_t hw0 = shamem_read(LCD_Palette[act_off]);
    if (hw0 != 0)
    {
        drifted = 1;
        drift_idx = 0;
        drift_hw = hw0;
    }
    for (int k = 0; k < 8 && !drifted; k++)
    {
        int idx = key_ix[k];
        uint32_t hw = shamem_read(LCD_Palette[3 * idx + act_off]);
        if ((hw & 0x3F000000u) != 0x3F000000u)
        {
            drifted = 1;
            drift_idx = idx;
            drift_hw = hw;
        }
    }
    if (!drifted) return;
    EngDrvOut(LCD_Palette[0], 0);
    EngDrvOut(LCD_Palette[0x300], 0);
#ifdef CONFIG_EOSM
    canon_pal_ensure_saved();
#endif
    for (int k = 0; k < 8; k++)
    {
        int idx = key_ix[k];
#ifdef CONFIG_EOSM
        uint32_t v = (canon_pal_saved[idx] & 0x00FFFFFFu) | 0x3F000000u;
#else
        uint32_t v = (LCD_Palette[3 * idx + 2] & 0x00FFFFFFu) | 0x3F000000u;
#endif
        EngDrvOut(LCD_Palette[3 * idx], v);
        EngDrvOut(LCD_Palette[3 * idx + 0x300], v);
    }
    for (int g = COLOR_GRAY(0); g <= COLOR_GRAY(100); g++)
    {
#ifdef CONFIG_EOSM
        uint32_t v = (canon_pal_saved[g] & 0x00FFFFFFu) | 0x3F000000u;
#else
        uint32_t v = (LCD_Palette[3 * g + 2] & 0x00FFFFFFu) | 0x3F000000u;
#endif
        EngDrvOut(LCD_Palette[3 * g], v);
        EngDrvOut(LCD_Palette[3 * g + 0x300], v);
    }
    if (log_drift && !get_halfshutter_pressed() && lv_focus_status != 3 && drift_logs++ < 8)
        dbg("hud: pal drifted idx=%d hw=%08x -> restored opaque", drift_idx, (unsigned int) drift_hw);
}

/* Hardware-synced dual-bank palette fade from opaque black to LiveView + HUD. */
static void palette_fade_from_black(void)
{
#ifdef CONFIG_EOSM
    if (!page_fade)
    {
        palette_canon();
        hud_palette_ensure_opaque(0);
        return;
    }
    for (int p = 52; p >= 13; p -= 13)
    {
        if (!DISPLAY_IS_ON || ml_shutdown_requested)
        {
            palette_canon();
            return;
        }
        palette_blend_black(p);
    }
    palette_canon();
    hud_palette_ensure_opaque(0);
#else
    if (!page_fade)
    {
        for (int p = 60; p >= 3; p -= 3)
        {
            if (!DISPLAY_IS_ON || ml_shutdown_requested)
            {
                palette_canon();
                return;
            }
            palette_blend_black(p);
            delay_us_20bit(900u);
        }
        palette_canon();
        hud_palette_ensure_opaque(0);
        return;
    }
    for (int p = 60; p >= 3; p -= 3)
    {
        if (!DISPLAY_IS_ON || ml_shutdown_requested)
        {
            palette_canon();
            return;
        }
        palette_blend_black(p);
        delay_us_20bit(3500u);
    }
    palette_canon();
    hud_palette_ensure_opaque(0);
#endif
}

/* Canon letting go of the hold on its screen (WINSYS_BMP_DIRTY_BIT_NEG):
 * taken again, so it doesn't draw over ours (#64). Unless it keeps
 * happening: on the 100D (#73) 0.1.6 took it again and again, Canon kept
 * flipping its buffers in answer, and the film OS did nothing but redraw,
 * with Canon still getting the buttons. After a few times in a row the hold
 * is left alone until the camera is restarted, and the camera works as it
 * did on 0.1.5, where the hold was taken once. 1 if it was taken again. */
static int hold_given_up = 0;

static int hold_again(const char *who)
{
    static int times = 0, lost = 0, since = 0;
    if (hold_given_up) return 0;
    int now = get_ms_clock();
    if (!since || now - since > 3000) { since = now ? now : 1; lost = 0; }
    if (++lost > 4)
    {
        hold_given_up = 1;
        dbg("%s: Canon took its screen back %d times in 3 s: this camera doesn't keep the hold, "
            "not taking it again until a restart (#73)", who, lost);
        return 0;
    }
    canon_gui_disable_front_buffer();
    if (times++ % 50 == 0) dbg("%s: Canon took its screen back, held again (seen %d time%s so far)", who, times, times == 1 ? "" : "s");
    return 1;
}

/* Take the display from Canon's GUI the same way the ML menu does:
 * switch Canon to the ML menu GUI mode (LiveView stops drawing its
 * overlays and stops handling keys), wait for it to land, stop Canon from
 * flipping its own bitmap buffer, then turn the bitmap layer back on for
 * us. In that order: ML's menu does the same (piggyback_canon_menu), and
 * 0.1.6, which held the buffer from before the switch so Canon's own menu
 * wouldn't show for a moment outside LiveView (#19), left the 100D with the
 * hold never sticking and the buttons going to Canon (#73). The wait ends
 * as soon as Canon reports the mode, rather than after a fixed 200 ms, so
 * Canon's menu shows for less of a moment than on 0.1.5. On a DSLR shot
 * through its viewfinder the display may be off, and may come on only after
 * Canon reports the mode; the film OS leaves when it finds it off
 * (fos_port_abort). So where it is still off after that wait, it is waited
 * for too, as ML does after asking for Canon's menu (enter_menu_mode): before
 * the hold, so Canon has put its own screen up, and for 1 s at most. */
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
/* EOS M 2.0.2 ICU (sub-CPU) steals REAR WHEEL (Av/Tv), RIGHT (Flash), and LEFT (MF -> 0x50!)
 * whenever PROP_GUI_STATE == 0 (GUISTATE_IDLE), forwarding only 0x54 (COM_SW_SOMETHING).
 * Sending PROP_GUI_STATE = 6 ("LV Set") unlocks raw 0x02/0x03, 0x26/0x27, 0x28/0x29 from the ICU,
 * while handle_other_events() swallows type=1 param=8 so Canon's main CPU stays in LiveViewApp.
 * On half-shutter press (0x50), we immediately restore PROP_GUI_STATE = 0 for native AF/capture. */
static void eosm_icu_keys_release(int swallow_zero, int now)
{
    int was_active = filmroll_icu_keys_active;
    /* Set swallow window BEFORE clearing filmroll_icu_keys_active so no race window
     * can let Canon's GUI_ChangeMode(0) (0x803 + 0x10000020) kill LiveViewApp. */
    if (swallow_zero)
        filmroll_icu_swallow_0_until = now + 800;
    else
        filmroll_icu_swallow_0_until = 0;
    filmroll_icu_keys_active = 0;
    if (was_active || gui_state == 6)
    {
        uint32_t st0 = 0;
        prop_request_change(PROP_GUI_STATE, &st0, sizeof(st0));
    }
}

static int eosm_icu_want(int now)
{
    /* Wait until the boot loading curtain has handed off to the HUD before
     * switching PROP_GUI_STATE 0 -> 6, otherwise Canon wipes the BMP buffer
     * mid-loading screen and causes a 1-frame blink on READY. */
    return (filmroll_boot_curtain_done && !boot_black_locked && lv && (display_idle() || gui_state == 6) && !ui_running &&
            !lens_retract_icu_detected && !filmroll_is_lv_err_dialog() && !canon_menu_allowed && !wake_from_sleep &&
            !ml_shutdown_requested && DISPLAY_IS_ON && CURRENT_GUI_MODE == 0 &&
            !get_halfshutter_pressed() && job_state_ready_to_take_pic() &&
            !is_movie_mode() && now >= icu_unlock_after_ms && (now - last_shot_ms > 1500));
}

static void eosm_icu_keys_step(void)
{
    static int icu_reject_streak = 0;
    static int icu_last_try_ms = 0;
    static int gs6_stable_since = 0;
    int now = get_ms_clock();
    int want = eosm_icu_want(now);
    if (want)
    {
        if (gui_state == 6)
        {
            if (!gs6_stable_since) gs6_stable_since = now ? now : 1;
            else if (now - gs6_stable_since >= 800) icu_reject_streak = 0;
        }
        else
        {
            gs6_stable_since = 0;
            if (!filmroll_icu_keys_active || gui_state == GUISTATE_IDLE)
            {
                /* Stepped backoff when Canon transiently bounces PROP_GUI_STATE 6 -> 0
                 * during early LV settle; never misclassify as retracted lens. */
                int retry_ms = (icu_reject_streak >= 3) ? 1000 : (now < 6500 ? 600 : 250);
                if (now - icu_unlock_last_req_ms >= retry_ms)
                {
                    static int logged = 0;
                    if (filmroll_icu_keys_active && icu_last_try_ms && (now - icu_last_try_ms <= 2200))
                    {
                        if (icu_reject_streak < 10) icu_reject_streak++;
                    }
                    else
                    {
                        icu_reject_streak = 0;
                    }
                    icu_last_try_ms = now;
                    filmroll_icu_keys_active = 1;
                    filmroll_icu_swallow_0_until = 0;
                    icu_unlock_last_req_ms = now;
                    uint32_t st6 = 6;
                    prop_request_change(PROP_GUI_STATE, &st6, sizeof(st6));
                    if (logged++ < 6)
                        dbg("icu: raw keys unlocked (PROP_GUI_STATE 0 -> 6, gs=%d)", gui_state);
                }
            }
        }
    }
    else
    {
        icu_reject_streak = 0;
        gs6_stable_since = 0;
        if (filmroll_icu_keys_active)
        {
            /* Never arm the type=1 param=0 swallow window once LiveView or LCD
             * turns off (power-off / sensor-cleaning transition!). */
            eosm_icu_keys_release(!ml_shutdown_requested && lv && DISPLAY_IS_ON, now);
        }
    }
}
#endif

static void boot_curtain_finish(int brief_ready)
{
    static int curtain_logged = 0;
    if (!filmroll_boot_curtain_done)
    {
        filmroll_boot_stage = 5;
        if (brief_ready && DISPLAY_IS_ON)
            msleep(70);                     /* let 100% READY be visible cleanly */
        filmroll_boot_curtain_done = 1;
    }
    for (int i = 0; i < 10 && !filmroll_boot_curtain_stopped; i++)
        msleep(10);
    if (!curtain_logged)
    {
        curtain_logged = 1;
        dbg("boot curtain: t_disp=%d t_init=%d flags=%d t_draw=%d wipes=%d",
            filmroll_boot_t_disp, filmroll_boot_t_init, filmroll_boot_init_flags,
            filmroll_boot_t_draw, filmroll_boot_wipes);
    }
}

/* DIGIC 5 LiveView hardware saturation register (0xC0F140c4): 0x0000 = pure
 * monochrome EVF/LCD preview (Leica / cinema-monitor style, 0% CPU, 30 fps,
 * never affects RAW/JPEG capture); 0x8080 = normal colour LiveView. */
static int peaking_bw_active = 0;
static void peaking_bw_set(int enable)
{
    if (enable)
    {
        if (!lv || !DISPLAY_IS_ON || lens_info.job_state || ml_shutdown_requested) return;
        int cur = (int) shamem_read(0xC0F140c4) & 0xFF;
        if (cur != 0)
            EngDrvOutLV(0xC0F140c4, 0x0000);
        peaking_bw_active = 1;
    }
    else if (peaking_bw_active)
    {
        if (!lens_info.job_state)
        {
            if (lv && !ml_shutdown_requested)
                EngDrvOutLV(0xC0F140c4, 0x8080);
            else
                EngDrvOut(0xC0F140c4, 0x8080);
        }
        peaking_bw_active = 0;
    }
}

static void film_ui_open(int chained)
{
    int from_boot = !filmroll_boot_curtain_done;
    /* Wait for any in-flight hud_step() draw to finish before touching VRAM/palette. */
    for (int i = 0; i < 25 && hud_in_tick; i++)
        msleep(2);
    peaking_bw_set(0);
    boot_curtain_finish(0);
    NotifyBoxHide();
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
    /* Release our LV ICU key-unlock BEFORE blacking out the screen. For
     * lens-wait we stay in Canon GUI mode 0, so release non-blockingly and
     * keep the swallow window armed so async PROP_GUI_STATE 6 -> 0 cannot
     * kill LiveViewApp. */
    if (filmroll_icu_keys_active || gui_state == 6)
    {
        eosm_icu_keys_release(1, get_ms_clock());
        if (!ui_is_lens_wait)
        {
            for (int i = 0; i < 10 && gui_state == 6; i++)
                msleep(5);
            msleep(20);
            filmroll_icu_swallow_0_until = 0;
        }
    }
#endif
    if (ui_is_lens_wait)
    {
        filmroll_lv_stop_seen = 0;
        /* Keep Canon GUI mode at 0 so Canon's hidden collapsible-lens dialog
         * continues monitoring the barrel switch and immediately flips
         * display_idle() 0 -> 1 once extended. Smoothly hardware-alpha fade
         * LiveView -> black (zero top/bottom scanout split), then fill VRAM
         * and keep palette_black() locked before fos_ui_run's fade-in. */
        if (DISPLAY_IS_ON)
        {
            canon_gui_disable_front_buffer();
            if (!from_boot && !chained && lv)
            {
                bmp_on();
                palette_fade_to_black();
            }
            else
            {
                palette_black();
            }
            fill_both_vram_black();
            CancelDateTimer();
            bmp_on();
            palette_black();
        }
        ui_lens_wait_start_ms = get_ms_clock();
        ui_last_mode_poke = ui_lens_wait_start_ms;
        idle_wakeup_reset_counters(-10);
        dbg("film os: open (lens wait, gui=%d real=%x idle=%x chained=%d)",
            CURRENT_GUI_MODE,
            (unsigned int) (uintptr_t) bmp_vram_real(),
            (unsigned int) (uintptr_t) bmp_vram_idle(),
            chained);
        return;
    }
    /* Smoothly hardware-alpha fade LiveView -> opaque black BEFORE SetGUIRequestMode
     * so LiveView -> UI transitions are completely tear-free and visually unified. */
    if (DISPLAY_IS_ON)
    {
        canon_gui_disable_front_buffer();
        if (!from_boot && !chained && lv)
        {
            bmp_on();
            palette_fade_to_black();
        }
        else
        {
            palette_black();
        }
        BMP_LOCK( bmp_fill(COLOR_BLACK, BMP_W_MINUS, BMP_H_MINUS, BMP_TOTAL_WIDTH, BMP_TOTAL_HEIGHT); )
        if (!from_boot && lv) bmp_on();
        palette_black();
    }
    int on_before = DISPLAY_IS_ON, waited = 0;
    SetGUIRequestMode(GUIMODE_ML_MENU);
    int t0 = get_ms_clock();
    for (int i = 0; i < 125; i++)
    {
        if (CURRENT_GUI_MODE == GUIMODE_ML_MENU) break;
        if (DISPLAY_IS_ON) palette_black();
        msleep(2);
    }
    if (!DISPLAY_IS_ON)
    {
        fake_simple_button(MLEV_TURN_ON_DISPLAY);
        int t1 = get_ms_clock();                /* by the clock: a sleep may take longer than asked */
        while (!DISPLAY_IS_ON && get_ms_clock() - t1 < 1000 &&
               !ui_abort && !ml_shutdown_requested && !get_halfshutter_pressed())
            msleep(10);
        waited = get_ms_clock() - t1;
        msleep(DISPLAY_IS_ON ? 20 : 0);
    }
    int on = DISPLAY_IS_ON;
    photo_mode = 0;
    ui_fade_k = 0;
    photo_k = 0;
#ifdef CONFIG_EOSM
    hw_vram_slot = 0;
    hw_vram_active = 0;
#endif
    if (on) palette_black();
    canon_gui_disable_front_buffer();
    CancelDateTimer();
    /* Lock hardware palette black and fill BOTH buffers opaque black so Canon's
     * 1-frame overdraw during GUIMODE_ML_MENU entry never flashes on screen. */
    if (on)
    {
        uint8_t *real = bmp_vram_real();
        uint8_t *idle = bmp_vram_idle();
        BMP_LOCK(
            bmp_fill(COLOR_BLACK, BMP_W_MINUS, BMP_H_MINUS, BMP_TOTAL_WIDTH, BMP_TOTAL_HEIGHT);
            if (idle && idle != real)
            {
                for (int y = BMP_H_MINUS; y < BMP_H_PLUS; y++)
                    memset(idle + BMP_W_MINUS + y * BMPPITCH, COLOR_BLACK, BMP_TOTAL_WIDTH);
            }
        )
        bmp_on();
    }
    ui_last_mode_poke = get_ms_clock();
    dbg("film os: open; Canon GUI mode %d (asked %d) after %d ms, hold %s; display %s before, %s at the hold (waited %d ms)",
        CURRENT_GUI_MODE, GUIMODE_ML_MENU, ui_last_mode_poke - t0, hold_given_up ? "given up" : "taken",
        on_before ? "on" : "off", on ? "on" : "off", waited);
    dbg("state[ui]: gui=%d gs=%d uilock=%x recgate=%x mode=%d iso=%d/%d lock=%d afsys=%d",
        CURRENT_GUI_MODE, gui_state, icu_uilock,
#ifdef CONFIG_EOSM
        (unsigned int) (*(volatile uint32_t *) 0x3df5c),
#else
        0u,
#endif
        shooting_mode, lens_info.raw_iso, lens_info.iso, iso_lock, lv_af_system);
}

static void peaking_erase_dirty(uint8_t *cur_bv);

static void fill_both_vram_black(void)
{
    uint8_t *cur  = bmp_vram();
    uint8_t *real = bmp_vram_real();
    uint8_t *idle = bmp_vram_idle();
    BMP_LOCK(
        bmp_fill(COLOR_BLACK, BMP_W_MINUS, BMP_H_MINUS, BMP_TOTAL_WIDTH, BMP_TOTAL_HEIGHT);
        if (real && real != cur)
        {
            for (int y = BMP_H_MINUS; y < BMP_H_PLUS; y++)
                memset(real + BMP_W_MINUS + y * BMPPITCH, COLOR_BLACK, BMP_TOTAL_WIDTH);
        }
        if (idle && idle != real && idle != cur)
        {
            for (int y = BMP_H_MINUS; y < BMP_H_PLUS; y++)
                memset(idle + BMP_W_MINUS + y * BMPPITCH, COLOR_BLACK, BMP_TOTAL_WIDTH);
        }
    )
}

static void clear_both_vram_empty(void)
{
    uint8_t *cur  = bmp_vram();
    uint8_t *real = bmp_vram_real();
    uint8_t *idle = bmp_vram_idle();
    BMP_LOCK(
        bmp_fill(0, BMP_W_MINUS, BMP_H_MINUS, BMP_TOTAL_WIDTH, BMP_TOTAL_HEIGHT);
        if (real && real != cur)
        {
            for (int y = BMP_H_MINUS; y < BMP_H_PLUS; y++)
                memset(real + BMP_W_MINUS + y * BMPPITCH, 0, BMP_TOTAL_WIDTH);
        }
        if (idle && idle != real && idle != cur)
        {
            for (int y = BMP_H_MINUS; y < BMP_H_PLUS; y++)
                memset(idle + BMP_W_MINUS + y * BMPPITCH, 0, BMP_TOTAL_WIDTH);
        }
    )
}

static volatile int shot_bmp_hidden = 0; /* BMP overlay hidden during post-shot return to LV */

/* Deterministic, idempotent power-off cleanup: called synchronously from
 * filmos_deinit() (PROP_TERMINATE_SHUT_REQ) AND after filmroll_task() exits
 * TASK_LOOP, so Canon's front buffer and ICU PROP_GUI_STATE=6 are ALWAYS
 * released immediately even when ml_shutdown_requested fires during msleep().
 * Uses RAM/MMIO only (never SD card I/O) so it is safe from PropMgr context. */
static void filmroll_shutdown_cleanup(void)
{
    if (shutdown_cleaned) return;
    shutdown_cleaned = 1;
    peaking_bw_set(0);
    lens_retract_icu_detected = 0;
    boot_black_locked = 0;
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
    eosm_icu_keys_release(0, get_ms_clock());
#endif
    shot_bmp_hidden = 0;
    if (ui_running)
    {
        /* Power-off from M-Film UI / Playback: lock black palette and fill BOTH
         * VRAM buffers with opaque COLOR_BLACK (2) BEFORE restoring Canon's
         * palette so M-Film's custom indices NEVER flash green on Sensor Cleaning. */
        peaking_drawn = 0;
        peak_dirty_num = 0;
        palette_black();
        fill_both_vram_black();
        palette_canon();
        canon_gui_enable_front_buffer(0);
    }
    else if (canon_gui_front_buffer_disabled())
    {
        /* Power-off while we still hold Canon's front buffer (LiveView):
         * NEVER do a full-screen VRAM fill here — Canon's Sensor Cleaning task
         * draws its black background + static "Sensor cleaning" text synchronously
         * on LV stop, and any full-screen fill wipes that static text. Only erase
         * residual peaking pixels, restore Canon's palette, and release immediately. */
        if (peak_dirty_num > 0)
            peaking_erase_dirty(bmp_vram());
        peaking_drawn = 0;
        peak_dirty_num = 0;
        palette_canon();
        canon_gui_enable_front_buffer(0);
    }
    else
    {
        /* Canon ALREADY owns the front buffer and may already be drawing Sensor Cleaning.
         * NEVER call clear_both_vram_empty() here (that would erase Sensor Cleaning!);
         * only erase any remaining peaking pixels if peaking was drawn without HUD hold. */
        if (peak_dirty_num > 0)
            peaking_erase_dirty(bmp_vram());
        peaking_drawn = 0;
    }
}

/* Returns 1 if the collapsible lens is still retracted after returning to
 * Canon GUI mode 0 and ui_task should chain directly back into FOS_OPEN_LENS
 * under solid hardware black (never flashing Canon's native lens dialog). */
static int film_ui_close()
{
    photo_mode = 0;
#ifdef CONFIG_EOSM
    hw_vram_restore();
#endif
    if (ml_shutdown_requested)
    {
        /* Power-off exit from M-Film UI or Playback:
         * lock black + fill BOTH buffers black BEFORE restoring Canon's palette. */
        filmroll_shutdown_cleanup();
        vram_shown = 0;
        canon_handover = 0;
        return 0;
    }
    if (filmroll_lv_stop_seen || (!lv && !DISPLAY_IS_ON))
    {
        /* Display-off / auto-sleep / early power-off exit from M-Film UI:
         * cleanly blank M-Film's custom-palette VRAM and restore Canon's palette
         * + front buffer, WITHOUT latching shutdown_cleaned = 1 (so waking up
         * from auto-sleep never permanently disables fos_port_present/palette!). */
        peaking_bw_set(0);
        peaking_drawn = 0;
        peak_dirty_num = 0;
        palette_black();
        fill_both_vram_black();
        palette_canon();
        canon_gui_enable_front_buffer(0);
        vram_shown = 0;
        canon_handover = 0;
        return 0;
    }
    if (ui_after & AFTER_CANON_MENU)
    {
        /* Entering Canon's native menu: do NOT transition through mode 0 (LiveView)!
         * Keep hardware palette 0..254 locked opaque black; ui_task switches directly
         * GUIMODE_ML_MENU -> GUIMODE_MENU so LiveView never flashes. */
        palette_black();
        canon_gui_disable_front_buffer();
        fill_both_vram_black();
        if (DISPLAY_IS_ON) bmp_on();
        canon_handover = 0;
        return 0;
    }
    if (ui_is_lens_wait)
    {
        canon_handover = 0;
        if (!ml_shutdown_requested && !filmroll_lv_stop_seen && lv && DISPLAY_IS_ON)
        {
            /* Clear both VRAMs and pre-render the M-Film HUD under solid opaque
             * black, then fade LiveView + HUD in together on the exact same frame.
             * Call bmp_on() AFTER the fade so palette_disable(0) never breaks
             * palette_black() when _bmp_unmuted is still 0 on cold boot. */
            palette_black();
            canon_gui_disable_front_buffer();
            clear_both_vram_empty();
            hud_prerender_for_lv();
            palette_fade_from_black();
            if (DISPLAY_IS_ON && !ml_shutdown_requested)
            {
                bmp_on();
                hud_palette_ensure_opaque(0);
            }
            if (HUD_HOLDS && DISPLAY_IS_ON && !ml_shutdown_requested)
            {
                canon_gui_disable_front_buffer();
                canon_handover = 1;
                return 0;
            }
            vram_shown = 0;
            canon_gui_enable_front_buffer(0);
            if (!ml_shutdown_requested && DISPLAY_IS_ON)
                bmp_on();
            return 0;
        }
        /* Power-off / display-off path: fill both VRAMs with opaque COLOR_BLACK (2)
         * BEFORE restoring Canon's palette so Canon's Sensor Cleaning screen draws
         * on solid pure black (no green flash and no frozen LiveView behind it). */
        lens_retract_icu_detected = 0;
        fill_both_vram_black();
        palette_canon();
        vram_shown = 0;
        canon_gui_enable_front_buffer(0);
        if (!ml_shutdown_requested && !shutdown_cleaned && DISPLAY_IS_ON)
            bmp_on();
        return 0;
    }
    /* Keep hardware palette locked opaque black while switching back to mode 0
     * so if the collapsible lens is still retracted, Canon's native dialog
     * never flashes before we chain straight back into FOS_OPEN_LENS. */
    if (DISPLAY_IS_ON)
    {
        palette_black();
        canon_gui_disable_front_buffer();
        fill_both_vram_black();
    }
    if (CURRENT_GUI_MODE != 0)
        SetGUIRequestMode(0);
    for (int i = 0; i < 125 && CURRENT_GUI_MODE != 0; i++)
    {
        if (DISPLAY_IS_ON) palette_black();
        msleep(2);
    }
    /* Settle window (20 ms): if an in-flight GUIMODE_ML_MENU (93) poke lands right as
     * Film OS closes, dismiss it cleanly under hardware black before revealing LV. */
    for (int i = 0; i < 10; i++)
    {
        if (CURRENT_GUI_MODE != 0)
        {
            SetGUIRequestMode(0);
            for (int j = 0; j < 25 && CURRENT_GUI_MODE != 0; j++)
            {
                if (DISPLAY_IS_ON) palette_black();
                msleep(2);
            }
        }
        if (DISPLAY_IS_ON) palette_black();
        msleep(2);
    }
    if (lv && !DISPLAY_IS_ON && !ml_shutdown_requested)
    {
        fake_simple_button(MLEV_TURN_ON_DISPLAY);
        for (int i = 0; i < 15 && !DISPLAY_IS_ON; i++)
            msleep(10);
    }
    if (lens_retracted_now())
    {
        if (DISPLAY_IS_ON)
        {
            palette_black();
            canon_gui_disable_front_buffer();
            fill_both_vram_black();
            bmp_on();
            palette_black();
        }
        canon_handover = 0;
        return 1;
    }
    canon_handover = 0;
    if (!ml_shutdown_requested && lv && DISPLAY_IS_ON)
    {
        /* Clear both VRAMs and pre-render the M-Film HUD under solid opaque
         * black, then fade LiveView + HUD in together on the exact same frame. */
        palette_black();
        canon_gui_disable_front_buffer();
        clear_both_vram_empty();
        hud_prerender_for_lv();
        palette_fade_from_black();
        if (DISPLAY_IS_ON && !ml_shutdown_requested)
        {
            bmp_on();
            hud_palette_ensure_opaque(0);
        }
        if (HUD_HOLDS && DISPLAY_IS_ON && !ml_shutdown_requested)
        {
            canon_gui_disable_front_buffer();
            canon_handover = 1;
            return 0;
        }
        vram_shown = 0;
        canon_gui_enable_front_buffer(0);
        redraw();
        if (DISPLAY_IS_ON) bmp_on();
        return 0;
    }
    palette_black();
    fill_both_vram_black();
    palette_canon();
    vram_shown = 0;
    canon_gui_enable_front_buffer(0);
    return 0;
}

static void screen_dim(int on);

/* frame times are kept while the film OS runs and logged when it closes:
 * writing the card in the middle of an animation would stall it */
static struct fos_stat stat_all;

static void ui_task(int open)
{
    int chained = 0;
    int ran = 0, on = 0, gui = 0;
    const char *why = "by itself";
    for (;;)
    {
        keyq_in = keyq_out = 0;
        ui_abort = 0;
        ui_after = 0;
        ui_left_for = 0;
        ui_chain_open = -1;
        film_ui_open(chained);
        DBG_STATE("film os: open");
        memset(&stat_all, 0, sizeof(stat_all));

        int t0 = get_ms_clock();
        fos_ui_run(open);
        ran = get_ms_clock() - t0;
        on = DISPLAY_IS_ON;
        gui = CURRENT_GUI_MODE;
        why = ui_left_for ? ui_left_for : "by itself";

        /* Seamless handoff from EXTEND LENS -> Home/Prints/Shelf under solid black */
        if (ui_is_lens_wait && ui_chain_open >= 0 && !ml_shutdown_requested && DISPLAY_IS_ON)
        {
            int next = ui_chain_open;
            ui_chain_open = -1;
            palette_black();
            canon_gui_disable_front_buffer();
            fill_both_vram_black();
            ui_is_lens_wait = 0;
            open = next;
            chained = 1;
            dbg("film os: lens wait -> open %d", open);
            continue;
        }

        int reenter_lens = film_ui_close();
        if (reenter_lens && !ml_shutdown_requested && DISPLAY_IS_ON)
        {
            if (ui_after & AFTER_APPLY)
            {
                apply_film(roll_film);
                expsim_due = 1;
                beep();
                ui_after &= ~AFTER_APPLY;
            }
            if (dev_busy)
            {
                dev_busy = 0;
                powersave_permit();
            }
            screen_dim(0);
            ui_is_lens_wait = 1;
            open = FOS_OPEN_LENS;
            chained = 1;
            dbg("film os: lens still retracted -> returning to lens prompt");
            continue;
        }
        break;
    }
    if (ui_after & AFTER_CANON_MENU)
    {
        /* Set canon_menu_allowed BEFORE clearing ui_running so filmroll_task
         * cannot race in during dbg() SD writes and kick GUIMODE_ML_MENU -> 0! */
        canon_menu_allowed = 1;
        canon_menu_seen = 0;
        canon_menu_exiting = 0;
        canon_menu_to_prints = 0;
        canon_menu_opened_ms = get_ms_clock();
        palette_black();
    }
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
    icu_unlock_after_ms = get_ms_clock() + 120;
#endif
    pal_fast_guard_until = get_ms_clock() + 650;
    ui_chain_open = -1;
    ui_is_lens_wait = 0;
    ui_running = 0;
    hud_dirty = 1;
    dbg("film os: left after %d ms: %s; display %s, Canon GUI mode %d", ran, why, on ? "on" : "off", gui);
    DBG_STATE("film os: closed");
    if (stat_all.frames)
    {
        struct fos_stat *s = &stat_all;
        /* the labels painted in the frames are their time too: a frame that read the card for one
         * is the one that stutters, so it is in the total, the rate and the worst. coarse: the
         * frames whose canisters were drawn coarse (the line fits dbg's 192 with five-figure counts) */
        int n = s->frames, total = s->draw_ms + s->paint_ms + s->present_ms + s->rest_ms;
        dbg("film os: %d frames in %d ms = %d/s; per frame %d ms draw (%d canisters) + %d label paint + %d present + %d rest, worst %d, open %d ms, quality %d, %d coarse",
            n, total, total ? n * 1000 / total : 0, s->draw_ms / n, s->cans_ms / n, s->paint_ms / n, s->present_ms / n,
            s->rest_ms / n, s->worst_ms, s->open_ms, fos_can_quality, s->coarse);
    }
    /* every label painted, the ones painted while the shelf rested too: what one costs on this camera */
    if (stat_all.labels)
        dbg("film os: %d labels painted in %d ms (%d ms of it in the frames)",
            stat_all.labels, stat_all.labels_ms, stat_all.paint_ms);

    if (ui_after & AFTER_APPLY)
    {
        apply_film(roll_film);
        expsim_due = 1;
        beep();
        film_capture_check();
    }
    if (dev_busy)
    {
        /* left in the middle of developing */
        dev_busy = 0;
        powersave_permit();
    }
    screen_dim(0);
    if (ui_after & AFTER_CANON_MENU)
    {
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
        eosm_icu_keys_release(0, get_ms_clock());
#endif
        canon_menu_allowed = 1;
        canon_menu_seen = 0;
        canon_menu_exiting = 0;
        canon_menu_to_prints = 0;
        canon_menu_opened_ms = get_ms_clock();
        dbg("canon menu: opened via Settings (direct GUIMODE_MENU transition)");
        palette_black();
        /* Transition DIRECTLY GUIMODE_ML_MENU -> GUIMODE_MENU without visiting mode 0 (LV),
         * re-asserting palette_black() every 2 ms so Canon cannot overwrite palette mid-switch. */
        SetGUIRequestMode(GUIMODE_MENU);
        for (int i = 0; i < 100 && CURRENT_GUI_MODE != GUIMODE_MENU && !ml_shutdown_requested; i++)
        {
            palette_black();
            msleep(2);
        }
        if (CURRENT_GUI_MODE != GUIMODE_MENU && !ml_shutdown_requested)
        {
            fake_simple_button(BGMT_MENU);
            for (int i = 0; i < 150 && CURRENT_GUI_MODE != GUIMODE_MENU && !ml_shutdown_requested; i++)
            {
                palette_black();
                msleep(2);
            }
        }
        vram_shown = 0;
        canon_gui_enable_front_buffer(1);
        redraw();
        for (int i = 0; i < 40 && !ml_shutdown_requested; i++)
        {
            palette_black();
            msleep(2);
        }
        palette_canon();
        if (DISPLAY_IS_ON) bmp_on();
    }
}

static void open_ui(int screen)
{
    if (ui_running)
        return;
    if (!fos_fonts_ready())
    {
        NotifyBox(5000, "Film OS: ML/DATA/" FOS_FONT_FILE " is missing");
        return;
    }
    ui_is_lens_wait = (screen == FOS_OPEN_LENS) ? 1 : 0;
    ui_running = 1;
    /* the same priority as ML's own menu redraw: Canon's tasks still come
     * first, and the film OS rests between frames */
    task_create("film_os", 0x1a, 0x4000, ui_task, (void *) screen);
}

/* ---- what the film OS asks of the camera (see fos.h) */

int fos_port_ms()
{
    return get_ms_clock();
}

static void ui_overdrawn_check(int at_once);

/* A frame that is late already is not held back by a rest every time. The film OS asks for the least
 * there is then (1 ms), and the least msleep has is one of the camera's 10 ms ticks: on a moving shelf
 * that was 11 ms of every 74 (an EOS M's log: 48 drawing, 12 on the screen, 11 resting, 13 frames a
 * second). The tasks below ours wait for us to rest, so they still get their tick every REST_EVERY
 * ms; the ones above take the processor when they want it, rest or no rest. While a roll develops
 * every rest is kept: that goes on for minutes, and nothing is on the screen to stutter. */
#define REST_EVERY 200
static int rest_due(int ms, int now)
{
    static int rested_at = 0;
    if (ms <= 1 && !dev_busy && now - rested_at < REST_EVERY) return 0;
    rested_at = now;
    return 1;
}

void fos_port_sleep(int ms)
{
    if (rest_due(ms, get_ms_clock())) msleep(ms);
    if (ml_shutdown_requested || shutdown_cleaned || (ui_is_lens_wait && (!lv || filmroll_lv_stop_seen)))
        return;
    int now = get_ms_clock();

    /* the Canon dialog under us times out unless poked (CONFIG_MENU_TIMEOUT_FIX) */
    if (!ui_is_lens_wait && lv && now - ui_last_mode_poke > 2000)
    {
        SetGUIRequestMode(GUIMODE_ML_MENU);
        ui_last_mode_poke = now;
    }
    /* Keep Canon's retracted-lens dialog from auto-sleeping LV/LCD after ~5.5 s
     * when no button is pressed (capped at 60 s so the camera can still sleep
     * if forgotten in a bag), and keep awake while developing. */
    static int last_wake = 0;
    int want_wake = dev_busy || (ui_is_lens_wait && (now - ui_lens_wait_start_ms < 60000));
    if (want_wake && now - last_wake > (ui_is_lens_wait ? 1800 : 5000))
    {
        idle_wakeup_reset_counters(-10);
        last_wake = now;
    }
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
    /* When EXTEND LENS was entered via boot ICU probe rejection (err=0, idle=1
     * stealth retract on EOS M), probe PROP_GUI_STATE=6 every 900 ms. Once the
     * user extends the lens, Canon accepts gui_state==6 uninterrupted for 600 ms
     * and we smoothly exit EXTEND LENS into LiveView + HUD. */
    if (ui_is_lens_wait && lens_retract_icu_detected)
    {
        static int probe_session = 0;
        static int last_icu_probe = 0;
        static int gs6_since = 0;
        if (probe_session != ui_lens_wait_start_ms)
        {
            probe_session = ui_lens_wait_start_ms;
            last_icu_probe = 0;
            gs6_since = 0;
        }
        if (!display_idle() || filmroll_is_lv_err_dialog())
        {
            gs6_since = 0;
        }
        else if (gui_state == 6)
        {
            if (!gs6_since) gs6_since = now ? now : 1;
            else if (now - gs6_since >= 600)
            {
                lens_retract_icu_detected = 0;
                gs6_since = 0;
                dbg("lens wait: ICU probe accepted (gs=6 stable 600ms), lens extended");
            }
        }
        else
        {
            gs6_since = 0;
            if (now - ui_lens_wait_start_ms >= 600 && (!last_icu_probe || now - last_icu_probe >= 900))
            {
                uint32_t st6 = 6;
                filmroll_icu_keys_active = 1;
                filmroll_icu_swallow_0_until = 0;
                prop_request_change(PROP_GUI_STATE, &st6, sizeof(st6));
                last_icu_probe = now ? now : 1;
            }
        }
    }
#endif
#ifdef CONFIG_EOSM
    uint32_t probe = ui_is_lens_wait ? shamem_read(LCD_Palette[3 * PALETTE_PROBE]) : LCD_Palette[3 * PALETTE_PROBE + 2];
    uint32_t blk_ref = canon_pal_ready ? canon_pal_saved[COLOR_BLACK] : LCD_Palette[3 * COLOR_BLACK + 2];
#else
    uint32_t probe = shamem_read(LCD_Palette[3 * PALETTE_PROBE]);
    uint32_t blk_ref = LCD_Palette[3 * COLOR_BLACK + 2];
#endif
    uint32_t probe0 = ui_is_lens_wait ? shamem_read(LCD_Palette[0]) : 0;
    if ((probe && probe != palette_probe) ||
        (probe0 && probe0 != blk_ref) ||
        now - ui_last_palette > (ui_is_lens_wait ? 250 : 1000))
    {
        palette_ours();
        ui_last_palette = now;
    }
    /* Canon can let go of the hold on its screen by itself (a dialog of its
     * own changing under us): take it again, and look for what it drew now;
     * not on a camera that never keeps it (#73, hold_again) */
    int let_go = !canon_gui_front_buffer_disabled() && hold_again("film os");
    ui_overdrawn_check(let_go);
}

int fos_port_key()
{
    if (keyq_out == keyq_in)
        return FK_NONE;
    int k = keyq[keyq_out];
    keyq_out = (keyq_out + 1) % KEYQ;
    return k;
}

int fos_port_abort()
{
    if (ui_is_lens_wait)
    {
        ui_left_for = ml_shutdown_requested ? "power off" :
                      filmroll_lv_stop_seen ? "LV stop" :
                      !lv ? "left LV" :
                      !DISPLAY_IS_ON ? "display off" : 0;
        return ui_left_for != 0;
    }
    ui_left_for = ui_abort ? "shutter or REC button" : ml_shutdown_requested ? "power off" :
                  get_halfshutter_pressed() ? "half-press" : !DISPLAY_IS_ON ? "display off" : 0;
    if (ui_left_for)
        return 1;
    /* a Canon dialog took over (low battery, card door...): give the mode
     * request time to land, then let go if Canon keeps something else up */
    static int mismatch_since = 0;
    int now = get_ms_clock();
    if (CURRENT_GUI_MODE == GUIMODE_ML_MENU)
        mismatch_since = 0;
    else if (!mismatch_since)
        mismatch_since = now;
    else if (now - mismatch_since > 1500)
    {
        dbg("film os: Canon GUI mode %d, leaving", CURRENT_GUI_MODE);
        mismatch_since = 0;
        ui_left_for = "Canon's GUI mode";
        return 1;
    }
    return 0;
}

/* Canon drawing over our screen. On some DSLRs Canon keeps drawing its own
 * screen straight onto the one we show, with its buffer held or not: over
 * the top plate on the 50D, 500D, 550D, 600D and 6D (#43 #44 #64 #17), over
 * the film OS on the 60D (its exposure scale, #25 #49), the 550D (its
 * battery icon, #50) and the 600D (#64). Each row we put on the screen
 * leaves a sum of what it holds (the film OS's rows as they're presented,
 * the plate's as they're copied: the two never show at once, so they share
 * it). Every 50 ms half the rows are read back; once a row no longer
 * matches, all of them are, and the rows Canon drew on are put back at
 * once, from what we drew (the film OS's canvas, the plate's rows). If it
 * never matches for 2 s (Canon drawing all the time, or a camera that
 * doesn't read back what we wrote), the check rests for 5 s, then 10, up to
 * a minute, so it can't keep painting without end. The log counts how many
 * times it found Canon's drawing and says on which rows, every 50th time. */
static uint16_t shown_sum[FOS_H];        /* 16 bits a row: 1 KB less at boot, and a 1 in 65,536 miss */

static uint16_t row_sum(const uint8_t *row)
{
    const uint32_t *w = (const uint32_t *) row, *end = w + FOS_W / 4;
    uint32_t a = 0, b = 0;
    /* every other 4 pixels, four of them a turn: the same sum as one a turn, and a third fewer
     * instructions (the loop's own count and branch were as much as its work), on every row put on
     * the screen and on half the rows every 50 ms */
    for (; w + 8 <= end; w += 8)
    {
        a += w[0]; b += a;
        a += w[2]; b += a;
        a += w[4]; b += a;
        a += w[6]; b += a;
    }
    for (; w < end; w += 2) { a += w[0]; b += a; }
    uint32_t h = a ^ (b << 1);
    return (uint16_t) (h ^ (h >> 16));
}

struct overdraw_check { const char *what; int half, in_a_row, rest, resting_until, times; };

/* 1 if the buffer on the screen isn't the one we last drew in: Canon put
 * its other one in front (its screen, not ours, until we draw it there).
 * Logged, so a tester's log tells that apart from Canon drawing over ours;
 * not after Canon had its screen back (vram_shown 0), when flipping its
 * buffers is its own business. */
static int vram_moved(const uint8_t *vram)
{
    static int times = 0;
    if (vram == vram_shown) return 0;
    if (vram_shown && times++ % 50 == 0)
        dbg("screen: Canon put its other buffer on the screen, %x -> %x (seen %d time%s so far)",
            (uint32_t) (uintptr_t) vram_shown, (uint32_t) (uintptr_t) vram, times, times == 1 ? "" : "s");
    vram_shown = vram;
    return 1;
}

/* how many rows of vram Canon has drawn over since their sums were taken:
 * the first and the last in *y0, *y1, each marked in stale (a bit a row)
 * if it is given */
static int overdrawn(struct overdraw_check *o, const uint8_t *vram, uint8_t *stale, int *y0, int *y1)
{
    int now = get_ms_clock();
    if (o->resting_until && now - o->resting_until < 0) return 0;
    o->resting_until = 0;
    o->half ^= 1;
    int y = o->half;
    for (; y < FOS_H; y += 2)
        if (row_sum(vram + y * BMPPITCH) != shown_sum[y])
            break;
    int n = 0;
    if (y < FOS_H)
        for (y = 0; y < FOS_H; y++)
            if (row_sum(vram + y * BMPPITCH) != shown_sum[y])
            {
                if (!n++) *y0 = y;
                *y1 = y;
                if (stale) stale[y >> 3] |= 1 << (y & 7);
            }
    if (!n)
    {
        o->in_a_row = 0;
        o->rest = 0;
        return 0;
    }
    if (++o->in_a_row > 40)
    {
        o->in_a_row = 0;
        o->rest = o->rest ? MIN(o->rest * 2, 60000) : 5000;
        o->resting_until = (now + o->rest) ? now + o->rest : 1;
        dbg("%s: drawn over for 2 s on end (rows %d-%d), not checking for %d s", o->what, *y0, *y1, o->rest / 1000);
        return 0;
    }
    if (o->times++ % 50 == 0)
        dbg("%s: Canon drew over rows %d-%d (%d of them), put back; seen %d time%s so far, logged every 50th",
            o->what, *y0, *y1, n, o->times, o->times == 1 ? "" : "s");
    return n;
}

static void ui_overdrawn_check(int at_once)
{
    static struct overdraw_check check = { .what = "film os" };
    static int last = 0;
    int now = get_ms_clock();
    if (now - last < 50 && !at_once) return;
    last = now;
#ifdef CONFIG_EOSM
    uint8_t *vram = hw_vram_front();
#else
    uint8_t *vram = bmp_vram_real();
#endif
    if (!vram || !DISPLAY_IS_ON) return;
    int y0, y1;
    if (vram_moved(vram))
    {
        /* all of ours into the buffer now in front; not again within 300 ms,
         * so a camera flipping its buffers every frame (the 100D on 0.1.6,
         * #73) leaves the film OS time for its buttons */
        static int moved_at = 0;
        if (now - moved_at > 300)
        {
            moved_at = now ? now : 1;
            fos_ui_overdrawn(0, FOS_H);
        }
    }
    else if (overdrawn(&check, vram, 0, &y0, &y1))
        fos_ui_overdrawn(y0, y1 + 1);
}

void fos_port_present(const uint8_t *rows, int pitch, int y0, int y1)
{
    if (ml_shutdown_requested || shutdown_cleaned || ui_abort || (ui_is_lens_wait && (!lv || filmroll_lv_stop_seen)))
        return;
    uint8_t *vram = bmp_vram_real();
    if (!vram || !DISPLAY_IS_ON)
        return;
    y0 = COERCE(y0, 0, FOS_H);
    y1 = COERCE(y1, y0, FOS_H);
    /* In lens-wait mode we stay in Canon GUI mode 0 without SetGUIRequestMode;
     * mirror into idle VRAM too so the prompt is always visible regardless of
     * which double-buffer Canon's DispDev is scanning out at boot. Swap the
     * background index with Canon's COLOR_BLACK (2) using a 32-bit word fast-path
     * (4 pixels/iter for solid background) so power-off palette reload can never
     * flash green while keeping EXTEND LENS animation at 27-30 fps. */
    uint8_t *idle = bmp_vram_idle();
    if (idle == vram) idle = 0;
    uint8_t bg_ix = ui_is_lens_wait ? lens_wait_bg_ix() : 0;
    int swap_bg = (ui_is_lens_wait && bg_ix && bg_ix != COLOR_BLACK);
    uint32_t bg4 = (uint32_t) bg_ix * 0x01010101u;
    uint32_t blk4 = (uint32_t) COLOR_BLACK * 0x01010101u;
    if (!swap_bg)
    {
#ifdef CONFIG_EOSM
        if (!ui_is_lens_wait && idle)
        {
            if (y1 - y0 >= 120)
            {
                /* True DIGIC 5 hardware double-buffering: render full frame into the
                 * off-screen BMP buffer, then flip 0xC0F140D0/D4 atomically on VBlank. */
                hw_wait_latch_done();
                int next_slot = hw_vram_slot ^ 1;
                uint8_t *front = hw_vram_slot ? idle : vram;
                uint8_t *back  = next_slot ? idle : vram;
                for (int y = 0; y < y0; y++)
                    memcpy(back + y * BMPPITCH, front + y * BMPPITCH, FOS_W);
                for (int y = y0; y < y1; y++)
                {
                    if (ml_shutdown_requested || shutdown_cleaned || ui_abort)
                        return;
                    memcpy(back + y * BMPPITCH, rows + (y - y0) * pitch, FOS_W);
                }
                for (int y = y1; y < FOS_H; y++)
                    memcpy(back + y * BMPPITCH, front + y * BMPPITCH, FOS_W);
                uint32_t phys = ((uint32_t) (uintptr_t) back) & ~0x40000000u;
                *(volatile uint32_t *) DIGIC5_BMP_ADDR_EVEN = phys;
                *(volatile uint32_t *) DIGIC5_BMP_ADDR_ODD  = phys;
                *(volatile uint32_t *) DIGIC5_DISP_LATCH    = 1u;
                hw_vram_slot = next_slot;
                hw_vram_active = 1;
                vram_shown = back;
            }
            else
            {
                uint8_t *front = hw_vram_front();
                for (int y = y0; y < y1; y++)
                {
                    if (ml_shutdown_requested || shutdown_cleaned || ui_abort)
                        return;
                    memcpy(front + y * BMPPITCH, rows + (y - y0) * pitch, FOS_W);
                }
            }
            for (int y = y0; y < y1; y++)
                shown_sum[y] = row_sum(rows + (y - y0) * pitch);
            return;
        }
#endif
        uint8_t *mirror = ui_is_lens_wait ? idle : 0;
        for (int y = y0; y < y1; y++)
        {
            if (ml_shutdown_requested || shutdown_cleaned || ui_abort || (ui_is_lens_wait && (!lv || filmroll_lv_stop_seen)))
                return;
            const uint8_t *src = rows + (y - y0) * pitch;
            memcpy(vram + y * BMPPITCH, src, FOS_W);
            if (mirror)
                memcpy(mirror + y * BMPPITCH, src, FOS_W);
        }
        for (int y = y0; y < y1; y++)
            shown_sum[y] = row_sum(rows + (y - y0) * pitch);
        return;
    }
    uint8_t line[FOS_W] __attribute__((aligned(4)));
    for (int y = y0; y < y1; y++)
    {
        if (ml_shutdown_requested || shutdown_cleaned || ui_abort || (ui_is_lens_wait && (!lv || filmroll_lv_stop_seen)))
            return;
        const uint8_t *src = rows + (y - y0) * pitch;
        uint8_t *dst = vram + y * BMPPITCH;
        if (((uintptr_t) src & 3) == 0)
        {
            const uint32_t *sw = (const uint32_t *) src;
            uint32_t *lw = (uint32_t *) line;
            for (int i = 0; i < FOS_W / 4; i++)
            {
                uint32_t w = sw[i];
                if (w == bg4)
                    lw[i] = blk4;
                else if (w == blk4)
                    lw[i] = bg4;
                else
                {
                    uint32_t o = 0;
                    for (int s = 0; s < 32; s += 8)
                    {
                        uint32_t b = (w >> s) & 0xFFu;
                        if (b == bg_ix) b = COLOR_BLACK;
                        else if (b == COLOR_BLACK) b = bg_ix;
                        o |= b << s;
                    }
                    lw[i] = o;
                }
            }
        }
        else
        {
            for (int x = 0; x < FOS_W; x++)
            {
                uint8_t p = src[x];
                line[x] = (p == bg_ix) ? COLOR_BLACK : (p == COLOR_BLACK) ? bg_ix : p;
            }
        }
        memcpy(dst, line, FOS_W);
        if (idle)
            memcpy(idle + y * BMPPITCH, line, FOS_W);
        shown_sum[y] = row_sum(line);
    }
}

/* Hardware-synced dual-bank palette ramp.
 * On EOS M (DIGIC 5), Fade OFF commits in a single atomic VSync bank flip;
 * Fade ON steps smoothly at native 60 Hz VSync (zero tearing). */
static void palette_ramp_ui(int from_k, int to_k)
{
#ifdef CONFIG_EOSM
    if (!page_fade)
    {
        ui_fade_k = to_k;
        palette_ours();
        return;
    }
    int step = 52;
    int cur = from_k;
    while (cur != to_k)
    {
        if (!DISPLAY_IS_ON || ml_shutdown_requested || shutdown_cleaned || ui_abort)
            break;
        if (cur < to_k) { cur += step; if (cur > to_k) cur = to_k; }
        else            { cur -= step; if (cur < to_k) cur = to_k; }
        ui_fade_k = cur;
        palette_ours();
    }
    ui_fade_k = to_k;
#else
    int step = 12;
    uint32_t us = page_fade ? 1500u : 850u;
    int cur = from_k;
    while (cur != to_k)
    {
        if (!DISPLAY_IS_ON || ml_shutdown_requested || shutdown_cleaned || ui_abort)
            break;
        if (cur < to_k) { cur += step; if (cur > to_k) cur = to_k; }
        else            { cur -= step; if (cur < to_k) cur = to_k; }
        ui_fade_k = cur;
        palette_ours();
        if (cur != to_k) delay_us_20bit(us);
    }
    ui_fade_k = to_k;
#endif
}

static void palette_ramp_photo(int from_k, int to_k)
{
#ifdef CONFIG_EOSM
    if (!page_fade)
    {
        photo_k = to_k;
        palette_ours();
        return;
    }
    int step = 52;
    int cur = from_k;
    while (cur != to_k)
    {
        if (!DISPLAY_IS_ON || ml_shutdown_requested || shutdown_cleaned || ui_abort)
            break;
        if (cur < to_k) { cur += step; if (cur > to_k) cur = to_k; }
        else            { cur -= step; if (cur < to_k) cur = to_k; }
        photo_k = cur;
        palette_ours();
    }
    photo_k = to_k;
#else
    int step = 12;
    uint32_t us = page_fade ? 1500u : 850u;
    int cur = from_k;
    while (cur != to_k)
    {
        if (!DISPLAY_IS_ON || ml_shutdown_requested || shutdown_cleaned || ui_abort)
            break;
        if (cur < to_k) { cur += step; if (cur > to_k) cur = to_k; }
        else            { cur -= step; if (cur < to_k) cur = to_k; }
        photo_k = cur;
        palette_ours();
        if (cur != to_k) delay_us_20bit(us);
    }
    photo_k = to_k;
#endif
}

void fos_port_palette()
{
    if (ml_shutdown_requested || shutdown_cleaned || ui_abort || (ui_is_lens_wait && (!lv || filmroll_lv_stop_seen)))
        return;
    /* once: Canon's own entries, to check the colour conversion against */
    static int logged = 0;
    if (!logged && debug_log)
    {
        logged = 1;
        dbg("canon palette 1-7: %08x %08x %08x %08x %08x %08x %08x",
            LCD_Palette[3 * 1 + 2], LCD_Palette[3 * 2 + 2], LCD_Palette[3 * 3 + 2], LCD_Palette[3 * 4 + 2],
            LCD_Palette[3 * 5 + 2], LCD_Palette[3 * 6 + 2], LCD_Palette[3 * 7 + 2]);
        dbg("canon palette 8-15: %08x %08x %08x %08x %08x %08x %08x %08x",
            LCD_Palette[3 * 8 + 2], LCD_Palette[3 * 9 + 2], LCD_Palette[3 * 10 + 2], LCD_Palette[3 * 11 + 2],
            LCD_Palette[3 * 12 + 2], LCD_Palette[3 * 13 + 2], LCD_Palette[3 * 14 + 2], LCD_Palette[3 * 15 + 2]);
    }
    photo_mode = 0;
    ui_fade_k = 256;
    palette_ours();
    ui_last_palette = get_ms_clock();
}

void fos_port_fade(int k)
{
    if (ml_shutdown_requested || shutdown_cleaned || ui_abort || (ui_is_lens_wait && (!lv || filmroll_lv_stop_seen)))
        return;
    photo_mode = 0;
    ui_fade_k = COERCE(k, 0, 256);
    palette_ours();
    ui_last_palette = get_ms_clock();
}

void fos_port_photo(const uint8_t (*pal)[3], int n, int k)
{
    if (ml_shutdown_requested || shutdown_cleaned || ui_abort || (ui_is_lens_wait && (!lv || filmroll_lv_stop_seen)))
        return;
    photo_n = COERCE(n, 0, FOS_PRINT_COLOURS);
    memcpy(photo_pal, pal, photo_n * 3);
    photo_mode = 1;
    photo_k = COERCE(k, 0, 256);
    palette_ours();
    ui_last_palette = get_ms_clock();
}

void fos_port_log(const char *msg)
{
    dbg("%s", msg);
}

int fos_port_dev_cap()
{
    return 0;
}

/* ---- the card */

const char *fos_port_card()
{
    static char root[8];
    snprintf(root, sizeof(root), "%s:/", get_shooting_card()->drive_letter);
    return root;
}

/* how long the card takes, so a log tells the card's part of a develop from the CPU's: the reads, the
 * seeks and the writes since the last line, said when a file closes once the reads have come to a
 * megabyte (a RAW file) or the writes to a quarter of one (a print's JPEG).  The read's time is in
 * two parts, the card's own and the copy out of the buffer Canon's DMA fills. */
static int read_bytes, read_calls, seek_calls, write_bytes, write_calls;
static uint64_t read_us, copy_us, seek_us, write_us;

void *fos_port_open(const char *path, int write)
{
    /* the path names its card; fos_lab looks on the other one itself */
    if (!path || !*path) return 0;
    return write ? FIO_CreateFile(path) : FIO_OpenFile(path, O_RDONLY | O_SYNC);
}

/* Canon reads files by DMA: into memory the CPU caches, it goes through
 * an uncached buffer. Taken at start (card_buffer), while there is memory
 * for it: on a 5D Mark II, asked for only when the darkroom first read a
 * roll's log, it wasn't there, and every read came back empty (#10). */
#ifdef FEATURE_FILMOS_CORE
#define BOUNCE (256 * 1024)     /* a RAW chunk (192 KB, fos_dev.c) in one read; a quarter of it if there is no room */
#else
#define BOUNCE (64 * 1024)
#endif
static uint8_t *bounce = 0;
static int bounce_size = 0;

static int card_buffer()
{
    for (int size = BOUNCE; !bounce && size >= 4096; size /= 4)
    {
        bounce = fio_malloc(size);
        if (bounce) bounce_size = size;
        else dbg("read: no %d-byte buffer for card reads", size);
    }
    return bounce != 0;
}

static int card_read(void *f, void *buf, int size);

int fos_port_read(void *f, void *buf, int size)
{
    int got = card_read(f, buf, size);
    if (got > 0) read_bytes += got;
    read_calls++;
    return got;
}

static int card_read(void *f, void *buf, int size)
{
    if (buf != CACHEABLE(buf))
    {
        uint64_t t0 = get_us_clock();
        int got = FIO_ReadFile(f, buf, size);
        read_us += get_us_clock() - t0;
        return got;
    }
    if (!card_buffer()) return -1;
    int done = 0;
    while (done < size)
    {
        int n = MIN(size - done, bounce_size);
        uint64_t t0 = get_us_clock();
        int got = FIO_ReadFile(f, UNCACHEABLE(bounce), n);
        uint64_t t1 = get_us_clock();
        read_us += t1 - t0;
        if (got <= 0) break;
        /* in words whatever buf's alignment: memcpy would read the uncached buffer a byte at a time */
        fos_wcopy((uint8_t *) buf + done, UNCACHEABLE(bounce), got);
        copy_us += get_us_clock() - t1;
        done += got;
        if (got < n) break;
    }
    return done;
}

int fos_port_write(void *f, const void *buf, int size)
{
    uint64_t t0 = get_us_clock();
    int put = FIO_WriteFile(f, buf, size);
    write_us += get_us_clock() - t0;
    if (put > 0) write_bytes += put;
    write_calls++;
    return put;
}

int fos_port_seek(void *f, int offset)
{
    uint64_t t0 = get_us_clock();
    int at = FIO_SeekSkipFile(f, offset, SEEK_SET);
    seek_us += get_us_clock() - t0;
    seek_calls++;
    return at == offset ? 0 : -1;
}

void fos_port_close(void *f)
{
    if (f) FIO_CloseFile(f);
    if (read_bytes >= 1024 * 1024)
    {
        int ms = (int) (read_us / 1000), all = (int) ((read_us + copy_us + seek_us) / 1000);
        dbg("card: %d KB read in %d ms: card %d ms in %d reads (%d KB/s), copy %d ms, %d seeks %d ms",
            read_bytes / 1024, all, ms, read_calls, ms > 0 ? (int) ((int64_t) read_bytes / ms * 1000 / 1024) : 0,
            (int) (copy_us / 1000), seek_calls, (int) (seek_us / 1000));
        read_bytes = read_calls = seek_calls = 0;
        read_us = copy_us = seek_us = 0;
    }
    if (write_bytes >= 256 * 1024)
    {
        int ms = (int) (write_us / 1000);
        dbg("card: %d KB written in %d ms, %d writes (%d KB/s)", write_bytes / 1024, ms, write_calls,
            ms > 0 ? (int) ((int64_t) write_bytes / ms * 1000 / 1024) : 0);
        write_bytes = write_calls = 0;
        write_us = 0;
    }
}

/* FOS_TRY_LJDEC: off in every build.  The first camera test of this (EOS M 2.0.2, 2026-12-19) stopped
 * the darkroom at the first frame: the log ends at the frame's "dev: ... raw" line with none of the
 * lines below, the film OS no longer answered its keys, and the camera had to be switched off.  So one
 * of the steps before the first line never came back; each now says so before it starts, for a build
 * made on purpose to find which.  No build registers it until that is known and put right. */
#if defined(FEATURE_FILMOS_CORE) && defined(FOS_TRY_LJDEC)
/* Canon's own lossless JPEG decoder, a test of M-Film Core on the EOS M 2.0.2: the engine that wrote
 * the CR2 can read it back, which ML's mlv_play and pic_view already do for lossless MLV and DNG
 * frames (modules/silent/lossless.c, the addresses there).  The darkroom asks for it on the first two
 * frames it develops after the camera starts, at 14 and then 16 bits, and compares what it wrote with
 * its own decode as that goes along; the print is still made from its own decode.  Nothing here waits
 * forever: a decode that has not finished in 10 s is left alone, its memory with it, and not asked for
 * again until the camera restarts. */
#include <exmem.h>
#include <raw.h>

struct ljdec_args
{
    void *address;
    int depth_type;
    int is_not_16bpp;
    int x_2;
    int x_1;
    int x_mul;
    int y_2;
    int ysize_raw;
    int y_mul;
};

static void (*ljdec_setup)(struct ljdec_args *args, void (*read_cbr)(int *), void (*done_cbr)(int *), int *ctx, int *a5);
static void (*ljdec_start)(struct memSuite *src);
static void (*ljdec_cleanup)(void);
static struct semaphore *ljdec_sem;
static int ljdec_off;                       /* no decoder, or one that did not finish */
static struct memSuite *ljdec_dst;
static const uint8_t *ljdec_out;
static int ljdec_bpp;

static void ljdec_done(int *ctx) { (void) ctx; give_semaphore(ljdec_sem); }
static void ljdec_read(int *ctx) { (void) ctx; }

/* a suite of one block of size bytes: shoot memory, or one of the RAW buffers if that is too broken up */
static struct memSuite *ljdec_block(int size, int *srm)
{
    *srm = 0;
    struct memSuite *m = shoot_malloc_suite_contig(size);
    if (m) return m;
    m = srm_malloc_suite(1);
    if (m && (int) GetSizeOfMemoryChunk(GetFirstChunkFromSuite(m)) >= size) { *srm = 1; return m; }
    if (m) srm_free_suite(m);
    return 0;
}

static int ljdec_dst_srm;

static int ljdec_decode(const char *path, int off, int len, int w, int h, int bpp, int *read_ms_out, int *dec_ms)
{
    if (ljdec_off || ljdec_dst || len <= 0 || w <= 0 || h <= 0 || (w & 7)) return -1;
    if (!ljdec_setup)
    {
        if (!is_camera("EOSM", "2.0.2")) { ljdec_off = 1; return -1; }
        ljdec_setup   = (void *) 0xFF42DBD0;
        ljdec_start   = (void *) 0xFF42DC98;
        ljdec_cleanup = (void *) 0xFF42DDFC;
        ljdec_sem = create_named_semaphore("fos_ljdec", SEM_CREATE_LOCKED);
        if (!ljdec_sem) { ljdec_off = 1; return -1; }
    }
    int out_size = bpp == 16 ? w * h * 2 : w * h * 14 / 8;
    int src_srm = 0;
    int t0 = get_ms_clock();
    dbg("ljpeg: asking for a %d KB block for the RAW strip", len / 1024);
    struct memSuite *src = ljdec_block(len, &src_srm);
    if (!src) { dbg("ljpeg: no %d KB block for the RAW strip", len / 1024); return -1; }
    dbg("ljpeg: got it (%s); asking for a %d KB block for the decoded frame", src_srm ? "a RAW buffer" : "shoot memory", out_size / 1024);
    struct memSuite *dst = ljdec_block(out_size, &ljdec_dst_srm);
    if (!dst)
    {
        dbg("ljpeg: no %d KB block for the decoded frame", out_size / 1024);
        if (src_srm) srm_free_suite(src); else shoot_free_suite(src);
        return -1;
    }
    void *in = GetMemoryAddressOfMemoryChunk(GetFirstChunkFromSuite(src));
    void *out = GetMemoryAddressOfMemoryChunk(GetFirstChunkFromSuite(dst));
    int got = -1;
    dbg("ljpeg: got it (%s); reading the strip to %x, the frame goes to %x", ljdec_dst_srm ? "a RAW buffer" : "shoot memory", in, out);
    FILE *f = FIO_OpenFile(path, O_RDONLY | O_SYNC);
    if (f)
    {
        if (FIO_SeekSkipFile(f, off, SEEK_SET) == off) got = FIO_ReadFile(f, in, len);
        FIO_CloseFile(f);
    }
    int t1 = get_ms_clock();
    if (got != len)
    {
        dbg("ljpeg: read %d of %d bytes", got, len);
        if (src_srm) srm_free_suite(src); else shoot_free_suite(src);
        if (ljdec_dst_srm) srm_free_suite(dst); else shoot_free_suite(dst);
        return -1;
    }
    struct ljdec_args a;
    memset(&a, 0, sizeof(a));
    a.address = out;
    a.depth_type = 4;
    a.is_not_16bpp = bpp == 16 ? 0 : 1;
    a.x_1 = w;
    a.ysize_raw = h;
    int ctx = 0;
    dbg("ljpeg: read; setting Canon's decoder up");
    ljdec_setup(&a, ljdec_read, ljdec_done, &ctx, &ctx);
    dbg("ljpeg: set up; starting it");
    ljdec_start(src);
    dbg("ljpeg: started; waiting for it");
    if (take_semaphore(ljdec_sem, 10000) != 0)
    {
        /* still running, or never started: its memory may still be written, so it is not given back */
        ljdec_off = 1;
        dbg("ljpeg: Canon's decoder did not finish in 10 s (%d bits); not asked again", bpp);
        return -1;
    }
    ljdec_cleanup();
    if (src_srm) srm_free_suite(src); else shoot_free_suite(src);
    int t2 = get_ms_clock();
    dbg("ljpeg: %d KB strip read in %d ms, Canon's decoder %d ms, %d x %d at %d bits", len / 1024, t1 - t0, t2 - t1, w, h, bpp);
    ljdec_dst = dst;
    ljdec_out = out;
    ljdec_bpp = bpp;
    *read_ms_out = t1 - t0;
    *dec_ms = t2 - t1;
    return 0;
}

/* sample i of what the decoder wrote, in memory order: 16 bits, or Canon's 14 packed 8 to 14 bytes */
static int ljdec_px(int i)
{
    if (!ljdec_out || i < 0) return -1;
    if (ljdec_bpp == 16) return ((const uint16_t *) ljdec_out)[i];
    const struct raw_pixblock *p = (const struct raw_pixblock *) (ljdec_out + (i >> 3) * 14);
    switch (i & 7)
    {
        case 0: return p->a;
        case 1: return p->b_lo | (p->b_hi << 12);
        case 2: return p->c_lo | (p->c_hi << 10);
        case 3: return p->d_lo | (p->d_hi << 8);
        case 4: return p->e_lo | (p->e_hi << 6);
        case 5: return p->f_lo | (p->f_hi << 4);
        case 6: return p->g_lo | (p->g_hi << 2);
        default: return p->h;
    }
}

static void ljdec_release(void)
{
    if (ljdec_dst)
    {
        if (ljdec_dst_srm) srm_free_suite(ljdec_dst); else shoot_free_suite(ljdec_dst);
    }
    ljdec_dst = 0;
    ljdec_out = 0;
}

static const struct fos_hwdec ljdec = { ljdec_decode, ljdec_px, ljdec_release };
#endif

/* A DCIM folder holds up to 9999 frames; a folder whose entries go round in
 * a circle (a card damaged by a power cut) would keep the film OS listing it
 * for ever, so it stops well past that (#266) */
#define LIST_MAX 20000
static int listed_size;

int fos_port_list(const char *dir, int (*fn)(void *ctx, const char *name, int is_dir), void *ctx)
{
    char path[FIO_MAX_PATH_LENGTH];
    int len = snprintf(path, sizeof(path), "%s", dir);
    if (len > 0 && len < (int) sizeof(path) - 1 && path[len - 1] != '/') strcat(path, "/");
    struct fio_file file;
    struct fio_dirent *d = FIO_FindFirstEx(path, &file);
    if (IS_ERROR(d)) return -1;
    int n = 0, seen = 0;
    do
    {
        if (++seen > LIST_MAX)
        {
            dbg("list: %s has more than %d entries, stopped there", dir, LIST_MAX);
            break;
        }
        if (file.name[0] == '.') continue;
        n++;
        listed_size = (file.mode & ATTR_DIRECTORY) ? 0 : (int) file.size;
        if (!fn(ctx, file.name, (file.mode & ATTR_DIRECTORY) != 0)) break;
    }
    while (FIO_FindNextEx(d, &file) == 0);
    FIO_FindClose(d);
    return n;
}

int fos_port_listed_size()
{
    return listed_size;
}

int fos_port_size(const char *path)
{
    uint32_t size = 0;
    if (!path || !*path || FIO_GetFileSize(path, &size) != 0) return -1;
    return (int) size;
}

int fos_port_mkdir(const char *path)
{
    if (!path || !*path) return -1;
    if (is_dir(path)) return 0;

    char sub[FIO_MAX_PATH_LENGTH];
    int len = snprintf(sub, sizeof(sub), "%s", path);
    if (len <= 0 || len >= (int) sizeof(sub)) return -1;

    /* Strip trailing slashes */
    while (len > 0 && (sub[len - 1] == '/' || sub[len - 1] == '\\'))
    {
        sub[--len] = 0;
    }

    /* Create parent directories recursively */
    for (char *p = sub + 1; *p; p++)
    {
        if (*p == '/' || *p == '\\')
        {
            char c = *p;
            *p = 0;
            if (p - sub > 2 || (p - sub == 2 && sub[1] != ':'))
            {
                if (!is_dir(sub))
                {
                    FIO_CreateDirectory(sub);
                }
            }
            *p = c;
        }
    }
    FIO_CreateDirectory(sub);
    return is_dir(sub) ? 0 : -1;
}

/* Canon's FIO_RemoveFile, for a file or an empty folder. Whether it takes a
 * folder on every camera isn't known, so what counts is that the path is
 * gone afterwards, as a folder and as a file. */
int fos_port_remove(const char *path)
{
    FIO_RemoveFile(path);
    if (is_dir(path)) return -1;
    FILE *f = FIO_OpenFile(path, O_RDONLY | O_SYNC);
    if (f) FIO_CloseFile(f);
    return f ? -1 : 0;
}

void *fos_port_alloc(int size)
{
    void *p = tmp_malloc(size);
    if (!p) dbg("alloc: %d bytes failed", size);
    return p;
}

void fos_port_free(void *p)
{
    if (p) free(p);
}

/* memory that stays, for the chosen language's file: cached, as the fonts' is */
void *fos_port_keep(int size)
{
    void *p = malloc(size);
    if (!p) dbg("keep: %d bytes failed", size);
    return p;
}

void fos_port_unkeep(void *p)
{
    if (p) free(p);
}

void fos_port_roll(struct fos_roll *r)
{
    if (roll_loaded && !recent_valid)
    {
        update_log_path();
        read_back_log();
    }
    memset(r, 0, sizeof(*r));
    r->loaded = roll_loaded;
    r->number = roll_number;
    r->film = COERCE(roll_film, 0, fos_nfilms - 1);
    r->exposures = roll_exposures;
    r->shot = frames_shot;
    r->need_wind = need_wind;
    snprintf(r->loaded_at, sizeof(r->loaded_at), "%s", loaded_at);
    r->nrecent = nrecent;
    for (int i = 0; i < nrecent && i < FOS_RECENT; i++)
    {
        r->recent[i].no = recent[i].no;
        memcpy(r->recent[i].time, recent[i].time, sizeof(r->recent[i].time));
        memcpy(r->recent[i].fstop, recent[i].fstop, sizeof(r->recent[i].fstop));
    }
}

/* Screen orientation on the swivel screens (60D, 600D, 650D, 700D, 70D, #49).
 * Canon turns the whole screen, its own and ours, by the hinge's switch. A
 * broken switch leaves it the wrong way round, and Canon's menu has nothing
 * to set it by hand; ML's Display menu does it once, until the switch says
 * otherwise. With an orientation set here, Canon's NormalDisplay /
 * ReverseDisplay / MirrorDisplay put it back whenever the camera changes it
 * (Canon's 0 normal, 1 reverse, 2 mirror, as in ML's display_orientation_toggle).
 * Back on Auto, the screen goes back to the way Canon last turned it. */
#if defined(CONFIG_VARIANGLE_DISPLAY) && defined(DISPLAY_ORIENTATION)
#define CAN_FLIP 1
extern void NormalDisplay();
extern void ReverseDisplay();
extern void MirrorDisplay();

static void flip_to(int o)
{
    if (o == 0) NormalDisplay();
    else if (o == 1) ReverseDisplay();
    else MirrorDisplay();
}

static void flip_step(int now_please)
{
    static int canon_had = -1, we_set = -1, last = 0, times = 0;
    if (!DISPLAY_IS_ON) return;
    int o = DISPLAY_ORIENTATION;
    if (o < 0 || o > 2) return;
    if (!scr_flip)
    {
        /* back to Auto: the way Canon last turned it */
        if (canon_had >= 0 && o != canon_had) flip_to(canon_had);
        canon_had = we_set = -1;
        return;
    }
    int want = COERCE(scr_flip - 1, 0, 2);
    if (o == want) return;
    int now = get_ms_clock();
    if (!now_please && last && now - last < 300) return;   /* give Canon's change time to land */
    last = now ? now : 1;
    /* not the way we last set it: Canon turned it, and that is the hinge's
     * latest word (the first time, its word from before). Auto goes back to that */
    if (o != we_set) canon_had = o;
    if (times++ < 20) dbg("screen: orientation %d (Canon's %d), set %d", o, canon_had, want);
    we_set = want;
    flip_to(want);
}
#else
#define CAN_FLIP 0
static void flip_step(int now_please) { (void) now_please; }
#endif

static int *setting_var(int s)
{
    switch (s)
    {
        case FS_HUD:        return &hud_enabled;
        case FS_LEDS:       return &leds_on_half;
        case FS_WIND:       return &wind_mode;
        case FS_APKEYS:     return &aperture_keys;
        case FS_LENS_WIDE:  return &lens_widest;
        case FS_FSTOP:      return &manual_fstop;
        case FS_STARTUP:    return &startup_picker;
        case FS_PLAYLOCK:   return &play_lock;
        case FS_LOW_BATT:   return &low_batt_warn_en;
        case FS_DEBUG:      return &debug_log;
        case FS_MODE:       return &film_mode;
        case FS_FILM:       return &film_sel;
        case FS_EXP:        return &exp_sel;
        case FS_SCR_STD:    return &scr_std;
        case FS_SCR_SAT:    return &scr_sat;
        case FS_SCR_WARM:   return &scr_warm;
        case FS_SCR_BRIGHT: return &scr_bright;
        case FS_SCR_FLIP:   return &scr_flip;
        case FS_EXPSIM:     return &expsim_set;
        case FS_HUD_STYLE:  return &hud_style;
        case FS_HUD_BATT:   return &hud_batt;
        case FS_HUD_BATT_PCT: return &hud_batt_pct;
        case FS_SIZE:       return &print_size;
        case FS_STAMP:      return &date_stamp;
        case FS_RECENT:     return &recent_films;
        case FS_ISO_LOCK:   return &iso_lock;
        case FS_FAV:        return &fav_films;
        case FS_FAV2:       return &fav_fifth;
        case FS_FADE:       return &page_fade;
        case FS_CANON_OFF:  return &canon_hidden;
        case FS_LANG:       return &lang_set;
        case FS_SHOOT_MODE: return &shoot_mode_pref;
        case FS_METERING:   return &metering_pref;
        case FS_FOCUS_MODE: return &focus_mode_pref;
        case FS_PEAKING:    return &peaking_mode;
        case FS_PEAK_STYLE: return &peaking_style;
        case FS_PEAK_COLOR: return &peaking_color;
        case FS_PEAK_SENS:  return &peaking_sens;
        case FS_PEAK_WIDTH: return &peaking_width;
    }
    return 0;
}

/* The language of Canon's own menu, for Settings > Language: Auto. Canon keeps it in a property that
 * Magic Lantern names and nothing in it reads; which number is which language is not known yet, so
 * this only writes the number in the log (the handler is heard only in a build whose film OS is in
 * autoexec.bin), and Auto is English until the numbers are. */
#ifdef FEATURE_FILMOS_CORE
static int canon_lang = -1;
PROP_HANDLER(PROP_LANGUAGE)
{
    canon_lang = buf[0];
}
#if defined(CONFIG_EOSM)
/* Canon EOS M 2.0.2 native Shoot 2 -> Focus mode property (verified via live spy):
 * 0 = AF (Canon sets PROP_AF_MODE=0), 1 = MF (Canon sets PROP_AF_MODE=3 + STM ring),
 * 2 = AF+MF (Canon sets PROP_AF_MODE=0 + STM ring while holding half-shutter). */
#define PROP_EOSM_FOCUS_MODE 0x8004004A
static volatile int eosm_focus_mode_val = -1;
static volatile int eosm_focus_mode_len = 0;
PROP_HANDLER(PROP_EOSM_FOCUS_MODE)
{
    uint32_t v = 0;
    if (buf && len > 0)
        memcpy(&v, buf, len < 4 ? len : 4);
    eosm_focus_mode_val = (int) v;
    eosm_focus_mode_len = (int) len;
    if (canon_menu_allowed && v <= 2)
        focus_mode_pref = (int) v;
}
#endif
static int lens_has_af_switch(void)
{
    if (!lens_info.lens_exists) return 0;
    const char *n = lens_info.name;
    /* All Canon EF / EF-S lenses (mounted via EF-EOS M adapter) have a physical
     * AF/MF barrel switch; EF-M lenses ("EF-M...") do not. */
    if (n[0] == 'E' && n[1] == 'F' && !(n[2] == '-' && n[3] == 'M'))
        return 1;
    if (lens_info.lens_id && lens_hw_switch_seen_id == (int) lens_info.lens_id)
        return 1;
    return 0;
}

static int effective_focus_mode(void)
{
    if (lens_has_af_switch())
    {
        if (hw_switch_mf >= 0) return hw_switch_mf ? 1 : 0;
        return is_manual_focus() ? 1 : 0;
    }
    return COERCE(focus_mode_pref, 0, 2);
}

#if defined(PROP_AF_MODE)
PROP_HANDLER(PROP_AF_MODE)
{
    uint32_t v = 0;
    if (buf && len > 0)
        memcpy(&v, buf, len < 4 ? len : 4);
    int new_mf = ((v & 0xF) == AF_MODE_MANUAL_FOCUS);
    int old_mf = (filmroll_af_mode_val >= 0)
                 ? ((filmroll_af_mode_val & 0xF) == AF_MODE_MANUAL_FOCUS) : -1;
    filmroll_af_mode_val = (int) v;
    if (hw_switch_mf < 0 && !get_halfshutter_pressed())
        hw_switch_mf = new_mf;
    if (old_mf >= 0 && new_mf != old_mf)
    {
        int now = get_ms_clock();
        /* Canon EOS M emits a standalone 0x54 (COM_SW_SOMETHING) when an EF/EF-S
         * lens physical AF/MF switch transitions (especially MF -> AF), which would
         * otherwise falsely trigger the red-REC Film Shelf shortcut. */
        pending_rec54_ms = 0;
        rec54_ignore_until = now + 800;
        /* When half-shutter is NOT pressed and we didn't just write PROP_EOSM_FOCUS_MODE,
         * this is a physical lens barrel AF/MF switch flip: lock UI to physical switch. */
        if (!get_halfshutter_pressed() &&
            (!last_focus_write_ms || (now - last_focus_write_ms) > 300))
        {
            hw_switch_mf = new_mf;
            if (lens_info.lens_id &&
                !(lens_info.name[0] == 'E' && lens_info.name[1] == 'F' &&
                  lens_info.name[2] == '-' && lens_info.name[3] == 'M'))
                lens_hw_switch_seen_id = (int) lens_info.lens_id;
            hud_fast_dirty = 1;
            hud_dirty = 1;
            af_switch_log_mf = new_mf;
        }
    }
}
#endif
#else
#define canon_lang (-1)
#endif

static int cam_lang()
{
    static int said = -2;
    if (canon_lang != said)
    {
        said = canon_lang;
        dbg("language: Canon's menu language is %d", canon_lang);
    }
    /* EOS M 2.0.2 PROP_LANGUAGE: 12 = Simplified Chinese (verified in FILMROLL.LOG),
     * 13 = Traditional Chinese. */
    if (canon_lang == 12) return FOS_LANG_ZHCN;
    if (canon_lang == 13) return FOS_LANG_ZHTW;
    return -1;
}

int fos_port_get(int s)
{
    int *v = setting_var(s);
    if (s == FS_FSTOP) return current_fstop();
    if (s == FS_SCR_FLIP && !CAN_FLIP) return -1;
    if (s == FS_EXPSIM) return expsim_get();
    if (s == FS_FLASH) return flash_get();
    if (s == FS_CAM_LANG) return cam_lang();
#ifdef CONFIG_EOSM
    if (s == FS_NO_LENS) return GetCFnData(0, 7) ? 1 : 0;
#else
    if (s == FS_NO_LENS) return -1;
#endif
#ifndef CONFIG_PROP_REQUEST_CHANGE
    if (s == FS_ISO_LOCK) return -1;                    /* the 1300D: Magic Lantern can't set the ISO */
    if (s == FS_SHOOT_MODE) return -1;
    if (s == FS_METERING) return -1;
    if (s == FS_FOCUS_MODE) return -1;
#endif
    if (s == FS_HUD) return 1;                          /* viewfinder is always enabled */
    if (s == FS_WIND) return wind_mode ? 1 : 0;
    if (s == FS_ISO_LOCK) return COERCE(iso_lock, 0, 2);
    if (s == FS_HUD_STYLE) return COERCE(hud_style, 0, FOS_HUD_STYLES - 1);
    if (s == FS_SIZE) return COERCE(print_size, 0, FOS_SIZES - 1);
    if (s == FS_CANON_OFF || s == FS_FOCUS || s == FS_BOOTANIM) return -1;
    if (s == FS_LOW_BATT) return low_batt_warn_en ? 1 : 0;
    if (s == FS_SHOOT_MODE) return COERCE(shoot_mode_pref, 0, 1);
    if (s == FS_METERING) return COERCE(metering_pref, 0, 3);
    if (s == FS_FOCUS_MODE) return effective_focus_mode();
    if (s == FS_PEAKING) return COERCE(peaking_mode, 0, 2);
    if (s == FS_PEAK_STYLE) return COERCE(peaking_style, 0, 1);
    if (s == FS_PEAK_COLOR) return COERCE(peaking_color, 0, 3);
    if (s == FS_PEAK_SENS) return COERCE(peaking_sens, 0, 2);
    if (s == FS_PEAK_WIDTH) return COERCE(peaking_width, 0, 2);
    return v ? *v : 0;
}

void fos_port_set(int s, int value)
{
    if (s == FS_HUD) { hud_enabled = 1; hud_dirty = 1; return; }
#ifdef CONFIG_EOSM
    if (s == FS_NO_LENS)
    {
        SetCFnData(0, 7, value ? 1 : 0);
        dbg("cfn: release shutter w/o lens (C.Fn-7) -> %d", value ? 1 : 0);
        return;
    }
#endif
    if (s == FS_FOCUS_MODE && lens_has_af_switch()) return;
    int *v = setting_var(s);
    if (v) *v = value;
    hud_dirty = 1;
    if (s == FS_SCR_FLIP) flip_step(1);
    if (s == FS_EXPSIM) expsim_due = 1;
    if (s == FS_FLASH) flash_due = value ? 1 : 0;
    if (s == FS_SHOOT_MODE) { shoot_mode_due = 1; shoot_mode_urgent = 1; }
    if (s == FS_METERING) metering_due = 1;
    if (s == FS_FOCUS_MODE)
    {
        if (lens_has_af_switch()) return;
        focus_mode_due = 1;
    }
    if (s == FS_ISO_LOCK) iso_mode_due = 1;
    /* screen colour: the whole film OS changes at once */
    if (s == FS_SCR_STD || s == FS_SCR_SAT || s == FS_SCR_WARM || s == FS_SCR_BRIGHT)
    {
        palette_ours();
        ui_last_palette = get_ms_clock();
    }
}

/* The screen's backlight to its lowest while the darkroom works by itself
 * (INFO on the developing screen), as Magic Lantern's own power saving dims
 * it in LiveView. It is Canon's LCD brightness setting, which the camera
 * keeps: so what it was goes into a file on the card before it is turned
 * down, and comes back when the film OS closes or, had the camera lost
 * power meanwhile (a battery run flat by a long roll), when it next starts. */
#define DIM_FILE "ML/SETTINGS/FILMDIM.BIN"
static int dim_saved = 0;               /* the brightness from before, 0: not dimmed */

static void screen_dim(int on)
{
    if (on && !dim_saved && backlight_level > 1)
    {
        uint8_t level = (uint8_t) backlight_level;
        FILE *f = FIO_CreateFile(DIM_FILE);
        if (!f) return;                 /* nowhere to keep it: not dimmed */
        FIO_WriteFile(f, &level, 1);
        FIO_CloseFile(f);
        dim_saved = level;
        set_backlight_level(1);
        dbg("screen: dimmed from %d", dim_saved);
    }
    else if (!on && dim_saved)
    {
        set_backlight_level(COERCE(dim_saved, 1, 7));
        FIO_RemoveFile(DIM_FILE);
        dbg("screen: brightness back to %d", dim_saved);
        dim_saved = 0;
    }
}

/* at start: the camera went off dimmed */
static void screen_dim_recover()
{
    int size = 0;
    uint8_t *level = (uint8_t *) read_entire_file(DIM_FILE, &size);
    if (!level) return;
    if (size >= 1 && level[0] >= 2 && level[0] <= 7) dim_saved = level[0];
    fio_free(level);
    if (dim_saved) screen_dim(0);
    else FIO_RemoveFile(DIM_FILE);
}

void fos_port_action(int action, int a, int b)
{
    switch (action)
    {
        case FA_LOAD:
            if (ROLL_IN_PROGRESS) rewind_roll();
            load_roll(a, fos_exposure_choices[COERCE(b, 0, FOS_NEXP - 1)]);
            ui_after |= AFTER_APPLY;
            break;
        case FA_REWIND:
            rewind_roll();
            break;
        case FA_BUSY:
            if (a && !dev_busy) powersave_prohibit();
            if (!a && dev_busy) powersave_permit();
            dev_busy = a;
            dbg("darkroom: %s; memory free: malloc %d KB, AllocateMemory %d KB", a ? "developing" : "done",
                GetFreeMemForMalloc() / 1024, GetFreeMemForAllocateMemory() / 1024);
            break;
        case FA_DIM:
            screen_dim(a);
            break;
        case FA_REAPPLY:
            if (roll_loaded) ui_after |= AFTER_APPLY;
            break;
        case FA_CANON_MENU:
            ui_after |= AFTER_CANON_MENU;
            break;
    }
}

void fos_port_clock(char *buf, int size)
{
    /* screens ask every frame; the RTC is read once a second */
    static char cached[8];
    static int last = -100000;
    int now_ms = get_ms_clock();
    if (now_ms - last > 1000)
    {
        struct tm now;
        LoadCalendarFromRTC(&now);
        snprintf(cached, sizeof(cached), "%02d:%02d", now.tm_hour, now.tm_min);
        last = now_ms;
    }
    snprintf(buf, size, "%s", cached);
}

int fos_port_lens_manual()
{
    return lens_is_manual();
}

const char *fos_port_lens_name()
{
    return lens_info.name[0] ? lens_info.name : "Lens";
}

int fos_port_lens_ready()
{
    static int ready_session = 0;
    static int ready_since = 0;
    int now = get_ms_clock();
    if (ready_session != ui_lens_wait_start_ms)
    {
        ready_session = ui_lens_wait_start_ms;
        ready_since = 0;
    }
    if (shooting_screen() && !filmroll_is_lv_err_dialog() && !lens_retract_icu_detected)
    {
        if (!ready_since) ready_since = now ? now : 1;
        return (now - ready_since >= 120) ? 1 : 0;
    }
    ready_since = 0;
    return 0;
}

/* M-Film's version (VERSION at the top of the repository; build_fork.sh writes fos_version.h) */
#if defined(__has_include)
#if __has_include("fos_version.h")
#include "fos_version.h"
#endif
#endif
#ifndef MFILM_VERSION
#define MFILM_VERSION "dev"
#endif

const char *fos_port_model()
{
    /* "Canon EOS 650D": as the camera reports itself */
    return camera_model[0] ? camera_model : "Canon camera";
}

const char *fos_port_version()
{
    return MFILM_VERSION;
}

/* The battery. The LP-E6 cameras' battery reports its charge (Magic Lantern
 * reads it once a second: battery.c); on the others Canon gives the level of
 * its own icon and nothing finer (0 nearly flat, 1 low, more: fine), which
 * Magic Lantern's own LiveView bar draws as 5, 30 and 100 %. */
/* On EOS M 2.0.2, PROP_BATTERY_POWER (0x80030004) encodes:
 * 2 = Normal/Full, 1 = Low, 0 = Critical/Blinking, 3 = Dead/Exhausted (Canon shows gui=35). */
static inline int battery_is_dead(void)
{
#ifdef CONFIG_EOSM
    return (battery_level_bars == 3) || (CURRENT_GUI_MODE == 35);
#else
    return 0;
#endif
}

int fos_port_battery(int *exact)
{
    int bars = battery_level_bars;
    if (exact) *exact = 0;
    if (battery_is_dead())
        return 0;
#ifdef CONFIG_BATTERY_INFO
    int pct = GetBatteryLevel();
    if (pct > 0 && pct <= 100)          /* 0 until the battery has answered */
    {
        if (exact) *exact = 1;
        return pct;
    }
#endif
    return bars <= 0 ? 5 : bars == 1 ? 30 : 100;
}

/* Low-battery (bars == 0): direct localized power-off prompt + safe config save.
 * Dead-battery (bars == 3 / gui == 35): immediately yield screen to Canon's native
 * "Change the battery pack" dialog without wiping VRAM, then trigger Canon's native
 * PROP_ICU_AUTO_POWEROFF = 0 safe shutdown after 4 s if Canon hasn't powered off yet. */
static int low_batt_since = 0;
static int low_batt_warned = 0;
static int dead_batt_handled = 0;
static int dead_batt_since = 0;
static int dead_batt_shut_sent = 0;

static void low_batt_step(int now)
{
    if (!ml_started || ml_shutdown_requested)
        return;
    if (battery_is_dead())
    {
        if (!dead_batt_handled)
        {
            dead_batt_handled = 1;
            dead_batt_since = now ? now : 1;
            dbg("battery: dead/exhausted (bars=%d gui=%d) -> yielding to Canon native prompt",
                battery_level_bars, CURRENT_GUI_MODE);
            config_save();
            powersave_permit();
            peaking_bw_set(0);
            if (ui_running)
                ui_abort = 1;
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
            eosm_icu_keys_release(0, now);
#endif
            if (peak_dirty_num > 0)
                peaking_erase_dirty(bmp_vram());
            peaking_drawn = 0;
            peak_dirty_num = 0;
            palette_canon();
            if (canon_gui_front_buffer_disabled())
                canon_gui_enable_front_buffer(0);
        }
#ifdef CONFIG_PROP_REQUEST_CHANGE
        if (!dead_batt_shut_sent && dead_batt_since && (now - dead_batt_since >= 4000))
        {
            dead_batt_shut_sent = 1;
            uint32_t pwr_off = 0;
            dbg("battery: dead sustained 4s -> triggering Canon PROP_ICU_AUTO_POWEROFF=0");
            prop_request_change(PROP_ICU_AUTO_POWEROFF, &pwr_off, 4);
        }
#endif
        return;
    }
    if (battery_level_bars <= 0)
    {
        if (!low_batt_warned)
        {
            if (!low_batt_since) low_batt_since = now ? now : 1;
            if (now - low_batt_since >= 2000)
            {
                low_batt_warned = 1;
                dbg("battery: bars=0 sustained 2s -> saving config, permitting powersave & showing power-off prompt");
                config_save();
                powersave_permit();
                hud_dirty = 1;
            }
        }
    }
    else
    {
        if (low_batt_warned)
        {
            dbg("battery: recovered bars=%d -> low-batt warning cleared", battery_level_bars);
            hud_dirty = 1;
        }
        low_batt_since = 0;
        low_batt_warned = 0;
    }
}


void fos_port_stat(const struct fos_stat *s)
{
    stat_all.frames += s->frames;
    stat_all.draw_ms += s->draw_ms;
    stat_all.present_ms += s->present_ms;
    stat_all.rest_ms += s->rest_ms;
    stat_all.cans_ms += s->cans_ms;
    stat_all.paint_ms += s->paint_ms;
    stat_all.labels += s->labels;
    stat_all.labels_ms += s->labels_ms;
    stat_all.coarse += s->coarse;
    if (s->worst_ms > stat_all.worst_ms) stat_all.worst_ms = s->worst_ms;
    if (s->open_ms) stat_all.open_ms = s->open_ms;
}

/* ---------------------------------------------------------------- viewfinder HUD */

static volatile int hud_showing = 0;    /* HUD drawn on the LiveView screen */

static int hud_visible()
{
    if (canon_menu_allowed || ui_running || wake_from_sleep || battery_is_dead()) return 0;
    return lv && (display_idle() || (qmenu_open && !lv_paused && CURRENT_GUI_MODE == 0)) && !RECORDING;
}

/* a DSLR shooting through the viewfinder: the back screen shows Canon's
 * settings display, and the top plate (fos_hud_plate) goes over it */
static int plate_visible()
{
    return !FOS_LV_ONLY && !canon_menu_allowed && hud_enabled && roll_loaded && !lv && display_is_on() && display_idle()
        && !film_movie_mode() && !ui_running;
}

/* Magic Lantern's own LiveView overlays never draw: the film OS (or
 * Canon's clean screen) is all you see */
int filmroll_overlays_active()
{
    return 1;
}

/* the HUD draws with Canon's palette */
static struct fos_hud_palette hud_pal;

static void hud_palette_init()
{
    hud_pal.clear = COLOR_EMPTY;
    hud_pal.black = COLOR_BLACK;
    hud_pal.white = COLOR_WHITE;
    hud_pal.red = COLOR_RED;
    hud_pal.dark_red = COLOR_DARK_RED;
    hud_pal.green = COLOR_GREEN2;
    hud_pal.yellow = COLOR_YELLOW;
    for (int i = 0; i <= 100; i++)
        hud_pal.gray[i] = COLOR_GRAY(i);
}

/* the shutter speed as the LEDs show it: 1/125 is 125, slow ones keep the " */
static void shutter_led(char *buf, int size)
{
    if (!lens_info.raw_shutter)
    {
        snprintf(buf, size, "--");
        return;
    }
    const char *s = lens_format_shutter(lens_info.raw_shutter);
    int n = 0;
    for (; *s && n < size - 1; s++)
        if ((*s >= '0' && *s <= '9') || *s == '.' || *s == '"')
            buf[n++] = *s;
    buf[n] = 0;
}

static int hud_stale = 0;               /* some rows are stale, nothing else changed: copy just those */

/* Off-screen band rendering (48 rows at a time, ~34 KB from malloc):
 * enabled on EOS M as well (filmos.mo runs in post-boot memory), giving
 * flicker-free AF box movement, clean banner/style switches, and instant
 * overdraw recovery without ghost pixels. */
#define BAND 48                         /* rows at a time: 34 KB, from malloc the first time */
static uint8_t *band;
static uint32_t *put_sum;               /* each row as we last put it on the screen, all its pixels (in band's block) */
static uint8_t *stale;                  /* a bit a row (in band's block) */

static void hud_all_stale()
{
    if (stale) memset(stale, 0xFF, FOS_H / 8);
}

/* the pixels of a row in [x0, x1) pairs, to tell when it changed */
static uint32_t span_sum(const uint8_t *row, const int *x, int n)
{
    uint32_t a = 1, b = 0;
    for (int i = 0; i < n; i += 2)
    {
        int j = x[i], end = x[i + 1];
        for (; j < end && (j & 3); j++) { a += row[j]; b += a; }
        for (; j + 4 <= end; j += 4) { a += *(const uint32_t *) (row + j); b += a; }
        for (; j < end; j++) { a += row[j]; b += a; }
    }
    return a ^ (b << 16) ^ (b >> 16);
}

/* The HUD (plate 0) or the plate onto the screen: the rows that changed and
 * the stale ones, or every row (all). only_stale: nothing on it changed, so
 * only the bands with stale rows need putting together. Returns how many
 * rows it copied, -1 if it drew straight onto the screen (no memory). */
static int hud_put(const struct fos_hud *h, int plate, int all, int only_stale, uint32_t band_mask)
{
    uint8_t *vram = bmp_vram();
    if (!vram) return 0;
    static int no_band = 0;
    if (!band && !no_band)
    {
        band = malloc(BAND * FOS_W + FOS_H * sizeof(uint32_t) + FOS_H / 8);
        if (band)
        {
            put_sum = (uint32_t *) (band + BAND * FOS_W);
            stale = (uint8_t *) (put_sum + FOS_H);
            hud_all_stale();
        }
        else
        {
            no_band = 1;
            dbg("hud: no memory to put it together off-screen, drawing it straight onto the screen");
        }
    }
    if (!band)
    {
#if !FOS_LV_ONLY
        if (plate) fos_hud_plate(vram, BMPPITCH, h, &hud_pal);
        else
#else
        (void) plate;
#endif
        {
            clrscr();
            fos_hud_draw(vram, BMPPITCH, h, &hud_pal);
        }
        return -1;
    }

    if (vram_moved(vram)) { hud_all_stale(); band_mask = 0x3FFu; }
    int copied = 0;
    for (int y0 = 0, b = 0; y0 < FOS_H; y0 += BAND, b++)
    {
        int n = MIN(BAND, FOS_H - y0);
        if (!all)
        {
            int has_stale = 0;
            for (int y = y0; y < y0 + n; y += 8) has_stale |= stale[y >> 3];
            if (only_stale && !has_stale) continue;
            if (!has_stale && !(band_mask & (1u << b))) continue;
        }
        memset(band, hud_pal.clear, n * FOS_W);
#if !FOS_LV_ONLY
        if (plate) fos_hud_plate_rows(band, FOS_W, y0, n, h, &hud_pal);
        else
#endif
            fos_hud_draw_rows(band, FOS_W, y0, n, h, &hud_pal);
        for (int y = y0; y < y0 + n; y++)
        {
            /* Because Canon's front buffer is held, the whole 720px overlay row is ours:
             * copying full changed rows atomically erases old AF box / banner positions. */
            int x[4] = { 0, FOS_W }, nx = 2;
            const uint8_t *src = band + (y - y0) * FOS_W;
            uint32_t sum = span_sum(src, x, nx);
            uint8_t bit = 1 << (y & 7);
            if (!all && !(stale[y >> 3] & bit) && sum == put_sum[y]) continue;
            uint8_t *dst = vram + y * BMPPITCH;
            memcpy(dst, src, FOS_W);
            put_sum[y] = sum;
            stale[y >> 3] &= ~bit;
            if (plate) shown_sum[y] = row_sum(dst);     /* for the check, as it reads back */
            copied++;
        }
    }
    return copied;
}

#if !FOS_LV_ONLY
/* The top plate's watchdog (Canon drawing over our screen, above): checked
 * every 50 ms while the plate is up, from hud_step and the main loop. */
static volatile int plate_on_screen = 0;

static void plate_sums()
{
    uint8_t *vram = bmp_vram();
    if (!vram) return;
    for (int y = 0; y < FOS_H; y++)
        shown_sum[y] = row_sum(vram + y * BMPPITCH);
}

/* 1 if Canon drew over the plate: its rows are stale, for hud_step to put back */
static int plate_overdrawn()
{
    static struct overdraw_check check = { .what = "hud: the plate" };
    /* not up, or about to be drawn or put back anyway: the main loop's check
     * between hud_steps calls hud_step, whose own check would otherwise find
     * the same rows again, count them twice and read the screen twice */
    if (!plate_on_screen || hud_dirty || hud_stale) return 0;
    uint8_t *vram = bmp_vram();
    int y0, y1;
    if (!vram || !overdrawn(&check, vram, stale, &y0, &y1)) return 0;
    if (stale) hud_stale = 1;
    else hud_dirty = 1;                             /* drawn straight onto the screen: all of it again */
    return 1;
}
#endif

static int hud_shoot_mode_code()
{
    if (film_movie_mode()) return -1;
    if ((shoot_mode_due || qmenu_open) && (shooting_mode == SHOOTMODE_AV || shooting_mode == SHOOTMODE_M))
        return shoot_mode_pref ? 1 : 0;
    if (shooting_mode == SHOOTMODE_AV) return 0;
    if (shooting_mode == SHOOTMODE_M) return 1;
    return -1;
}

/* Check AF result & FOCUS_CONFIRMATION BEFORE lv_focus_status == 3:
 * Canon fires PROP_LV_AF_RESULT (0 = locked) immediately upon lock/beep, while
 * lv_focus_status can linger at 3 for 1-2 LiveView frames. Checking result first
 * lets the AF box turn green simultaneously with the focus-lock beep. */
static int hud_af_state_now(int now)
{
    int efm = effective_focus_mode();
    if (efm == 1) return 0;
    if (!lens_has_af_switch() && is_manual_focus() && efm != 2) return 0;
    int half = get_halfshutter_pressed();
    if (half)
    {
        if (filmroll_lv_af_result == 0)
            return 2;
        if (filmroll_lv_af_result > 0 && (now - filmroll_lv_af_result_ms) < 6000)
            return 3;
        if (FOCUS_CONFIRMATION)
            return 2;
        if (af_locked_by_status)
            return 2;
        if (lv_focus_status == 3)
            return 1;
        return 0;
    }
    /* Shutter released: snap green lock straight back to idle white immediately;
     * briefly retain red AF-failure flash (350 ms) so user notices a miss. */
    if (filmroll_lv_af_result > 0 && (now - filmroll_lv_af_result_ms) < 350)
        return 3;
    if (lv_focus_status == 3)
        return 1;
    return 0;
}

static void hud_draw(int lit, int blink, int plate, int all, int only_stale, uint32_t band_mask)
{
    int now = get_ms_clock();
    struct fos_hud h;
    memset(&h, 0, sizeof(h));
    h.lit = lit;
    h.blink = blink;
    h.fstop = current_fstop();
    h.widest = lens_is_manual() ? lens_widest : 0;
    if (lit)
    {
        int ev8 = get_ae_value();               /* meter reading, 1/8 EV, + = too bright */
        h.meter = 1;
        h.want = h.fstop + (ev8 * 3 + (ev8 >= 0 ? 4 : -4)) / 8;
    }
    shutter_led(h.shutter, sizeof(h.shutter));
    h.frame = frames_shot + 1;
    h.exposures = roll_exposures;
    h.finished = ROLL_FINISHED;
    h.need_wind = need_wind;
    h.focus_screen = 0;
    h.film = fos_films[COERCE(roll_film, 0, fos_nfilms - 1)].name;
    h.iso = fos_films[COERCE(roll_film, 0, fos_nfilms - 1)].box_iso;
    h.cam_iso = lens_info.raw_iso ? lens_info.iso : 0;
    h.cam_iso_auto = lens_info.iso_auto;
    h.iso_locked = (iso_lock == 1) ? 1 : 0;
    h.shoot_mode = hud_shoot_mode_code();
    h.ae_ev8 = (int) (int8_t) lens_info.ae;
    h.af_show = 1;
    {
        int ax = af_box_x, ay = af_box_y;
        af_box_clamp(&ax, &ay);
        h.af_x = ax;
        h.af_y = ay;
    }
    h.af_size = COERCE(af_box_size, 0, 4);
    h.af_adjust = af_adjust_mode ? 1 : 0;
    h.af_state = hud_af_state_now(now);
    h.no_roll = !roll_loaded;
    if (hud_banner_until && now - hud_banner_until < 0 && hud_banner_msg[0])
        h.banner = hud_banner_msg;
    else if (h.shoot_mode < 0 && !af_adjust_mode)
        h.banner = "SWITCH TOP DIAL TO PHOTO MODE (Av / M ONLY)";
    h.low_batt = (low_batt_warn_en && low_batt_warned) ? 1 : 0;
    h.style = COERCE(hud_style, 0, FOS_HUD_STYLES - 1);
    h.flash = now - leds_until < 0;
    h.batt = hud_batt ? fos_port_battery(&h.batt_exact) : -1;
    h.batt_pct = hud_batt_pct ? 1 : 0;
    h.qmenu = qmenu_open ? 1 : 0;
    h.qmenu_sel = COERCE(qmenu_sel, 0, 6);
    h.metering = COERCE(metering_pref, 0, 3);
    h.iso_mode = COERCE(iso_lock, 0, 2);
    h.focus_mode = effective_focus_mode();
    h.expsim = expsim_get() > 0 ? 1 : 0;
    int put = hud_put(&h, plate, all, only_stale, band_mask);
#if !FOS_LV_ONLY
    if (put < 0 && plate) plate_sums();
#else
    (void) put;
#endif
}

static void hud_prerender_for_lv(void)
{
    int now = get_ms_clock();
    int lit = !leds_on_half || get_halfshutter_pressed() || now < leds_until;
    int blink = (now / 400) % 2;
    hud_all_stale();
    hud_draw(lit, blink, 0, 1, 0, 0x3FFu);
    uint8_t *real = bmp_vram_real();
    uint8_t *idle = bmp_vram_idle();
    if (real && idle && idle != real)
    {
        BMP_LOCK(
            for (int y = 0; y < FOS_H; y++)
                memcpy(idle + y * BMPPITCH, real + y * BMPPITCH, FOS_W);
        )
    }
}

static void hud_clear()
{
    uint8_t *vram = bmp_vram();
    if (vram)
        fos_hud_clear(vram, BMPPITCH, COERCE(hud_style, 0, FOS_HUD_STYLES - 1), &hud_pal);
    hud_all_stale();
}

static uint32_t band_mask_for_y(int y0, int y1)
{
    y0 = COERCE(y0, 0, FOS_H - 1);
    y1 = COERCE(y1, y0, FOS_H - 1);
    uint32_t m = 0;
    for (int b = y0 / BAND; b <= y1 / BAND; b++)
        m |= 1u << b;
    return m;
}

struct af_sentinel { int x, y; uint8_t val; };
static struct af_sentinel af_sent[8];
static int af_sent_valid = 0, af_sent_y0 = 0, af_sent_y1 = 0;

static void af_sentinel_capture(const uint8_t *vram, int afx, int afy, int afsz)
{
    if (!vram || !stale) { af_sent_valid = 0; return; }
    int bw = af_box_w_px[afsz], bh = af_box_h_px[afsz];
    int x0 = COERCE(afx - bw / 2, 1, FOS_W - 2);
    int y0 = COERCE(afy - bh / 2, 1, FOS_H - 2);
    int x1 = COERCE(afx - bw / 2 + bw - 1, 1, FOS_W - 2);
    int y1 = COERCE(afy - bh / 2 + bh - 1, 1, FOS_H - 2);
    /* 4 coloured bracket corners + 4 outer 1px COLOR_BLACK shadow pixels:
     * all 8 are non-zero and immune to focus peaking, so Canon overdraw of
     * the AF box is caught immediately even while focus peaking is active. */
    const int pts[8][2] = {
        { x0, y0 }, { x1, y0 }, { x0, y1 }, { x1, y1 },
        { x0 - 1, y0 - 1 }, { x1 + 1, y0 - 1 }, { x0 - 1, y1 + 1 }, { x1 + 1, y1 + 1 },
    };
    for (int i = 0; i < 8; i++)
    {
        af_sent[i].x = pts[i][0];
        af_sent[i].y = pts[i][1];
        af_sent[i].val = vram[pts[i][1] * BMPPITCH + pts[i][0]];
    }
    af_sent_y0 = COERCE(y0 - 16, 0, FOS_H - 1);
    af_sent_y1 = COERCE(y1 + 16, af_sent_y0, FOS_H - 1);
    af_sent_valid = 1;
}

static int af_sentinel_check_and_mark(void)
{
    if (!af_sent_valid || !hud_showing || ui_running || canon_menu_allowed ||
        shot_bmp_hidden || !stale)
        return 0;
    uint8_t *vram = bmp_vram();
    if (!vram) return 0;
    for (int i = 0; i < 8; i++)
    {
        uint8_t want = af_sent[i].val;
        if (!want) continue;
        if (peaking_drawn && (want == peak_dirty_col_hi || want == peak_dirty_col_lo))
            continue;
        if (vram[af_sent[i].y * BMPPITCH + af_sent[i].x] != want)
        {
            for (int y = af_sent_y0; y <= af_sent_y1; y++)
                stale[y >> 3] |= 1 << (y & 7);
            return 1;
        }
    }
    return 0;
}

/* one HUD refresh; called from the main loop */
static void hud_step_inner(void);
static void hud_step(void)
{
    hud_in_tick = 1;
    hud_step_inner();
    hud_in_tick = 0;
}
static void hud_step_inner(void)
{
    static int sig_valid = 0;
    static int last_sig_meter = 0, last_sig_bar = 0, last_sig_af = 0, last_sig_banner = 0, last_sig_layout = 0, last_sig_qmenu = 0;
    static int prev_af_y0 = 0, prev_af_y1 = FOS_H - 1;
    static int last_all = 0;
    static int drawn = 0;
    static int was_visible = -1;
    static int plate_drawn = 0;

    int plate = plate_visible();
    int visible = hud_visible() || plate;
    if (visible * 2 + plate != was_visible)
    {
        dbg("hud: visible %d plate %d (enabled %d roll %d lv %d movie %d ui %d)",
            visible, plate, hud_enabled, roll_loaded, lv, film_movie_mode(), ui_running);
        was_visible = visible * 2 + plate;
        hud_all_stale();                    /* someone else's screen was there */
        sig_valid = 0;
    }
    hud_showing = visible;

    /* On a DSLR Canon keeps drawing its own screen (the settings display, or
     * its LiveView overlays) and flipping it over ours: the two flicker in
     * turn, and a change of aperture or shutter brings Canon's back. While the
     * HUD or the plate is up, stop Canon flipping its buffer, as the ML menu
     * does, and wipe what it left. Canon gets the screen back as soon as ours
     * goes (a Canon menu, playback, the display off). The film OS's own pages
     * take the buffer themselves (film_ui_open), and leave it held for ours
     * when they close (film_ui_close). The EOS M does the same where it is
     * asked to (HUD_HOLDS). */
    /* Canon's screen comes back only once ours has been gone a moment: the
     * display isn't idle for a blink while a frame is taken, and giving the
     * screen back then (and taking it again) flashed Canon's screen, and its
     * picture of the frame, over ours (#17). The film OS's pages take the
     * screen at once, and so does anything that isn't a blink. */
    static int canon_held = 0, gone_since = 0;
    static int shot_visible_since = 0, shot_reheld = 0;
    if (canon_handover && !ui_running)      /* once the film OS has gone, or the hold would be dropped below */
    {
        canon_handover = 0;
        canon_held = 1;
        dbg("hud: Canon's screen still held from the film OS");
    }
    int reveal_bmp = 0;
    if (visible && HUD_HOLDS)
    {
        gone_since = 0;
        if (!canon_held)
        {
            shot_bmp_hidden = 0;
            shot_visible_since = 0;
            shot_reheld = 0;
            int from_boot = !filmroll_boot_curtain_done || boot_black_locked;
            boot_black_locked = 0;
            if (!filmroll_boot_curtain_done)
                boot_curtain_finish(1);
            if (from_boot && lv && !plate && DISPLAY_IS_ON && !ml_shutdown_requested)
            {
                /* Keep palette locked to solid black while clearing VRAM and
                 * pre-rendering the HUD, then smoothly fade LiveView + HUD in
                 * together so Canon's native viewfinder never flashes. Call
                 * bmp_on() AFTER the fade so palette_disable(0) cannot wipe
                 * palette_black() when _bmp_unmuted is still 0 on cold boot. */
                palette_black();
                canon_gui_disable_front_buffer();
                clear_both_vram_empty();
                hud_prerender_for_lv();
                palette_fade_from_black();
                if (DISPLAY_IS_ON && !ml_shutdown_requested)
                {
                    bmp_on();
                    hud_palette_ensure_opaque(0);
                }
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
                if (gui_state != 6)
                    icu_unlock_after_ms = get_ms_clock() + 350;
#endif
            }
            else
            {
                canon_gui_disable_front_buffer();
                /* Wipe BOTH front & idle VRAM to 0 while the boot palette STILL locks
                 * index 0 and all Canon indices to opaque black, so neither M-FILM nor
                 * hidden Canon mode banners can bleed through when palette_canon() runs
                 * (bmp_off() only latches on the next VSync). */
                if (!plate) clear_both_vram_empty();
                if (lv && !plate)
                {
                    bmp_off();
                    reveal_bmp = 1;
                }
                palette_canon();
                if (!reveal_bmp && DISPLAY_IS_ON) bmp_on();
            }
            canon_held = 1;
            hud_all_stale();
            hud_dirty = 1;
            dbg("hud: Canon's screen held (boot wipes=%d @%d)", filmroll_boot_wipes, filmroll_boot_wipe_ms);
            dbg("state[lv]: gui=%d gs=%d uilock=%x recgate=%x mode=%d iso=%d/%d lock=%d afsys=%d",
                CURRENT_GUI_MODE, gui_state, icu_uilock,
#ifdef CONFIG_EOSM
                (unsigned int) (*(volatile uint32_t *) 0x3df5c),
#else
                0u,
#endif
                shooting_mode, lens_info.raw_iso, lens_info.iso, iso_lock, lv_af_system);
        }
        else if (shot_bmp_hidden)
        {
            /* Returning to LiveView after a photo: Canon re-enables its front buffer
             * and flips its BMP buffer ~70 ms after LiveView resumes. Keep the BMP
             * overlay hidden (YUV LiveView is already visible) until Canon's flip
             * lands or 180 ms elapses, then wipe & paint our HUD off-screen before
             * turning BMP back on so Canon's native LiveView UI never flashes. */
            int s_now = get_ms_clock();
            if (!shot_visible_since)
                shot_visible_since = s_now ? s_now : 1;
            if (!canon_gui_front_buffer_disabled())
            {
                hold_again("hud");
                shot_reheld = 1;
            }
            if (DISPLAY_IS_ON && (shot_reheld || (s_now - shot_visible_since >= 180)))
            {
                if (lv && !plate)
                {
                    bmp_off();
                    reveal_bmp = 1;
                }
                if (!canon_gui_front_buffer_disabled())
                    hold_again("hud");
                if (!plate) clrscr();
                if (!reveal_bmp && DISPLAY_IS_ON) bmp_on();
                hud_all_stale();
                hud_stale = 1;
                hud_dirty = 1;
                shot_bmp_hidden = 0;
                shot_visible_since = 0;
                shot_reheld = 0;
            }
            else
            {
                bmp_off();
                return;
            }
        }
        else if (!canon_gui_front_buffer_disabled() && hold_again("hud"))
        {
            /* Canon let go of the hold by itself, and would draw over ours
             * from now on (#64): hide BMP off-screen, wipe cleanly, and put
             * all of ours back before turning BMP back on. */
            if (lv && !plate)
            {
                bmp_off();
                reveal_bmp = 1;
            }
            if (!plate) clrscr();
            hud_all_stale();
            hud_stale = 1;
            hud_dirty = 1;
        }
    }
    else if (canon_held)
    {
        int now = get_ms_clock();
        int lv_shutting_down = (!lv && !display_idle() && DISPLAY_IS_ON &&
                                !ui_running && !canon_menu_allowed &&
                                !get_halfshutter_pressed() &&
                                job_state_ready_to_take_pic() &&
                                (now - last_shot_ms > 2500));
        if (!gone_since)
        {
            gone_since = now ? now : 1;
            if (!visible && !lv_shutting_down)
                dbg("hud: ours gone, Canon's screen still held (lv %d idle %d on %d gui %d gs %d job %d half %d)",
                    lv, display_idle(), DISPLAY_IS_ON, CURRENT_GUI_MODE, gui_state, lens_info.job_state, get_halfshutter_pressed());
        }
        /* On power-off, clear our HUD to solid black and release Canon's front
         * buffer without forcing a stale LV redraw (0) so Canon's native LiveView
         * icons don't flash while Canon's automatic sensor-cleaning UI still draws. */
        if (ml_shutdown_requested)
        {
            shot_visible_since = 0;
            shot_reheld = 0;
            filmroll_shutdown_cleanup();
            canon_held = 0;
            gone_since = 0;
        }
        else if (ui_running || canon_menu_allowed)
        {
            int was_hidden = shot_bmp_hidden;
            shot_bmp_hidden = 0;
            shot_visible_since = 0;
            shot_reheld = 0;
            dbg("hud: Canon's screen given back after %d ms%s", now - gone_since,
                ui_running ? " (to the film OS)" : " (Canon menu)");
            canon_held = 0;
            gone_since = 0;
            if (!ui_running)
            {
                vram_shown = 0;
                canon_gui_enable_front_buffer(1);
                if (was_hidden && DISPLAY_IS_ON) bmp_on();
            }
        }
        else if (!lv && (lv_shutting_down || (now - gone_since >= 150)) &&
                 !get_halfshutter_pressed() && job_state_ready_to_take_pic() &&
                 (now - last_shot_ms > 2500))
        {
            /* LiveView genuinely stopped (power-off / sensor-cleaning): when
             * !lv && !display_idle() && DISPLAY_IS_ON, release IMMEDIATELY (0 ms,
             * BEFORE dbg() SD I/O) — matching M-Film UI shutdown timing so Canon's
             * initial Sensor Cleaning draw (full black + "传感器清洁" static text)
             * is NEVER suppressed by a 150 ms WINSYS_BMP_DIRTY_BIT_NEG hold or
             * overwritten after it draws. */
            int was_hidden = shot_bmp_hidden;
            int held_ms = now - gone_since;
            shot_bmp_hidden = 0;
            shot_visible_since = 0;
            shot_reheld = 0;
            peaking_bw_set(0);
            if (peak_dirty_num > 0)
                peaking_erase_dirty(bmp_vram());
            peaking_drawn = 0;
            peak_dirty_num = 0;
            palette_canon();
            canon_held = 0;
            gone_since = 0;
            vram_shown = 0;
            canon_gui_enable_front_buffer(0);
            if (was_hidden && DISPLAY_IS_ON) bmp_on();
            dbg("hud: Canon's screen given back after %d ms (left LV%s)",
                held_ms, lv_shutting_down ? ", immediate" : "");
        }
        else if (!DISPLAY_IS_ON && (now - gone_since >= 2500) &&
                 job_state_ready_to_take_pic() && (now - last_shot_ms > 2500))
        {
            /* Match stock M-Film 0.2.8: NEVER call canon_gui_enable_front_buffer(1)
             * during a photo capture blackout; only release on true sleep. */
            int was_hidden = shot_bmp_hidden;
            shot_bmp_hidden = 0;
            shot_visible_since = 0;
            shot_reheld = 0;
            dbg("hud: Canon's screen given back after %d ms (display off)", now - gone_since);
            canon_held = 0;
            gone_since = 0;
            vram_shown = 0;
            canon_gui_enable_front_buffer(1);
            if (was_hidden && DISPLAY_IS_ON) bmp_on();
        }
        else if (shot_bmp_hidden || !job_state_ready_to_take_pic() || (now - last_shot_ms < 3500))
        {
            /* Hide only the BMP overlay during capture blackout & LV resume so Canon's
             * native LiveView icons cannot flash during the gap before hud_visible() == 1.
             * Safety timeout prevents BMP from ever remaining stuck off. */
            if (shot_bmp_hidden && (now - gone_since >= 5000) &&
                job_state_ready_to_take_pic() && (now - last_shot_ms > 5000))
            {
                shot_bmp_hidden = 0;
                shot_visible_since = 0;
                shot_reheld = 0;
                if (DISPLAY_IS_ON) bmp_on();
            }
            else
            {
                shot_bmp_hidden = 1;
                shot_visible_since = 0;
                shot_reheld = 0;
                bmp_off();
            }
        }
    }

    /* the plate off (LiveView on, or a Canon menu over it): hand the screen back */
    if (plate_drawn && !plate)
    {
#if !FOS_LV_ONLY
        uint8_t *vram = bmp_vram();
        if (vram && display_idle() && !ui_running) fos_hud_plate_clear(vram, BMPPITCH, &hud_pal);
#endif
        plate_drawn = 0;
#if !FOS_LV_ONLY
        plate_on_screen = 0;
#endif
        hud_all_stale();
        sig_valid = 0;
    }

    if (!visible)
    {
        /* roll rewound or LiveView left: reset signature */
        if (drawn && !roll_loaded && lv && display_idle() && !ui_running)
        {
            hud_clear();
            drawn = 0;
        }
        sig_valid = 0;
        af_sent_valid = 0;
        return;
    }
    drawn = 1;
#if !FOS_LV_ONLY
    plate_overdrawn();
#endif

    int now = get_ms_clock();
    /* A dial turned: the readout lights for a moment, as a camera's does when
     * its shutter or aperture is changed. With "LEDs on half-press" it stayed
     * dim until the shutter button was pressed, so a change only showed
     * clearly once a picture was taken (#23).
     * Only for a value the photographer sets (the shutter in M and Tv, the
     * aperture in M and Av), or one that changed as a button or dial was used:
     * the camera's own metering changing them is not a dial. */
    static int seen_shutter = -1, seen_fstop = -1, dial_until = 0;
    int fstop_now = current_fstop();
    int by_hand = last_key_ms && now - last_key_ms < 600;
    int shutter_set = shooting_mode == SHOOTMODE_M || shooting_mode == SHOOTMODE_TV || by_hand;
    int fstop_set = shooting_mode == SHOOTMODE_M || shooting_mode == SHOOTMODE_AV || by_hand;
    if (seen_shutter >= 0 && ((lens_info.raw_shutter != seen_shutter && shutter_set) || (fstop_now != seen_fstop && fstop_set)))
        dial_until = now + 2000;
    seen_shutter = lens_info.raw_shutter;
    seen_fstop = fstop_now;
    int lit = !leds_on_half || get_halfshutter_pressed() || now < leds_until || now - dial_until < 0;
    int blink = (now / 400) % 2;
    int ev8 = lit ? get_ae_value() : 0;
    int afx = af_box_x, afy = af_box_y;
    af_box_clamp(&afx, &afy);
    int afsz = COERCE(af_box_size, 0, 4);
    int afst = hud_af_state_now(now);
    int banner_on = hud_banner_until && now - hud_banner_until < 0 && hud_banner_msg[0];
    int style = COERCE(hud_style, 0, FOS_HUD_STYLES - 1);
    int flash_on = now - leds_until < 0;
    int batt = hud_batt ? fos_port_battery(0) : -1;

    int sig_layout = style | ((!roll_loaded) << 4) | (plate << 5) | ((hud_batt_pct ? 1 : 0) << 6);
    int sig_meter  = lit | (blink << 1) | ((fstop_now & 0x1F) << 2) | ((ev8 & 0xFF) << 7) | ((lens_widest & 0x1F) << 15) | ((batt & 0x7F) << 20);
    int sig_bar    = lit | (blink << 1) | (need_wind << 2) | ((frames_shot & 0xFF) << 3)
                   | (lens_info.raw_shutter << 11) | ((fstop_now & 0x1F) << 19)
                   | (flash_on << 24) | ((ROLL_FINISHED ? 1 : 0) << 25) | ((af_adjust_mode ? 1 : 0) << 26);
    sig_bar       ^= (lens_info.raw_iso << 5) ^ (lens_info.iso_auto << 13) ^ (lens_info.ae << 17)
                   ^ ((hud_shoot_mode_code() & 3) << 9) ^ (iso_lock << 27) ^ ((batt & 0x7F) << 20);
    int sig_af     = afx | (afy << 10) | (afsz << 20) | ((af_adjust_mode ? 1 : 0) << 23) | (afst << 24);
    int sig_banner = (banner_on ? 1 : 0) | ((af_adjust_mode ? 1 : 0) << 1) | ((hud_shoot_mode_code() < 0 ? 1 : 0) << 2)
                   | (((low_batt_warn_en && low_batt_warned) ? 1 : 0) << 3) | ((hud_banner_seq & 0xFFFF) << 4);
    int sig_qmenu  = (qmenu_open ? 1 : 0) | ((COERCE(qmenu_sel, 0, 6)) << 1)
                   | ((COERCE(metering_pref, 0, 3)) << 4) | ((COERCE(iso_lock, 0, 2)) << 6)
                   | ((expsim_get() > 0 ? 1 : 0) << 8) | ((hud_shoot_mode_code() & 3) << 9)
                   | ((lens_info.ae & 0xFF) << 11) | (style << 19) | ((effective_focus_mode()) << 22);

    int af_y0 = afy - af_box_h_px[afsz] / 2 - 16;
    int af_y1 = afy + af_box_h_px[afsz] / 2 + 16;

    int af_busy = get_halfshutter_pressed() || (lv_focus_status == 3);
    static int last_af_meter_ms = 0;
    uint32_t band_mask = 0;
    int all = !af_busy && (now - last_all > 5000);
    int full_reset = !sig_valid || hud_dirty || all || sig_layout != last_sig_layout;
    int meter_due = !af_busy || (now - last_af_meter_ms >= 180);
    int meter_changed = 0;
    if (full_reset)
    {
        band_mask = 0x3FFu;
    }
    else
    {
        if (meter_due && sig_meter != last_sig_meter)
        {
            band_mask |= (style == FOS_HUD_CLASSIC && roll_loaded) ? 0x3FFu : (1u << 9);
            meter_changed = 1;
        }
        if (meter_due && sig_bar != last_sig_bar)
        {
            band_mask |= (1u << 9);
            meter_changed = 1;
        }
        if (sig_banner != last_sig_banner)
            band_mask |= (1u << 0);
        if (sig_af != last_sig_af)
            band_mask |= band_mask_for_y(prev_af_y0, prev_af_y1) | band_mask_for_y(af_y0, af_y1);
        if (sig_qmenu != last_sig_qmenu)
            band_mask |= band_mask_for_y(354, 428);
    }

    static int last_pal_chk = 0;
    int pal_fast = (now - pal_fast_guard_until < 0);
    if (!plate && now - last_pal_chk >= (pal_fast ? 30 : 150))
    {
        last_pal_chk = now;
        hud_palette_ensure_opaque(pal_fast ? 0 : 1);
    }

    static int last_af_chk = 0, af_od_logs = 0;
    if (!plate && !af_busy && band && put_sum && stale && !peaking_drawn &&
        sig_valid && !all && !hud_dirty && now - last_af_chk >= 500)
    {
        last_af_chk = now;
        uint8_t *vram = bmp_vram();
        if (vram)
        {
            int cy0 = COERCE(af_y0, 0, FOS_H - 1);
            int cy1 = COERCE(af_y1, cy0, FOS_H - 1);
            int xfull[2] = { 0, FOS_W };
            int bad = 0, by0 = -1, by1 = -1;
            for (int y = cy0; y <= cy1; y++)
            {
                if (span_sum(vram + y * BMPPITCH, xfull, 2) != put_sum[y])
                {
                    stale[y >> 3] |= 1 << (y & 7);
                    if (by0 < 0) by0 = y;
                    by1 = y;
                    bad++;
                }
            }
            if (bad)
            {
                band_mask |= band_mask_for_y(by0, by1);
                if (!af_busy && af_od_logs++ < 8)
                    dbg("hud: af rows overdrawn (%d..%d, %d rows), restored", by0, by1, bad);
            }
        }
    }

    int changed = band_mask != 0;
    if (changed || all || hud_stale)
    {
        hud_dirty = 0;
        hud_fast_dirty = 0;
        hud_stale = 0;
        sig_valid = 1;
        last_sig_layout = sig_layout;
        if (full_reset || meter_due)
        {
            last_sig_meter = sig_meter;
            last_sig_bar = sig_bar;
            if (af_busy && (full_reset || meter_changed))
                last_af_meter_ms = now;
        }
        last_sig_af = sig_af;
        last_sig_banner = sig_banner;
        last_sig_qmenu = sig_qmenu;
        prev_af_y0 = af_y0;
        prev_af_y1 = af_y1;
        if (all) last_all = now;
        hud_draw(lit, blink, plate, all, !changed, band_mask);
        if (!plate)
            af_sentinel_capture(bmp_vram(), afx, afy, afsz);
        else
            af_sent_valid = 0;
        plate_drawn = plate;
#if !FOS_LV_ONLY
        plate_on_screen = plate;
#endif
    }
    else
    {
        hud_fast_dirty = 0;
    }
    if (reveal_bmp && DISPLAY_IS_ON)
        bmp_on();
}

/* ---------------------------------------------------------------- keys */

/* while the film OS is up it gets the dial and the buttons; anything it
 * doesn't use goes on to Canon, like the ML menu does */
static int ui_key(struct event *event, int key)
{
    if (key != 0)
        idle_wakeup_reset_counters(event->param);
    if (ui_is_lens_wait)
    {
        if (key == 0 || key == MODULE_KEY_UNPRESS_HALFSHUTTER || key == MODULE_KEY_UNPRESS_FULLSHUTTER)
            return 1;
        if (key == MODULE_KEY_MENU || key == MODULE_KEY_TRASH || key == MODULE_KEY_TOUCH_2_FINGER)
        {
            ui_chain_open = FOS_OPEN_HOME;
            keyq_push(FK_LEAVE);
            return 0;
        }
        if (key == MODULE_KEY_PLAY)
        {
            ui_chain_open = FOS_OPEN_PRINTS;
            keyq_push(FK_LEAVE);
            return 0;
        }
        /* Block half-shutter, full-shutter, REC, and all other keys in EXTEND LENS */
        return 0;
    }
    int dir = 0;
    switch (key)
    {
        case MODULE_KEY_PRESS_HALFSHUTTER:
        case MODULE_KEY_PRESS_FULLSHUTTER:
        case MODULE_KEY_REC:
            ui_abort = 1;
            if (DISPLAY_IS_ON && !ml_shutdown_requested)
            {
                /* Lock hardware palette to opaque black IMMEDIATELY before Canon's ICU
                 * switches GUIMODE_ML_MENU (93) -> 0 and reloads Canon's default palette
                 * over Prints' 256-color photo pixels (prevents garbled screen). */
                palette_black();
                canon_gui_disable_front_buffer();
            }
            return 0;
        case MODULE_KEY_UNPRESS_HALFSHUTTER:
        case MODULE_KEY_UNPRESS_FULLSHUTTER:
            return 1;                   /* Canon must see the shutter let go */

        case MODULE_KEY_WHEEL_LEFT:     dir = FOS_TWO_DIALS ? FK_DIAL_L : FK_WHEEL_L; break;    /* the top dial, or the only one */
        case MODULE_KEY_WHEEL_RIGHT:    dir = FOS_TWO_DIALS ? FK_DIAL_R : FK_WHEEL_R; break;
        case MODULE_KEY_WHEEL_UP:       dir = FK_WHEEL_L; break;
        case MODULE_KEY_WHEEL_DOWN:     dir = FK_WHEEL_R; break;

        case MODULE_KEY_PRESS_LEFT:     keyq_push(FK_LEFT); return 0;
        case MODULE_KEY_PRESS_RIGHT:    keyq_push(FK_RIGHT); return 0;
        case MODULE_KEY_PRESS_UP:       keyq_push(FK_UP); return 0;
        case MODULE_KEY_PRESS_DOWN:     keyq_push(FK_DOWN); return 0;
        case MODULE_KEY_UNPRESS_UDLR:
            keyq_push(FK_RELEASE | FK_LEFT);
            keyq_push(FK_RELEASE | FK_RIGHT);
            keyq_push(FK_RELEASE | FK_UP);
            keyq_push(FK_RELEASE | FK_DOWN);
            return 0;

        case MODULE_KEY_PRESS_SET:
        case MODULE_KEY_Q:
        case MODULE_KEY_JOY_CENTER:     keyq_push(FK_SET); return 0;
        case MODULE_KEY_UNPRESS_SET:    return 0;
        case MODULE_KEY_MENU:           keyq_push(FK_MENU); return 0;
        case MODULE_KEY_INFO:           keyq_push(FK_INFO); return 0;
        case MODULE_KEY_PLAY:           keyq_push(FK_PLAY); return 0;
        case MODULE_KEY_TRASH:
        case MODULE_KEY_TOUCH_2_FINGER: keyq_push(FK_HOME); return 0;

        case 0:
            return 1;                   /* not a button: Canon's business */
        default:
            return 0;
    }

    /* newer firmware may group several wheel clicks into one event */
    int count = MAX(1, MIN(event->arg, 8));
    for (int i = 0; i < count; i++)
        keyq_push(dir);
    return 0;
}

/* Decode EOS M 1-finger touch screen coordinates (0..719 x 0..479).
 * Verified from EOS M 2.0.2 ROM (0xFF3355F8..0xFF3356F0): Canon's TouchPanel
 * driver writes live 1-finger pixel coordinates to uint16_t[2] at 0x4D408
 * (X = 0..719, Y = 0..479) before dispatching BGMT_TOUCH_1_FINGER (0x6f). */
static int extract_touch_xy(struct event *event, int *tx, int *ty)
{
    int rx = -1, ry = -1;
#ifdef CONFIG_EOSM
    rx = (int) (*(const volatile uint16_t *) 0x4D408);
    ry = (int) (*(const volatile uint16_t *) 0x4D40A);
#endif
    if (rx >= 0 && rx < FOS_W && ry >= 0 && ry < FOS_H && (rx != 0 || ry != 0))
    {
        *tx = rx;
        *ty = ry;
        return 1;
    }

    uintptr_t obj = (uintptr_t) event->obj;
    if (obj >= 0x4000 && obj < 0x10000000 && (obj & 3) == 0)
    {
        const uint32_t *w = (const uint32_t *) event->obj;
        uint32_t w1 = w[1];
        if (w1 >= 0x4000 && w1 < 0x10000000 && (w1 & 3) == 0)
        {
            const uint32_t *sub = (const uint32_t *) (uintptr_t) w1;
            uint32_t s1 = sub[1];
            int sx = (int) (s1 & 0xFFFF);
            int sy = (int) ((s1 >> 16) & 0xFFFF);
            if (sx >= 0 && sx < FOS_W && sy >= 0 && sy < FOS_H && (sx != 0 || sy != 0))
            {
                *tx = sx;
                *ty = sy;
                return 1;
            }
        }
    }
    return 0;
}

/* Explicit list of physical user buttons/unpress/touch codes that must be
 * swallowed so Canon's native UI never pops up, while allowing Canon's
 * internal system/LV/display-wake GMT_* events to pass through cleanly. */
static int is_blocked_user_key(struct event *event, unsigned int key)
{
    if (key != 0) return 1;
    switch (event->param)
    {
#ifdef BGMT_UNPRESS_SET
        case BGMT_UNPRESS_SET:
#endif
#ifdef BGMT_Q_SET
        case BGMT_Q_SET:
#endif
#ifdef BGMT_UNPRESS_LEFT
        case BGMT_UNPRESS_LEFT:
        case BGMT_UNPRESS_RIGHT:
        case BGMT_UNPRESS_UP:
        case BGMT_UNPRESS_DOWN:
#endif
#ifdef BGMT_UNPRESS_UDLR
        case BGMT_UNPRESS_UDLR:
#endif
#ifdef CONFIG_TOUCHSCREEN
        case BGMT_TOUCH_1_FINGER:
        case BGMT_UNTOUCH_1_FINGER:
        case BGMT_TOUCH_2_FINGER:
        case BGMT_UNTOUCH_2_FINGER:
#ifdef BGMT_TOUCH_MOVE
        case BGMT_TOUCH_MOVE:
#endif
#ifdef BGMT_TOUCH_PINCH_START
        case BGMT_TOUCH_PINCH_START:
#endif
#ifdef BGMT_TOUCH_PINCH_STOP
        case BGMT_TOUCH_PINCH_STOP:
#endif
#endif
            return 1;
    }
    return 0;
}

/* System-critical Canon events that must ALWAYS pass through so shooting,
 * battery/card door safety, and clean shutdown continue to work reliably. */
static int is_passthrough_event(struct event *event, int key)
{
    if (event->param < 0) return 1;
    switch (key)
    {
        case MODULE_KEY_PRESS_HALFSHUTTER:
        case MODULE_KEY_UNPRESS_HALFSHUTTER:
        case MODULE_KEY_PRESS_FULLSHUTTER:
        case MODULE_KEY_UNPRESS_FULLSHUTTER:
        case MODULE_KEY_LV:
            return 1;
    }
    switch (event->param)
    {
#ifdef GMT_OLC_INFO_CHANGED
        case GMT_OLC_INFO_CHANGED:
#endif
#ifdef GMT_GUICMD_START_AS_CHECK
        case GMT_GUICMD_START_AS_CHECK:
#endif
#ifdef GMT_GUICMD_OPEN_SLOT_COVER
        case GMT_GUICMD_OPEN_SLOT_COVER:
#endif
#ifdef GMT_GUICMD_LOCK_OFF
        case GMT_GUICMD_LOCK_OFF:
#endif
            return 1;
    }
    return 0;
}


static unsigned int lv_key(struct event *event, unsigned int key, int count)
{
    int now = get_ms_clock();

    /* Touchscreen handling on EOS M:
     *  - 2-finger tap opens M-Film Home
     *  - 1-finger tap places the single-point AF box directly (never triggers Canon UI!)
     *  - All untouch / move / pinch events are swallowed so Canon's hidden buttons never fire. */
#ifdef CONFIG_TOUCHSCREEN
    if (event->param == BGMT_TOUCH_2_FINGER)
    {
        af_touch_active = 0;
        af_adjust_mode = 0;
        qmenu_open = 0;
        if (lv && display_idle()) open_ui(FOS_OPEN_HOME);
        return 0;
    }
    if (event->param == BGMT_TOUCH_1_FINGER)
    {
        af_touch_active = 1;
        af_touch_last_ms = now;
        qmenu_open = 0;
        if (lv && display_idle())
        {
            int tx = 0, ty = 0;
            if (extract_touch_xy(event, &tx, &ty))
            {
                af_box_clamp(&tx, &ty);
                af_box_x = tx;
                af_box_y = ty;
                af_box_dirty = 1;
                filmroll_lv_af_result = -1;
                hud_fast_dirty = 1;
            }
        }
        return 0;
    }
#ifdef BGMT_TOUCH_MOVE
    if (event->param == BGMT_TOUCH_MOVE)
    {
        if (af_touch_active && lv && display_idle() && now - af_touch_last_ms >= 35)
        {
            int tx = 0, ty = 0;
            if (extract_touch_xy(event, &tx, &ty))
            {
                af_touch_last_ms = now;
                af_box_clamp(&tx, &ty);
                af_box_x = tx;
                af_box_y = ty;
                af_box_dirty = 1;
                filmroll_lv_af_result = -1;
                hud_fast_dirty = 1;
            }
        }
        return 0;
    }
#endif
    if (event->param == BGMT_UNTOUCH_1_FINGER || event->param == BGMT_UNTOUCH_2_FINGER
#ifdef BGMT_TOUCH_PINCH_START
        || event->param == BGMT_TOUCH_PINCH_START
#endif
#ifdef BGMT_TOUCH_PINCH_STOP
        || event->param == BGMT_TOUCH_PINCH_STOP
#endif
       )
    {
        af_touch_active = 0;
        return 0;
    }
#endif

    /* MENU / TRASH: open M-Film Home (never Canon's native menu!) */
    if (key == MODULE_KEY_MENU || key == MODULE_KEY_TRASH)
    {
        af_adjust_mode = 0;
        qmenu_open = 0;
        open_ui(FOS_OPEN_HOME);
        return 0;
    }

    /* PLAY: always open M-Film Prints (never Canon's native playback!).
     * FS_PLAYLOCK=1 shows developed prints only; FS_PLAYLOCK=0 also previews
     * undeveloped rolls (contact sheet + single frame) with an UNDEVELOPED badge. */
    if (key == MODULE_KEY_PLAY)
    {
        af_adjust_mode = 0;
        qmenu_open = 0;
        open_ui(FOS_OPEN_PRINTS);
        return 0;
    }

    /* REC (red movie button): quick-open Film Shelf (never starts Canon movie recording!).
     * Do NOT bind MODULE_KEY_LV: EOS M1 has no physical LV button and Canon emits LV wake events
     * (BGMT_LV == BGMT_REC == 0x1E on EOS M). Ignore during sleep wake cooldown. */
    if (key == MODULE_KEY_REC)
    {
        if (wake_from_sleep || now - rec54_ignore_until < 0)
            return 0;
        af_adjust_mode = 0;
        qmenu_open = 0;
        open_ui(FOS_OPEN_SHELF);
        return 0;
    }

    /* INFO: toggle single-point AF area adjustment mode (Requirement #5) */
    if (key == MODULE_KEY_INFO)
    {
        qmenu_open = 0;
        af_adjust_mode = !af_adjust_mode;
        if (af_adjust_mode)
            hud_set_banner("AF: ARROWS MOVE / WHEEL SIZE / SET CENTER", 2200);
        else
            hud_set_banner(0, 0);
        hud_fast_dirty = 1;
        return 0;
    }

    /* While in INFO single-point AF adjustment mode:
     *  - UP / DOWN / LEFT / RIGHT move the real Canon single-point AF box immediately
     *  - Rear wheel RIGHT enlarges AF box, LEFT shrinks AF box (5 sizes, saved)
     *  - SET quick-centers the AF box to optical center (360, 240) */
    if (af_adjust_mode)
    {
        int ax = af_box_x, ay = af_box_y;
        switch (key)
        {
            case MODULE_KEY_PRESS_LEFT:
                ax -= 28; af_box_clamp(&ax, &ay);
                af_box_x = ax; af_box_y = ay; af_box_dirty = 1;
                filmroll_lv_af_result = -1; hud_fast_dirty = 1;
                return 0;
            case MODULE_KEY_PRESS_RIGHT:
                ax += 28; af_box_clamp(&ax, &ay);
                af_box_x = ax; af_box_y = ay; af_box_dirty = 1;
                filmroll_lv_af_result = -1; hud_fast_dirty = 1;
                return 0;
            case MODULE_KEY_PRESS_UP:
                ay -= 24; af_box_clamp(&ax, &ay);
                af_box_x = ax; af_box_y = ay; af_box_dirty = 1;
                filmroll_lv_af_result = -1; hud_fast_dirty = 1;
                return 0;
            case MODULE_KEY_PRESS_DOWN:
                ay += 24; af_box_clamp(&ax, &ay);
                af_box_x = ax; af_box_y = ay; af_box_dirty = 1;
                filmroll_lv_af_result = -1; hud_fast_dirty = 1;
                return 0;
            case MODULE_KEY_WHEEL_RIGHT:
            case MODULE_KEY_WHEEL_DOWN:
            {
                int sz = COERCE(af_box_size + 1, 0, 4);
                af_box_size = sz;
                af_box_clamp(&ax, &ay);
                af_box_x = ax; af_box_y = ay; af_box_dirty = 1;
                hud_set_banner(af_size_names[sz], 1100);
                return 0;
            }
            case MODULE_KEY_WHEEL_LEFT:
            case MODULE_KEY_WHEEL_UP:
            {
                int sz = COERCE(af_box_size - 1, 0, 4);
                af_box_size = sz;
                af_box_clamp(&ax, &ay);
                af_box_x = ax; af_box_y = ay; af_box_dirty = 1;
                hud_set_banner(af_size_names[sz], 1100);
                return 0;
            }
            case MODULE_KEY_PRESS_SET:
            case MODULE_KEY_Q:
                af_box_x = 360;
                af_box_y = 240;
                af_box_dirty = 1;
                filmroll_lv_af_result = -1;
                hud_set_banner("AF POINT CENTERED", 900);
                return 0;
            default:
                return is_blocked_user_key(event, key) ? 0 : 1;
        }
    }

    /* Panasonic Lumix-style Quick Menu (toggled by SET): 7 tiles over LiveView */
    if (qmenu_open)
    {
        if (key == MODULE_KEY_PRESS_SET || key == MODULE_KEY_Q)
        {
            qmenu_open = 0;
            hud_fast_dirty = 1;
            return 0;
        }
        if (key == MODULE_KEY_PRESS_LEFT)
        {
            qmenu_sel = (qmenu_sel + 6) % 7;
            leds_until = now + 4000;
            hud_fast_dirty = 1;
            return 0;
        }
        if (key == MODULE_KEY_PRESS_RIGHT)
        {
            qmenu_sel = (qmenu_sel + 1) % 7;
            leds_until = now + 4000;
            hud_fast_dirty = 1;
            return 0;
        }
        if (key == MODULE_KEY_PRESS_UP || key == MODULE_KEY_PRESS_DOWN ||
            key == MODULE_KEY_WHEEL_LEFT || key == MODULE_KEY_WHEEL_RIGHT ||
            key == MODULE_KEY_WHEEL_UP || key == MODULE_KEY_WHEEL_DOWN)
        {
            int dir = (key == MODULE_KEY_PRESS_UP || key == MODULE_KEY_WHEEL_RIGHT || key == MODULE_KEY_WHEEL_DOWN) ? 1 : -1;
            switch (COERCE(qmenu_sel, 0, 6))
            {
                case 0: /* MODE: Av / M (paint HUD first, fire blocking Canon switch 25 ms later) */
                    shoot_mode_pref = (hud_shoot_mode_code() == 1) ? 0 : 1;
                    shoot_mode_due = 1;
                    shoot_mode_urgent = 1;
                    shoot_mode_fire_ms = now + 25;
                    break;
                case 1: /* EV: Exposure Compensation (Av mode only) */
                    if (shooting_mode == SHOOTMODE_AV)
                        pending_ev_steps += dir;
                    break;
                case 2: /* METER: Eval / Partial / Spot / Center-wtd */
                    metering_pref = (COERCE(metering_pref, 0, 3) + dir + 4) % 4;
                    metering_due = 1;
                    break;
                case 3: /* ISO: Free / Locked / Auto */
                    iso_lock = (COERCE(iso_lock, 0, 2) + dir + 3) % 3;
                    iso_mode_due = 1;
                    break;
                case 4: /* FOCUS: AF / MF / AF+MF (locked to physical switch on EF/EF-S lenses) */
                    if (lens_has_af_switch())
                    {
                        hud_set_banner(effective_focus_mode() ? "LENS SWITCH: MF (LOCKED)"
                                                              : "LENS SWITCH: AF (LOCKED)", 1400);
                    }
                    else
                    {
                        focus_mode_pref = (COERCE(focus_mode_pref, 0, 2) + dir + 3) % 3;
                        focus_mode_due = 1;
                    }
                    break;
                case 5: /* HUD: Classic / Minimal / Rangefinder / Clean */
                    hud_enabled = 1;
                    hud_style = (COERCE(hud_style, 0, FOS_HUD_STYLES - 1) + dir + FOS_HUD_STYLES) % FOS_HUD_STYLES;
                    hud_all_stale();
                    hud_dirty = 1;
                    break;
                case 6: /* ESIM: Exposure Simulation ON / OFF */
                    expsim_set = expsim_get() > 0 ? 0 : 1;
                    expsim_due = 1;
                    break;
            }
            leds_until = now + 4000;
            hud_fast_dirty = 1;
            return 0;
        }
        return is_blocked_user_key(event, key) ? 0 : 1;
    }

    /* Normal viewfinder mode: consistent wheel = Aperture in both Av & M,
     * UP/DOWN = EV in Av and Shutter Speed in M, LEFT/RIGHT = ISO, SET = Q.MENU.
     * All hardware changes are queued to filmroll_task so Canon never draws its own UI. */

    /* Rear wheel: Aperture in BOTH Av and M modes for consistency */
    if (key == MODULE_KEY_WHEEL_LEFT || key == MODULE_KEY_WHEEL_RIGHT ||
        key == MODULE_KEY_WHEEL_UP || key == MODULE_KEY_WHEEL_DOWN)
    {
        int dir = (key == MODULE_KEY_WHEEL_RIGHT || key == MODULE_KEY_WHEEL_DOWN) ? 1 : -1;
        int steps = dir * count;
        if (shooting_mode == SHOOTMODE_AV || shooting_mode == SHOOTMODE_M)
        {
            if (lens_is_manual())
                step_manual_fstop(steps);
            else
                pending_av_steps += steps;
            leds_until = now + 2200;
            hud_fast_dirty = 1;
        }
        return 0;
    }

    /* UP / DOWN: Av -> Exposure Comp (±EV), M -> Shutter Speed */
    if (key == MODULE_KEY_PRESS_UP || key == MODULE_KEY_PRESS_DOWN)
    {
        int dir = (key == MODULE_KEY_PRESS_UP) ? 1 : -1;
        if (shooting_mode == SHOOTMODE_M)
        {
            pending_tv_steps += dir;
        }
        else if (shooting_mode == SHOOTMODE_AV)
        {
            pending_ev_steps += dir;
        }
        leds_until = now + 2200;
        hud_fast_dirty = 1;
        return 0;
    }

    /* LEFT / RIGHT: ISO adjustment when Free, polite notice when Locked or Auto */
    if (key == MODULE_KEY_PRESS_LEFT || key == MODULE_KEY_PRESS_RIGHT)
    {
        if (iso_lock == 1)
        {
            hud_set_banner("ISO LOCKED TO FILM", 1400);
        }
        else if (iso_lock == 2)
        {
            hud_set_banner("ISO: AUTO MODE", 1400);
        }
        else
        {
            pending_iso_steps += (key == MODULE_KEY_PRESS_RIGHT) ? 1 : -1;
            leds_until = now + 2200;
            hud_fast_dirty = 1;
        }
        return 0;
    }

    /* SET / Q_SET: no roll -> Film Shelf, End-of-Roll -> dialog, Wind -> wind on, else -> Q.MENU */
    if (key == MODULE_KEY_PRESS_SET || key == MODULE_KEY_Q)
    {
        if (!roll_loaded)
        {
            open_ui(FOS_OPEN_SHELF);
            return 0;
        }
        if (ROLL_FINISHED)
        {
            open_ui(FOS_OPEN_END);
            return 0;
        }
        if (need_wind)
        {
            need_wind = 0;
            leds_until = now + 1500;
            hud_dirty = 1;
            return 0;
        }
        if (!shoot_mode_due && (shooting_mode == SHOOTMODE_AV || shooting_mode == SHOOTMODE_M))
            shoot_mode_pref = (shooting_mode == SHOOTMODE_M) ? 1 : 0;
        qmenu_open = 1;
        leds_until = now + 4000;
        hud_fast_dirty = 1;
        return 0;
    }

    /* Swallow every physical button/unpress/touch event so Canon's native UI
     * never opens, while allowing internal Canon GMT_* system events (LV refresh,
     * display wake-up, etc.) to pass through so the screen never goes black. */
    return is_blocked_user_key(event, key) ? 0 : 1;
}

static int normalize_key(struct event *event)
{
#ifdef FEATURE_FILMOS_RETRACT
    /* test builds only (retract.c): the power-off request is held there while the lens is pulled in */
    extern int retract_event(struct event *event);
    retract_event(event);
#endif
    int key = module_translate_key(event->param, MODULE_KEY_PORTABLE);
#ifdef CONFIG_EOSM
    /* EOS M 2.0.2 ROM (0xFF0CC8EC): SUB DIAL LEFT = 0x00, SUB DIAL RIGHT = 0x01;
     * MAIN DIAL LEFT = 0x02, MAIN DIAL RIGHT = 0x03. Accept BOTH pairs so the
     * single rear wheel works reliably everywhere (INFO AF size, Av/M, M-Film UI). */
    if (event->param == 0x00) return MODULE_KEY_WHEEL_LEFT;
    if (event->param == 0x01) return MODULE_KEY_WHEEL_RIGHT;
#endif
    return key;
}

static volatile int last_non54_ev_ms = 0;

int handle_filmroll_keys(struct event *event)
{
    /* Catch Canon menu -> LiveView exit synchronously on the very first event
     * (including GMT_OLC_INFO_CHANGED) before Canon's LiveView icons can flash. */
    if (canon_menu_allowed && canon_menu_seen && CURRENT_GUI_MODE == 0)
    {
        bmp_off();
        canon_gui_disable_front_buffer();
    }
    else if (shot_bmp_hidden && !ui_running && !canon_menu_allowed && !ml_shutdown_requested)
    {
        bmp_off();
    }

    int key = normalize_key(event);
    int ev_now = get_ms_clock();
    if (key && key != MODULE_KEY_PRESS_HALFSHUTTER && key != MODULE_KEY_UNPRESS_HALFSHUTTER &&
        key != MODULE_KEY_PRESS_FULLSHUTTER && key != MODULE_KEY_UNPRESS_FULLSHUTTER)
    {
        last_key_ms = ev_now ? ev_now : 1;
    }

#if defined(CONFIG_EOSM) && defined(GMT_GUICMD_PRESS_BUTTON_SOMETHING)
    /* On EOS M 2.0.2 in Still mode with PROP_GUI_STATE == 6, EVERY other physical control
     * emits its own explicit key/touch/shutter event, whereas the red REC button emits ONLY
     * a standalone 0x54 (COM_SW_SOMETHING). Disambiguate with a 55 ms quiet window and ignore
     * spurious 0x54 bursts emitted during sleep wake or Canon menu exit. */
    if (event->param != GMT_OLC_INFO_CHANGED)
    {
        if (event->param == GMT_GUICMD_PRESS_BUTTON_SOMETHING)
        {
            if (!canon_menu_allowed && !ml_shutdown_requested && !wake_from_sleep &&
                DISPLAY_IS_ON && ev_now - rec54_ignore_until >= 0 &&
                !get_halfshutter_pressed() && job_state_ready_to_take_pic() &&
                ev_now - last_non54_ev_ms >= 90 &&
                ((ui_running && !ui_is_lens_wait) || (lv && display_idle() && filmroll_icu_keys_active && gui_state == 6)))
            {
                pending_rec54_ms = ev_now ? ev_now : 1;
                pending_rec54_ui = ui_running;
            }
        }
        else
        {
            last_non54_ev_ms = ev_now;
            pending_rec54_ms = 0;
        }
    }
#endif

    /* Zero-cost RAM trace of physical keys across ALL modes (U=M-Film UI, C=Canon menu,
     * A=LiveView AF adjust, L=LiveView normal), collapsing 0x54 spam into a counter. */
    if (debug_log && event->param >= 0 && event->param != GMT_OLC_INFO_CHANGED
#ifdef BGMT_TOUCH_MOVE
        && event->param != BGMT_TOUCH_MOVE
#endif
        && key != MODULE_KEY_PRESS_HALFSHUTTER && key != MODULE_KEY_UNPRESS_HALFSHUTTER
        && key != MODULE_KEY_PRESS_FULLSHUTTER && key != MODULE_KEY_UNPRESS_FULLSHUTTER)
    {
        int mode_flag = ui_running ? 2 : canon_menu_allowed ? 3 : (af_adjust_mode ? 1 : 0);
        key_trace_push(event->param, key, mode_flag);
    }

    if (ui_running)
    {
#ifdef BGMT_UNPRESS_LEFT
        /* the EOS M reports each direction's release on its own, and the
         * portable key codes have no name for those */
        switch (event->param)
        {
            case BGMT_UNPRESS_LEFT:  keyq_push(FK_RELEASE | FK_LEFT);  return 0;
            case BGMT_UNPRESS_RIGHT: keyq_push(FK_RELEASE | FK_RIGHT); return 0;
            case BGMT_UNPRESS_UP:    keyq_push(FK_RELEASE | FK_UP);    return 0;
            case BGMT_UNPRESS_DOWN:  keyq_push(FK_RELEASE | FK_DOWN);  return 0;
        }
#endif
        return ui_key(event, key);
    }

    /* Canon's own menu was explicitly opened from Settings > Canon menu:
     * allow normal Canon navigation until the user returns to LiveView.
     * Pressing PLAY cleanly exits Canon menu straight into M-Film Prints
     * (never Canon's native playback). Also hide BMP synchronously the moment
     * CURRENT_GUI_MODE returns to 0 so Canon LiveView icons never flash. */
    if (canon_menu_allowed)
    {
        if (canon_menu_seen && CURRENT_GUI_MODE == 0)
        {
            bmp_off();
            canon_gui_disable_front_buffer();
        }
        if (key == MODULE_KEY_PLAY)
        {
            canon_menu_to_prints = 1;
            return 0;
        }
        if (canon_menu_seen && key == MODULE_KEY_MENU && CURRENT_GUI_MODE == GUIMODE_MENU)
            canon_menu_exiting = 1;
        return 1;
    }

    /* CRITICAL: Always let ALL 4 shutter events (PRESS & UNPRESS HALF/FULL) and hardware
     * safety events reach Canon BEFORE display-off filtering! Swallowing UNPRESS_FULLSHUTTER
     * or UNPRESS_HALFSHUTTER while DISPLAY_IS_ON == 0 during exposure or sleep wake freezes Canon! */
    if (is_passthrough_event(event, key))
    {
        if (key == MODULE_KEY_PRESS_HALFSHUTTER || key == MODULE_KEY_PRESS_FULLSHUTTER)
        {
            int now = get_ms_clock();
            if ((!DISPLAY_IS_ON || lv_paused) && !ml_shutdown_requested &&
                job_state_ready_to_take_pic() && (now - last_shot_ms > 2500))
            {
                idle_wakeup_reset_counters(event->param);
                pending_rec54_ms = 0;
                rec54_ignore_until = now + 2000;
                wake_from_sleep = 1;
                if (!DISPLAY_IS_ON)
                {
                    wake_shutter_req_ms = now ? now : 1;
                    fake_simple_button(MLEV_TURN_ON_DISPLAY);
                }
            }
        }
        if (key == MODULE_KEY_PRESS_HALFSHUTTER)
        {
            int now = get_ms_clock();
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
            icu_unlock_after_ms = now + 200;
            if (filmroll_icu_keys_active || gui_state == 6)
                eosm_icu_keys_release(1, now);
#endif
            if (af_adjust_mode) { af_adjust_mode = 0; hud_set_banner(0, 0); }
            if (qmenu_open) qmenu_open = 0;
            /* Only reset AF result on a true rising edge (unpressed -> pressed),
             * never wiping an active focus lock if HALFSHUTTER repeats while held. */
            if (!af_half_was_down && !(get_halfshutter_pressed() && (filmroll_lv_af_result == 0 || FOCUS_CONFIRMATION || af_locked_by_status)))
            {
                af_half_was_down = 1;
                af_saw_focusing = 0;
                af_locked_by_status = 0;
                if ((now - filmroll_lv_af_result_ms) > 80)
                    filmroll_lv_af_result = -1;
            }
            half_press_ms = now ? now : 1;
            hud_fast_dirty = 1;
        }
        else if (key == MODULE_KEY_UNPRESS_HALFSHUTTER)
        {
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
            icu_unlock_after_ms = get_ms_clock() + 500;
#endif
            half_press_ms = 0;
            af_half_was_down = 0;
            af_saw_focusing = 0;
            af_locked_by_status = 0;
            if (filmroll_lv_af_result == 0)
                filmroll_lv_af_result = -1;     /* instant green -> white on release */
            hud_fast_dirty = 1;
        }
        return 1;
    }

    /* During photo capture blackout (shutter exposure / RAW write), NEVER enter
     * auto-sleep wake logic or call idle_wakeup_reset_counters / fake_simple_button. */
    if (!DISPLAY_IS_ON && (!job_state_ready_to_take_pic() || (ev_now - last_shot_ms <= 2500)))
        return is_blocked_user_key(event, key) ? 0 : 1;

    /* Display-off handling (auto-sleep): intercept PLAY/MENU/REC so Canon's native
     * playback or menu NEVER opens from sleep. Shutter events already passed through above.
     * Do NOT bind MODULE_KEY_LV here: Canon wake events can emit LV and wrongly open Shelf. */
    if (!DISPLAY_IS_ON && !ml_shutdown_requested &&
        event->param >= 0 && event->param != GMT_OLC_INFO_CHANGED
#ifdef BGMT_TOUCH_MOVE
        && event->param != BGMT_TOUCH_MOVE
#endif
        )
    {
        idle_wakeup_reset_counters(event->param);
        if (wake_from_sleep)
        {
            /* Camera is in deep auto-sleep (e.g. EOS M gui=106): wake cleanly into
             * LiveView first instead of racing open_ui() against sleep recovery. */
            if (is_blocked_user_key(event, key) || key == MODULE_KEY_PLAY ||
                key == MODULE_KEY_MENU || key == MODULE_KEY_TRASH || key == MODULE_KEY_REC)
            {
                pending_rec54_ms = 0;
                rec54_ignore_until = ev_now + 2000;
                wake_shutter_req_ms = ev_now ? ev_now : 1;
                fake_simple_button(MLEV_TURN_ON_DISPLAY);
                hud_dirty = 1;
                return 0;
            }
            return 1;
        }
        if (key == MODULE_KEY_PLAY)
        {
            af_adjust_mode = 0;
            qmenu_open = 0;
            open_ui(FOS_OPEN_PRINTS);
            return 0;
        }
        if (key == MODULE_KEY_MENU || key == MODULE_KEY_TRASH)
        {
            af_adjust_mode = 0;
            qmenu_open = 0;
            open_ui(FOS_OPEN_HOME);
            return 0;
        }
        if (key == MODULE_KEY_REC)
        {
            af_adjust_mode = 0;
            qmenu_open = 0;
            open_ui(FOS_OPEN_SHELF);
            return 0;
        }
        if (is_blocked_user_key(event, key))
        {
            pending_rec54_ms = 0;
            rec54_ignore_until = ev_now + 2000;
            fake_simple_button(MLEV_TURN_ON_DISPLAY);
            hud_dirty = 1;
            return 0;               /* wake LCD without triggering Canon native UI */
        }
        return 1;
    }

#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
    /* Swallow the synthetic 0x37 emitted by Canon's 0xFF0CCCE4 on PROP_GUI_STATE 6 -> 0
     * ONLY while idle in LiveView (never during shutter/capture!). */
    if (event->param == 0x37 && lv && DISPLAY_IS_ON && job_state_ready_to_take_pic() &&
        (filmroll_icu_keys_active ||
         (filmroll_icu_swallow_0_until && get_ms_clock() < filmroll_icu_swallow_0_until)))
        return 0;
#endif

    /* newer firmware may group several wheel clicks into one event */
    int count = 1;
    if (key == MODULE_KEY_WHEEL_LEFT || key == MODULE_KEY_WHEEL_RIGHT ||
        key == MODULE_KEY_WHEEL_UP || key == MODULE_KEY_WHEEL_DOWN)
        count = MAX(1, MIN(event->arg, 8));

    return lv_key(event, key, count);
}

/* ---------------------------------------------------------------- the ML menu, replaced */

#ifdef MODULE
int filmroll_menu_requested()
{
    if (shooting_screen())
        open_ui(FOS_OPEN_HOME);
    return 1;
}
#else
void filmroll_menu_requested()
{
    if (shooting_screen())
        open_ui(FOS_OPEN_HOME);
}
#endif

static void filmroll_init()
{
    filmroll_boot_stage = 1;
    hud_enabled = 1;                        /* viewfinder is always enabled */
    if (roll_loaded)
        update_log_path();
    fos_ui_init();
    hud_palette_init();
    dbg("init: M-Film " MFILM_VERSION ", fork build %s %s, roll %d loaded %d shot %d/%d, startup %d hud %d",
        __DATE__, __TIME__, roll_number, roll_loaded, frames_shot, roll_exposures,
        startup_picker, hud_enabled);
}

/* The film OS's fonts are a file on the card (see fos_gfx.h): kept in
 * memory taken after boot, not in autoexec.bin */
static void load_fonts()
{
    int size = 0;
    uint8_t *raw = read_entire_file("ML/DATA/" FOS_FONT_FILE, &size);
    if (!raw)
    {
        dbg("fonts: ML/DATA/%s not found", FOS_FONT_FILE);
        return;
    }
    uint8_t *blob = malloc(size);       /* cached memory, for drawing */
    if (blob)
    {
        memcpy(blob, raw, size);
        if (!fos_fonts_load(blob, size))
        {
            free(blob);
            blob = 0;
        }
    }
    fio_free(raw);
    dbg("fonts: %d bytes, %s", size, blob ? "loaded" : "not usable");
}

/* the films beyond the built-in ones, from the card; the file stays in
 * memory (the films point into it) */
static void load_films()
{
    int size = 0;
    uint8_t *raw = read_entire_file("ML/DATA/" FOS_FILM_FILE, &size);
    if (!raw)
    {
        dbg("films: ML/DATA/%s not found, the built-in ones only", FOS_FILM_FILE);
        return;
    }
    uint8_t *blob = malloc(size);
    if (blob)
    {
        memcpy(blob, raw, size);
        if (!fos_films_load(blob, size))
        {
            free(blob);
            blob = 0;
        }
    }
    fio_free(raw);
#if defined(FEATURE_FILMOS_CORE) && defined(FOS_TRY_LJDEC)
    fos_dev_hwdec(&ljdec);              /* Canon's decoder, tried on the first two frames developed */
#endif
    dbg("films: %d (%d bytes, %s)", fos_nfilms, size, blob ? "loaded" : "not usable");
}

/* the film OS is the camera's start screen */
static void startup_task()
{
    filmroll_boot_stage = 4;
    /* wait (up to ~15 s) for ML to finish booting and LiveView to settle */
    int retracted_since = 0;
    for (int i = 0; i < 500; i++)
    {
        if (ml_started && shooting_screen() && get_ms_clock() >= 2850)
            break;
        if (ml_started && battery_is_dead())
        {
            dbg("startup: dead battery (bars=%d gui=%d) -> yielding immediately to Canon",
                battery_level_bars, CURRENT_GUI_MODE);
            boot_curtain_finish(0);
            palette_canon();
            canon_gui_enable_front_buffer(0);
            powersave_permit();
            return;
        }
        if (ml_started && lens_retracted_now())
        {
            int now = get_ms_clock();
            if (!retracted_since) retracted_since = now ? now : 1;
            if (now >= 2700 && (now - retracted_since >= 400))
            {
                dbg("battery: bars=%d -> %d%%", battery_level_bars, fos_port_battery(0));
                dbg("startup: collapsible lens retracted (err=%d idle=%d '%s'), opening M-Film lens prompt",
                    filmroll_is_lv_err_dialog(), display_idle(), lens_info.name);
                open_ui(FOS_OPEN_LENS);
                while (ui_running && !ml_shutdown_requested)
                    msleep(30);
                if (shooting_screen())
                    hud_dirty = 1;
                return;
            }
        }
        else
        {
            retracted_since = 0;
        }
        if (i % 33 == 0 && ml_started)
            DBG_STATE("startup waiting");
        msleep(30);
    }
    msleep(40);

    DBG_STATE("startup check");
    dbg("battery: bars=%d -> %d%%", battery_level_bars, fos_port_battery(0));
    dbg("startup lens: err=%d ex=%d ap=%d/%d fl=%d id=%d '%s'", filmroll_is_lv_err_dialog(),
        lens_info.lens_exists, lens_info.raw_aperture, lens_info.raw_aperture_min,
        lens_info.focal_len, lens_info.lens_id, lens_info.name);
    if (!ml_started || !shooting_screen())
    {
        boot_curtain_finish(0);
        clear_both_vram_empty();
        bmp_off();
        palette_canon();
        canon_gui_enable_front_buffer(1);
        if (DISPLAY_IS_ON) bmp_on();
        dbg("startup: not on the shooting screen, film OS skipped");
        return;
    }
    int shelf = startup_picker == 2 || (startup_picker == 1 && !ROLL_IN_PROGRESS);
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
    /* On EOS M, a retracted collapsible lens (e.g. EF-M 11-22mm) frequently
     * cold-boots with err=0 & idle=1 (~67% of boots), in which case Canon
     * rejects PROP_GUI_STATE 0 -> 6 whereas an extended lens accepts it
     * immediately. Probe under a silent pure-black cover BEFORE revealing
     * LiveView so a retracted lens goes straight into EXTEND LENS with 0 ms
     * of LiveView exposure, and an extended lens already has raw keys unlocked. */
    if (lens_info.lens_exists && lv && DISPLAY_IS_ON && !ml_shutdown_requested)
    {
        boot_curtain_finish(1);
        palette_black();
        canon_gui_disable_front_buffer();
        fill_both_vram_black();
        boot_black_locked = 1;

        int accepted = 0;
        int saw_err = 0;
        for (int attempt = 0; attempt < 2 && !accepted && !saw_err; attempt++)
        {
            int try_start = get_ms_clock();
            int gs6_since = 0;
            uint32_t st6 = 6;
            filmroll_icu_keys_active = 1;
            filmroll_icu_swallow_0_until = 0;
            icu_unlock_last_req_ms = try_start;
            prop_request_change(PROP_GUI_STATE, &st6, sizeof(st6));

            while (1)
            {
                msleep(20);
                int now = get_ms_clock();
                if (ml_shutdown_requested || !DISPLAY_IS_ON || !lv)
                {
                    eosm_icu_keys_release(0, now);
                    boot_black_locked = 0;
                    filmroll_shutdown_cleanup();
                    return;
                }
                palette_black();
                if (!canon_gui_front_buffer_disabled())
                    canon_gui_disable_front_buffer();
                if (filmroll_is_lv_err_dialog() || !display_idle() || lens_retracted_now())
                {
                    saw_err = 1;
                    break;
                }
                if (gui_state == 6)
                {
                    if (!gs6_since) gs6_since = now ? now : 1;
                    else if (now - gs6_since >= 800)
                    {
                        accepted = 1;
                        break;
                    }
                }
                else
                {
                    gs6_since = 0;
                    if (now - try_start >= 320)
                        break;
                }
                if (now - try_start >= 1250)
                    break;
            }
        }
        if (!accepted)
        {
            if (!filmroll_is_lv_err_dialog() && display_idle())
                lens_retract_icu_detected = 1;
            dbg("startup: boot ICU probe rejected (err=%d idle=%d gs=%d '%s'), opening M-Film lens prompt",
                filmroll_is_lv_err_dialog(), display_idle(), gui_state, lens_info.name);
            eosm_icu_keys_release(1, get_ms_clock());
            boot_black_locked = 0;
            open_ui(FOS_OPEN_LENS);
            while (ui_running && !ml_shutdown_requested)
                msleep(30);
            if (shooting_screen())
                hud_dirty = 1;
            return;
        }
        dbg("startup: boot ICU probe accepted (gs=6 stable 800ms)");
        if (shelf)
        {
            eosm_icu_keys_release(1, get_ms_clock());
            boot_black_locked = 0;
        }
    }
#endif
    if (shelf)
        open_ui(FOS_OPEN_SHELF);
}

/* Step a Canon 1/8-EV raw value (aperture, shutter, AE comp) by `steps` 1/3-stop
 * increments (Canon's 1/3 stops sit at mod-8 offsets 0, 3, 5). */
static int step_third_raw(int cur, int steps, int lo, int hi)
{
    static const int offs[3] = { 0, 3, 5 };
    /* find nearest 1/3-stop index (in units of 1/3 stop from 0) */
    int base = (cur >= 0) ? (cur / 8) : ((cur - 7) / 8);
    int rem = cur - base * 8;
    int sub = (rem >= 7) ? 3 : (rem >= 4) ? 2 : (rem >= 2) ? 1 : 0;
    int idx = base * 3 + sub + steps;
    int b2 = (idx >= 0) ? (idx / 3) : ((idx - 2) / 3);
    int r2 = idx - b2 * 3;
    int raw = b2 * 8 + offs[r2];
    return COERCE(raw, lo, hi);
}

/* Standard Canon 1/3-stop ISO table (0 = Auto ISO, 72 = ISO 100 .. 128 = ISO 12800) */
static const uint8_t free_iso_codes[] = {
    0, 72, 75, 77, 80, 83, 85, 88, 91, 93, 96, 99, 101, 104, 107, 109, 112, 115, 117, 120, 123, 125, 128
};
static const uint8_t full_iso_codes[] = {
    0, 72, 80, 88, 96, 104, 112, 120, 128
};

/* Step ISO cleanly (including Auto ISO = 0 at the bottom stop) and show a crisp HUD banner.
 * Learns automatically if Canon C.Fn only accepts full-stop ISO increments so later presses
 * never waste time retrying rejected 1/3 stops. */
static void step_and_set_iso(int cur_raw, int steps)
{
    static int full_only = 0;
    const uint8_t *tbl = full_only ? full_iso_codes : free_iso_codes;
    int n = full_only ? (int) (sizeof(full_iso_codes) / sizeof(full_iso_codes[0]))
                      : (int) (sizeof(free_iso_codes) / sizeof(free_iso_codes[0]));
    int best = 0;
    if (cur_raw > 0)
    {
        best = 1;
        for (int i = 2; i < n; i++)
            if (ABS((int) tbl[i] - cur_raw) < ABS((int) tbl[best] - cur_raw))
                best = i;
    }
    int dir = steps > 0 ? 1 : -1;
    int idx = COERCE(best + steps, 0, n - 1);
    if (idx != best)
    {
        for (int tries = 0; tries < 4; tries++)
        {
            uint8_t want = tbl[idx];
            if (lens_set_rawiso(want))
            {
                if (tries > 0 && !full_only && want != 0 && ((want - 72) % 8 == 0))
                    full_only = 1;
                break;
            }
            int next = idx + dir;
            if (next < 0 || next >= n) break;
            idx = next;
        }
    }

    char msg[32];
    snprintf(msg, sizeof(msg), "ISO: %d", lens_info.iso);
    if (lens_info.raw_iso == 0)
    {
        if (lens_info.iso_auto > 0)
            snprintf(msg, sizeof(msg), "ISO: AUTO (%d)", lens_info.iso_auto);
        else
            snprintf(msg, sizeof(msg), "ISO: AUTO");
    }
    dbg("iso: step %d from raw %d -> raw %d (%s)", steps, cur_raw, lens_info.raw_iso, msg);
    hud_set_banner(msg, 1200);
}

/* Format a concise Clean-mode adjustment banner when tweaking shutter/aperture/EV */
static void clean_expo_banner()
{
    if (hud_style != FOS_HUD_CLEAN || !roll_loaded) return;
    char sh[12], ap[8], msg[48];
    shutter_led(sh, sizeof(sh));
    fos_format_fstop(ap, sizeof(ap), current_fstop());
    if (shooting_mode == SHOOTMODE_AV && lens_info.ae)
    {
        int a = ABS(lens_info.ae);
        int w = MIN(a / 8, 9);
        int t = (a % 8) >= 5 ? 7 : (a % 8) >= 2 ? 3 : 0;
        snprintf(msg, sizeof(msg), "f/%s  %s  EV %c%d.%d", ap, sh, lens_info.ae > 0 ? '+' : '-', w, t);
    }
    else
        snprintf(msg, sizeof(msg), "f/%s  %s", ap, sh);
    hud_set_banner(msg, 1500);
}

/* Manage the Settings > Canon menu whitelist window and dismiss any unexpected
 * Canon GUI dialog that somehow appeared while lockdown is active. */
static void canon_guard_step()
{
    int now = get_ms_clock();
    if (canon_menu_allowed)
    {
        if (canon_menu_to_prints)
        {
            canon_menu_to_prints = 0;
            canon_menu_allowed = 0;
            canon_menu_seen = 0;
            canon_menu_exiting = 0;
            pending_rec54_ms = 0;
            rec54_ignore_until = now + 600;
            /* Jump DIRECTLY from GUIMODE_MENU -> GUIMODE_ML_MENU under palette_black()
             * without visiting mode 0, so Canon LiveView never flashes. */
            palette_black();
            canon_gui_disable_front_buffer();
            fill_both_vram_black();
            dbg("canon menu: PLAY -> direct transition to M-Film Prints");
            open_ui(FOS_OPEN_PRINTS);
            return;
        }
        if (CURRENT_GUI_MODE == GUIMODE_MENU)
            canon_menu_seen = 1;
        /* Catch return from Canon menu the instant CURRENT_GUI_MODE drops to 0 (no wait
         * for display_idle!), hiding Canon's BMP overlay immediately so Canon LV never flashes. */
        if (lv && CURRENT_GUI_MODE == 0 &&
            (canon_menu_seen || now - canon_menu_opened_ms > 2500))
        {
            bmp_off();
            canon_gui_disable_front_buffer();
            palette_canon();
            clrscr();
            canon_menu_allowed = 0;
            canon_menu_seen = 0;
            canon_menu_exiting = 0;
            pending_rec54_ms = 0;
            rec54_ignore_until = now + 600;
            hud_all_stale();
            hud_dirty = 1;
            hud_step();
            if (DISPLAY_IS_ON) bmp_on();
            dbg("canon menu: exited back to LiveView, lockdown restored");
        }
        return;
    }

    if (ui_running || ml_shutdown_requested || !DISPLAY_IS_ON || battery_is_dead()) return;

#ifdef JUDGE_BOTTOM_INFO_DISP_TIMER_STATE
    if (lv && display_idle())
        MEM(JUDGE_BOTTOM_INFO_DISP_TIMER_STATE) = 0;
#endif

    /* When M-Film UI is NOT running (!ui_running), dismiss any unexpected non-zero
     * Canon GUI mode once half-shutter is released, with backoff so a stuck mode
     * can never trigger an SD-card log storm or stall filmroll_task. */
    static int last_dismiss = 0;
    static int dismiss_fails = 0;
    static int last_dismiss_mode = 0;
    int cur_gui = CURRENT_GUI_MODE;
    if (cur_gui == 0)
    {
        dismiss_fails = 0;
        last_dismiss_mode = 0;
    }
    else if (lv && job_state_ready_to_take_pic() && !get_halfshutter_pressed())
    {
        if (cur_gui != last_dismiss_mode)
        {
            last_dismiss_mode = cur_gui;
            dismiss_fails = 0;
        }
        int interval = (dismiss_fails >= 3) ? 1000 : 150;
        if (now - last_dismiss > interval)
        {
            last_dismiss = now;
            if (dismiss_fails == 0)
            {
                dbg("lockdown: dismissing unexpected Canon GUI mode %d", cur_gui);
                SetGUIRequestMode(0);
            }
            else if (dismiss_fails == 1 && cur_gui == GUIMODE_ML_MENU)
            {
                /* Canon's own mode 93 can ignore bare SetGUIRequestMode(0); re-sync
                 * via GUIMODE_ML_MENU -> 0 under black palette (same sequence that
                 * film_ui_open/close uses) so the HUD & AF box never freeze. */
                dbg("lockdown: mode 93 stuck -> pulsing ML_MENU -> 0 recovery");
                palette_black();
                canon_gui_disable_front_buffer();
                SetGUIRequestMode(GUIMODE_ML_MENU);
                msleep(20);
                SetGUIRequestMode(0);
                for (int wi = 0; wi < 40 && CURRENT_GUI_MODE != 0 && !ml_shutdown_requested; wi++)
                {
                    palette_black();
                    msleep(2);
                }
                clear_both_vram_empty();
                palette_canon();
                hud_palette_ensure_opaque(0);
            }
            else
            {
                if (dismiss_fails == 3)
                    dbg("lockdown: Canon GUI mode %d still stuck after 3 tries -> backing off", cur_gui);
                SetGUIRequestMode(0);
            }
            dismiss_fails++;
            hud_all_stale();
            hud_dirty = 1;
        }
    }

    /* Self-heal if LiveView preview is genuinely stuck with display_idle()==0.
     * NEVER hammer SetGUIRequestMode(0) while Q.MENU is open, right after an Av/M
     * mode switch, or while LiveView is running normally under ICU gs=6 (doing so
     * stalls Canon's GUI task and causes Q.MENU Right-arrow lag!). */
    static int lens_retract_since = 0;
    if (lens_retracted_now() && !qmenu_open &&
        (now - shoot_mode_last_ms > 1500) && (now - last_shot_ms > 2500))
    {
        if (!lens_retract_since) lens_retract_since = now ? now : 1;
        else if (now - lens_retract_since >= 120)
        {
            lens_retract_since = 0;
            dbg("lockdown: collapsible lens retracted mid-session (err=%d idle=%d), opening M-Film lens prompt",
                filmroll_is_lv_err_dialog(), display_idle());
            open_ui(FOS_OPEN_LENS);
            return;
        }
    }
    else
    {
        lens_retract_since = 0;
    }
    static int stuck_idle_since = 0;
    static int last_heal = 0;
    int benign_icu_lv = 0;
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
    if (gui_state == 6 && filmroll_icu_keys_active && !lv_paused)
        benign_icu_lv = 1;
#endif
    if (lv && CURRENT_GUI_MODE == 0 && !display_idle() && !qmenu_open && !benign_icu_lv &&
        (now - shoot_mode_last_ms > 1500) &&
        !get_halfshutter_pressed() && job_state_ready_to_take_pic())
    {
        if (!stuck_idle_since) stuck_idle_since = now ? now : 1;
        else if (now - stuck_idle_since > 800 && now - last_heal > 1500)
        {
            last_heal = now;
            dbg("lockdown: stuck idle=0 (lv=%d on=%d gui=%d gs=%d paused=%d icu=%d), healing",
                lv, DISPLAY_IS_ON, CURRENT_GUI_MODE, gui_state, lv_paused, filmroll_icu_keys_active);
            lv_paused = 0;
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
            if (gui_state == 6 && !filmroll_icu_keys_active)
                filmroll_icu_keys_active = 1;
            else
                SetGUIRequestMode(0);
#else
            SetGUIRequestMode(0);
#endif
            hud_all_stale();
            hud_dirty = 1;
        }
    }
    else
    {
        stuck_idle_since = 0;
    }
}

/* Non-blocking PROP_LV_AFFRAME push helper (never sleeps on filmroll_task!). */
static int af_fb_pending = 0, af_fb_seq = 0, af_fb_ms = 0, af_fb_orig_bw = 720, af_fb_orig_bh = 480;

static void af_send_frame_now(int use_orig_size)
{
#ifdef CONFIG_PROP_REQUEST_CHANGE
    uint32_t aff[32];
    memset(aff, 0, sizeof(aff));
    int len = filmroll_afframe_len;
    if (len >= 104 && len <= (int) sizeof(aff))
        memcpy(aff, (const void *) filmroll_afframe, len);
    else
    {
        len = 124;
        aff[0] = 5184;
        aff[1] = 3456;
        aff[4] = 720;
        aff[5] = 480;
        aff[20] = 1;
    }
    int sw = (int) aff[0];
    int sh = (int) aff[1];
    if (sw < 1000 || sw > 12000 || sh < 600 || sh > 8000)
    {
        sw = 5184; sh = 3456;
        aff[0] = (uint32_t) sw;
        aff[1] = (uint32_t) sh;
    }
    int sz = COERCE(af_box_size, 0, 4);
    int ax = af_box_x, ay = af_box_y;
    af_box_clamp(&ax, &ay);
    int orig_bw = (aff[4] >= 160 && aff[4] <= (uint32_t) sw / 2) ? (int) aff[4] : 720;
    int orig_bh = (aff[5] >= 120 && aff[5] <= (uint32_t) sh / 2) ? (int) aff[5] : 480;
    int bw_s = use_orig_size ? af_fb_orig_bw : COERCE(af_box_w_px[sz] * sw / FOS_W, 360, sw / 3);
    int bh_s = use_orig_size ? af_fb_orig_bh : COERCE(af_box_h_px[sz] * sh / FOS_H, 240, sh / 3);
    int sx = COERCE(ax * sw / FOS_W - bw_s / 2, 100, sw - bw_s - 100);
    int sy = COERCE(ay * sh / FOS_H - bh_s / 2, 100, sh - bh_s - 100);

    aff[2] = (uint32_t) sx;
    aff[3] = (uint32_t) sy;
    aff[4] = (uint32_t) bw_s;
    aff[5] = (uint32_t) bh_s;
    aff[25] = 1;

    af_fb_seq = filmroll_afframe_seq;
    af_fb_ms = get_ms_clock();
    af_fb_orig_bw = orig_bw;
    af_fb_orig_bh = orig_bh;
    af_fb_pending = (!use_orig_size && (bw_s != orig_bw || bh_s != orig_bh)) ? 1 : 0;

    prop_request_change(PROP_LV_AFFRAME, aff, len);
#else
    (void) use_orig_size;
#endif
}

/* Flush RAM key-event trace lazily to ML/FILMROLL.LOG only when camera is idle. */
static void key_trace_flush(int now)
{
    if (!debug_log) return;
    if (get_halfshutter_pressed() || af_box_dirty || !job_state_ready_to_take_pic() ||
        (now - last_shot_ms < 2500) || (last_key_ms && now - last_key_ms < 800)) return;
    if (key_trace_out != key_trace_in || key_trace_54 > 0)
    {
        static const char *const tag_str[4] = { "L", "A", "U", "C" };
        char line[180];
        int pos = snprintf(line, sizeof(line), "keys:");
        while (key_trace_out != key_trace_in && pos < (int) sizeof(line) - 24)
        {
            struct key_trace_entry e = key_trace_buf[key_trace_out];
            key_trace_out = (key_trace_out + 1) % KEY_TRACE_N;
            pos += snprintf(line + pos, sizeof(line) - pos, " %x(%d%s)",
                            (int) e.param, (int) e.key, tag_str[e.flags & 3]);
        }
        int n54 = key_trace_54;
        key_trace_54 = 0;
        if (n54 > 0 && pos < (int) sizeof(line) - 16)
            snprintf(line + pos, sizeof(line) - pos, " [54x%d]", n54);
        dbg("%s", line);
    }
    static int other_flushed = 0;
    if (filmroll_other_n > other_flushed)
    {
        char line[180];
        int pos = snprintf(line, sizeof(line), "other_ev:");
        while (other_flushed < filmroll_other_n && pos < (int) sizeof(line) - 14)
        {
            unsigned int v = filmroll_other_ev[other_flushed++];
            pos += snprintf(line + pos, sizeof(line) - pos, " %x:%x", (v >> 24) & 0xFFu, v & 0xFFFFFFu);
        }
        dbg("%s", line);
    }
}

/* Execute queued AF-box movements, 1/3-stop exposure adjustments, Av/M shooting
 * mode enforcement, and FlexiZone-Single AF sync safely on filmroll_task. */
static void camera_ctrl_step()
{
    if (ui_running || canon_menu_allowed || ml_shutdown_requested) return;
    if (!lv || !(display_idle() || (qmenu_open && !lv_paused && CURRENT_GUI_MODE == 0))) return;

    int now = get_ms_clock();

    /* 1. Non-blocking single-point AF box sync to Canon PROP_LV_AFFRAME
     *    (EOS M 2.0.2 requires aff[25] = 1 and len = 124 bytes, verified in ROM 0xFF2A4474). */
    if (af_box_dirty && !get_halfshutter_pressed())
    {
        af_box_dirty = 0;
        af_send_frame_now(0);
        hud_fast_dirty = 1;
    }
    else if (af_fb_pending && !get_halfshutter_pressed() && now - af_fb_ms >= 150)
    {
        af_fb_pending = 0;
        if (filmroll_afframe_seq == af_fb_seq)
            af_send_frame_now(1);
    }

    if (get_halfshutter_pressed() || !job_state_ready_to_take_pic()) return;

#ifdef CONFIG_PROP_REQUEST_CHANGE
    /* 2. Queued exposure adjustments (never triggers Canon UI!) */
    if (pending_av_steps)
    {
        int s = pending_av_steps;
        pending_av_steps = 0;
        if (!lens_is_manual() && lens_info.raw_aperture)
        {
            int cur = lens_info.raw_aperture;
            int lo = lens_info.raw_aperture_min ? lens_info.raw_aperture_min : 10;
            int hi = lens_info.raw_aperture_max ? lens_info.raw_aperture_max : 96;
            int want = step_third_raw(cur, s, lo, hi);
            if (!lens_set_rawaperture(want) && lens_info.raw_aperture == cur)
                lens_set_rawaperture(COERCE(want + (s > 0 ? 1 : -1), lo, hi));
            clean_expo_banner();
            hud_fast_dirty = 1;
        }
    }
    if (pending_tv_steps)
    {
        int s = pending_tv_steps;
        pending_tv_steps = 0;
        if (lens_info.raw_shutter)
        {
            int cur = lens_info.raw_shutter;
            int want = step_third_raw(cur, s, 16, FASTEST_SHUTTER_SPEED_RAW);
            if (!lens_set_rawshutter(want) && lens_info.raw_shutter == cur)
                lens_set_rawshutter(COERCE(want + (s > 0 ? 1 : -1), 16, FASTEST_SHUTTER_SPEED_RAW));
            clean_expo_banner();
            hud_fast_dirty = 1;
        }
    }
    if (pending_ev_steps)
    {
        int s = pending_ev_steps;
        pending_ev_steps = 0;
        int cur = lens_info.ae;
        int want = step_third_raw(cur, s, -MAX_AE_EV * 8, MAX_AE_EV * 8);
        if (!lens_set_ae(want) && lens_info.ae == cur)
            lens_set_ae(COERCE(want + (s > 0 ? 1 : -1), -MAX_AE_EV * 8, MAX_AE_EV * 8));
        clean_expo_banner();
        hud_fast_dirty = 1;
    }
    if (pending_iso_steps)
    {
        int s = pending_iso_steps;
        pending_iso_steps = 0;
        if (iso_lock == 0)
        {
            step_and_set_iso(lens_info.raw_iso, s);
            hud_fast_dirty = 1;
        }
    }

#ifdef PROP_METERING_MODE
    /* 2b. Camera metering mode (0=Evaluative(3), 1=Partial(4), 2=Spot(1), 3=Center-wtd(5)) */
    if (metering_due)
    {
        static const int canon_metering[4] = { 3, 4, 1, 5 };
        int m = canon_metering[COERCE(metering_pref, 0, 3)];
        metering_due = 0;
        prop_request_change(PROP_METERING_MODE, &m, 4);
        dbg("metering: set pref %d -> Canon %d", metering_pref, m);
        hud_fast_dirty = 1;
    }
#endif

#if defined(CONFIG_EOSM) && defined(FEATURE_FILMOS_CORE)
    /* 2c. EOS M 2.0.2 native EF-M Focus Mode via PROP_EOSM_FOCUS_MODE (0x8004004A):
     * 0 = AF, 1 = MF (disables half-shutter AF & enables STM electronic focus ring),
     * 2 = AF+MF (half-shutter AF + STM focus ring fine-tune while holding half-shutter).
     * Canon automatically updates PROP_AF_MODE (0x80000004) and lens state (~7 ms later). */
    static int eosm_focus_synced = 0;
    int has_sw = lens_has_af_switch();
    int fnow = get_ms_clock();
    if (af_switch_log_mf >= 0)
    {
        int m = af_switch_log_mf;
        af_switch_log_mf = -1;
        dbg("focus: lens switch -> %s (af_mode=%d, locked=%d, rec54 suppressed 800ms)",
            m ? "MF" : "AF", filmroll_af_mode_val, has_sw);
    }
    if (has_sw)
    {
        /* Physical AF/MF barrel switch owns focus mode: never overwrite EF-M config
         * or send PROP_EOSM_FOCUS_MODE; keep hw_switch_mf synced when idle. */
        focus_mode_due = 0;
        if (filmroll_af_mode_val >= 0 && !get_halfshutter_pressed())
        {
            int cur_mf = ((filmroll_af_mode_val & 0xF) == AF_MODE_MANUAL_FOCUS);
            if (hw_switch_mf != cur_mf)
            {
                hw_switch_mf = cur_mf;
                hud_fast_dirty = 1;
                hud_dirty = 1;
            }
        }
    }
    else
    {
        if (!eosm_focus_synced && eosm_focus_mode_val >= 0 && eosm_focus_mode_len > 0)
        {
            eosm_focus_synced = 1;
            if (eosm_focus_mode_val != COERCE(focus_mode_pref, 0, 2))
                focus_mode_due = 1;
        }
        if (focus_mode_due)
        {
            uint32_t want_fm = (uint32_t) COERCE(focus_mode_pref, 0, 2);
            int flen = (eosm_focus_mode_len > 0 && eosm_focus_mode_len <= 4) ? eosm_focus_mode_len : 4;
            focus_mode_due = 0;
            last_focus_write_ms = fnow ? fnow : 1;
            prop_request_change(PROP_EOSM_FOCUS_MODE, &want_fm, (size_t) flen);
            dbg("focus: set pref %d -> PROP_EOSM_FOCUS_MODE %d (%dB, prev=%d)",
                focus_mode_pref, (int) want_fm, flen, eosm_focus_mode_val);
            hud_fast_dirty = 1;
        }
    }
#elif defined(PROP_AF_MODE)
    if (focus_mode_due)
    {
        uint16_t want_af = (uint16_t) ((focus_mode_pref == 1) ? 3 : 0);
        focus_mode_due = 0;
        prop_request_change(PROP_AF_MODE, &want_af, sizeof(want_af));
        dbg("focus: set pref %d -> PROP_AF_MODE %d (2B)", focus_mode_pref, (int) want_af);
        hud_fast_dirty = 1;
    }
#endif

    /* 3. Shooting mode enforcement: only Av and M are supported.
     * Use non-blocking prop_request_change(PROP_SHOOTING_MODE) instead of blocking
     * set_shooting_mode() so filmroll_task NEVER stalls on repeated Q.MENU Av/M toggles! */
    static int last_mode_try = 0;
    if (!film_movie_mode() && (shoot_mode_due || (shooting_mode != SHOOTMODE_AV && shooting_mode != SHOOTMODE_M)))
    {
        int want = shoot_mode_pref ? SHOOTMODE_M : SHOOTMODE_AV;
        int creative = (shooting_mode == SHOOTMODE_AV || shooting_mode == SHOOTMODE_M ||
                        shooting_mode == SHOOTMODE_TV || shooting_mode == SHOOTMODE_P);
        if (creative && shooting_mode != want &&
            ((shoot_mode_urgent && now - shoot_mode_fire_ms >= 0) || now - last_mode_try > 1500))
        {
            shoot_mode_urgent = 0;
            last_mode_try = now;
            shoot_mode_last_ms = now;
#ifdef PROP_SHOOTING_MODE
            prop_request_change(PROP_SHOOTING_MODE, &want, 4);
#else
            set_shooting_mode(want);
#endif
            hud_fast_dirty = 1;
        }
        if (!creative || shooting_mode == want)
        {
            shoot_mode_due = 0;
            shoot_mode_urgent = 0;
        }
    }

    /* 4. Single-Point AF sync: if Canon is in Face+Tracking (2) or Multi (3),
     * switch to FlexiZone-Single (1) so single-point AF box drives autofocus. */
    static int af_sys_tries = 0, last_af_sys_try = 0;
    if (!is_manual_focus() && (lv_af_system == 2 || lv_af_system == 3) &&
        af_sys_tries < 3 && now - last_af_sys_try > 2000)
    {
        af_sys_tries++;
        last_af_sys_try = now;
        int single = 1;
        prop_request_change(PROP_LIVE_VIEW_AF_SYSTEM, &single, 4);
        dbg("af: lv_af_system was %d, requested FlexiZone-Single (1) (try %d)", lv_af_system, af_sys_tries);
    }
#endif
}

/* Ultra-fast, zero-flicker 2-buffer diff-draw focus peaking (~4-8 ms/frame).
 * Step A: Pure L1-cached YUV split-axis 2nd-derivative scan (0 uncacheable VRAM reads
 *         for the ~98.5% non-edge pixels; sliding-window 3-load fast path for 720px LV).
 * Step B: Sorted 2-buffer diff-update (<0.8 ms): unchanged in-focus pixels are NEVER
 *         erased to 0, eliminating VSync red-peaking flicker completely.
 * Peaking flows freely inside the AF box; rapid AF-box move/resize defers peaking for
 * 160 ms so INFO/wheel controls stay 100% instant.
 * Modes:   0 = Off, 1 = MF (pure MF or turning focus ring in AF+MF), 2 = Always.
 * Styles:  0 = Crisp colour, 1 = Leica B&W (0%-CPU DIGIC 5 mono LiveView + colour peaking).
 * Colours: 0 = Red, 1 = Yellow, 2 = Green, 3 = White. Sens: 0 = Low, 1 = Med, 2 = High.
 * Width:   0 = Thin (1x1 full-res), 1 = Medium (2x2), 2 = Thick (3x3). */
#define PEAK_MAX_DIRTY 10000
#define PEAK_HI_BIT    0x80000000u
#define PEAK_OFF_MASK  0x7FFFFFFFu
static uint32_t *peak_dirty_off = 0;
static uint32_t *peak_dirty_alt = 0;
static int peak_dirty_pw = 1;
static uint8_t *peak_dirty_bv = 0;
static uint32_t peak_last_lv_addr = 0;
static int peaking_defer_until = 0;
static int peak_x_lut[720];
static int peak_x_lut_lw = 0;

static inline void peak_clr_px(uint8_t *p, uint8_t hi, uint8_t lo)
{
    uint8_t v = *p;
    if (v == hi || v == lo) *p = 0;
}

static inline void peak_put_px(uint8_t *p, uint8_t col, uint8_t old_hi, uint8_t old_lo)
{
    uint8_t v = *p;
    if (v == 0 || v == old_hi || v == old_lo) *p = col;
}

static inline void peak_erase_one(uint8_t *bv, uint32_t off, uint8_t hi, uint8_t lo, int pw)
{
    uint8_t *p = bv + off;
    uint8_t *p1 = p + BMPPITCH;
    peak_clr_px(p, hi, lo);
    peak_clr_px(p1, hi, lo);
    if (pw >= 2)
    {
        peak_clr_px(p + 1, hi, lo);
        peak_clr_px(p1 + 1, hi, lo);
        if (pw >= 3)
        {
            peak_clr_px(p + 2, hi, lo);
            peak_clr_px(p1 + 2, hi, lo);
            uint8_t *p2 = p1 + BMPPITCH;
            peak_clr_px(p2, hi, lo);
            peak_clr_px(p2 + 1, hi, lo);
            peak_clr_px(p2 + 2, hi, lo);
        }
    }
}

static inline void peak_draw_one(uint8_t *bv, uint32_t off, uint8_t col, uint8_t old_hi, uint8_t old_lo, int pw)
{
    uint8_t *p = bv + off;
    uint8_t *p1 = p + BMPPITCH;
    *p = col;
    peak_put_px(p1, col, old_hi, old_lo);
    if (pw >= 2)
    {
        peak_put_px(p + 1, col, old_hi, old_lo);
        peak_put_px(p1 + 1, col, old_hi, old_lo);
        if (pw >= 3)
        {
            peak_put_px(p + 2, col, old_hi, old_lo);
            peak_put_px(p1 + 2, col, old_hi, old_lo);
            uint8_t *p2 = p1 + BMPPITCH;
            peak_put_px(p2, col, old_hi, old_lo);
            peak_put_px(p2 + 1, col, old_hi, old_lo);
            peak_put_px(p2 + 2, col, old_hi, old_lo);
        }
    }
}

static void peaking_erase_dirty_on(uint8_t *bv, uint8_t hi, uint8_t lo, int pw)
{
    if (!bv || !peak_dirty_off || peak_dirty_num <= 0) return;
    for (int i = 0; i < peak_dirty_num; i++)
        peak_erase_one(bv, peak_dirty_off[i] & PEAK_OFF_MASK, hi, lo, pw);
}

static void peaking_erase_dirty(uint8_t *cur_bv)
{
    if (peak_dirty_num <= 0) return;
    uint8_t hi = peak_dirty_col_hi;
    uint8_t lo = peak_dirty_col_lo;
    int pw = peak_dirty_pw;
    int leaving = (!lv || !display_idle() || ml_shutdown_requested || shutdown_cleaned || filmroll_lv_stop_seen);
    if (leaving && (hi == COLOR_WHITE || lo == COLOR_WHITE))
    {
        /* Never erase white pixels while leaving LV / shutting down so Canon's
         * white "Sensor cleaning" text cannot be touched when peaking color is White. */
        peak_dirty_num = 0;
        return;
    }
    uint8_t *idle = bmp_vram_idle();
    if (peak_dirty_bv)
        peaking_erase_dirty_on(peak_dirty_bv, hi, lo, pw);
    if (cur_bv && cur_bv != peak_dirty_bv)
        peaking_erase_dirty_on(cur_bv, hi, lo, pw);
    /* Never touch bmp_vram_idle() when leaving LV or shutting down: Canon renders
     * its Sensor Cleaning dialog into idle VRAM while front buffer is held. */
    if (!leaving && idle && idle != peak_dirty_bv && idle != cur_bv)
        peaking_erase_dirty_on(idle, hi, lo, pw);
    peak_dirty_num = 0;
}

static void peaking_step(int now)
{
    static int adapt_thr = 28, last_sens = -1, thr_tick = 0;

    /* Always mode stays live before, during, and after AF lock; MF mode stays live
     * in MF and AF+MF (off in pure AF); stops immediately on shutdown / LV-stop /
     * UI / Canon menu / sleep / capture blackout. */
    int active = (!ui_running && !canon_menu_allowed && !ml_shutdown_requested &&
                  !shutdown_cleaned && !filmroll_lv_stop_seen && !battery_is_dead() &&
                  !wake_from_sleep && job_state_ready_to_take_pic() &&
                  DISPLAY_IS_ON && lv && display_idle() && !film_movie_mode());
    int want = 0;
    if (active && peaking_mode == 2)
        want = 1;
    else if (active && peaking_mode == 1)
    {
        int efm = effective_focus_mode();
        if (efm == 1 || efm == 2 || (!lens_has_af_switch() && is_manual_focus()))
            want = 1;
    }

    uint8_t *bv = bmp_vram();
    if (!bv) { peaking_bw_set(0); peak_last_lv_addr = 0; return; }
    int sens = COERCE(peaking_sens, 0, 2);
    int style = COERCE(peaking_style, 0, 1);
    int pw = COERCE(peaking_width, 0, 2) + 1;   /* 1 = 1x2 crisp, 2 = 2x2, 3 = 3x3 */
    static const int floor_tbl[3] = { 26, 18, 12 };
    static const int pthr_tbl[3]  = {  6, 14, 28 };
    if (sens != last_sens)
    {
        adapt_thr = floor_tbl[sens] + 8;
        last_sens = sens;
    }
    uint8_t pcol_hi = (peaking_color == 1) ? hud_pal.yellow
                    : (peaking_color == 2) ? hud_pal.green
                    : (peaking_color == 3) ? hud_pal.white
                    : hud_pal.red;
    uint8_t pcol_lo = (peaking_color == 1) ? COLOR_ORANGE
                    : (peaking_color == 2) ? COLOR_GREEN1
                    : (peaking_color == 3) ? hud_pal.gray[60]
                    : hud_pal.dark_red;

    if (!want)
    {
        peaking_bw_set(0);
        peak_last_lv_addr = 0;
        if (peaking_drawn || peak_dirty_num > 0)
        {
            peaking_erase_dirty(bv);
            peaking_drawn = 0;
            if (lv && DISPLAY_IS_ON && !ui_running && !ml_shutdown_requested && !shutdown_cleaned)
                hud_dirty = 1;
        }
        return;
    }

    /* Style 1 (Leica B&W): engage 0%-CPU hardware monochrome LiveView; Style 0: colour. */
    peaking_bw_set(style == 1);

    /* Yield CPU during active AF-box move / wheel resize / touch input so controls
     * stay 100% lag-free (Leica B&W remains seamlessly engaged during the pause). */
    if (now - peaking_defer_until < 0)
        return;

    if (!peak_dirty_off)
    {
        peak_dirty_off = malloc(PEAK_MAX_DIRTY * sizeof(uint32_t));
        peak_dirty_alt = malloc(PEAK_MAX_DIRTY * sizeof(uint32_t));
        if (!peak_dirty_off || !peak_dirty_alt) return;
    }

    struct vram_info *lv_v = get_yuv422_vram();
    if (!lv_v || !lv_v->vram || lv_v->width < 320 || lv_v->height < 240) return;
    uint32_t disp_addr = (uint32_t) YUV422_LV_BUFFER_DISPLAY_ADDR;
    /* Frame-change sync: skip re-scanning an unchanged LiveView DMA frame, and fire
     * immediately (~0-5 ms latency) the instant a fresh LiveView frame arrives. */
    if (disp_addr && disp_addr == peak_last_lv_addr && peaking_drawn &&
        peak_dirty_bv == bv && peak_dirty_pw == pw && peak_dirty_col_hi == pcol_hi)
        return;
    peak_last_lv_addr = disp_addr;

    const uint8_t *yuv = (const uint8_t *) (disp_addr ? CACHEABLE(disp_addr) : CACHEABLE(lv_v->vram));
    int lw = lv_v->width, lh = lv_v->height, lp = lv_v->pitch;
    if (lw != 720 && lw != peak_x_lut_lw)
    {
        int lx_max = lw - 2;
        for (int x = 0; x < 720; x++)
        {
            int lx = (x * lw) / 720;
            if (lx < 1) lx = 1;
            else if (lx > lx_max) lx = lx_max;
            peak_x_lut[x] = (lx << 1) + 1;
        }
        peak_x_lut_lw = lw;
    }

    int max_x = (roll_loaded && hud_style == FOS_HUD_CLASSIC) ? 648 : 712;
    int max_y = qmenu_open ? 348 : (roll_loaded && hud_style == FOS_HUD_CLASSIC ? 429 : 434);
    /* Always scan y += 2: Thin (pw=1) scans x += 1 (~3 ms, draws gap-free 1x2 crisp
     * contours); Med/Thick (pw>=2) scans x += 2 (~1.8 ms, draws 2x2 / 3x3). */
    int x_step = (pw == 1) ? 1 : 2;

    uint8_t old_hi = peak_dirty_col_hi;
    uint8_t old_lo = peak_dirty_col_lo;
    uint32_t *cur_buf = peak_dirty_alt;
    int thresh = adapt_thr;
    int n_over = 0;
    int n_total = ((max_y - 44) / 2) * ((max_x - 6) / x_step);
    if (n_total < 1) n_total = 1;
    /* Exclude AF-box border (plus shadow/arrows) and center lock dot from peaking
     * so same-color green peaking (or any peaking color) can never overlap or erase
     * the locked AF box when panning while holding half-shutter. */
    int afsz = COERCE(af_box_size, 0, 4);
    int afx = af_box_x, afy = af_box_y;
    af_box_clamp(&afx, &afy);
    int af_bw = af_box_w_px[afsz], af_bh = af_box_h_px[afsz];
    int af_x0 = afx - af_bw / 2, af_y0 = afy - af_bh / 2;
    int af_x1 = af_x0 + af_bw - 1, af_y1 = af_y0 + af_bh - 1;
    int pad_o = (af_adjust_mode ? 14 : 3) + pw;
    int pad_i = 5 + pw;
    int ox0 = af_x0 - pad_o, ox1 = af_x1 + pad_o;
    int oy0 = af_y0 - pad_o, oy1 = af_y1 + pad_o;
    int ix0 = af_x0 + pad_i, ix1 = af_x1 - pad_i;
    int iy0 = af_y0 + pad_i, iy1 = af_y1 - pad_i;
    int cdot_x0 = afx - (4 + pw), cdot_x1 = afx + 4;
    int cdot_y0 = afy - (4 + pw), cdot_y1 = afy + 4;

    int dirty = 0;

    if (lw == 720 && x_step == 1)
    {
        /* Fast 720px sliding-window path (3 L1-cached byte loads/pixel, ~3 ms) */
        for (int y = 44; y < max_y; y += 2)
        {
            int in_af_y = (y >= oy0 && y <= oy1);
            int in_af_iy = (y >= iy0 && y <= iy1);
            int in_cdot_y = (y >= cdot_y0 && y <= cdot_y1);
            int ly = (lh == 480) ? y : ((y * lh) / 480);
            if (ly < 1) ly = 1;
            else if (ly > lh - 2) ly = lh - 2;
            const uint8_t *yr = yuv + ly * lp;
            const uint8_t *yu = yr - lp;
            const uint8_t *yd = yr + lp;
            uint32_t row_off = (uint32_t) (y * BMPPITCH);
            uint8_t *br0 = bv + row_off;
            int ox = (6 << 1) + 1;
            int xl = (int) yr[ox - 2];
            int yc = (int) yr[ox];
            for (int x = 6; x < max_x; x++, ox += 2)
            {
                int xr = (int) yr[ox + 2];
                int d2x = (yc << 1) - xl - xr;
                if (d2x < 0) d2x = -d2x;
                int yuv_u = (int) yu[ox];
                int yuv_d = (int) yd[ox];
                int d2y = (yc << 1) - yuv_u - yuv_d;
                if (d2y < 0) d2y = -d2y;
                int e = (d2x > d2y) ? d2x : d2y;
                if (e >= thresh)
                {
                    int d1x = xr - xl; if (d1x < 0) d1x = -d1x;
                    int d1y = yuv_d - yuv_u; if (d1y < 0) d1y = -d1y;
                    int d1 = (d1x > d1y) ? d1x : d1y;
                    e -= (d1 >> 2);
                    int eff_thr = (yc < 22) ? (thresh + ((22 - yc) << 1)) : thresh;
                    if (e >= eff_thr)
                    {
                        n_over++;
                        int in_af_excl = (in_af_y && x >= ox0 && x <= ox1 &&
                                          ((!in_af_iy || x < ix0 || x > ix1) ||
                                           (in_cdot_y && x >= cdot_x0 && x <= cdot_x1)));
                        if (!in_af_excl && dirty < PEAK_MAX_DIRTY)
                        {
                            uint8_t cur_v = br0[x];
                            if (cur_v == 0 || cur_v == old_hi || cur_v == old_lo)
                            {
                                uint32_t tag = (e >= eff_thr + (eff_thr >> 1)) ? PEAK_HI_BIT : 0u;
                                cur_buf[dirty++] = (row_off + (uint32_t) x) | tag;
                            }
                        }
                    }
                }
                xl = yc;
                yc = xr;
            }
        }
    }
    else if (lw == 720)
    {
        /* Fast 720px 2x2 path for Med/Thick (~1.8 ms) */
        for (int y = 44; y < max_y; y += 2)
        {
            int in_af_y = (y >= oy0 && y <= oy1);
            int in_af_iy = (y >= iy0 && y <= iy1);
            int in_cdot_y = (y >= cdot_y0 && y <= cdot_y1);
            int ly = (lh == 480) ? y : ((y * lh) / 480);
            if (ly < 1) ly = 1;
            else if (ly > lh - 2) ly = lh - 2;
            const uint8_t *yr = yuv + ly * lp;
            const uint8_t *yu = yr - lp;
            const uint8_t *yd = yr + lp;
            uint32_t row_off = (uint32_t) (y * BMPPITCH);
            uint8_t *br0 = bv + row_off;
            for (int x = 6, ox = (6 << 1) + 1; x < max_x; x += 2, ox += 4)
            {
                int yc = (int) yr[ox];
                int xl = (int) yr[ox - 2];
                int xr = (int) yr[ox + 2];
                int d2x = (yc << 1) - xl - xr;
                if (d2x < 0) d2x = -d2x;
                int yuv_u = (int) yu[ox];
                int yuv_d = (int) yd[ox];
                int d2y = (yc << 1) - yuv_u - yuv_d;
                if (d2y < 0) d2y = -d2y;
                int e = (d2x > d2y) ? d2x : d2y;
                if (e < thresh) continue;
                int d1x = xr - xl; if (d1x < 0) d1x = -d1x;
                int d1y = yuv_d - yuv_u; if (d1y < 0) d1y = -d1y;
                int d1 = (d1x > d1y) ? d1x : d1y;
                e -= (d1 >> 2);
                int eff_thr = (yc < 22) ? (thresh + ((22 - yc) << 1)) : thresh;
                if (e < eff_thr) continue;

                n_over++;
                if (in_af_y && x >= ox0 && x <= ox1 &&
                    ((!in_af_iy || x < ix0 || x > ix1) ||
                     (in_cdot_y && x >= cdot_x0 && x <= cdot_x1)))
                    continue;
                if (dirty >= PEAK_MAX_DIRTY) continue;
                uint8_t cur_v = br0[x];
                if (cur_v != 0 && cur_v != old_hi && cur_v != old_lo) continue;
                uint32_t tag = (e >= eff_thr + (eff_thr >> 1)) ? PEAK_HI_BIT : 0u;
                cur_buf[dirty++] = (row_off + (uint32_t) x) | tag;
            }
        }
    }
    else
    {
        for (int y = 44; y < max_y; y += 2)
        {
            int in_af_y = (y >= oy0 && y <= oy1);
            int in_af_iy = (y >= iy0 && y <= iy1);
            int in_cdot_y = (y >= cdot_y0 && y <= cdot_y1);
            int ly = (y * lh) / 480;
            if (ly < 1) ly = 1;
            else if (ly > lh - 2) ly = lh - 2;
            const uint8_t *yr = yuv + ly * lp;
            const uint8_t *yu = yr - lp;
            const uint8_t *yd = yr + lp;
            uint32_t row_off = (uint32_t) (y * BMPPITCH);
            uint8_t *br0 = bv + row_off;
            for (int x = 6; x < max_x; x += x_step)
            {
                int ox = peak_x_lut[x];
                int yc = (int) yr[ox];
                int xl = (int) yr[ox - 2];
                int xr = (int) yr[ox + 2];
                int d2x = (yc << 1) - xl - xr;
                if (d2x < 0) d2x = -d2x;
                int yuv_u = (int) yu[ox];
                int yuv_d = (int) yd[ox];
                int d2y = (yc << 1) - yuv_u - yuv_d;
                if (d2y < 0) d2y = -d2y;
                int e = (d2x > d2y) ? d2x : d2y;
                if (e < thresh) continue;
                int d1x = xr - xl; if (d1x < 0) d1x = -d1x;
                int d1y = yuv_d - yuv_u; if (d1y < 0) d1y = -d1y;
                int d1 = (d1x > d1y) ? d1x : d1y;
                e -= (d1 >> 2);
                int eff_thr = (yc < 22) ? (thresh + ((22 - yc) << 1)) : thresh;
                if (e < eff_thr) continue;

                n_over++;
                if (in_af_y && x >= ox0 && x <= ox1 &&
                    ((!in_af_iy || x < ix0 || x > ix1) ||
                     (in_cdot_y && x >= cdot_x0 && x <= cdot_x1)))
                    continue;
                if (dirty >= PEAK_MAX_DIRTY) continue;
                uint8_t cur_v = br0[x];
                if (cur_v != 0 && cur_v != old_hi && cur_v != old_lo) continue;
                uint32_t tag = (e >= eff_thr + (eff_thr >> 1)) ? PEAK_HI_BIT : 0u;
                cur_buf[dirty++] = (row_off + (uint32_t) x) | tag;
            }
        }
    }

    /* Shutdown race guard: if PropMgr triggered power-off during Step A, abort
     * BEFORE touching BMP VRAM so zero red dots leak onto Sensor Cleaning. */
    if (ml_shutdown_requested || shutdown_cleaned || filmroll_lv_stop_seen || !lv || !DISPLAY_IS_ON)
        return;

    /* Step B: Zero-flicker sorted 2-buffer diff update (<0.6 ms).
     * Unchanged in-focus pixels are NEVER erased to 0. */
    uint32_t *old_buf = peak_dirty_off;
    int old_num = peak_dirty_num;
    if (peak_dirty_bv != bv || peak_dirty_pw != pw || old_hi != pcol_hi || old_lo != pcol_lo)
    {
        peaking_erase_dirty(bv);
        for (int i = 0; i < dirty; i++)
        {
            if (ml_shutdown_requested || shutdown_cleaned) return;
            uint32_t e = cur_buf[i];
            uint8_t col = (e & PEAK_HI_BIT) ? pcol_hi : pcol_lo;
            peak_draw_one(bv, e & PEAK_OFF_MASK, col, pcol_hi, pcol_lo, pw);
        }
    }
    else if (pw == 1)
    {
        int oi = 0, ni = 0;
        while (oi < old_num && ni < dirty)
        {
            if (ml_shutdown_requested || shutdown_cleaned) return;
            uint32_t oe = old_buf[oi], ne = cur_buf[ni];
            uint32_t oo = oe & PEAK_OFF_MASK, no = ne & PEAK_OFF_MASK;
            if (oo < no)
            {
                peak_erase_one(bv, oo, old_hi, old_lo, 1);
                oi++;
            }
            else if (oo == no)
            {
                if ((oe ^ ne) & PEAK_HI_BIT)
                {
                    uint8_t col = (ne & PEAK_HI_BIT) ? pcol_hi : pcol_lo;
                    peak_draw_one(bv, no, col, old_hi, old_lo, 1);
                }
                oi++;
                ni++;
            }
            else
            {
                uint8_t col = (ne & PEAK_HI_BIT) ? pcol_hi : pcol_lo;
                peak_draw_one(bv, no, col, old_hi, old_lo, 1);
                ni++;
            }
        }
        while (oi < old_num)
        {
            if (ml_shutdown_requested || shutdown_cleaned) return;
            peak_erase_one(bv, old_buf[oi++] & PEAK_OFF_MASK, old_hi, old_lo, 1);
        }
        while (ni < dirty)
        {
            if (ml_shutdown_requested || shutdown_cleaned) return;
            uint32_t ne = cur_buf[ni++];
            uint8_t col = (ne & PEAK_HI_BIT) ? pcol_hi : pcol_lo;
            peak_draw_one(bv, ne & PEAK_OFF_MASK, col, old_hi, old_lo, 1);
        }
    }
    else
    {
        int oi = 0, ni = 0;
        while (oi < old_num && ni < dirty)
        {
            if (ml_shutdown_requested || shutdown_cleaned) return;
            uint32_t oo = old_buf[oi] & PEAK_OFF_MASK;
            uint32_t no = cur_buf[ni] & PEAK_OFF_MASK;
            if (oo < no)
            {
                peak_erase_one(bv, oo, old_hi, old_lo, pw);
                oi++;
            }
            else if (oo == no)
            {
                oi++;
                ni++;
            }
            else
            {
                ni++;
            }
        }
        while (oi < old_num)
        {
            if (ml_shutdown_requested || shutdown_cleaned) return;
            peak_erase_one(bv, old_buf[oi++] & PEAK_OFF_MASK, old_hi, old_lo, pw);
        }
        for (int i = 0; i < dirty; i++)
        {
            if (ml_shutdown_requested || shutdown_cleaned) return;
            uint32_t ne = cur_buf[i];
            uint8_t col = (ne & PEAK_HI_BIT) ? pcol_hi : pcol_lo;
            peak_draw_one(bv, ne & PEAK_OFF_MASK, col, old_hi, old_lo, pw);
        }
    }

    /* Swap buffers */
    peak_dirty_off = cur_buf;
    peak_dirty_alt = old_buf;
    peak_dirty_num = dirty;
    peak_dirty_col_hi = pcol_hi;
    peak_dirty_col_lo = pcol_lo;
    peak_dirty_pw = pw;
    peak_dirty_bv = bv;

    /* Hysteresis-stabilised percentile threshold controller */
    if ((++thr_tick & 1) == 0)
    {
        int permille = (n_over * 1000) / n_total;
        int target_pm = pthr_tbl[sens];
        if (permille > (target_pm * 5) / 4)
            adapt_thr = MIN(adapt_thr + 2, 160);
        else if (permille < (target_pm * 2) / 3 && n_over > 15)
            adapt_thr = MAX(adapt_thr - 1, floor_tbl[sens]);
    }
    peaking_drawn = 1;
}

/* Film ISO mode (FS_ISO_LOCK): 0 = Free, 1 = Locked to film's speed, 2 = Camera Auto ISO. */
static void iso_lock_step()
{
#ifdef CONFIG_PROP_REQUEST_CHANGE
    static int wait_until = 0, logged = 0;
    if (ui_running || canon_menu_allowed || film_movie_mode()) return;
    if (iso_lock == 0) { iso_mode_due = 0; return; }
    if (get_halfshutter_pressed() || !job_state_ready_to_take_pic()) return;
    int now = get_ms_clock();
    if (iso_lock == 2)
    {
        if (lens_info.raw_iso == 0) { iso_mode_due = 0; wait_until = now + 1000; return; }
        if (!iso_mode_due && now - wait_until < 0) return;
        iso_mode_due = 0;
        if (logged++ < 20) dbg("iso auto: raw ISO %d -> 0 (Auto)", lens_info.raw_iso);
        lens_set_rawiso(0);
        hud_fast_dirty = 1;
        wait_until = now + 1000;
        return;
    }
    if (!roll_loaded || ROLL_FINISHED) { iso_mode_due = 0; return; }
    const struct fos_film *f = &fos_films[COERCE(roll_film, 0, fos_nfilms - 1)];
    int want = iso_to_raw(f->iso);
    if (lens_info.raw_iso == want) { iso_mode_due = 0; wait_until = now + 1000; return; }
    if (!iso_mode_due && now - wait_until < 0) return;
    iso_mode_due = 0;
    if (logged++ < 20) dbg("iso lock: raw ISO %d, back to the film's %d (raw %d)", lens_info.raw_iso, f->iso, want);
    lens_set_rawiso(want);
    hud_set_banner("ISO LOCKED TO FILM", 1500);
    wait_until = now + 1000;
#endif
}

/* Canon's AF method (FlexiZone - Single, - Multi, Face+Tracking on the EOS M), as it stands and
 * whenever it changes, in the log. Magic Lantern follows it (lv_af_system, propvalues.c) and nothing
 * in it sets it; which number is which on a given camera is not written down anywhere. A Focus area
 * item in Settings would have to ask Canon for one of them, and must only ever ask for a number
 * this log has shown that camera to give. Only read here. */
static void af_method_log()
{
    static int was = -1000;
    int now = lv_af_system;
    if (now == was) return;
    was = now;
    dbg("af: Canon's AF method is %d", now);
}

/* Everything runs from one task that waits for ML to finish booting, so
 * nothing touches Canon's GUI state before it exists: start screen first,
 * then frame logging and the HUD. */
static void filmroll_task()
{
    while (!ml_started && !ml_shutdown_requested)
        msleep(100);
    if (ml_shutdown_requested)
    {
        filmroll_shutdown_cleanup();
        return;
    }
    dbg("main: started");

    load_fonts();
    fos_ui_lang();
    filmroll_boot_stage = 2;
    load_films();
    filmroll_boot_stage = 3;
    dbg("read: %s", card_buffer() ? "card buffer ready" : "no card buffer: the darkroom can't read the card");
    screen_dim_recover();
    startup_task();
    film_capture_check();

    int last_alive = 0;
    int last_af_res = -2, last_af_seq = 0, last_fc = -1, last_lfs = -1, last_half = -1;
    int prev_disp_on = DISPLAY_IS_ON ? 1 : 0, disp_off_since = 0, disp_woke_ms = 0;
    TASK_LOOP
    {
        poll_frames();
#if defined(CONFIG_EOSM) && defined(GMT_GUICMD_PRESS_BUTTON_SOMETHING)
        if (pending_rec54_ms)
        {
            int now54 = get_ms_clock();
            if (get_halfshutter_pressed() || ml_shutdown_requested || canon_menu_allowed ||
                wake_from_sleep || now54 - rec54_ignore_until < 0 ||
                !DISPLAY_IS_ON || !job_state_ready_to_take_pic())
            {
                pending_rec54_ms = 0;
            }
            else if (now54 - pending_rec54_ms >= 80)
            {
                int was_ui = pending_rec54_ui;
                pending_rec54_ms = 0;
                if (!was_ui && !ui_running && lv && display_idle())
                {
                    dbg("rec: standalone 0x54 -> Film Shelf");
                    af_adjust_mode = 0;
                    qmenu_open = 0;
                    open_ui(FOS_OPEN_SHELF);
                }
                else if (was_ui && ui_running && !ui_is_lens_wait)
                {
                    dbg("rec: standalone 0x54 -> smooth fade exit UI");
                    keyq_push(FK_LEAVE);
                }
            }
        }
#endif
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
        eosm_icu_keys_step();
#endif

        /* Fast-path HUD refresh BEFORE camera_ctrl_step(): repaints Q.MENU Av/M
         * and AF lock in <15 ms BEFORE blocking calls like set_shooting_mode()! */
        static int last_af_locked = 0, af_diag_logs = 0;
        int cur_af_res = filmroll_lv_af_result;
        int cur_af_seq = filmroll_lv_af_seq;
        int cur_fc = FOCUS_CONFIRMATION;
        int cur_lfs = lv_focus_status;
        int cur_half = get_halfshutter_pressed();
        int af_now = get_ms_clock();
        if (!cur_half)
        {
            /* Wait 250 ms after MODULE_KEY_PRESS_HALFSHUTTER before clearing af_half_was_down
             * so a brief lag in HALFSHUTTER_PRESSED cannot let a key repeat wipe AF lock. */
            if (!half_press_ms || (af_now - half_press_ms > 250))
                af_half_was_down = 0;
            af_saw_focusing = 0;
            af_locked_by_status = 0;
            if (filmroll_lv_af_result == 0)
                filmroll_lv_af_result = -1;
        }
        else
        {
            if (cur_lfs == 3)
            {
                af_saw_focusing = 1;
                af_locked_by_status = 0;
            }
            else if (af_saw_focusing && cur_af_res <= 0)
            {
                af_locked_by_status = 1;
            }
        }
        int cur_af_locked = af_locked_by_status;
        int af_changed = (cur_af_res != last_af_res) || (cur_af_seq != last_af_seq) ||
                         (cur_fc != last_fc) || (cur_lfs != last_lfs) ||
                         (cur_half != last_half) || (cur_af_locked != last_af_locked);
        if (af_changed)
        {
            if (cur_half && af_diag_logs < 6 && (cur_lfs != last_lfs || cur_af_seq != last_af_seq || cur_af_locked != last_af_locked))
            {
                af_diag_logs++;
                dbg("af: half=%d lfs=%d res=%d(len=%d) fc=%d lock=%d -> st=%d",
                    cur_half, cur_lfs, cur_af_res, filmroll_lv_af_len, cur_fc,
                    cur_af_locked, hud_af_state_now(af_now));
            }
            last_af_res = cur_af_res;
            last_af_seq = cur_af_seq;
            last_fc = cur_fc;
            last_lfs = cur_lfs;
            last_half = cur_half;
            last_af_locked = cur_af_locked;
        }
        int fast_hud_tick = hud_fast_dirty;
        if (hud_dirty || hud_fast_dirty || af_changed)
        {
            hud_step();
            if (af_changed && lv && DISPLAY_IS_ON && !ui_running)
                hud_palette_ensure_opaque(0);
        }

        camera_ctrl_step();

        /* the roll has just been finished: once the camera is quiet, ask
         * whether to develop it now or load a new one first */
        if (end_due && get_ms_clock() > end_due && ROLL_FINISHED)
        {
            if (!ui_running && !canon_menu_allowed && shooting_screen() && !get_halfshutter_pressed() && job_state_ready_to_take_pic())
            {
                end_due = 0;
                dbg("roll %03d finished: asking", roll_number);
                open_ui(FOS_OPEN_END);
            }
        }
        else if (end_due && !ROLL_FINISHED) end_due = 0;

        /* Auto-sleep detection & wake recovery:
         * Taking a photo blanks DISPLAY_IS_ON for ~200-500 ms during shutter exposure,
         * which MUST NEVER trigger sleep/wake recovery (calling SetGUIRequestMode during
         * photo write deadlocks Canon!). Only treat LCD-off as true auto-sleep after
         * >= 2500 ms continuous off with no recent shot and camera ready. */
        int cur_disp_on = DISPLAY_IS_ON ? 1 : 0;
        int dnow = get_ms_clock();
        if (!cur_disp_on)
        {
            if (prev_disp_on)
            {
                prev_disp_on = 0;
                disp_off_since = dnow ? dnow : 1;
            }
            if (!wake_from_sleep && disp_off_since && (dnow - disp_off_since >= 2500) &&
                !get_halfshutter_pressed() && job_state_ready_to_take_pic() &&
                (dnow - last_shot_ms > 3000))
            {
                wake_from_sleep = 1;
                pending_rec54_ms = 0;
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
                eosm_icu_keys_release(0, dnow);
#endif
                /* Release Canon's front buffer while sleeping so Canon's native
                 * wake-up state machine never stalls waiting on our overlay lock. */
                if (!ui_running && !canon_menu_allowed)
                    canon_gui_enable_front_buffer(1);
                dbg("sleep: true auto-sleep detected (off >=2500ms), released ICU + front buffer");
            }
            if (wake_shutter_req_ms && !ml_shutdown_requested && !ui_running && !canon_menu_allowed &&
                job_state_ready_to_take_pic())
            {
                if (dnow - wake_shutter_req_ms > 2500)
                {
                    wake_shutter_req_ms = 0;
                }
                else if (dnow - wake_shutter_req_ms >= 150)
                {
                    static int last_wake_poke_ms = 0;
                    if (!last_wake_poke_ms || dnow - last_wake_poke_ms >= 350)
                    {
                        last_wake_poke_ms = dnow;
                        dbg("wake: forcing display on from auto-sleep (gui=%d lv=%d)", CURRENT_GUI_MODE, lv);
                        if (lv_paused) { ResumeLiveView(); lv_paused = 0; }
                        if (CURRENT_GUI_MODE != 0) SetGUIRequestMode(0);
#ifndef CONFIG_EOSM
                        if (!lv) force_liveview();
#endif
                        fake_simple_button(MLEV_TURN_ON_DISPLAY);
                    }
                }
            }
        }
        else
        {
            wake_shutter_req_ms = 0;
            if (!prev_disp_on)
            {
                prev_disp_on = 1;
                disp_off_since = 0;
                disp_woke_ms = dnow;
                pal_fast_guard_until = dnow + 650;
                if (wake_from_sleep)
                {
                    pending_rec54_ms = 0;
                    rec54_ignore_until = dnow + 1500;
                    if (!ui_running && !canon_menu_allowed && !ml_shutdown_requested)
                    {
                        /* Cover LCD with solid hardware black the instant it wakes so
                         * Canon's native LiveView UI never flashes during the 350 ms settle. */
                        palette_black();
                        canon_gui_disable_front_buffer();
                        fill_both_vram_black();
                        bmp_on();
                        palette_black();
                    }
                }
                else if (!ui_running && !canon_menu_allowed && !ml_shutdown_requested)
                {
                    /* Short blackout (e.g. after taking a photo): keep BMP hidden until
                     * hud_step() finishes re-holding & redrawing off-screen. */
                    if (shot_bmp_hidden) bmp_off();
                    hud_all_stale();
                    hud_dirty = 1;
                }
            }
            if (wake_from_sleep && !ui_running && !canon_menu_allowed && !ml_shutdown_requested &&
                !get_halfshutter_pressed() && job_state_ready_to_take_pic() &&
                dnow - disp_woke_ms >= 350)
            {
                dbg("wake: post-sleep check (lv=%d paused=%d idle=%d gui=%d gs=%d)",
                    lv, lv_paused, display_idle(), CURRENT_GUI_MODE, gui_state);
                if (!lv || lv_paused || !display_idle() || CURRENT_GUI_MODE != 0)
                {
                    if (lv_paused) { ResumeLiveView(); lv_paused = 0; }
#ifndef CONFIG_EOSM
                    if (!lv) force_liveview();
#endif
                    if (CURRENT_GUI_MODE != 0) SetGUIRequestMode(0);
                    msleep(120);
                    if (!lv || !display_idle())
                    {
                        dbg("wake: still paused after gentle nudge, cycling ML_MENU -> 0");
                        palette_black();
                        canon_gui_disable_front_buffer();
                        fill_both_vram_black();
                        if (DISPLAY_IS_ON) bmp_on();
                        SetGUIRequestMode(GUIMODE_ML_MENU);
                        for (int wi = 0; wi < 40 && CURRENT_GUI_MODE != GUIMODE_ML_MENU; wi++)
                        {
                            palette_black();
                            msleep(5);
                        }
                        msleep(20);
                        SetGUIRequestMode(0);
                        for (int wi = 0; wi < 30 && CURRENT_GUI_MODE != 0; wi++)
                        {
                            palette_black();
                            msleep(10);
                        }
                        msleep(30);
                    }
                }
                if (!DISPLAY_IS_ON && !ml_shutdown_requested)
                {
                    fake_simple_button(MLEV_TURN_ON_DISPLAY);
                    for (int wi = 0; wi < 15 && !DISPLAY_IS_ON; wi++)
                        msleep(10);
                }
                int wdone = get_ms_clock();
                pending_rec54_ms = 0;
                rec54_ignore_until = wdone + 800;
#if defined(CONFIG_EOSM) && defined(CONFIG_PROP_REQUEST_CHANGE)
                icu_unlock_after_ms = wdone + 250;
#endif
                wake_from_sleep = 0;
                wake_shutter_req_ms = 0;
                filmroll_lv_stop_seen = 0;
                if (lens_retracted_now())
                {
                    dbg("wake: collapsible lens retracted, opening M-Film lens prompt");
                    open_ui(FOS_OPEN_LENS);
                }
                else
                {
                    palette_black();
                    canon_gui_disable_front_buffer();
                    clear_both_vram_empty();
                    hud_prerender_for_lv();
                    palette_fade_from_black();
                    if (DISPLAY_IS_ON && !ml_shutdown_requested)
                    {
                        bmp_on();
                        hud_palette_ensure_opaque(0);
                    }
                    canon_handover = 1;
                    hud_all_stale();
                    hud_dirty = 1;
                    hud_step();
                }
            }
            else if (wake_from_sleep && !ui_running && !canon_menu_allowed && !ml_shutdown_requested)
            {
                palette_black();
                if (!canon_gui_front_buffer_disabled())
                    canon_gui_disable_front_buffer();
            }
        }

        if (ui_running && ui_abort && DISPLAY_IS_ON && !ml_shutdown_requested)
            palette_black();

        if (canon_menu_allowed || (!ui_running && (CURRENT_GUI_MODE != 0 || (lv && (!display_idle() || lens_retract_icu_detected || filmroll_is_lv_err_dialog())))))
            canon_guard_step();

        if (!hud_dirty && !hud_fast_dirty && !hud_stale && af_sentinel_check_and_mark())
            hud_stale = 1;

        if (hud_dirty || hud_fast_dirty || hud_stale || shot_bmp_hidden || (k % 5 == 0))
        {
            if (hud_fast_dirty || af_box_dirty)
                peaking_defer_until = get_ms_clock() + 160;
            if (peak_dirty_num > 0 && (hud_dirty || hud_stale || shot_bmp_hidden || af_box_dirty))
                peaking_erase_dirty(bmp_vram());
            hud_step();
        }
#if !FOS_LV_ONLY
        else if (plate_overdrawn())
            hud_step();                     /* Canon drew over the plate: at once */
#endif
        if (!fast_hud_tick)
            peaking_step(get_ms_clock());

        if (k % 5 == 0)
        {
            canon_guard_step();
            flip_step(0);
            expsim_step();
            flash_step();
            iso_lock_step();
            int now = get_ms_clock();
            low_batt_step(now);
            key_trace_flush(now);
            if (now - last_alive > 60000)
            {
                dbg("main: alive, roll %d loaded %d shot %d/%d file %d",
                    roll_number, roll_loaded, frames_shot, roll_exposures, last_file_number);
                last_alive = now;
            }
        }
        msleep((canon_menu_allowed && canon_menu_exiting) ? 1 :
               (peaking_drawn && peaking_mode != 0 && !ui_running && !canon_menu_allowed) ? 5 : 15);
    }
    if (ml_shutdown_requested)
    {
        filmroll_shutdown_cleanup();
        if (peak_dirty_num > 0)
            peaking_erase_dirty(bmp_vram());
    }
}

#ifndef MODULE
INIT_FUNC("filmroll", filmroll_init);
TASK_CREATE("film_main", filmroll_task, 0, 0x1e, 0x2000);
#else
#include "filmos_mod.h"
#endif
