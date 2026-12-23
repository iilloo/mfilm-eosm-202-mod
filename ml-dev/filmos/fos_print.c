/* fos_print: reading a print (the BMP the darkroom writes, fos_dev.c).
 *
 * Kept apart from the darkroom so every build can show prints: the shelf's
 * sample of each film is one, also in builds made --no-darkroom.
 */

#include "fos.h"
#include "fos_dev.h"
#include <math.h>
#include <string.h>

uint8_t fos_bmp_head[FOS_BMP_PIXELS];

static int u16le(const uint8_t *p) { return p[0] | p[1] << 8; }
static unsigned u32le(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned) p[3] << 24; }

static int is_print(const uint8_t *h)
{
    return h[0] == 'B' && h[1] == 'M' && u32le(h + 10) == FOS_BMP_PIXELS && u32le(h + 18) == FOS_PRINT_W
        && !memcmp(h + FOS_BMP_META, "FOP2", 4);
}

/* ---------------------------------------------------------------- whole files */

/* The darkroom's files are written under their own names from the first
 * byte: a power cut while developing (the battery running out, #266) leaves
 * one empty or short. These tell a whole one by its size and its first (for
 * a JPEG, also its last) bytes, so such a frame is developed again. */

int fos_print_whole(const char *path)
{
    if (fos_port_size(path) != FOS_BMP_SIZE) return 0;
    void *f = fos_port_open(path, 0);
    if (!f) return 0;
    uint8_t *h = fos_bmp_head;
    int ok = fos_port_read(f, h, FOS_BMP_PIXELS) == FOS_BMP_PIXELS && is_print(h) && u32le(h + 2) == FOS_BMP_SIZE;
    fos_port_close(f);
    return ok;
}

int fos_zoom_whole(const char *path)
{
    struct fos_zoom z;
    if (!fos_zoom_open(path, &z)) return 0;
    fos_zoom_close(&z);
    return 1;
}

int fos_jpeg_whole(const char *path)
{
    int size = fos_port_size(path);
    if (size < 4) return 0;
    void *f = fos_port_open(path, 0);
    if (!f) return 0;
    uint8_t a[2], b[2];
    int ok = fos_port_read(f, a, 2) == 2 && a[0] == 0xFF && a[1] == 0xD8
          && fos_port_seek(f, size - 2) >= 0 && fos_port_read(f, b, 2) == 2 && b[0] == 0xFF && b[1] == 0xD9;
    fos_port_close(f);
    return ok;
}

int fos_print_thumb(const char *path, uint8_t *thumb)
{
    void *f = fos_port_open(path, 0);
    if (!f) return 0;
    uint8_t *h = fos_bmp_head;
    int ok = fos_port_read(f, h, FOS_BMP_PIXELS) == FOS_BMP_PIXELS && is_print(h)
          && fos_port_seek(f, FOS_BMP_THUMB) >= 0 && fos_port_read(f, thumb, FOS_THUMB_SIZE) == FOS_THUMB_SIZE;
    fos_port_close(f);
    return ok;
}

int fos_print_load(const char *path, struct fos_print *p)
{
    memset(p, 0, sizeof(*p));
    void *f = fos_port_open(path, 0);
    if (!f) return 0;
    uint8_t *h = fos_bmp_head;
    int ok = fos_port_read(f, h, FOS_BMP_PIXELS) == FOS_BMP_PIXELS && is_print(h);
    if (ok)
    {
        const uint8_t *m = h + FOS_BMP_META;
        p->film = m[4];
        p->frame = u16le(m + 6);
        memcpy(p->when, m + 8, 19);
        memcpy(p->fstop, m + 28, 7);
        p->x0 = u16le(m + 36);
        p->w = u16le(m + 38);
        if (!p->w || p->x0 + p->w > FOS_PRINT_W) p->x0 = 0, p->w = FOS_PRINT_W;
        for (int i = 0; i < FOS_PRINT_COLOURS; i++)
        {
            const uint8_t *q = h + FOS_BMP_PAL + 4 * (i + 1);
            p->pal[i][0] = q[2]; p->pal[i][1] = q[1]; p->pal[i][2] = q[0];
        }
        p->px = fos_port_alloc(FOS_PRINT_W * FOS_PRINT_H);
        ok = p->px && fos_port_read(f, p->px, FOS_PRINT_W * FOS_PRINT_H) == FOS_PRINT_W * FOS_PRINT_H;
    }
    fos_port_close(f);
    if (!ok) fos_print_free(p);
    return ok;
}

void fos_print_free(struct fos_print *p)
{
    fos_port_free(p->px);
    p->px = 0;
}

/* ---------------------------------------------------------------- zoom files */

int fos_zoom_open(const char *path, struct fos_zoom *z)
{
    uint8_t h[FOS_ZOOM_HEAD];
    memset(z, 0, sizeof(*z));
    z->f = fos_port_open(path, 0);
    if (!z->f) return 0;
    if (fos_port_read(z->f, h, FOS_ZOOM_HEAD) == FOS_ZOOM_HEAD && !memcmp(h, "FOZ1", 4))
    {
        z->w = u16le(h + 4);
        z->h = u16le(h + 6);
    }
    /* and all its rows: one cut short (#266) is no zoom file */
    if (z->w < 16 || z->h < 16 || fos_port_size(path) != FOS_ZOOM_HEAD + z->w * z->h) fos_zoom_close(z);
    return z->f != 0;
}

int fos_zoom_read(struct fos_zoom *z, int x, int y, int step, uint8_t *out, int pitch, int ow, int oh, uint8_t *rows)
{
    if (!z->f || step < 1 || x < 0 || y < 0 || x + ow * step > z->w + step - 1 || y + oh * step > z->h + step - 1) return 0;
    int nrows = oh * step;
    if (y + nrows > z->h) nrows = z->h - y;
    if (fos_port_seek(z->f, FOS_ZOOM_HEAD + y * z->w) < 0) return 0;
    if (fos_port_read(z->f, rows, nrows * z->w) != nrows * z->w) return 0;
    for (int j = 0; j < oh; j++)
    {
        int ry = j * step;
        const uint8_t *s = rows + (ry < nrows ? ry : nrows - 1) * z->w + x;
        uint8_t *o = out + j * pitch;
        if (step == 1) memcpy(o, s, ow);
        else
            for (int i = 0; i < ow; i++)
            {
                int sx = i * step;
                o[i] = s[x + sx < z->w ? sx : z->w - 1 - x];
            }
    }
    return 1;
}

void fos_zoom_close(struct fos_zoom *z)
{
    if (z->f) fos_port_close(z->f);
    z->f = 0;
}

/* Fast undeveloped-frame preview from Canon CR2 IFD2 (uncompressed 16-bit
 * linear RGB, 660x441 on EOS M) scaled to 720x480 with a 240-colour uniform
 * 6x6x6 RGB + 24-step greyscale palette and 2x2 Bayer dithering. */
/* Full 12-bit linear -> 8-bit sRGB transfer LUT (IFD2 RGB is 16-bit linear with
 * black level ~2048 and 12-bit dynamic range above black; converting directly
 * from 12-bit linear before gamma eliminates shadow posterization). */
static uint8_t cr2_srgb12_lut[4096];

/* Precomputed quantization LUTs (offset +32 covers [-32, 287] with zero divisions
 * and zero clamp branches on ARM946E-S, which has no hardware divide instruction). */
static uint8_t cr2_q5_r[320], cr2_q5_g[320], cr2_q5_b[320], cr2_q23[320];
static int cr2_quant_ready;

static void cr2_quant_init(void)
{
    if (cr2_quant_ready) return;
    for (int i = 0; i < 4096; i++)
    {
        float x = (float) i / 4095.0f;
        float s = (x <= 0.0031308f) ? (12.92f * x) : (1.055f * powf(x, 1.0f / 2.4f) - 0.055f);
        int v = (int) (s * 255.0f + 0.5f);
        if (v < 0) v = 0; else if (v > 255) v = 255;
        cr2_srgb12_lut[i] = (uint8_t) v;
    }
    for (int i = 0; i < 320; i++)
    {
        int v = i - 32;
        int q5 = v <= 0 ? 0 : (v >= 255 ? 5 : ((v * 5 + 127) / 255));
        int q23 = v <= 0 ? 0 : (v >= 255 ? 23 : ((v * 23 + 127) / 255));
        cr2_q5_r[i] = (uint8_t) (q5 * 36);
        cr2_q5_g[i] = (uint8_t) (q5 * 6);
        cr2_q5_b[i] = (uint8_t) q5;
        cr2_q23[i] = (uint8_t) (217 + q23);
    }
    cr2_quant_ready = 1;
}

