/* fos_print: reading a print (the BMP the darkroom writes, fos_dev.c).
 *
 * Kept apart from the darkroom so every build can show prints: the shelf's
 * sample of each film is one, also in builds made --no-darkroom.
 */

#include "fos.h"
#include "fos_dev.h"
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
static const uint8_t cr2_srgb_lut[256] =
{
      0,  21,  28,  34,  39,  43,  46,  50,  53,  56,  59,  61,  64,  66,  68,  70,
     72,  74,  76,  78,  80,  82,  84,  85,  87,  89,  90,  92,  93,  95,  96,  98,
     99, 101, 102, 103, 105, 106, 107, 109, 110, 111, 112, 114, 115, 116, 117, 118,
    119, 120, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135,
    136, 137, 138, 139, 140, 141, 142, 143, 144, 144, 145, 146, 147, 148, 149, 150,
    151, 151, 152, 153, 154, 155, 156, 156, 157, 158, 159, 160, 160, 161, 162, 163,
    164, 164, 165, 166, 167, 167, 168, 169, 170, 170, 171, 172, 173, 173, 174, 175,
    175, 176, 177, 178, 178, 179, 180, 180, 181, 182, 182, 183, 184, 184, 185, 186,
    186, 187, 188, 188, 189, 190, 190, 191, 192, 192, 193, 194, 194, 195, 195, 196,
    197, 197, 198, 199, 199, 200, 200, 201, 202, 202, 203, 203, 204, 205, 205, 206,
    206, 207, 207, 208, 209, 209, 210, 210, 211, 212, 212, 213, 213, 214, 214, 215,
    215, 216, 217, 217, 218, 218, 219, 219, 220, 220, 221, 221, 222, 223, 223, 224,
    224, 225, 225, 226, 226, 227, 227, 228, 228, 229, 229, 230, 230, 231, 231, 232,
    232, 233, 233, 234, 234, 235, 235, 236, 236, 237, 237, 238, 238, 239, 239, 240,
    240, 241, 241, 242, 242, 243, 243, 244, 244, 245, 245, 246, 246, 247, 247, 248,
    248, 249, 249, 249, 250, 250, 251, 251, 252, 252, 253, 253, 254, 254, 255, 255,
};

static uint8_t cr2_quant(int r, int g, int b, int x, int y)
{
    static const int8_t bayer[4] = { -18, 6, 18, -6 };
    int d = bayer[((y & 1) << 1) | (x & 1)];
    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    if (mx - mn <= 14)
    {
        int l = (r * 77 + g * 150 + b * 29) >> 8;
        int gi = (l + (d >> 2)) * 23 / 255;
        if (gi < 0) gi = 0;
        if (gi > 23) gi = 23;
        return (uint8_t) (217 + gi);
    }
    int ri = (r + d) * 5 / 255;
    int gi = (g + d) * 5 / 255;
    int bi = (b + d) * 5 / 255;
    if (ri < 0) ri = 0; else if (ri > 5) ri = 5;
    if (gi < 0) gi = 0; else if (gi > 5) gi = 5;
    if (bi < 0) bi = 0; else if (bi > 5) bi = 5;
    return (uint8_t) (1 + ri * 36 + gi * 6 + bi);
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

    int ok = (fos_port_seek(f, (int) strip_off) >= 0);
    if (ok && !portrait)
    {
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
            for (int dx = 0; dx < bw; dx++)
            {
                int sx = (orient == 3) ? (w - 1 - (dx * w / bw)) : (dx * w / bw);
                const uint8_t *q = src_row + sx * 6;
                int rv = ((int) u16le(q)     - 2048) >> 4;
                int gv = ((int) u16le(q + 2) - 2048) >> 4;
                int bv = ((int) u16le(q + 4) - 2048) >> 4;
                if (rv < 0) rv = 0; else if (rv > 255) rv = 255;
                if (gv < 0) gv = 0; else if (gv > 255) gv = 255;
                if (bv < 0) bv = 0; else if (bv > 255) bv = 255;
                dst[dx] = cr2_quant(cr2_srgb_lut[rv], cr2_srgb_lut[gv], cr2_srgb_lut[bv], bx + dx, by + dy);
            }
        }
    }
    else if (ok && portrait)
    {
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
                    int sx = (orient == 6) ? (dy * w / bh) : (w - 1 - (dy * w / bh));
                    const uint8_t *q = src_row + sx * 6;
                    int rv = ((int) u16le(q)     - 2048) >> 4;
                    int gv = ((int) u16le(q + 2) - 2048) >> 4;
                    int bv = ((int) u16le(q + 4) - 2048) >> 4;
                    if (rv < 0) rv = 0; else if (rv > 255) rv = 255;
                    if (gv < 0) gv = 0; else if (gv > 255) gv = 255;
                    if (bv < 0) bv = 0; else if (bv > 255) bv = 255;
                    uint8_t cr = cr2_srgb_lut[rv], cg = cr2_srgb_lut[gv], cb = cr2_srgb_lut[bv];
                    uint8_t *dst = dst_buf + (by + dy) * dst_pitch;
                    for (int dx = c0; dx <= c1; dx++)
                        dst[dx] = cr2_quant(cr, cg, cb, dx, by + dy);
                }
            }
        }
    }
    return ok;
}

