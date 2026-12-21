#ifndef _filmroll_h_
#define _filmroll_h_

struct event;

/* button hook, called from handle_common_events_by_feature; 0 = handled */
int handle_filmroll_keys(struct event *event);

/* called instead of opening the Magic Lantern menu (menu.c). With the film OS
 * as a module (FEATURE_FILMOS_MODULE): 1 = it took it, 0 = open ML's menu as
 * usual (the module isn't loaded) */
#if defined(FEATURE_FILMOS_MODULE) || defined(MODULE)
int filmroll_menu_requested();
#else
void filmroll_menu_requested();
#endif

/* ML's own LiveView overlays stay out of the way of the film OS and the
 * viewfinder HUD (always, in this fork) */
int filmroll_overlays_active();

/* LiveView AF result from PROP_LV_AF_RESULT (0 = locked, 1 = failed, -1 = none) */
extern volatile int filmroll_lv_af_result;
extern volatile int filmroll_lv_af_result_ms;
extern volatile int filmroll_lv_af_seq;
extern volatile int filmroll_lv_af_len;

/* Full raw Canon PROP_LV_AFFRAME payload (EOS M 2.0.2 = 124 bytes / 31 words) */
extern volatile unsigned int filmroll_afframe[32];
extern volatile int filmroll_afframe_len;
extern volatile int filmroll_afframe_seq;

/* Non-refresh event->type != 0 spy ring (diagnostic for EOS M LiveView events) */
extern volatile unsigned int filmroll_other_ev[16];
extern volatile int filmroll_other_n;

/* EOS M ICU raw-key unlock: holds PROP_GUI_STATE = 6 ("LV Set") while idle in LiveView
 * so the ICU forwards raw LEFT/RIGHT/WHEEL events instead of stealing them as MF/Flash/Av. */
extern volatile int filmroll_icu_keys_active;
extern volatile int filmroll_icu_swallow_0_until;
extern volatile int filmroll_lv_stop_seen;
extern volatile int filmroll_boot_stage;
extern volatile int filmroll_boot_curtain_done;
extern volatile int filmroll_boot_curtain_stopped;
extern volatile int filmroll_boot_t_disp;
extern volatile int filmroll_boot_t_init;
extern volatile int filmroll_boot_t_draw;
extern volatile int filmroll_boot_init_flags;
extern volatile int filmroll_boot_wipes;
extern volatile int filmroll_boot_wipe_ms;

/* 1 when Canon's ErrCardForLVApp_handler (collapsible-lens warning) is on top */
int filmroll_is_lv_err_dialog(void);

#endif