static uint8_t cr2_lin12_srgb(int raw)
{
    int v = raw - 2048;
    if (v <= 0) return 0;
    if (v >= 4095) return 255;
    return cr2_srgb12_lut[v];
}

static uint8_t cr2_quant(int r, int g, int b, int x, int y)
{
    static const int8_t bayer4[16] = {
        -22,   1, -16,   7,
         13, -10,  19,  -4,
        -13,  10, -19,   4,
         22,  -1,  16,  -7,
    };
    int d = bayer4[((y & 3) << 2) | (x & 3)];
    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    if (mx - mn <= 14)
    {
        int l = (r * 77 + g * 150 + b * 29) >> 8;
        return cr2_q23[l + (d >> 2) + 32];
    }
    return (uint8_t) (1 + cr2_q5_r[r + d + 32] + cr2_q5_g[g + d + 32] + cr2_q5_b[b + d + 32]);
}

static void cr2_build_palette(uint8_t pal[FOS_PRINT_COLOURS][3])
{
    int pi = 0;
    for (int r = 0; r < 6; r++)
        for (int g = 0; g < 6; g++)
            for (int b = 0; b < 6; b++)
            {
                pal[pi][0] = (uint8_t) (r * 51);
                pal[pi][1] = (uint8_t) (g * 51);
                pal[pi][2] = (uint8_t) (b * 51);
                pi++;
            }
    for (int g = 0; g < 24; g++)
    {
        uint8_t v = (uint8_t) (g * 255 / 23);
        pal[pi][0] = pal[pi][1] = pal[pi][2] = v;
        pi++;
    }
    while (pi < FOS_PRINT_COLOURS)
    {
        pal[pi][0] = pal[pi][1] = pal[pi][2] = 0;
        pi++;
    }
}

static int cr2_parse_ifd(void *f, uint8_t *ifdbuf, int *orient_out,
                         int *w_out, int *h_out,
                         unsigned *strip_off_out, unsigned *strip_len_out)
{
    uint8_t hdr[16];
    if (fos_port_read(f, hdr, 16) != 16 || hdr[0] != 'I' || hdr[1] != 'I' || u16le(hdr + 2) != 42)
        return 0;

    unsigned ifd = u32le(hdr + 4);
    int orient = 1;
    int w = 0, h = 0, comp = 0, photo = 0;
    unsigned strip_off = 0, strip_len = 0;

    for (int idx = 0; idx < 3 && ifd; idx++)
    {
        uint8_t cntb[2];
        if (fos_port_seek(f, (int) ifd) < 0 || fos_port_read(f, cntb, 2) != 2) { ifd = 0; break; }
        int n = u16le(cntb);
        if (n <= 0 || n > 128) { ifd = 0; break; }
        int ifd_bytes = n * 12 + 4;
        if (ifdbuf)
        {
            if (fos_port_read(f, ifdbuf, ifd_bytes) != ifd_bytes) { ifd = 0; break; }
            for (int i = 0; i < n; i++)
            {
                const uint8_t *ent = ifdbuf + i * 12;
                int tag = u16le(ent);
                unsigned val = u32le(ent + 8);
                if (idx == 0 && tag == 274) orient = (int) (val & 0xFFFFu);
                if (idx == 2)
                {
                    if (tag == 256) w = (int) (val & 0xFFFFu);
                    else if (tag == 257) h = (int) (val & 0xFFFFu);
                    else if (tag == 259) comp = (int) (val & 0xFFFFu);
                    else if (tag == 262) photo = (int) (val & 0xFFFFu);
                    else if (tag == 273) strip_off = val;
                    else if (tag == 279) strip_len = val;
                }
            }
            ifd = u32le(ifdbuf + n * 12);
        }
        else
        {
            uint8_t ent[12];
            for (int i = 0; i < n; i++)
            {
                if (fos_port_read(f, ent, 12) != 12) { ifd = 0; break; }
                int tag = u16le(ent);
                unsigned val = u32le(ent + 8);
                if (idx == 0 && tag == 274) orient = (int) (val & 0xFFFFu);
                if (idx == 2)
                {
                    if (tag == 256) w = (int) (val & 0xFFFFu);
                    else if (tag == 257) h = (int) (val & 0xFFFFu);
                    else if (tag == 259) comp = (int) (val & 0xFFFFu);
                    else if (tag == 262) photo = (int) (val & 0xFFFFu);
                    else if (tag == 273) strip_off = val;
                    else if (tag == 279) strip_len = val;
                }
            }
            uint8_t nextb[4];
            if (fos_port_read(f, nextb, 4) != 4) break;
            ifd = u32le(nextb);
        }
    }

    if (w <= 0 || w > 2048 || h <= 0 || h > 2048 || comp != 1 || photo != 2 ||
        !strip_off || strip_len < (unsigned) w * (unsigned) h * 6u)
        return 0;

    /* Canon CR2 IFD2 (e.g. 660x441 on EOS M) prepends 1 bright calibration/metadata
     * row (row 0, avg ~5200) before the exact 3:2 (660x440) image; skip it cleanly. */
    if (h > 1 && w * 2 == (h - 1) * 3)
    {
        strip_off += (unsigned) w * 6u;
        strip_len -= (unsigned) w * 6u;
        h -= 1;
    }

    *orient_out = orient;
    *w_out = w;
    *h_out = h;
    *strip_off_out = strip_off;
    *strip_len_out = strip_len;
    return 1;
}

static int cr2_render_rect(void *f, unsigned strip_off, int w, int h, int orient,
                           uint8_t *rowbuf, int chunk_rows,
                           uint8_t *dst_buf, int dst_pitch,
                           int bx, int by, int bw, int bh,
                           int *out_x0, int *out_w)
{
    unsigned row_bytes = (unsigned) w * 6u;
    int portrait = (orient == 6 || orient == 8);
    int dw = portrait ? (bh * h / w) : bw;
    if (dw > bw) dw = bw;
    if (dw < 1) dw = 1;
    int dx0 = bx + (bw - dw) / 2;
    if (out_x0) *out_x0 = dx0;
    if (out_w) *out_w = dw;

    cr2_quant_init();
    int ok = (fos_port_seek(f, (int) strip_off) >= 0);
    if (ok && !portrait)
    {
        uint16_t sx_off[FOS_PRINT_W];
        for (int dx = 0; dx < bw; dx++)
        {
            int sx = (orient == 3) ? (w - 1 - (dx * w / bw)) : (dx * w / bw);
            sx_off[dx] = (uint16_t) (sx * 6);
        }
        int buf_y0 = -1, buf_cnt = 0;
        unsigned file_pos = strip_off;
        for (int dy = 0; dy < bh; dy++)
        {
            int sy = (orient == 3) ? (h - 1 - (dy * h / bh)) : (dy * h / bh);
            if (sy < buf_y0 || sy >= buf_y0 + buf_cnt)
            {
                int y0, cnt;
                if (orient == 3)
                {
                    y0 = sy - chunk_rows + 1;
                    if (y0 < 0) y0 = 0;
                    cnt = sy - y0 + 1;
                }
                else
                {
                    y0 = sy;
                    cnt = chunk_rows;
                    if (y0 + cnt > h) cnt = h - y0;
                }
                unsigned want_pos = strip_off + (unsigned) y0 * row_bytes;
                if (file_pos != want_pos)
                {
                    if (fos_port_seek(f, (int) want_pos) < 0) { ok = 0; break; }
                    file_pos = want_pos;
                }
                int want_bytes = (int) ((unsigned) cnt * row_bytes);
                if (fos_port_read(f, rowbuf, want_bytes) != want_bytes) { ok = 0; break; }
                file_pos += (unsigned) want_bytes;
                buf_y0 = y0;
                buf_cnt = cnt;
            }
            const uint8_t *src_row = rowbuf + (unsigned) (sy - buf_y0) * row_bytes;
            uint8_t *dst = dst_buf + (by + dy) * dst_pitch + bx;
            int py = by + dy;
            for (int dx = 0; dx < bw; dx++)
            {
                const uint16_t *q16 = (const uint16_t *) (src_row + sx_off[dx]);
                dst[dx] = cr2_quant(cr2_lin12_srgb((int) q16[0]),
                                    cr2_lin12_srgb((int) q16[1]),
                                    cr2_lin12_srgb((int) q16[2]), bx + dx, py);
            }
        }
    }
    else if (ok && portrait)
    {
        uint16_t sy_off[FOS_PRINT_H];
        for (int dy = 0; dy < bh; dy++)
        {
            int sx = (orient == 6) ? (dy * w / bh) : (w - 1 - (dy * w / bh));
            sy_off[dy] = (uint16_t) (sx * 6);
        }
        int prev_dx = -1;
        for (int y0 = 0; y0 < h && ok; y0 += chunk_rows)
        {
            int cnt = chunk_rows;
            if (y0 + cnt > h) cnt = h - y0;
            int want_bytes = (int) ((unsigned) cnt * row_bytes);
            if (fos_port_read(f, rowbuf, want_bytes) != want_bytes) { ok = 0; break; }
            for (int r = 0; r < cnt; r++)
            {
                int sy = y0 + r;
                const uint8_t *src_row = rowbuf + (unsigned) r * row_bytes;
                int dx_a = dx0 + ((orient == 6) ? (h - 1 - sy) : sy) * dw / h;
                int dx_b = dx0 + ((orient == 6) ? (h - 1 - (sy + 1 < h ? sy + 1 : sy)) : (sy + 1 < h ? sy + 1 : sy)) * dw / h;
                if (dx_a == prev_dx && sy + 1 < h) continue;
                prev_dx = dx_a;
                int c0 = dx_a < dx_b ? dx_a : dx_b;
                int c1 = dx_a > dx_b ? dx_a : dx_b;
                if (c0 < dx0) c0 = dx0;
                if (c1 >= dx0 + dw) c1 = dx0 + dw - 1;
                for (int dy = 0; dy < bh; dy++)
                {
                    const uint16_t *q16 = (const uint16_t *) (src_row + sy_off[dy]);
                    uint8_t cr = cr2_lin12_srgb((int) q16[0]);
                    uint8_t cg = cr2_lin12_srgb((int) q16[1]);
                    uint8_t cb = cr2_lin12_srgb((int) q16[2]);
                    int py = by + dy;
                    uint8_t *dst = dst_buf + py * dst_pitch;
                    for (int dx = c0; dx <= c1; dx++)
                        dst[dx] = cr2_quant(cr, cg, cb, dx, py);
                }
            }
        }
    }
    return ok;
}