int fos_print_load_cr2_preview(const char *path, struct fos_print *p)
{
    memset(p, 0, sizeof(*p));
    void *f = fos_port_open(path, 0);
    if (!f) return 0;

    uint8_t *ifdbuf = fos_port_alloc(128 * 12 + 4);
    int orient = 1, w = 0, h = 0;
    unsigned strip_off = 0, strip_len = 0;
    int parsed = cr2_parse_ifd(f, ifdbuf, &orient, &w, &h, &strip_off, &strip_len);
    fos_port_free(ifdbuf);
    if (!parsed)
    {
        fos_port_close(f);
        return 0;
    }

    cr2_build_palette(p->pal);

    unsigned row_bytes = (unsigned) w * 6u;
    int chunk_rows = 128;
    if (chunk_rows > h) chunk_rows = h;
    p->px = fos_port_alloc(FOS_PRINT_W * FOS_PRINT_H);
    uint8_t *rowbuf = 0;
    while (chunk_rows >= 1 && !rowbuf)
    {
        rowbuf = fos_port_alloc((int) ((unsigned) chunk_rows * row_bytes));
        if (!rowbuf) chunk_rows >>= 1;
    }
    if (!p->px || !rowbuf)
    {
        fos_port_free(rowbuf);
        fos_print_free(p);
        fos_port_close(f);
        return 0;
    }

    if (orient == 6 || orient == 8)
        memset(p->px, 1, FOS_PRINT_W * FOS_PRINT_H); /* index 1 = RGB(0,0,0) black */

    int dx0 = 0, dw = FOS_PRINT_W;
    int ok = cr2_render_rect(f, strip_off, w, h, orient, rowbuf, chunk_rows,
                             p->px, FOS_PRINT_W, 0, 0, FOS_PRINT_W, FOS_PRINT_H, &dx0, &dw);
    p->x0 = (uint16_t) dx0;
    p->w = (uint16_t) dw;

    fos_port_free(rowbuf);
    fos_port_close(f);
    if (!ok) fos_print_free(p);
    return ok;
}

int fos_print_load_cr2_sheet(const char *const *paths, int count, struct fos_print *p)
{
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
    int rowbuf_cap = 512 * 1024;
    uint8_t *rowbuf = 0;
    while (rowbuf_cap >= 16 * 1024 && !rowbuf)
    {
        rowbuf = fos_port_alloc(rowbuf_cap);
        if (!rowbuf) rowbuf_cap >>= 1;
    }

    int rows = (count + 5) / 6;
    int y0 = (FOS_PRINT_H - rows * FOS_THUMB_H) / 2;

    for (int i = 0; i < count; i++)
    {
        int cx = (i % 6) * FOS_THUMB_W + FOS_SHEET_FX;
        int cy = y0 + (i / 6) * FOS_THUMB_H + FOS_SHEET_FY;
        int done = 0;
        if (paths && paths[i] && paths[i][0] && rowbuf)
        {
            void *f = fos_port_open(paths[i], 0);
            if (f)
            {
                int orient = 1, w = 0, h = 0;
                unsigned strip_off = 0, strip_len = 0;
                if (cr2_parse_ifd(f, ifdbuf, &orient, &w, &h, &strip_off, &strip_len))
                {
                    int row_bytes = w * 6;
                    int chunk_rows = rowbuf_cap / row_bytes;
                    if (chunk_rows > h) chunk_rows = h;
                    if (chunk_rows >= 1)
                        done = cr2_render_rect(f, strip_off, w, h, orient, rowbuf, chunk_rows,
                                               p->px, FOS_PRINT_W, cx, cy, FOS_SHEET_FW, FOS_SHEET_FH, 0, 0);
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
    fos_port_free(ifdbuf);
    return 1;
}
