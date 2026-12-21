/* fos_hud: the SLR viewfinder over LiveView - a strip of red seven-segment
 * LEDs along the bottom, the meter's needle among them.
 *
 * Unlike the film OS screens this draws with Canon's palette (LiveView
 * shows through index 0, and Canon keeps drawing its own bits), so it
 * takes the indices it may use from the caller. The camera puts it
 * together off-screen a band of rows at a time (fos_hud_draw_rows,
 * fos_hud_plate_rows) and copies to the screen only the rows that changed:
 * drawn straight onto the screen, each redraw showed for a moment what it
 * starts with (#44, #64).
 */

#include "fos.h"
#include "fos_lang.h"

#define W        720
#define H        480
#define BAR_H    44                     /* LED readout at the bottom */
#define VIEW_H   (H - BAR_H)

/* the focusing screen's box in the middle of the view */
#define BOX_N    129
#define BOX_X    (W / 2 - 64)
#define BOX_Y    (VIEW_H / 2 - 64)

static uint8_t *vr;
static int vp;
static const struct fos_hud_palette *pal;
/* the band being drawn: screen rows org_y .. org_y + band_h, vr is org_y */
static int org_y = 0, band_h = H;

static void fill(int x, int y, int w, int h, uint8_t c)
{
    y -= org_y;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > W) w = W - x;
    if (y + h > band_h) h = band_h - y;
    for (int j = 0; j < h; j++)
        memset(vr + (y + j) * vp + x, c, w > 0 ? w : 0);
}

static void band(uint8_t *buf, int pitch, int y0, int n, const struct fos_hud_palette *p)
{
    vr = buf; vp = pitch; pal = p;
    org_y = y0; band_h = n;
}

/* text through a coverage map: grey on black, or red LEDs (two levels) */
static int text_gray(const struct fos_font *f, int x, int y, const char *s, int pct, int track)
{
    uint8_t map[16];
    map[0] = 0;
    for (int i = 1; i < 16; i++)
        map[i] = i < 3 ? 0 : pal->gray[pct * i / 15];
    return fos_text_map(vr, vp, W, band_h, f, x, y - org_y, s, map, track);
}

static int text_color(const struct fos_font *f, int x, int y, const char *s, uint8_t hi, uint8_t lo, int track)
{
    uint8_t map[16];
    for (int i = 0; i < 16; i++)
        map[i] = i < 5 ? 0 : i < 10 ? lo : hi;
    return fos_text_map(vr, vp, W, band_h, f, x, y - org_y, s, map, track);
}

static int text_led(const struct fos_font *f, int x, int y, const char *s, int on, int track)
{
    uint8_t map[16];
    for (int i = 0; i < 16; i++)
        map[i] = i < 5 ? 0 : !on ? pal->gray[i < 10 ? 6 : 9] : i < 10 ? pal->dark_red : pal->red;
    return fos_text_map(vr, vp, W, band_h, f, x, y - org_y, s, map, track);
}

/* ---------------------------------------------------------------- seven segments */