/* Fast per-image adaptive 240-colour median-cut palette (sparse non-zero 5-5-5
 * bin compaction) + register-carried serpentine Sierra Lite error diffusion. */
struct cr2_bin {
    uint8_t r, g, b, pad;
    uint32_t c;
};

struct cr2_box {
    int start, end;
    uint8_t r0, r1, g0, g1, b0, b1;
    uint32_t count;
};

static void cr2_box_bounds(struct cr2_box *bx, const struct cr2_bin *bins)
{
    uint8_t r0 = 31, r1 = 0, g0 = 31, g1 = 0, b0 = 31, b1 = 0;
    uint32_t cnt = 0;
    for (int i = bx->start; i < bx->end; i++)
    {
        uint8_t r = bins[i].r, g = bins[i].g, b = bins[i].b;
        cnt += bins[i].c;
        if (r < r0) r0 = r;
        if (r > r1) r1 = r;
        if (g < g0) g0 = g;
        if (g > g1) g1 = g;
        if (b < b0) b0 = b;
        if (b > b1) b1 = b;
    }
    bx->r0 = r0; bx->r1 = r1;
    bx->g0 = g0; bx->g1 = g1;
    bx->b0 = b0; bx->b1 = b1;
    bx->count = cnt;
}

static int cr2_median_cut(const uint16_t *hist, uint8_t pal[FOS_PRINT_COLOURS][3])
{
    int nbins = 0;
    for (int i = 0; i < 32768; i++)
        if (hist[i]) nbins++;
    if (nbins == 0)
    {
        cr2_build_palette(pal);
        return FOS_PRINT_COLOURS;
    }

    struct cr2_bin *bins = fos_port_alloc(nbins * (int) sizeof(*bins));
    struct cr2_box *boxes = fos_port_alloc(FOS_PRINT_COLOURS * (int) sizeof(*boxes));
    if (!bins || !boxes)
    {
        if (bins) fos_port_free(bins);
        if (boxes) fos_port_free(boxes);
        cr2_build_palette(pal);
        return FOS_PRINT_COLOURS;
    }

    int bi = 0;
    for (int i = 0; i < 32768; i++)
    {
        uint16_t c = hist[i];
        if (!c) continue;
        bins[bi].r = (uint8_t) (i >> 10);
        bins[bi].g = (uint8_t) ((i >> 5) & 31);
        bins[bi].b = (uint8_t) (i & 31);
        bins[bi].pad = 0;
        bins[bi].c = c;
        bi++;
    }

    boxes[0].start = 0;
    boxes[0].end = nbins;
    cr2_box_bounds(&boxes[0], bins);
    int nb = 1;

    while (nb < FOS_PRINT_COLOURS)
    {
        int best = -1;
        uint32_t best_score = 0;
        for (int i = 0; i < nb; i++)
        {
            if (boxes[i].end - boxes[i].start < 2) continue;
            int sr = boxes[i].r1 - boxes[i].r0;
            int sg = boxes[i].g1 - boxes[i].g0;
            int sb = boxes[i].b1 - boxes[i].b0;
            int span = sr > sg ? (sr > sb ? sr : sb) : (sg > sb ? sg : sb);
            if (span == 0) continue;
            uint32_t score = (uint32_t) span * boxes[i].count;
            if (score > best_score) { best_score = score; best = i; }
        }
        if (best < 0) break;

        struct cr2_box b = boxes[best];
        int sr = (b.r1 - b.r0) * 2;
        int sg = (b.g1 - b.g0) * 4;
        int sb = (b.b1 - b.b0) * 3;
        int axis = (sg >= sr && sg >= sb) ? 1 : (sr >= sb ? 0 : 2);

        uint32_t proj[32];
        memset(proj, 0, sizeof(proj));
        for (int i = b.start; i < b.end; i++)
        {
            int v = (axis == 0) ? bins[i].r : (axis == 1 ? bins[i].g : bins[i].b);
            proj[v] += bins[i].c;
        }
        int lo = (axis == 0) ? b.r0 : (axis == 1 ? b.g0 : b.b0);
        int hi = (axis == 0) ? b.r1 : (axis == 1 ? b.g1 : b.b1);
        uint32_t half = b.count >> 1;
        uint32_t acc = 0;
        int split = lo;
        for (int v = lo; v < hi; v++)
        {
            acc += proj[v];
            split = v;
            if (acc >= half) break;
        }
        if (split >= hi) split = hi - 1;

        /* Partition bins[b.start .. b.end) in-place around <= split */
        int p = b.start, q = b.end - 1;
        while (p <= q)
        {
            int vp = (axis == 0) ? bins[p].r : (axis == 1 ? bins[p].g : bins[p].b);
            if (vp <= split) { p++; continue; }
            int vq = (axis == 0) ? bins[q].r : (axis == 1 ? bins[q].g : bins[q].b);
            if (vq > split) { q--; continue; }
            struct cr2_bin tmp = bins[p];
            bins[p] = bins[q];
            bins[q] = tmp;
            p++;
            q--;
        }
        if (p <= b.start || p >= b.end) break;

        struct cr2_box b2 = b;
        b.end = p;
        b2.start = p;
        cr2_box_bounds(&b, bins);
        cr2_box_bounds(&b2, bins);
        boxes[best] = b;
        boxes[nb++] = b2;
    }

    for (int i = 0; i < nb; i++)
    {
        uint32_t sr = 0, sg = 0, sb = 0, cnt = 0;
        for (int k = boxes[i].start; k < boxes[i].end; k++)
        {
            uint32_t c = bins[k].c;
            int r = bins[k].r, g = bins[k].g, b = bins[k].b;
            sr += (uint32_t) ((r << 3) | (r >> 2)) * c;
            sg += (uint32_t) ((g << 3) | (g >> 2)) * c;
            sb += (uint32_t) ((b << 3) | (b >> 2)) * c;
            cnt += c;
        }
        if (cnt)
        {
            pal[i][0] = (uint8_t) ((sr + (cnt >> 1)) / cnt);
            pal[i][1] = (uint8_t) ((sg + (cnt >> 1)) / cnt);
            pal[i][2] = (uint8_t) ((sb + (cnt >> 1)) / cnt);
        }
        else
            pal[i][0] = pal[i][1] = pal[i][2] = 0;
    }
    for (int i = nb; i < FOS_PRINT_COLOURS; i++)
        pal[i][0] = pal[i][1] = pal[i][2] = 0;

    fos_port_free(boxes);
    fos_port_free(bins);
    return nb > 0 ? nb : 1;
}

static void cr2_sort_palette(const uint8_t pal[FOS_PRINT_COLOURS][3], int npal, uint8_t *by_green)
{
    for (int i = 0; i < npal; i++) by_green[i] = (uint8_t) i;
    for (int i = 1; i < npal; i++)
    {
        uint8_t v = by_green[i];
        uint8_t gv = pal[v][1];
        int j = i - 1;
        while (j >= 0 && pal[by_green[j]][1] > gv)
        {
            by_green[j + 1] = by_green[j];
            j--;
        }
        by_green[j + 1] = v;
    }
}

static uint8_t cr2_nearest_miss(const struct fos_cr2_job *j, int r, int g, int b, int key)
{
    const uint8_t (*pal)[3] = j->print.pal;
    const uint8_t *bg = j->by_green;
    int npal = j->npal;
    int lo = 0, hi = npal - 1;
    while (lo < hi)
    {
        int mid = (lo + hi) >> 1;
        if (pal[bg[mid]][1] < g) lo = mid + 1;
        else hi = mid;
    }

    int best_i = bg[lo];
    int best_d = 0x7FFFFFFF;
    int l = lo, r_i = lo;
    for (int step = 0; step < npal; step++)
    {
        int cand = -1;
        if (l >= 0 && r_i < npal)
        {
            int dl = g - pal[bg[l]][1];
            int dr = pal[bg[r_i]][1] - g;
            cand = (dl <= dr) ? bg[l--] : bg[r_i++];
        }
        else if (l >= 0) cand = bg[l--];
        else if (r_i < npal) cand = bg[r_i++];
        else break;

        int dg = g - (int) pal[cand][1];
        if (4 * dg * dg >= best_d) break;
        int dr = r - (int) pal[cand][0];
        int db = b - (int) pal[cand][2];
        int d = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
        if (d < best_d)
        {
            best_d = d;
            best_i = cand;
            if (d == 0) break;
        }
    }
    uint8_t out = (uint8_t) (best_i + 1);
    j->inv[key] = out;
    return out;
}

/* Register-carried serpentine Sierra Lite error diffusion (2/4 right in registers,
 * 1/4 down-left + 1/4 down in nxt row): zero multiplies, 100% error conservation,
 * and skips solid black portrait letterbox pillars. */
static void cr2_dither_rows(struct fos_cr2_job *j, int y0, int y1)
{
    int stride = (FOS_PRINT_W + 2) * 3;
    int16_t *cur = j->err_rows + (y0 & 1) * stride;
    int16_t *nxt = j->err_rows + ((y0 & 1) ^ 1) * stride;
    uint8_t *inv = j->inv;
    const uint8_t (*pal)[3] = j->print.pal;
    int x0 = j->dx0;
    int x1 = j->dx0 + j->dw;
    uint8_t blk_idx = inv[0];
    if (!blk_idx) blk_idx = cr2_nearest_miss(j, 0, 0, 0, 0);

    for (int y = y0; y < y1; y++)
    {
        memset(nxt + (x0) * 3, 0, (size_t) (j->dw + 2) * 3 * sizeof(int16_t));
        const uint8_t *src = j->rgb + y * FOS_PRINT_W * 3;
        uint8_t *dst = j->print.px + y * FOS_PRINT_W;
        if (x0 > 0) memset(dst, blk_idx, (size_t) x0);
        if (x1 < FOS_PRINT_W) memset(dst + x1, blk_idx, (size_t) (FOS_PRINT_W - x1));

        int rev = y & 1;
        int x_start = rev ? (x1 - 1) : x0;
        int x_end   = rev ? (x0 - 1) : x1;
        int x_step  = rev ? -1 : 1;
        int er_f = 0, eg_f = 0, eb_f = 0;

        for (int x = x_start; x != x_end; x += x_step)
        {
            const int16_t *ec = cur + (x + 1) * 3;
            int r = (int) src[x * 3 + 0] + ((ec[0] + er_f) >> 2);
            int g = (int) src[x * 3 + 1] + ((ec[1] + eg_f) >> 2);
            int b = (int) src[x * 3 + 2] + ((ec[2] + eb_f) >> 2);
            if ((unsigned) r > 255u) r = r < 0 ? 0 : 255;
            if ((unsigned) g > 255u) g = g < 0 ? 0 : 255;
            if ((unsigned) b > 255u) b = b < 0 ? 0 : 255;

            int key = ((r & 0xF8) << 7) | ((g & 0xF8) << 2) | (b >> 3);
            uint8_t idx = inv[key];
            if (!idx) idx = cr2_nearest_miss(j, (r & 0xF8) + 4, (g & 0xF8) + 4, (b & 0xF8) + 4, key);
            dst[x] = idx;

            const uint8_t *pc = pal[idx - 1];
            int er = r - (int) pc[0];
            int eg = g - (int) pc[1];
            int eb = b - (int) pc[2];

            er_f = er << 1;
            eg_f = eg << 1;
            eb_f = eb << 1;

            int16_t *enb = nxt + (x + 1 - x_step) * 3;
            int16_t *enc = nxt + (x + 1) * 3;
            enb[0] = (int16_t) (enb[0] + er);
            enb[1] = (int16_t) (enb[1] + eg);
            enb[2] = (int16_t) (enb[2] + eb);
            enc[0] = (int16_t) (enc[0] + er);
            enc[1] = (int16_t) (enc[1] + eg);
            enc[2] = (int16_t) (enc[2] + eb);
        }
        int16_t *tmp = cur; cur = nxt; nxt = tmp;
    }
}

void fos_cr2_job_abort(struct fos_cr2_job *j)
{
    if (!j) return;
    if (j->rowbuf) { fos_port_free(j->rowbuf); j->rowbuf = 0; }
    if (j->rgb) { fos_port_free(j->rgb); j->rgb = 0; }
    if (j->inv) { fos_port_free(j->inv); j->inv = 0; }
    if (j->err_rows) { fos_port_free(j->err_rows); j->err_rows = 0; }
    if (j->f) { fos_port_close(j->f); j->f = 0; }
    if (j->print.px) fos_print_free(&j->print);
    j->active = 0;
    j->roll = 0;
    j->frame = 0;
}

int fos_cr2_job_start(struct fos_cr2_job *j, const char *path, int roll, int frame)
{
    fos_cr2_job_abort(j);
    memset(j, 0, sizeof(*j));
    if (!path || !path[0]) return 0;
    void *f = fos_port_open(path, 0);
    if (!f) return 0;

    uint8_t *ifdbuf = fos_port_alloc(128 * 12 + 4);
    int orient = 1, w = 0, h = 0;
    unsigned strip_off = 0, strip_len = 0;
    int parsed = cr2_parse_ifd(f, ifdbuf, &orient, &w, &h, &strip_off, &strip_len);
    fos_port_free(ifdbuf);
    if (!parsed) { fos_port_close(f); return 0; }

    cr2_quant_init();
    cr2_build_palette(j->print.pal);

    unsigned row_bytes = (unsigned) w * 6u;
    int chunk_rows = 48;
    if (chunk_rows > h) chunk_rows = h;
    j->print.px = fos_port_alloc(FOS_PRINT_W * FOS_PRINT_H);
    j->rgb = fos_port_alloc(FOS_PRINT_W * FOS_PRINT_H * 3);
    while (chunk_rows >= 1 && !j->rowbuf)
    {
        j->rowbuf = fos_port_alloc((int) ((unsigned) chunk_rows * row_bytes));
        if (!j->rowbuf) chunk_rows >>= 1;
    }
    if (!j->print.px || !j->rowbuf || fos_port_seek(f, (int) strip_off) < 0)
    {
        fos_port_close(f);
        fos_cr2_job_abort(j);
        return 0;
    }

    int portrait = (orient == 6 || orient == 8);
    int dw = portrait ? (FOS_PRINT_H * h / w) : FOS_PRINT_W;
    if (dw > FOS_PRINT_W) dw = FOS_PRINT_W;
    if (dw < 1) dw = 1;
    int dx0 = (FOS_PRINT_W - dw) / 2;
    if (portrait)
    {
        if (j->rgb)
            memset(j->rgb, 0, FOS_PRINT_W * FOS_PRINT_H * 3);
        else
            memset(j->print.px, 1, FOS_PRINT_W * FOS_PRINT_H);
        for (int dy = 0; dy < FOS_PRINT_H; dy++)
        {
            int sx = (orient == 6) ? (dy * w / FOS_PRINT_H) : (w - 1 - (dy * w / FOS_PRINT_H));
            j->lut[dy] = (uint16_t) (sx * 6);
        }
    }
    else
    {
        for (int dx = 0; dx < FOS_PRINT_W; dx++)
        {
            int sx = (orient == 3) ? (w - 1 - (dx * w / FOS_PRINT_W)) : (dx * w / FOS_PRINT_W);
            j->lut[dx] = (uint16_t) (sx * 6);
        }
    }

    j->f = f;
    j->strip_off = strip_off;
    j->file_pos = strip_off;
    j->w = w;
    j->h = h;
    j->orient = orient;
    j->chunk_rows = chunk_rows;
    j->phase = 0;
    j->dy = 0;
    j->dither_y = 0;
    j->npal = FOS_PRINT_COLOURS;
    j->buf_y0 = -1;
    j->buf_cnt = 0;
    j->prev_dx = -1;
    j->dx0 = dx0;
    j->dw = dw;
    j->print.x0 = (uint16_t) dx0;
    j->print.w = (uint16_t) dw;
    j->roll = roll;
    j->frame = frame;
    j->active = 1;
    return 1;
}