/* segments a..g as bits 0..6 */
static int seg_bits(int ch)
{
    static const uint8_t digits[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
    if (ch >= '0' && ch <= '9') return digits[ch - '0'];
    switch (ch)
    {
        case '-': return 0x40;
        case 'E': return 0x79;
        case 'n': return 0x54;
        case 'd': return 0x5E;
        case 'F': return 0x71;
        case 'b': return 0x7C;
        case 'u': return 0x1C;
        case 'L': return 0x38;
        case 'S': return 0x6D;
    }
    return 0;
}

/* the digits' size: the HUD's, or the top plate's bigger ones (seg_size) */
static int DIG_W = 15, DIG_H = 26, SEG_T = 3, DIG_GAP = 6;

static void seg_size(int w, int h, int t, int gap)
{
    DIG_W = w; DIG_H = h; SEG_T = t; DIG_GAP = gap;
}

/* one slanted digit; off segments are drawn faintly, like the unlit LEDs
 * you can just see behind a real viewfinder mask */
static void seg_digit(int x, int y, int bits, uint8_t on, uint8_t off)
{
    if (y - org_y >= band_h || y + DIG_H - org_y <= 0) return;     /* not in this band */
    int half = DIG_H / 2;
    for (int r = 0; r < DIG_H; r++)
    {
        int slant = (DIG_H - 1 - r) * (DIG_H * 3 / 26) / DIG_H;    /* leans right like the real ones */
        int yy = y + r;
        /* horizontals: a at the top, g in the middle, d at the bottom */
        int hseg = -1;
        if (r < SEG_T) hseg = 0;
        else if (r >= half - 1 && r < half - 1 + SEG_T) hseg = 6;
        else if (r >= DIG_H - SEG_T) hseg = 3;
        if (hseg >= 0)
        {
            /* chamfered ends: shorter where the segment meets the verticals */
            int inset = (hseg == 6 ? 2 : (r == 0 || r == DIG_H - 1) ? 2 : 1) * SEG_T / 3;
            fill(x + slant + inset + 1, yy, DIG_W - 2 * inset - 2, 1, (bits >> hseg) & 1 ? on : off);
        }
        /* verticals: f and b above the middle, e and c below */
        int upper = r < half;
        if (r > 1 && r < DIG_H - 2 && r != half - 1 + SEG_T / 2)
        {
            int left = upper ? 5 : 4, right = upper ? 1 : 2;
            fill(x + slant, yy, SEG_T - (r == 2 || r == DIG_H - 3 ? 1 : 0), 1, (bits >> left) & 1 ? on : off);
            fill(x + slant + DIG_W - SEG_T, yy, SEG_T, 1, (bits >> right) & 1 ? on : off);
        }
    }
}

/* a string of digits; '.' is a dot after the previous digit, '"' the
 * seconds mark; returns the width */
static int seg_text(int x, int y, const char *s, int lit)
{
    uint8_t on = lit ? pal->red : pal->gray[9], off = pal->gray[4];
    int x0 = x;
    for (; *s; s++)
    {
        if (*s == '.')
        {
            fill(x - DIG_GAP + 1, y + DIG_H - SEG_T, SEG_T, SEG_T, on);
            x += 2;
            continue;
        }
        if (*s == '"')
        {
            fill(x - 2, y, SEG_T * 2 / 3, DIG_H / 4, on);
            fill(x + SEG_T * 2 / 3, y, SEG_T * 2 / 3, DIG_H / 4, on);
            x += DIG_H / 3;
            continue;
        }
        seg_digit(x, y, seg_bits(*s), on, off);
        x += DIG_W + DIG_GAP;
    }
    return x - x0;
}

/* ---------------------------------------------------------------- the HUD */

/* the battery, 21 x 10: its charge as a bar, red when it is nearly flat */
static void batt_icon(int x, int y, int pct)
{
    uint8_t line = pal->gray[pct <= 10 ? 70 : 46];
    fill(x, y, 19, 1, line);
    fill(x, y + 9, 19, 1, line);
    fill(x, y, 1, 10, line);
    fill(x + 18, y, 1, 10, line);
    fill(x + 19, y + 3, 2, 4, line);
    fill(x + 1, y + 1, 17, 8, pal->black);
    int w = pct <= 0 ? 0 : 1 + pct * 14 / 100;
    fill(x + 2, y + 2, w, 6, pct <= 10 ? pal->red : pal->gray[pct <= 30 ? 60 : 82]);
}

static int batt_icon_with_pct(int x, int y, int pct, int show_pct)
{
    batt_icon(x, y, pct);
    if (!show_pct) return 21;
    char b[8];
    snprintf(b, sizeof(b), "%d%%", pct);
    int tw = text_gray(&fos_font_xs, x + 24, y + 9, b, pct <= 10 ? 90 : 62, 0);
    return 24 + tw;
}

/* the focusing screen: microprism collar and split-image circle */
static void focus_screen(int cx, int cy)
{
    if (cy + 64 <= org_y || cy - 64 >= org_y + band_h) return;
    for (int a = 0; a < 360; a += 2)
    {
        int c = fos_cos(a * 65536 / 360), s = fos_sin(a * 65536 / 360);
        int x = cx + c * 62 / 4096, y = cy + s * 62 / 4096;
        fill(x, y, 1, 1, pal->gray[70]);
        x = cx + c * 28 / 4096; y = cy + s * 28 / 4096;
        fill(x, y, 1, 1, pal->white);
    }
    fill(cx - 28, cy, 57, 1, pal->white);
}

/* real single-point AF box: follows Canon's PROP_LV_AFFRAME position & size.
 * 5 selectable sizes (0..4, default 2 = M; adjusted with rear wheel in INFO mode).
 * States: idle (white), INFO adjust (yellow + directional arrows),
 * focusing (thick white), locked (green + center dot), failed (red). */
static void af_box_draw(const struct fos_hud *h, const struct fos_hud_palette *p, int max_x, int max_y)
{
    if (!h->af_show) return;
    static const uint8_t box_w[5]   = { 56, 74,  94, 118, 148 };
    static const uint8_t box_h[5]   = { 40, 54,  68,  86, 106 };
    static const uint8_t box_arm[5] = { 12, 15,  19,  23,  28 };
    int sz = h->af_size;
    if (sz < 0) sz = 0;
    if (sz > 4) sz = 4;
    int bw = box_w[sz], bh = box_h[sz], arm = box_arm[sz];
    int pad = h->af_adjust ? 14 : 10;
    int cx = h->af_x, cy = h->af_y;
    if (cx < bw / 2 + pad) cx = bw / 2 + pad;
    if (cx > max_x - bw / 2 - pad) cx = max_x - bw / 2 - pad;
    if (cy < bh / 2 + pad) cy = bh / 2 + pad;
    if (cy > max_y - bh / 2 - pad) cy = max_y - bh / 2 - pad;

    int x0 = cx - bw / 2, y0 = cy - bh / 2;
    int x1 = x0 + bw - 1, y1 = y0 + bh - 1;
    if (y1 + 16 < org_y || y0 - 16 >= org_y + band_h) return;
    int thick = (h->af_adjust || h->af_state >= 1) ? 3 : 2;
    uint8_t col = h->af_adjust ? p->yellow :
                  h->af_state == 2 ? p->green :
                  h->af_state == 3 ? p->red : p->white;
    uint8_t sh = p->black;

    /* 1px black shadow around the four corner brackets for readability over bright scenes */
    /* top-left */
    fill(x0 - 1, y0 - 1, arm + 2, thick + 2, sh);
    fill(x0 - 1, y0 - 1, thick + 2, arm + 2, sh);
    /* top-right */
    fill(x1 - arm, y0 - 1, arm + 2, thick + 2, sh);
    fill(x1 - thick, y0 - 1, thick + 2, arm + 2, sh);
    /* bottom-left */
    fill(x0 - 1, y1 - thick, arm + 2, thick + 2, sh);
    fill(x0 - 1, y1 - arm, thick + 2, arm + 2, sh);
    /* bottom-right */
    fill(x1 - arm, y1 - thick, arm + 2, thick + 2, sh);
    fill(x1 - thick, y1 - arm, thick + 2, arm + 2, sh);

    /* coloured corner brackets */
    fill(x0, y0, arm, thick, col);
    fill(x0, y0, thick, arm, col);

    fill(x1 - arm + 1, y0, arm, thick, col);
    fill(x1 - thick + 1, y0, thick, arm, col);

    fill(x0, y1 - thick + 1, arm, thick, col);
    fill(x0, y1 - arm + 1, thick, arm, col);

    fill(x1 - arm + 1, y1 - thick + 1, arm, thick, col);
    fill(x1 - thick + 1, y1 - arm + 1, thick, arm, col);

    /* center crosshair / focus-lock dot */
    if (h->af_state == 2)
    {
        fill(cx - 4, cy - 4, 9, 9, sh);
        fill(cx - 3, cy - 3, 7, 7, col);
    }
    else
    {
        fill(cx - 5, cy - 1, 11, 3, sh);
        fill(cx - 1, cy - 5, 3, 11, sh);
        fill(cx - 4, cy, 9, 1, col);
        fill(cx, cy - 4, 1, 9, col);
    }

    /* INFO AF-adjust mode: directional chevrons with shadow on all 4 sides */
    if (h->af_adjust)
    {
        for (int r = 0; r < 5; r++)
        {
            /* black 1px shadow behind each chevron row/col */
            fill(cx - r - 1, y0 - 10 + r, 2 * r + 3, 1, sh);
            fill(cx - r - 1, y1 + 10 - r, 2 * r + 3, 1, sh);
            fill(x0 - 10 + r, cy - r - 1, 1, 2 * r + 3, sh);
            fill(x1 + 10 - r, cy - r - 1, 1, 2 * r + 3, sh);
        }
        for (int r = 0; r < 5; r++)
        {
            /* up */
            fill(cx - r, y0 - 10 + r, 2 * r + 1, 1, col);
            /* down */
            fill(cx - r, y1 + 10 - r, 2 * r + 1, 1, col);
            /* left */
            fill(x0 - 10 + r, cy - r, 1, 2 * r + 1, col);
            /* right */
            fill(x1 + 10 - r, cy - r, 1, 2 * r + 1, col);
        }
    }
}

/* compact shooting mode pill: "Av" or "M" */
static int mode_badge(int x, int by, int bh, const struct fos_hud *h, const struct fos_hud_palette *p)
{
    const char *m = h->shoot_mode == 0 ? "Av" : h->shoot_mode == 1 ? "M" : "!";
    int bw = 32, py = by + (bh - 22) / 2;
    uint8_t border = h->shoot_mode < 0 ? p->red : h->lit ? p->gray[65] : p->gray[36];
    fill(x, py, bw, 1, border);
    fill(x, py + 21, bw, 1, border);
    fill(x, py, 1, 22, border);
    fill(x + bw - 1, py, 1, 22, border);
    int tw = fos_text_w(&fos_font_xs, m, 8);
    if (h->shoot_mode < 0)
        text_color(&fos_font_xs, x + (bw - tw) / 2, py + 15, m, p->red, p->dark_red, 8);
    else
        text_gray(&fos_font_xs, x + (bw - tw) / 2, py + 15, m, h->lit ? 95 : 65, 8);
    return bw;
}

/* format actual camera ISO for viewfinder readout (always shown whether Locked or Free) */
static void format_iso_val(char *buf, int size, const struct fos_hud *h)
{
    if (h->cam_iso > 0)
        snprintf(buf, size, "%d", h->cam_iso);
    else if (h->cam_iso == 0 && h->cam_iso_auto > 0)
        snprintf(buf, size, "A%d", h->cam_iso_auto);
    else if (h->cam_iso == 0)
        snprintf(buf, size, "AUTO");
    else if (h->iso > 0)
        snprintf(buf, size, "%d", h->iso);
    else
        snprintf(buf, size, "---");
}

/* format exposure compensation in 1/8 EV (e.g. "+0.7", "-1.3") without snprintf quirks */
static int format_ev(char *buf, int size, int ev8)
{
    if (size < 5) { if (size > 0) buf[0] = 0; return 0; }
    if (!ev8) { buf[0] = 0; return 0; }
    int a = ev8 < 0 ? -ev8 : ev8;
    int whole = a / 8;
    if (whole > 9) whole = 9;
    int rem = a % 8;
    int tenth = rem >= 5 ? 7 : rem >= 2 ? 3 : 0;
    buf[0] = ev8 > 0 ? '+' : '-';
    buf[1] = (char) ('0' + whole);
    buf[2] = '.';
    buf[3] = (char) ('0' + tenth);
    buf[4] = 0;
    return 1;
}

/* draw "ISO 400" (or "ISO A400") at x, returning width drawn */
static int iso_readout(int x, int base, const struct fos_hud *h, const struct fos_hud_palette *p)
{
    char val[12];
    format_iso_val(val, sizeof(val), h);
    int w = text_gray(&fos_font_xs, x, base - 5, "ISO", h->lit ? 58 : 40, 8);
    w += 4;
    if (h->iso_locked)
        w += text_gray(&fos_font_mdb, x + w, base - 3, val, h->lit ? 88 : 62, 0);
    else
        w += text_color(&fos_font_mdb, x + w, base - 3, val, h->lit ? p->yellow : p->gray[78],
                        h->lit ? p->gray[55] : p->gray[45], 0);
    return w;
}

/* top-center pill for AF adjust mode, low-battery warning, or brief viewfinder notifications */
static void hud_banner(const struct fos_hud *h, const struct fos_hud_palette *p, int view_w)
{
    if (org_y >= 40) return;
    int low_batt_msg = 0;
    const char *msg = (h->banner && h->banner[0]) ? h->banner :
                      h->af_adjust ? "AF: ARROWS MOVE / WHEEL SIZE / SET CENTER" :
                      h->low_batt ? (low_batt_msg = 1, /* i18n: xs */ T("Low battery - please power off")) : 0;
    if (!msg) return;
    int track = 16;
    for (const unsigned char *s = (const unsigned char *) msg; *s; s++)
        if (*s >= 0x80) { track = 0; break; }
    int tw = fos_text_w(&fos_font_xs, msg, track);
    int pw = tw + 24;
    if (pw > view_w - 24) pw = view_w - 24;
    int px = (view_w - pw) / 2, py = 12, ph = 24;
    uint8_t border = low_batt_msg ? p->red : h->af_adjust ? p->yellow : p->gray[50];
    fill(px, py, pw, ph, p->black);
    fill(px, py, pw, 1, border);
    fill(px, py + ph - 1, pw, 1, border);
    fill(px, py, 1, ph, border);
    fill(px + pw - 1, py, 1, ph, border);
    if (low_batt_msg || h->af_adjust)
        text_color(&fos_font_xs, px + (pw - tw) / 2, py + 16, msg, p->yellow, p->gray[55], track);
    else
        text_gray(&fos_font_xs, px + (pw - tw) / 2, py + 16, msg, 92, track);
}

/* Panasonic Lumix-style viewfinder Quick Menu (SET button): 7 compact tiles
 * placed cleanly above the bottom bar and left of Classic's aperture strip. */
#define QM_X   12
#define QM_Y   354
#define QM_W   636
#define QM_H   74
#define QM_N   7

static void qmenu_draw(const struct fos_hud *h, const struct fos_hud_palette *p)
{
    if (!h->qmenu) return;
    if (QM_Y + QM_H <= org_y || QM_Y >= org_y + band_h) return;

    /* outer container */
    fill(QM_X, QM_Y, QM_W, QM_H, p->black);
    fill(QM_X, QM_Y, QM_W, 1, p->gray[45]);
    fill(QM_X, QM_Y + QM_H - 1, QM_W, 1, p->gray[35]);
    fill(QM_X, QM_Y, 1, QM_H, p->gray[35]);
    fill(QM_X + QM_W - 1, QM_Y, 1, QM_H, p->gray[35]);

    /* header strip */
    text_color(&fos_font_xs, QM_X + 8, QM_Y + 14, "Q.MENU", p->yellow, p->gray[55], 16);
    const char *hint = "<> SELECT   ^v/WHEEL CHANGE   SET CLOSE";
    int hw = fos_text_w(&fos_font_xs, hint, 10);
    text_gray(&fos_font_xs, QM_X + QM_W - 8 - hw, QM_Y + 14, hint, 62, 10);
    fill(QM_X + 1, QM_Y + 18, QM_W - 2, 1, p->gray[22]);

    static const char *const lbls[QM_N] = { "MODE", "EV", "METER", "ISO", "FOCUS", "HUD", "ESIM" };
    static const char *const m_vals[4]  = { "EVAL", "PART", "SPOT", "CENT" };
    static const char *const i_vals[3]  = { "FREE", "LOCK", "AUTO" };
    static const char *const f_vals[3]  = { "AF",   "MF",   "AF+MF" };
    static const char *const h_vals[4]  = { "CLSC", "MIN",  "RNGF", "CLN"  };

    char vbuf[16];
    int sel = h->qmenu_sel;
    if (sel < 0) sel = 0;
    if (sel >= QM_N) sel = QM_N - 1;
    int tw = 86, gap = 4, ty = QM_Y + 22, th = 48;
    int x0 = QM_X + (QM_W - (QM_N * tw + (QM_N - 1) * gap)) / 2;

    for (int i = 0; i < QM_N; i++)
    {
        int tx = x0 + i * (tw + gap);
        int on = (i == sel);
        fill(tx, ty, tw, th, on ? p->gray[14] : p->black);
        uint8_t bd = on ? p->yellow : p->gray[28];
        fill(tx, ty, tw, on ? 2 : 1, bd);
        fill(tx, ty + th - (on ? 2 : 1), tw, on ? 2 : 1, bd);
        fill(tx, ty, on ? 2 : 1, th, bd);
        fill(tx + tw - (on ? 2 : 1), ty, on ? 2 : 1, th, bd);

        const char *val = "";
        switch (i)
        {
            case 0: val = h->shoot_mode == 1 ? "M" : h->shoot_mode == 0 ? "Av" : "!"; break;
            case 1:
                if (h->shoot_mode == 1) val = "--";
                else if (format_ev(vbuf, sizeof(vbuf), h->ae_ev8)) val = vbuf;
                else val = "0.0";
                break;
            case 2: val = m_vals[h->metering >= 0 && h->metering < 4 ? h->metering : 0]; break;
            case 3: val = i_vals[h->iso_mode >= 0 && h->iso_mode < 3 ? h->iso_mode : 0]; break;
            case 4: val = f_vals[h->focus_mode >= 0 && h->focus_mode < 3 ? h->focus_mode : 0]; break;
            case 5: val = h_vals[h->style >= 0 && h->style < 4 ? h->style : 0]; break;
            case 6: val = h->expsim ? "ON" : "OFF"; break;
        }

        int lw = fos_text_w(&fos_font_xs, lbls[i], 10);
        if (on)
            text_color(&fos_font_xs, tx + (tw - lw) / 2, ty + 16, lbls[i], p->yellow, p->gray[55], 10);
        else
            text_gray(&fos_font_xs, tx + (tw - lw) / 2, ty + 16, lbls[i], 58, 10);

        const struct fos_font *vf = fos_text_w(&fos_font_mdb, val, 0) <= tw - 8 ? &fos_font_mdb : &fos_font_sm;
        int vw = fos_text_w(vf, val, 0);
        if (on)
            text_color(vf, tx + (tw - vw) / 2, ty + 39, val, p->white, p->gray[60], 0);
        else
            text_gray(vf, tx + (tw - vw) / 2, ty + 39, val, 84, 0);
    }
}

/* minimal M-Film overlay when no film roll is loaded (keeps Canon UI completely replaced) */
static void hud_no_roll(const struct fos_hud *h, const struct fos_hud_palette *p)
{
    int by = H - 40;
    if (org_y + band_h > by)
    {
        fill(0, by, W, 40, p->black);
        fill(0, by, W, 1, p->gray[24]);
        int x = 14;
        if (h->batt >= 0) x += batt_icon_with_pct(x, by + 15, h->batt, h->batt_pct) + 9;
        x += mode_badge(x, by, 40, h, p) + 14;
        iso_readout(x, by + 30, h, p);
        const char *msg = "NO FILM LOADED  -  PRESS MENU";
        int mw = fos_text_w(&fos_font_xs, msg, 24);
        text_gray(&fos_font_xs, W - 16 - mw, by + 24, msg, 75, 24);
    }
    if (h->focus_screen) focus_screen(W / 2, H / 2);
    af_box_draw(h, p, W, H - 40);
    hud_banner(h, p, W);
    qmenu_draw(h, p);
}

/* the frame counter at x: "12" and "/36", or End blinking; returns its width */
static int counter(int x, int ty, int base, const struct fos_hud *h, int lit)
{
    if (h->finished)
        return seg_text(x, ty, h->blink ? "End" : "   ", 1);
    char n[8];
    snprintf(n, sizeof(n), "%d", h->frame);
    int w = seg_text(x, ty, n, lit);
    snprintf(n, sizeof(n), "/%d", h->exposures);
    return w + 2 + text_gray(&fos_font_sm, x + w + 2, base - 2, n, lit ? 55 : 28, 0);
}

/* the meter along a line from x0 to x1: two stops under to two over, in
 * thirds, the needle where the light is against the aperture set */
static void meter_line(int x0, int x1, int y, const struct fos_hud *h)
{
    int mc = (x0 + x1) / 2, step = (x1 - x0) / 12;
    fill(mc - 6 * step, y, 12 * step + 1, 1, pal->gray[30]);
    for (int t = -6; t <= 6; t++)
    {
        int big = t % 3 == 0;
        fill(mc + t * step, y - (big ? 5 : 2), t == 0 ? 2 : 1, big ? 11 : 5, pal->gray[t == 0 ? 80 : big ? 50 : 28]);
    }
    if (!h->lit || !h->meter) return;
    int thirds = h->want - h->fstop;                /* + : more light than the aperture set wants */
    int out = thirds > 6 || thirds < -6;
    thirds = thirds > 6 ? 6 : thirds < -6 ? -6 : thirds;
    if (out && !h->blink) return;
    int x = mc + thirds * step;
    for (int r = 0; r < 8; r++)
        fill(x - (7 - r) / 2, y - 14 + r, 8 - r, 1, pal->red);
}

/* the styles' places on the screen: what each draws on, for fos_hud_spans */
#define MIN_W    472                    /* the minimal readout, bottom right (fits batt %, mode, meter, f, ISO, frame) */
#define MIN_H    40
#define MBOX_X   (W / 2 - 64)           /* the focusing screen on a view with no strips */
#define MBOX_Y   (H / 2 - 64)
#define RF_BAR   40                     /* the rangefinder's bar along the bottom */
#define RF_X0    56                     /* its bright frame */
#define RF_X1    (W - 56)
#define RF_Y0    36
#define RF_Y1    (H - RF_BAR - 24)
#define RF_ARM   44
#define RF_PW    64                     /* the rangefinder patch */
#define RF_PH    44
#define CLEAN_W  340                    /* the clean viewfinder's temporary readout, bottom right */

void fos_hud_draw(uint8_t *vram, int pitch, const struct fos_hud *h, const struct fos_hud_palette *p)
{
    fos_hud_draw_rows(vram, pitch, 0, H, h, p);
}

/* the parts of screen row y the HUD draws on, as x0, x1 pairs: for the
 * classic one the focusing screen's box and the LED bar.
 * Returns how many numbers it put in x: 0, 2 or 4. fos_hud_clear wipes
 * these, and a camera that puts the HUD together off-screen copies them. */
int fos_hud_spans(int style, int y, int x[4])
{
    int n = 0;
    switch (style)
    {
        case FOS_HUD_MINIMAL:
            if (y >= H - MIN_H) { x[n++] = W - MIN_W; x[n++] = W; }
            else if (y >= MBOX_Y && y < MBOX_Y + BOX_N) { x[n++] = MBOX_X; x[n++] = MBOX_X + BOX_N; }
            return n;
        case FOS_HUD_RANGE:
            if (y >= H - RF_BAR) { x[n++] = 0; x[n++] = W; }
            else if ((y >= RF_Y0 && y < RF_Y0 + RF_ARM) || (y >= RF_Y1 - RF_ARM && y < RF_Y1))
            {
                x[n++] = RF_X0; x[n++] = RF_X0 + RF_ARM;
                x[n++] = RF_X1 - RF_ARM; x[n++] = RF_X1;
            }
            else if (y >= (RF_Y0 + RF_Y1 - RF_PH) / 2 && y < (RF_Y0 + RF_Y1 + RF_PH) / 2)
            {
                x[n++] = (W - RF_PW) / 2; x[n++] = (W + RF_PW) / 2;
            }
            return n;
        case FOS_HUD_CLEAN:
            if (y >= H - MIN_H) { x[n++] = W - CLEAN_W; x[n++] = W; }
            return n;
    }
    if (y >= VIEW_H) { x[0] = 0; x[1] = W; return 2; }
    if (y >= BOX_Y && y < BOX_Y + BOX_N) { x[n++] = BOX_X; x[n++] = BOX_X + BOX_N; }
    return n;
}

/* the classic one: an SLR's finder, read along the bottom. Until 0.3 an aperture scale with the
 * meter's needle stood down the right side too: it covered that part of the picture, so the frame
 * looked narrower than the one taken. The needle is on the bar now, as in the other finders: the
 * light against the aperture set, two stops either way. */
static void hud_classic(const struct fos_hud *h, const struct fos_hud_palette *p)
{
    uint8_t bg = p->black;
    char label[12];


    /* the LED strip */
    int by = VIEW_H;
    if (org_y + band_h > by)
    {
        fill(0, by, W, BAR_H, bg);
        fill(0, by, W, 1, p->gray[18]);
        int ty = by + (BAR_H - DIG_H) / 2 + 1;
        int base = ty + DIG_H;

        /* mode badge ("Av" / "M") */
        mode_badge(12, by, BAR_H, h, p);

        /* wind reminder, or exposure compensation in Av mode */
        if (h->need_wind)
            text_led(&fos_font_mdb, 52, base - 3, "WIND", h->blink, 16);
        else if (h->shoot_mode == 0 && format_ev(label, sizeof(label), h->ae_ev8))
            text_gray(&fos_font_xs, 52, base - 5, label, h->lit ? 85 : 55, 0);

        /* shutter speed: 1/125 shows as 125, slow speeds keep their seconds mark */
        seg_text(114, ty, h->shutter, h->lit);

        /* aperture */
        text_gray(&fos_font_xs, 214, base - 4, "f", h->lit ? 70 : 30, 0);
        fos_format_fstop(label, sizeof(label), h->fstop);
        seg_text(225, ty, label, h->lit);

        /* ISO readout (always visible whether Locked or Free) */
        iso_readout(294, base, h, p);

        /* meter on dot */
        for (int r = -5; r <= 5; r++)
        {
            int w2 = fos_isqrt(25 - r * r);
            fill(394 - w2, by + BAR_H / 2 + r, 2 * w2 + 1, 1, h->lit ? p->red : p->gray[9]);
        }

        /* the frame counter, END at the end */
        int x = 412;
        x += counter(x, ty, base, h, h->lit || h->finished);

        /* the battery in the corner (with optional %), and beside it which film, quietly */
        int right = W - 16;
        if (h->batt >= 0)
        {
            if (h->batt_pct)
            {
                snprintf(label, sizeof(label), "%d%%", h->batt);
                int tw = fos_text_w(&fos_font_xs, label, 0);
                right -= tw;
                text_gray(&fos_font_xs, right, base - 6, label, h->batt <= 10 ? 90 : 62, 0);
                right -= 4;
            }
            right -= 21;
            batt_icon(right, by + (BAR_H - 10) / 2 + 1, h->batt);
            right -= 10;
        }
        if (h->film)
        {
            int max_w = right - (x + 10);
            int w = fos_text_w(&fos_font_xs, h->film, 24);
            if (w <= max_w)
                text_gray(&fos_font_xs, right - w, base - 6, h->film, 42, 24);
            else if (max_w > 48)
            {
                char short_f[18];
                fos_copy(short_f, sizeof(short_f), h->film, 12);
                w = fos_text_w(&fos_font_xs, short_f, 16);
                if (w <= max_w)
                    text_gray(&fos_font_xs, right - w, base - 6, short_f, 42, 16);
            }
        }
    }

    if (h->focus_screen) focus_screen(W / 2, VIEW_H / 2);
    af_box_draw(h, p, W, VIEW_H);
    hud_banner(h, p, W);
    qmenu_draw(h, p);
}

/* the minimal one: the view to its edges, and in the corner the mode, meter,
 * aperture, ISO and the frame */
static void hud_minimal(const struct fos_hud *h, const struct fos_hud_palette *p)
{
    int x0 = W - MIN_W, by = H - MIN_H;
    if (org_y + band_h > by)
    {
        fill(x0, by, MIN_W, MIN_H, p->black);
        fill(x0, by, MIN_W, 1, p->gray[18]);
        fill(x0, by, 1, MIN_H, p->gray[18]);
        int ty = by + (MIN_H - DIG_H) / 2 + 1, base = ty + DIG_H;
        char label[12];
        int x = x0 + 10;
        if (h->batt >= 0) x += batt_icon_with_pct(x, by + 15, h->batt, h->batt_pct) + 7;
        x += mode_badge(x, by, MIN_H, h, p) + 10;
        if (h->need_wind)
            text_led(&fos_font_mdb, x, base - 3, "WIND", h->blink, 12);
        else
            meter_line(x, x + 54, by + 24, h);
        x += 64;
        text_gray(&fos_font_xs, x, base - 4, "f", h->lit ? 70 : 30, 0);
        fos_format_fstop(label, sizeof(label), h->fstop);
        seg_text(x + 11, ty, label, h->lit);
        x += 78;
        iso_readout(x, base, h, p);
        counter(W - 96, ty, base, h, 1);
    }
    if (h->focus_screen) focus_screen(W / 2, H / 2);
    af_box_draw(h, p, W, H - MIN_H);
    hud_banner(h, p, W);
    qmenu_draw(h, p);
}

/* the rangefinder's: bright frame lines around the picture, the patch in
 * the middle, and a bar below with shutter, aperture, ISO, meter and frame */
static void hud_range(const struct fos_hud *h, const struct fos_hud_palette *p)
{
    /* the frame's corners */
    for (int c = 0; c < 4; c++)
    {
        int right = c & 1, low = c >> 1;
        int hx = right ? RF_X1 - RF_ARM : RF_X0, hy = low ? RF_Y1 - 2 : RF_Y0;
        int vx = right ? RF_X1 - 2 : RF_X0, vy = low ? RF_Y1 - RF_ARM : RF_Y0;
        fill(hx, hy, RF_ARM, 2, p->white);
        fill(vx, vy, 2, RF_ARM, p->white);
    }
    if (h->focus_screen)
    {
        int px = (W - RF_PW) / 2, py = (RF_Y0 + RF_Y1 - RF_PH) / 2;
        fill(px, py, RF_PW, 1, p->gray[80]);
        fill(px, py + RF_PH - 1, RF_PW, 1, p->gray[80]);
        fill(px, py, 1, RF_PH, p->gray[80]);
        fill(px + RF_PW - 1, py, 1, RF_PH, p->gray[80]);
    }

    int by = H - RF_BAR;
    if (org_y + band_h > by)
    {
        fill(0, by, W, RF_BAR, p->black);
        fill(0, by, W, 1, p->gray[18]);
        int ty = by + (RF_BAR - DIG_H) / 2 + 1, base = ty + DIG_H;
        char label[12];
        int x = 12;
        if (h->batt >= 0)
        {
            if (h->batt_pct)
            {
                batt_icon(x + 4, by + 6, h->batt);
                snprintf(label, sizeof(label), "%d%%", h->batt);
                int tw = fos_text_w(&fos_font_xs, label, 0);
                text_gray(&fos_font_xs, x + (30 - tw) / 2, by + 32, label, h->batt <= 10 ? 90 : 62, 0);
                x += 34;
            }
            else
            {
                batt_icon(x, by + 15, h->batt);
                x += 28;
            }
        }
        x += mode_badge(x, by, RF_BAR, h, p) + 10;
        seg_text(x, ty, h->shutter, h->lit);
        text_gray(&fos_font_xs, 178, base - 4, "f", h->lit ? 70 : 30, 0);
        fos_format_fstop(label, sizeof(label), h->fstop);
        seg_text(189, ty, label, h->lit);
        iso_readout(262, base, h, p);
        meter_line(362, 482, by + 24, h);
        int cw = counter(498, ty, base, h, 1);
        /* the film, or the wind reminder in its place */
        if (h->need_wind)
            text_led(&fos_font_mdb, W - 82, base - 3, "WIND", h->blink, 16);
        else if (h->film)
        {
            int w = fos_text_w(&fos_font_xs, h->film, 24);
            if (W - 14 - w > 498 + cw + 10)
                text_gray(&fos_font_xs, W - 14 - w, base - 6, h->film, 42, 24);
        }
    }
    af_box_draw(h, p, W, H - RF_BAR);
    hud_banner(h, p, W);
    qmenu_draw(h, p);
}

/* the clean one: LiveView alone (with single-point AF box), and the readout
 * in the corner when shooting, adjusting parameters, winding or at the end */
static void hud_clean(const struct fos_hud *h, const struct fos_hud_palette *p)
{
    int x0 = W - CLEAN_W, by = H - MIN_H;
    static int up;
    const int whole = band_h == H;
    if (org_y + band_h > by)
    {
        if (h->flash || h->need_wind || h->finished || h->af_adjust)
        {
            if (whole) up = 1;
            fill(x0, by, CLEAN_W, MIN_H, p->black);
            fill(x0, by, CLEAN_W, 1, p->gray[18]);
            fill(x0, by, 1, MIN_H, p->gray[18]);
            int ty = by + (MIN_H - DIG_H) / 2 + 1, base = ty + DIG_H;
            int x = x0 + 10;
            if (h->batt >= 0) x += batt_icon_with_pct(x, by + 15, h->batt, h->batt_pct) + 7;
            x += mode_badge(x, by, MIN_H, h, p) + 10;
            iso_readout(x, base, h, p);
            if (h->need_wind && !h->flash)
                text_led(&fos_font_mdb, W - 82, base - 3, "WIND", h->blink, 16);
            else
                counter(W - 96, ty, base, h, 1);
        }
        else
        {
            if (up || !whole) fill(x0, by, CLEAN_W, MIN_H, p->clear);
            if (whole) up = 0;
        }
    }
    af_box_draw(h, p, W, H - MIN_H);
    hud_banner(h, p, W);
    qmenu_draw(h, p);
}

void fos_hud_draw_rows(uint8_t *buf, int pitch, int y0, int rows, const struct fos_hud *h, const struct fos_hud_palette *p)
{
    band(buf, pitch, y0, rows, p);
    if (h->no_roll)
    {
        hud_no_roll(h, p);
        band(vr, vp, 0, H, p);
        return;
    }
    switch (h->style)
    {
        case FOS_HUD_MINIMAL: hud_minimal(h, p); break;
        case FOS_HUD_RANGE:   hud_range(h, p); break;
        case FOS_HUD_CLEAN:   hud_clean(h, p); break;
        default:              hud_classic(h, p); break;
    }
    band(vr, vp, 0, H, p);
}

/* make what a style draws on transparent again, so LiveView shows through */
void fos_hud_clear(uint8_t *vram, int pitch, int style, const struct fos_hud_palette *p)
{
    (void) style;
    band(vram, pitch, 0, H, p);
    fill(0, 0, W, H, p->clear);
}

/* ---------------------------------------------------------------- the top plate */

/* not on the EOS M / EOS M2: no optical viewfinder to shoot through, and boot
 * memory is short (MEMORY.md) */
#if !defined(CONFIG_EOSM) && !defined(CONFIG_EOSM2)

/* What a DSLR shows when you shoot through the viewfinder and the screen
 * on the back is Canon's settings display: a film camera's top plate in
 * its place, lit like the HUD's LEDs. Shutter, aperture and the frame
 * counter in big red digits, the meter's needle on a scale of stops, the
 * film and its speed. */
void fos_hud_plate(uint8_t *vram, int pitch, const struct fos_hud *h, const struct fos_hud_palette *p)
{
    fos_hud_plate_rows(vram, pitch, 0, H, h, p);
}

void fos_hud_plate_rows(uint8_t *buf, int pitch, int y0, int rows, const struct fos_hud *h, const struct fos_hud_palette *p)
{
    band(buf, pitch, y0, rows, p);
    char b[24];
    fill(0, 0, W, H, p->black);

    /* the maker's plate: name, and the film loaded */
    int nx = 28 + text_gray(&fos_font_sm, 28, 40, "M" "\x80" "FILM", 46, 40);
    if (h->batt >= 0)
    {
        batt_icon(nx + 20, 29, h->batt);
        if (h->batt_exact)
        {
            snprintf(b, sizeof(b), "%d%%", h->batt);
            text_gray(&fos_font_xs, nx + 48, 39, b, h->batt <= 10 ? 80 : 46, 16);
        }
    }
    if (h->film)
    {
        int w = fos_text_w(&fos_font_lg, h->film, 0);
        text_gray(&fos_font_lg, W - 28 - w, 46, h->film, 100, 0);
    }
    if (h->iso)
    {
        snprintf(b, sizeof(b), "ISO %d", h->iso);
        int w = fos_text_w(&fos_font_sm, b, 24);
        text_gray(&fos_font_sm, W - 28 - w, 74, b, 55, 24);
    }
    fill(28, 92, W - 56, 1, p->gray[18]);

    /* three windows: shutter, aperture, frames */
    static const char *const names[3] = { "SHUTTER", "APERTURE", "FRAME" };
    const int col[3] = { 28, 268, 488 };
    for (int i = 0; i < 3; i++)
        text_gray(&fos_font_xs, col[i], 132, names[i], 40, 48);
    seg_size(36, 64, 7, 12);
    int ty = 150;
    seg_text(col[0], ty, h->shutter, h->lit);
    fos_format_fstop(b, sizeof(b), h->fstop);
    int w = seg_text(col[1] + 22, ty, b, h->lit);
    text_gray(&fos_font_md, col[1], ty + 62, "f", h->lit ? 70 : 30, 0);
    (void) w;
    if (h->finished)
        seg_text(col[2], ty, h->blink ? "End" : "   ", 1);
    else
    {
        snprintf(b, sizeof(b), "%d", h->frame);
        int fw = seg_text(col[2], ty, b, 1);
        snprintf(b, sizeof(b), "/%d", h->exposures);
        text_gray(&fos_font_md, col[2] + fw + 4, ty + 62, b, 55, 0);
    }
    seg_size(15, 26, 3, 6);

    /* the meter: -2 .. +2 stops in thirds, the needle where the light is */
    int my = 286, mx0 = 120, mx1 = W - 120, mc = (mx0 + mx1) / 2, step = (mx1 - mx0) / 12;
    fill(mx0, my, mx1 - mx0, 1, p->gray[30]);
    for (int t = -6; t <= 6; t++)
    {
        int x = mc + t * step, big = t % 3 == 0;
        fill(x, my - (big ? 10 : 5), t == 0 ? 3 : 1, big ? 20 : 10, p->gray[t == 0 ? 70 : big ? 45 : 25]);
        if (big && t)
        {
            snprintf(b, sizeof(b), "%+d", t / 3);
            int tw = fos_text_w(&fos_font_xs, b, 0);
            text_gray(&fos_font_xs, x - tw / 2, my + 30, b, 40, 0);
        }
    }
    text_gray(&fos_font_xs, mx0 - 70, my + 5, "UNDER", 30, 24);
    text_gray(&fos_font_xs, mx1 + 16, my + 5, "OVER", 30, 24);
    if (h->lit && h->meter)
    {
        int thirds = h->want - h->fstop;            /* + : brighter than the aperture set wants (over) */
        int out = thirds > 6 || thirds < -6;
        thirds = thirds > 6 ? 6 : thirds < -6 ? -6 : thirds;
        if (!out || h->blink)
        {
            int x = mc + thirds * step;
            for (int r = 0; r < 14; r++)
                fill(x - (14 - r) / 2, my - 26 + r, 14 - r + 1, 1, p->red);
        }
    }

    /* the frames left, like the marks on a film counter */
    int n = h->exposures > 0 ? h->exposures : 36, done = h->finished ? n : h->frame - 1;
    int fx = 28, fw = (W - 56) / n;
    for (int i = 0; i < n; i++)
        fill(fx + i * fw, 364, fw - 3 > 1 ? fw - 3 : 1, 10, i < done ? p->gray[60] : i == done ? p->red : p->gray[14]);
    if (h->need_wind)
        text_led(&fos_font_mdb, 28, 420, "WIND ON", h->blink, 24);

    /* the way back to the film OS */
    const char *hint = FOS_KEY_TRASH "  Home     PLAY  Prints";
    int hw = fos_text_w(&fos_font_xs, hint, 24);
    text_gray(&fos_font_xs, W - 28 - hw, H - 22, hint, 36, 24);
    band(vr, vp, 0, H, p);
}

/* the plate off: Canon's screen shows again */
void fos_hud_plate_clear(uint8_t *vram, int pitch, const struct fos_hud_palette *p)
{
    band(vram, pitch, 0, H, p);
    fill(0, 0, W, H, p->clear);
}
#endif