int fos_cr2_job_step(struct fos_cr2_job *j, int max_rows)
{
    if (!j || !j->active) return -1;

    if (j->phase == 1)
    {
        uint16_t *hist = fos_port_alloc(32768 * (int) sizeof(uint16_t));
        j->inv = fos_port_alloc(32768);
        j->err_rows = fos_port_alloc((FOS_PRINT_W + 2) * 3 * 2 * (int) sizeof(int16_t));
        if (!hist || !j->inv || !j->err_rows)
        {
            if (hist) fos_port_free(hist);
            if (j->inv) { fos_port_free(j->inv); j->inv = 0; }
            if (j->err_rows) { fos_port_free(j->err_rows); j->err_rows = 0; }
            for (int y = 0; y < FOS_PRINT_H; y++)
            {
                const uint8_t *src = j->rgb + y * FOS_PRINT_W * 3;
                uint8_t *dst = j->print.px + y * FOS_PRINT_W;
                for (int x = 0; x < FOS_PRINT_W; x++)
                    dst[x] = cr2_quant(src[x * 3], src[x * 3 + 1], src[x * 3 + 2], x, y);
            }
            fos_port_free(j->rgb); j->rgb = 0;
            return 1;
        }
        memset(hist, 0, 32768 * sizeof(uint16_t));
        for (int y = 0; y < FOS_PRINT_H; y += 2)
        {
            const uint8_t *row = j->rgb + y * FOS_PRINT_W * 3;
            for (int x = j->dx0; x < j->dx0 + j->dw; x += 2)
            {
                const uint8_t *p = row + x * 3;
                int key = ((p[0] & 0xF8) << 7) | ((p[1] & 0xF8) << 2) | (p[2] >> 3);
                if (hist[key] < 65535u) hist[key]++;
            }
        }
        if (j->dw < FOS_PRINT_W) hist[0] = 64; /* ensure pure black exists for portrait bars */
        j->npal = cr2_median_cut(hist, j->print.pal);
        fos_port_free(hist);
        cr2_sort_palette(j->print.pal, j->npal, j->by_green);
        memset(j->inv, 0, 32768);
        memset(j->err_rows, 0, (FOS_PRINT_W + 2) * 3 * 2 * sizeof(int16_t));
        j->dither_y = 0;
        j->phase = 2;
        return 0;
    }

    if (j->phase == 2)
    {
        int end_y = j->dither_y + max_rows;
        if (end_y > FOS_PRINT_H) end_y = FOS_PRINT_H;
        cr2_dither_rows(j, j->dither_y, end_y);
        j->dither_y = end_y;
        if (j->dither_y >= FOS_PRINT_H)
        {
            if (j->rgb) { fos_port_free(j->rgb); j->rgb = 0; }
            if (j->inv) { fos_port_free(j->inv); j->inv = 0; }
            if (j->err_rows) { fos_port_free(j->err_rows); j->err_rows = 0; }
            return 1;
        }
        return 0;
    }

    unsigned row_bytes = (unsigned) j->w * 6u;
    int portrait = (j->orient == 6 || j->orient == 8);
    if (!portrait)
    {
        int end_dy = j->dy + max_rows;
        if (end_dy > FOS_PRINT_H) end_dy = FOS_PRINT_H;
        for (; j->dy < end_dy; j->dy++)
        {
            int dy = j->dy;
            int sy = (j->orient == 3) ? (j->h - 1 - (dy * j->h / FOS_PRINT_H)) : (dy * j->h / FOS_PRINT_H);
            if (sy < j->buf_y0 || sy >= j->buf_y0 + j->buf_cnt)
            {
                int y0, cnt;
                if (j->orient == 3)
                {
                    y0 = sy - j->chunk_rows + 1;
                    if (y0 < 0) y0 = 0;
                    cnt = sy - y0 + 1;
                }
                else
                {
                    y0 = sy;
                    cnt = j->chunk_rows;
                    if (y0 + cnt > j->h) cnt = j->h - y0;
                }
                unsigned want_pos = j->strip_off + (unsigned) y0 * row_bytes;
                if (j->file_pos != want_pos)
                {
                    if (fos_port_seek(j->f, (int) want_pos) < 0) { fos_cr2_job_abort(j); return -1; }
                    j->file_pos = want_pos;
                }
                int want_bytes = (int) ((unsigned) cnt * row_bytes);
                if (fos_port_read(j->f, j->rowbuf, want_bytes) != want_bytes) { fos_cr2_job_abort(j); return -1; }
                j->file_pos += (unsigned) want_bytes;
                j->buf_y0 = y0;
                j->buf_cnt = cnt;
            }
            const uint8_t *src_row = j->rowbuf + (unsigned) (sy - j->buf_y0) * row_bytes;
            if (j->rgb)
            {
                uint8_t *dst = j->rgb + dy * FOS_PRINT_W * 3;
                for (int dx = 0; dx < FOS_PRINT_W; dx++)
                {
                    const uint16_t *q16 = (const uint16_t *) (src_row + j->lut[dx]);
                    dst[dx * 3 + 0] = cr2_lin12_srgb((int) q16[0]);
                    dst[dx * 3 + 1] = cr2_lin12_srgb((int) q16[1]);
                    dst[dx * 3 + 2] = cr2_lin12_srgb((int) q16[2]);
                }
            }
            else
            {
                uint8_t *dst = j->print.px + dy * FOS_PRINT_W;
                for (int dx = 0; dx < FOS_PRINT_W; dx++)
                {
                    const uint16_t *q16 = (const uint16_t *) (src_row + j->lut[dx]);
                    dst[dx] = cr2_quant(cr2_lin12_srgb((int) q16[0]),
                                        cr2_lin12_srgb((int) q16[1]),
                                        cr2_lin12_srgb((int) q16[2]), dx, dy);
                }
            }
        }
        if (j->dy >= FOS_PRINT_H)
        {
            if (j->rowbuf) { fos_port_free(j->rowbuf); j->rowbuf = 0; }
            if (j->f) { fos_port_close(j->f); j->f = 0; }
            if (!j->rgb) return 1;
            j->phase = 1;
            return 0;
        }
        return 0;
    }
    else
    {
        int y0 = j->dy;
        int cnt = j->chunk_rows;
        if (cnt > max_rows) cnt = max_rows;
        if (y0 + cnt > j->h) cnt = j->h - y0;
        if (cnt > 0)
        {
            int want_bytes = (int) ((unsigned) cnt * row_bytes);
            if (fos_port_read(j->f, j->rowbuf, want_bytes) != want_bytes) { fos_cr2_job_abort(j); return -1; }
            for (int r = 0; r < cnt; r++)
            {
                int sy = y0 + r;
                const uint8_t *src_row = j->rowbuf + (unsigned) r * row_bytes;
                int dx_a = j->dx0 + ((j->orient == 6) ? (j->h - 1 - sy) : sy) * j->dw / j->h;
                int dx_b = j->dx0 + ((j->orient == 6) ? (j->h - 1 - (sy + 1 < j->h ? sy + 1 : sy)) : (sy + 1 < j->h ? sy + 1 : sy)) * j->dw / j->h;
                if (dx_a == j->prev_dx && sy + 1 < j->h) continue;
                j->prev_dx = dx_a;
                int c0 = dx_a < dx_b ? dx_a : dx_b;
                int c1 = dx_a > dx_b ? dx_a : dx_b;
                if (c0 < j->dx0) c0 = j->dx0;
                if (c1 >= j->dx0 + j->dw) c1 = j->dx0 + j->dw - 1;
                for (int dy = 0; dy < FOS_PRINT_H; dy++)
                {
                    const uint16_t *q16 = (const uint16_t *) (src_row + j->lut[dy]);
                    uint8_t cr = cr2_lin12_srgb((int) q16[0]);
                    uint8_t cg = cr2_lin12_srgb((int) q16[1]);
                    uint8_t cb = cr2_lin12_srgb((int) q16[2]);
                    if (j->rgb)
                    {
                        uint8_t *dst = j->rgb + dy * FOS_PRINT_W * 3;
                        for (int dx = c0; dx <= c1; dx++)
                        {
                            dst[dx * 3 + 0] = cr;
                            dst[dx * 3 + 1] = cg;
                            dst[dx * 3 + 2] = cb;
                        }
                    }
                    else
                    {
                        uint8_t *dst = j->print.px + dy * FOS_PRINT_W;
                        for (int dx = c0; dx <= c1; dx++)
                            dst[dx] = cr2_quant(cr, cg, cb, dx, dy);
                    }
                }
            }
            j->dy += cnt;
        }
        if (j->dy >= j->h)
        {
            if (j->rowbuf) { fos_port_free(j->rowbuf); j->rowbuf = 0; }
            if (j->f) { fos_port_close(j->f); j->f = 0; }
            if (!j->rgb) return 1;
            j->phase = 1;
            return 0;
        }
        return 0;
    }
}

int fos_cr2_job_finish(struct fos_cr2_job *j, struct fos_print *out)
{
    if (!j || !j->active) return 0;
    int st = 0;
    while ((st = fos_cr2_job_step(j, 128)) == 0) {}
    if (st == 1)
    {
        *out = j->print;
        j->print.px = 0;
        j->active = 0;
        j->roll = 0;
        j->frame = 0;
        return 1;
    }
    fos_cr2_job_abort(j);
    return 0;
}

int fos_print_load_cr2_preview(const char *path, struct fos_print *p)
{
    memset(p, 0, sizeof(*p));
    struct fos_cr2_job *j = fos_port_alloc((int) sizeof(*j));
    if (!j) return 0;
    memset(j, 0, sizeof(*j));
    int ok = 0;
    if (fos_cr2_job_start(j, path, 0, 0))
        ok = fos_cr2_job_finish(j, p);
    fos_cr2_job_abort(j);
    fos_port_free(j);
    return ok;
}

/* ---- Compact integer Baseline JPEG decoder for CR2 IFD1 160x120 thumbnails ---- */
struct jdec_huff {
    uint8_t fast_sym[256];
    uint8_t fast_len[256];
    int maxcode[17];
    int delta[17];
    uint8_t sym[256];
};

struct jdec {
    uint16_t qt[4][64];
    struct jdec_huff dc[2], ac[2];
    int w, h, nc, ri;
    struct { int id, hs, vs, qt, td, ta, pred; } c[3];
    const uint8_t *src, *end;
    uint32_t bitbuf;
    int bitcnt;
    int block[64];
    uint8_t mcu[6][64];
};

static const uint8_t jdec_zz[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

static int jdec_build_huff(struct jdec_huff *h, const uint8_t *counts, const uint8_t *syms)
{
    memset(h->fast_len, 0, sizeof(h->fast_len));
    int code = 0, k = 0;
    for (int len = 1; len <= 16; len++)
    {
        int cnt = counts[len - 1];
        if (k + cnt > 256) return 0;
        h->delta[len] = k - code;
        for (int i = 0; i < cnt; i++)
        {
            uint8_t s = syms[k++];
            h->sym[k - 1] = s;
            if (len <= 8)
            {
                int shift = 8 - len;
                int base = code << shift;
                int fill = 1 << shift;
                for (int j = 0; j < fill; j++)
                {
                    h->fast_sym[base + j] = s;
                    h->fast_len[base + j] = (uint8_t) len;
                }
            }
            code++;
        }
        h->maxcode[len] = code;
        code <<= 1;
    }
    return 1;
}

static void jdec_fill(struct jdec *d)
{
    while (d->bitcnt <= 24)
    {
        uint32_t b = 0;
        if (d->src < d->end)
        {
            b = *d->src++;
            if (b == 0xFF)
            {
                if (d->src < d->end && *d->src == 0x00)
                    d->src++;
                else
                {
                    d->src--;
                    b = 0;
                }
            }
        }
        d->bitbuf |= b << (24 - d->bitcnt);
        d->bitcnt += 8;
    }
}

static int jdec_getbits(struct jdec *d, int n)
{
    if (!n) return 0;
    if (d->bitcnt < n) jdec_fill(d);
    int v = (int) (d->bitbuf >> (32 - n));
    d->bitbuf <<= n;
    d->bitcnt -= n;
    return v;
}

static int jdec_extend(int v, int n)
{
    if (n && v < (1 << (n - 1))) v -= (1 << n) - 1;
    return v;
}

static int jdec_huff_dec(struct jdec *d, const struct jdec_huff *h)
{
    if (d->bitcnt < 16) jdec_fill(d);
    int idx = (int) (d->bitbuf >> 24);
    int flen = h->fast_len[idx];
    if (flen)
    {
        d->bitbuf <<= flen;
        d->bitcnt -= flen;
        return h->fast_sym[idx];
    }
    int code = 0;
    for (int len = 1; len <= 16; len++)
    {
        code = (code << 1) | (int) (d->bitbuf >> 31);
        d->bitbuf <<= 1;
        d->bitcnt--;
        if (code < h->maxcode[len])
            return h->sym[code + h->delta[len]];
    }
    return -1;
}

static uint8_t jdec_clamp8(int v)
{
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t) v;
}

/* Loeffler 8x8 integer IDCT (12-bit fixed-point) */
static void jdec_idct(const int *in, uint8_t *out)
{
    int tmp[64];
    for (int i = 0; i < 8; i++)
    {
        int s0 = in[i * 8 + 0], s1 = in[i * 8 + 1], s2 = in[i * 8 + 2], s3 = in[i * 8 + 3];
        int s4 = in[i * 8 + 4], s5 = in[i * 8 + 5], s6 = in[i * 8 + 6], s7 = in[i * 8 + 7];
        if ((s1 | s2 | s3 | s4 | s5 | s6 | s7) == 0)
        {
            int dc = s0 << 2;
            tmp[i * 8 + 0] = tmp[i * 8 + 1] = tmp[i * 8 + 2] = tmp[i * 8 + 3] = dc;
            tmp[i * 8 + 4] = tmp[i * 8 + 5] = tmp[i * 8 + 6] = tmp[i * 8 + 7] = dc;
            continue;
        }
        int p2 = s2, p3 = s6;
        int p1 = (p2 + p3) * 2217;
        int t2 = p1 + p3 * (-7567);
        int t3 = p1 + p2 * 3135;
        int t0 = (s0 + s4) << 12;
        int t1 = (s0 - s4) << 12;
        int x0 = t0 + t3 + 512;
        int x3 = t0 - t3 + 512;
        int x1 = t1 + t2 + 512;
        int x2 = t1 - t2 + 512;

        t0 = s7; t1 = s5; t2 = s3; t3 = s1;
        p3 = t0 + t2; int p4 = t1 + t3;
        p1 = t0 + t3; p2 = t1 + t2;
        int p5 = (p3 + p4) * 4816;
        t0 = t0 * 1223; t1 = t1 * 8410; t2 = t2 * 12586; t3 = t3 * 6149;
        p1 = p5 + p1 * (-3685);
        p2 = p5 + p2 * (-10497);
        p3 = p3 * (-8034);
        p4 = p4 * (-1597);
        t3 += p1 + p4;
        t2 += p2 + p3;
        t1 += p2 + p4;
        t0 += p1 + p3;

        tmp[i * 8 + 0] = (x0 + t3) >> 10;
        tmp[i * 8 + 7] = (x0 - t3) >> 10;
        tmp[i * 8 + 1] = (x1 + t2) >> 10;
        tmp[i * 8 + 6] = (x1 - t2) >> 10;
        tmp[i * 8 + 2] = (x2 + t1) >> 10;
        tmp[i * 8 + 5] = (x2 - t1) >> 10;
        tmp[i * 8 + 3] = (x3 + t0) >> 10;
        tmp[i * 8 + 4] = (x3 - t0) >> 10;
    }
    for (int i = 0; i < 8; i++)
    {
        int s0 = tmp[0 * 8 + i], s1 = tmp[1 * 8 + i], s2 = tmp[2 * 8 + i], s3 = tmp[3 * 8 + i];
        int s4 = tmp[4 * 8 + i], s5 = tmp[5 * 8 + i], s6 = tmp[6 * 8 + i], s7 = tmp[7 * 8 + i];
        int p2 = s2, p3 = s6;
        int p1 = (p2 + p3) * 2217;
        int t2 = p1 + p3 * (-7567);
        int t3 = p1 + p2 * 3135;
        int t0 = (s0 + s4) << 12;
        int t1 = (s0 - s4) << 12;
        int x0 = t0 + t3 + 65536 + (128 << 17);
        int x3 = t0 - t3 + 65536 + (128 << 17);
        int x1 = t1 + t2 + 65536 + (128 << 17);
        int x2 = t1 - t2 + 65536 + (128 << 17);

        t0 = s7; t1 = s5; t2 = s3; t3 = s1;
        p3 = t0 + t2; int p4 = t1 + t3;
        p1 = t0 + t3; p2 = t1 + t2;
        int p5 = (p3 + p4) * 4816;
        t0 = t0 * 1223; t1 = t1 * 8410; t2 = t2 * 12586; t3 = t3 * 6149;
        p1 = p5 + p1 * (-3685);
        p2 = p5 + p2 * (-10497);
        p3 = p3 * (-8034);
        p4 = p4 * (-1597);
        t3 += p1 + p4;
        t2 += p2 + p3;
        t1 += p2 + p4;
        t0 += p1 + p3;

        out[0 * 8 + i] = jdec_clamp8((x0 + t3) >> 17);
        out[7 * 8 + i] = jdec_clamp8((x0 - t3) >> 17);
        out[1 * 8 + i] = jdec_clamp8((x1 + t2) >> 17);
        out[6 * 8 + i] = jdec_clamp8((x1 - t2) >> 17);
        out[2 * 8 + i] = jdec_clamp8((x2 + t1) >> 17);
        out[5 * 8 + i] = jdec_clamp8((x2 - t1) >> 17);
        out[3 * 8 + i] = jdec_clamp8((x3 + t0) >> 17);
        out[4 * 8 + i] = jdec_clamp8((x3 - t0) >> 17);
    }
}

static int jdec_block(struct jdec *d, int ci, uint8_t *out)
{
    const uint16_t *qt = d->qt[d->c[ci].qt];
    int s = jdec_huff_dec(d, &d->dc[d->c[ci].td]);
    if (s < 0 || s > 11) return 0;
    int diff = jdec_extend(jdec_getbits(d, s), s);
    d->c[ci].pred += diff;
    memset(d->block, 0, sizeof(d->block));
    d->block[0] = d->c[ci].pred * (int) qt[0];
    int k = 1;
    while (k < 64)
    {
        int rs = jdec_huff_dec(d, &d->ac[d->c[ci].ta]);
        if (rs < 0) return 0;
        if (rs == 0) break;
        int run = rs >> 4;
        int sz = rs & 0x0F;
        if (sz == 0)
        {
            if (run == 15) { k += 16; continue; }
            break;
        }
        k += run;
        if (k >= 64) return 0;
        int v = jdec_extend(jdec_getbits(d, sz), sz);
        d->block[jdec_zz[k]] = v * (int) qt[jdec_zz[k]];
        k++;
    }
    jdec_idct(d->block, out);
    return 1;
}

static int jdec_baseline_rgb(struct jdec *d, const uint8_t *jpg, int len,
                             uint8_t *rgb, int max_w, int max_h, int *ow, int *oh)
{
    if (len < 16 || jpg[0] != 0xFF || jpg[1] != 0xD8) return 0;
    memset(d, 0, sizeof(*d));
    const uint8_t *p = jpg + 2;
    const uint8_t *end = jpg + len;
    int have_sof = 0, have_sos = 0;

    while (p + 2 <= end)
    {
        if (*p++ != 0xFF) continue;
        while (p < end && *p == 0xFF) p++;
        if (p >= end) break;
        uint8_t m = *p++;
        if (m == 0xD9) break;
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
        if (p + 2 > end) return 0;
        int seglen = ((int) p[0] << 8) | p[1];
        if (seglen < 2 || p + seglen > end) return 0;
        const uint8_t *q = p + 2;
        const uint8_t *qend = p + seglen;

        if (m == 0xDB) /* DQT */
        {
            while (q < qend)
            {
                int pq = *q >> 4, tq = *q & 0x0F;
                q++;
                if (tq >= 4 || pq != 0 || q + 64 > qend) return 0;
                for (int i = 0; i < 64; i++) d->qt[tq][jdec_zz[i]] = q[i];
                q += 64;
            }
        }
        else if (m == 0xC4) /* DHT */
        {
            while (q < qend)
            {
                int tc = *q >> 4, th = *q & 0x0F;
                q++;
                if (tc > 1 || th > 1 || q + 16 > qend) return 0;
                const uint8_t *cnts = q;
                q += 16;
                int tot = 0;
                for (int i = 0; i < 16; i++) tot += cnts[i];
                if (q + tot > qend) return 0;
                if (!jdec_build_huff(tc ? &d->ac[th] : &d->dc[th], cnts, q)) return 0;
                q += tot;
            }
        }
        else if (m == 0xDD) /* DRI */
        {
            if (seglen < 4) return 0;
            d->ri = ((int) q[0] << 8) | q[1];
        }
        else if (m == 0xC0) /* SOF0 baseline */
        {
            if (q + 6 > qend || q[0] != 8) return 0;
            d->h = ((int) q[1] << 8) | q[2];
            d->w = ((int) q[3] << 8) | q[4];
            d->nc = q[5];
            if (d->w <= 0 || d->h <= 0 || d->w > max_w || d->h > max_h || (d->nc != 1 && d->nc != 3))
                return 0;
            if (q + 6 + 3 * d->nc > qend) return 0;
            for (int i = 0; i < d->nc; i++)
            {
                d->c[i].id = q[6 + 3 * i];
                d->c[i].hs = q[7 + 3 * i] >> 4;
                d->c[i].vs = q[7 + 3 * i] & 0x0F;
                d->c[i].qt = q[8 + 3 * i];
                if (d->c[i].hs < 1 || d->c[i].hs > 2 || d->c[i].vs < 1 || d->c[i].vs > 2 || d->c[i].qt >= 4)
                    return 0;
            }
            if (d->nc == 3 && (d->c[1].hs != 1 || d->c[1].vs != 1 || d->c[2].hs != 1 || d->c[2].vs != 1))
                return 0;
            have_sof = 1;
        }
        else if (m == 0xDA) /* SOS */
        {
            if (!have_sof || q + 1 + 2 * d->nc > qend || q[0] != d->nc) return 0;
            for (int i = 0; i < d->nc; i++)
            {
                int id = q[1 + 2 * i];
                int td = q[2 + 2 * i] >> 4;
                int ta = q[2 + 2 * i] & 0x0F;
                if (td > 1 || ta > 1) return 0;
                for (int j = 0; j < d->nc; j++)
                    if (d->c[j].id == id) { d->c[j].td = td; d->c[j].ta = ta; }
            }
            d->src = qend;
            d->end = end;
            d->bitbuf = 0;
            d->bitcnt = 0;
            have_sos = 1;
            break;
        }
        p = qend;
    }

    if (!have_sof || !have_sos) return 0;
    int hs = d->c[0].hs, vs = d->c[0].vs;
    int mcu_w = hs * 8, mcu_h = vs * 8;
    int mx_cnt = (d->w + mcu_w - 1) / mcu_w;
    int my_cnt = (d->h + mcu_h - 1) / mcu_h;
    int ny = hs * vs;
    int mcu_idx = 0;

    for (int my = 0; my < my_cnt; my++)
    {
        for (int mx = 0; mx < mx_cnt; mx++)
        {
            if (d->ri && mcu_idx > 0 && (mcu_idx % d->ri) == 0)
            {
                d->bitbuf = 0;
                d->bitcnt = 0;
                while (d->src + 1 < d->end && d->src[0] != 0xFF) d->src++;
                if (d->src + 1 < d->end && d->src[0] == 0xFF && d->src[1] >= 0xD0 && d->src[1] <= 0xD7)
                    d->src += 2;
                d->c[0].pred = d->c[1].pred = d->c[2].pred = 0;
            }
            for (int b = 0; b < ny; b++)
                if (!jdec_block(d, 0, d->mcu[b])) return 0;
            if (d->nc == 3)
            {
                if (!jdec_block(d, 1, d->mcu[ny])) return 0;
                if (!jdec_block(d, 2, d->mcu[ny + 1])) return 0;
            }
            mcu_idx++;

            int x0 = mx * mcu_w, y0 = my * mcu_h;
            int pw = d->w - x0; if (pw > mcu_w) pw = mcu_w;
            int ph = d->h - y0; if (ph > mcu_h) ph = mcu_h;
            for (int py = 0; py < ph; py++)
            {
                uint8_t *dst = rgb + ((y0 + py) * d->w + x0) * 3;
                int by = (py >> 3) * hs;
                int cy = (vs == 2) ? (py >> 1) : py;
                for (int px = 0; px < pw; px++)
                {
                    int bi = by + (px >> 3);
                    int yv = d->mcu[bi][(py & 7) * 8 + (px & 7)];
                    if (d->nc == 1)
                    {
                        dst[0] = dst[1] = dst[2] = (uint8_t) yv;
                    }
                    else
                    {
                        int cx = (hs == 2) ? (px >> 1) : px;
                        int cb = (int) d->mcu[ny][cy * 8 + cx] - 128;
                        int cr = (int) d->mcu[ny + 1][cy * 8 + cx] - 128;
                        int rv = yv + ((359 * cr) >> 8);
                        int gv = yv - ((88 * cb + 183 * cr) >> 8);
                        int bv = yv + ((454 * cb) >> 8);
                        dst[0] = jdec_clamp8(rv);
                        dst[1] = jdec_clamp8(gv);
                        dst[2] = jdec_clamp8(bv);
                    }
                    dst += 3;
                }
            }
        }
    }
    *ow = d->w;
    *oh = d->h;
    return 1;
}

static int cr2_parse_ifd1_thumb(void *f, uint8_t *ifdbuf, int *orient_out,
                                unsigned *jpg_off_out, unsigned *jpg_len_out)
{
    uint8_t hdr[16];
    if (fos_port_read(f, hdr, 16) != 16 || hdr[0] != 'I' || hdr[1] != 'I' || u16le(hdr + 2) != 42)
        return 0;

    unsigned ifd = u32le(hdr + 4);
    int orient = 1;
    unsigned joff = 0, jlen = 0;

    for (int idx = 0; idx < 2 && ifd; idx++)
    {
        uint8_t cntb[2];
        if (fos_port_seek(f, (int) ifd) < 0 || fos_port_read(f, cntb, 2) != 2) { ifd = 0; break; }
        int n = u16le(cntb);
        if (n <= 0 || n > 128) { ifd = 0; break; }
        int ifd_bytes = n * 12 + 4;
        if (ifdbuf)
        {
            if (fos_port_read(f, ifdbuf, ifd_bytes) != ifd_bytes) { ifd = 0; break; }
            for (int i = 0; i < n; i++)
            {
                const uint8_t *ent = ifdbuf + i * 12;
                int tag = u16le(ent);
                unsigned val = u32le(ent + 8);
                if (idx == 0 && tag == 274) orient = (int) (val & 0xFFFFu);
                if (idx == 1)
                {
                    if (tag == 513) joff = val;
                    else if (tag == 514) jlen = val;
                }
            }
            ifd = u32le(ifdbuf + n * 12);
        }
        else
        {
            uint8_t ent[12];
            for (int i = 0; i < n; i++)
            {
                if (fos_port_read(f, ent, 12) != 12) { ifd = 0; break; }
                int tag = u16le(ent);
                unsigned val = u32le(ent + 8);
                if (idx == 0 && tag == 274) orient = (int) (val & 0xFFFFu);
                if (idx == 1)
                {
                    if (tag == 513) joff = val;
                    else if (tag == 514) jlen = val;
                }
            }
            uint8_t nextb[4];
            if (fos_port_read(f, nextb, 4) != 4) break;
            ifd = u32le(nextb);
        }
    }

    if (!joff || jlen < 64 || jlen > 65536) return 0;
    *orient_out = orient;
    *jpg_off_out = joff;
    *jpg_len_out = jlen;
    return 1;
}

static void cr2_blit_rgb_rect(const uint8_t *rgb, int sw, int sh, int orient,
                              uint8_t *dst_buf, int dst_pitch,
                              int bx, int by, int bw, int bh)
{
    int portrait = (orient == 6 || orient == 8);
    int dw = portrait ? (bh * sh / sw) : bw;
    if (dw > bw) dw = bw;
    if (dw < 1) dw = 1;
    int dx0 = bx + (bw - dw) / 2;

    for (int dy = 0; dy < bh; dy++)
    {
        uint8_t *dst = dst_buf + (by + dy) * dst_pitch + dx0;
        for (int dx = 0; dx < dw; dx++)
        {
            int sx, sy;
            if (orient == 6)
            {
                sx = dy * sw / bh;
                sy = sh - 1 - (dx * sh / dw);
            }
            else if (orient == 8)
            {
                sx = sw - 1 - (dy * sw / bh);
                sy = dx * sh / dw;
            }
            else if (orient == 3)
            {
                sx = sw - 1 - (dx * sw / dw);
                sy = sh - 1 - (dy * sh / bh);
            }
            else
            {
                sx = dx * sw / dw;
                sy = dy * sh / bh;
            }
            const uint8_t *q = rgb + (sy * sw + sx) * 3;
            dst[dx] = cr2_quant(q[0], q[1], q[2], dx0 + dx, by + dy);
        }
    }
}

int fos_print_load_cr2_sheet(const char *const *paths, int count, struct fos_print *p)
{
    cr2_quant_init();
    memset(p, 0, sizeof(*p));
    if (count <= 0) return 0;
    if (count > FOS_SHEET_MAX) count = FOS_SHEET_MAX;

    p->px = fos_port_alloc(FOS_PRINT_W * FOS_PRINT_H);
    if (!p->px) return 0;
    cr2_build_palette(p->pal);
    memset(p->px, 1, FOS_PRINT_W * FOS_PRINT_H); /* index 1 = RGB(0,0,0) black */
    p->x0 = 0;
    p->w = FOS_PRINT_W;

    uint8_t *ifdbuf = fos_port_alloc(128 * 12 + 4);
    struct jdec *jd = fos_port_alloc((int) sizeof(*jd));
    uint8_t *jbuf = fos_port_alloc(65536);
    uint8_t *rgb = fos_port_alloc(320 * 240 * 3);
    uint8_t *rowbuf = 0;
    int rowbuf_cap = 0;

    int rows = (count + 5) / 6;
    int y0 = (FOS_PRINT_H - rows * FOS_THUMB_H) / 2;

    for (int i = 0; i < count; i++)
    {
        int cx = (i % 6) * FOS_THUMB_W + FOS_SHEET_FX;
        int cy = y0 + (i / 6) * FOS_THUMB_H + FOS_SHEET_FY;
        int done = 0;
        if (paths && paths[i] && paths[i][0])
        {
            void *f = fos_port_open(paths[i], 0);
            if (f)
            {
                /* Fast path: CR2 IFD1 160x120 JPEG thumbnail (~14 KB, ~15x faster than IFD2) */
                if (jd && jbuf && rgb)
                {
                    int orient = 1;
                    unsigned joff = 0, jlen = 0;
                    if (cr2_parse_ifd1_thumb(f, ifdbuf, &orient, &joff, &jlen) &&
                        fos_port_seek(f, (int) joff) >= 0 &&
                        fos_port_read(f, jbuf, (int) jlen) == (int) jlen)
                    {
                        int jw = 0, jh = 0;
                        if (jdec_baseline_rgb(jd, jbuf, (int) jlen, rgb, 320, 240, &jw, &jh))
                        {
                            cr2_blit_rgb_rect(rgb, jw, jh, orient,
                                              p->px, FOS_PRINT_W, cx, cy, FOS_SHEET_FW, FOS_SHEET_FH);
                            done = 1;
                        }
                    }
                }
                /* Fallback: IFD2 uncompressed RGB preview */
                if (!done && fos_port_seek(f, 0) >= 0)
                {
                    int orient = 1, w = 0, h = 0;
                    unsigned strip_off = 0, strip_len = 0;
                    if (cr2_parse_ifd(f, ifdbuf, &orient, &w, &h, &strip_off, &strip_len))
                    {
                        if (!rowbuf)
                        {
                            rowbuf_cap = 256 * 1024;
                            while (rowbuf_cap >= 16 * 1024 && !rowbuf)
                            {
                                rowbuf = fos_port_alloc(rowbuf_cap);
                                if (!rowbuf) rowbuf_cap >>= 1;
                            }
                        }
                        if (rowbuf)
                        {
                            int row_bytes = w * 6;
                            int chunk_rows = rowbuf_cap / row_bytes;
                            if (chunk_rows > h) chunk_rows = h;
                            if (chunk_rows >= 1)
                                done = cr2_render_rect(f, strip_off, w, h, orient, rowbuf, chunk_rows,
                                                       p->px, FOS_PRINT_W, cx, cy, FOS_SHEET_FW, FOS_SHEET_FH, 0, 0);
                        }
                    }
                }
                fos_port_close(f);
            }
        }
        if (!done)
        {
            /* subtle dark-grey frame outline for missing/unreadable cell */
            memset(p->px + cy * FOS_PRINT_W + cx, 221, FOS_SHEET_FW);
            memset(p->px + (cy + FOS_SHEET_FH - 1) * FOS_PRINT_W + cx, 221, FOS_SHEET_FW);
            for (int yy = cy; yy < cy + FOS_SHEET_FH; yy++)
                p->px[yy * FOS_PRINT_W + cx] = p->px[yy * FOS_PRINT_W + cx + FOS_SHEET_FW - 1] = 221;
        }
    }

    fos_port_free(rowbuf);
    fos_port_free(rgb);
    fos_port_free(jbuf);
    fos_port_free(jd);
    fos_port_free(ifdbuf);
    return 1;
}
