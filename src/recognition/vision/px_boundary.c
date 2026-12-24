#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "px_boundary.h"

static void set_err(char *errbuf, size_t errlen, const char *msg) {
    if (errbuf && errlen) {
        snprintf(errbuf, errlen, "%s", msg);
    }
}

static void unpack_class(unsigned int id, int quant_bits, int *qr, int *qg, int *qb) {
    if (quant_bits >= 8) {
        *qr = (int)((id >> 16) & 255u);
        *qg = (int)((id >> 8) & 255u);
        *qb = (int)(id & 255u);
        return;
    }
    unsigned int mask = (1u << quant_bits) - 1u;
    *qb = (int)(id & mask);
    *qg = (int)((id >> quant_bits) & mask);
    *qr = (int)((id >> (2 * quant_bits)) & mask);
}

static int class_l1(unsigned int a, unsigned int b, int quant_bits) {
    int ar, ag, ab, br, bg, bb;
    unpack_class(a, quant_bits, &ar, &ag, &ab);
    unpack_class(b, quant_bits, &br, &bg, &bb);
    int dr = ar > br ? ar - br : br - ar;
    int dg = ag > bg ? ag - bg : bg - ag;
    int db = ab > bb ? ab - bb : bb - ab;
    return dr + dg + db;
}

static unsigned int class_id(unsigned char r, unsigned char g, unsigned char b, int quant_bits) {
    if (quant_bits >= 8) {
        return ((unsigned int)r << 16) | ((unsigned int)g << 8) | (unsigned int)b;
    }
    if (quant_bits < 1) {
        quant_bits = 1;
    }
    int shift = 8 - quant_bits;
    unsigned int qr = (unsigned int)(r >> shift);
    unsigned int qg = (unsigned int)(g >> shift);
    unsigned int qb = (unsigned int)(b >> shift);
    return (qr << (2 * quant_bits)) | (qg << quant_bits) | qb;
}

static int clampi(int v, int lo, int hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

/*
 * Fill stage: supersample with step fill_step_px (e.g. 0.1 → ss=10).
 * Paint solid white in SS space along recognized unit edges, then box-filter
 * down to screen pixels (coverage → white intensity on black board).
 */
static int fill_edges_subpixel(const unsigned int *cls,
                               const unsigned char *active,
                               int w,
                               int h,
                               int quant_bits,
                               int edge_min,
                               double fill_step_px,
                               double stroke_width_px,
                               PixelTable *board_out,
                               char *errbuf,
                               size_t errlen) {
    if (fill_step_px <= 0.0) {
        fill_step_px = 0.1;
    }
    if (stroke_width_px <= 0.0) {
        stroke_width_px = fill_step_px;
    }

    int ss = (int)lround(1.0 / fill_step_px);
    if (ss < 2) {
        ss = 2;
    }
    if (ss > 20) {
        ss = 20; /* cap memory */
    }

    int sw = w * ss;
    int sh = h * ss;
    size_t bits = (size_t)sw * (size_t)sh;
    size_t bytes = (bits + 7u) / 8u;
    unsigned char *ssmask = calloc(bytes, 1);
    if (!ssmask) {
        set_err(errbuf, errlen, "px_boundary: oom ss mask");
        return -1;
    }

    /* Exact SS width (not 2*half+1 which over-paints). */
    int width_ss = (int)lround(stroke_width_px / fill_step_px);
    if (width_ss < 1) {
        width_ss = 1;
    }

#define SS_SET(sx, sy)                                                                 \
    do {                                                                               \
        int _sx = (sx), _sy = (sy);                                                    \
        if (_sx >= 0 && _sx < sw && _sy >= 0 && _sy < sh) {                            \
            size_t _i = (size_t)_sy * (size_t)sw + (size_t)_sx;                        \
            ssmask[_i >> 3] |= (unsigned char)(1u << (_i & 7u));                        \
        }                                                                              \
    } while (0)

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            size_t i = (size_t)y * (size_t)w + (size_t)x;
            if (!active[i]) {
                continue;
            }
            unsigned int c = cls[i];

            /*
             * Single-sided hairline: attach stroke to the lower/left cell only
             * (at the shared edge), avoid painting both neighbors (was ~2px thick).
             */
            if (x + 1 < w) {
                size_t j = i + 1u;
                if (active[j] && class_l1(c, cls[j], quant_bits) >= edge_min) {
                    /* Just inside left cell, against the shared edge. */
                    int cx0 = (x + 1) * ss - width_ss;
                    int y0 = y * ss;
                    int y1 = (y + 1) * ss;
                    for (int sy = y0; sy < y1; sy++) {
                        for (int dx = 0; dx < width_ss; dx++) {
                            SS_SET(cx0 + dx, sy);
                        }
                    }
                }
            }
            if (y + 1 < h) {
                size_t j = i + (size_t)w;
                if (active[j] && class_l1(c, cls[j], quant_bits) >= edge_min) {
                    int cy0 = (y + 1) * ss - width_ss;
                    int x0 = x * ss;
                    int x1 = (x + 1) * ss;
                    for (int sx = x0; sx < x1; sx++) {
                        for (int dy = 0; dy < width_ss; dy++) {
                            SS_SET(sx, cy0 + dy);
                        }
                    }
                }
            }
        }
    }
#undef SS_SET

    /*
     * Coverage → white. Hairlines only occupy fill_step of a pixel; normalize by
     * stroke footprint so 0.1px strokes stay bright without widening.
     */
    double foot = (double)width_ss / (double)ss; /* fraction of pixel crossed by stroke */
    if (foot < 1e-6) {
        foot = 1e-6;
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int on = 0;
            int total = ss * ss;
            for (int sy = 0; sy < ss; sy++) {
                for (int sx = 0; sx < ss; sx++) {
                    size_t ii = ((size_t)(y * ss + sy) * (size_t)sw) + (size_t)(x * ss + sx);
                    if (ssmask[ii >> 3] & (unsigned char)(1u << (ii & 7u))) {
                        on++;
                    }
                }
            }
            if (on <= 0) {
                continue;
            }
            double cov = (double)on / (double)total;
            double intense = cov / foot; /* 1.0 when stroke fully fills its strip */
            if (intense > 1.0) {
                intense = 1.0;
            }
            unsigned char v = (unsigned char)clampi((int)(intense * 255.0 + 0.5), 1, 255);
            size_t o = ((size_t)y * (size_t)w + (size_t)x) * 3u;
            board_out->rgb[o] = v;
            board_out->rgb[o + 1u] = v;
            board_out->rgb[o + 2u] = v;
        }
    }

    free(ssmask);
    return 0;
}

int px_paint_board(const PixelTable *observation,
                   PxPaintParams params,
                   PixelTable *board_out,
                   char *errbuf,
                   size_t errlen) {
    return px_boundary_model(observation, NULL, params, board_out, errbuf, errlen);
}

int px_boundary_model(const PixelTable *observation,
                      const ChangeMask *mask,
                      PxPaintParams params,
                      PixelTable *board_out,
                      char *errbuf,
                      size_t errlen) {
    if (!observation || !observation->rgb || !board_out) {
        set_err(errbuf, errlen, "px_boundary: need observation/out");
        return -1;
    }
    if (mask &&
        (mask->width != observation->width || mask->height != observation->height || !mask->mask)) {
        set_err(errbuf, errlen, "px_boundary: mask size mismatch");
        return -1;
    }

    int quant_bits = params.quant_bits;
    if (quant_bits < 1) {
        quant_bits = 1;
    }
    if (quant_bits > 8) {
        quant_bits = 8;
    }
    int edge_min = params.edge_min < 1 ? 1 : params.edge_min;

    int w = observation->width;
    int h = observation->height;
    if (pixel_table_init(board_out, w, h) < 0) {
        set_err(errbuf, errlen, "px_boundary: oom");
        return -1;
    }

    size_t n = (size_t)w * (size_t)h;
    unsigned int *cls = malloc(n * sizeof(unsigned int));
    unsigned char *active = calloc(n, 1);
    if (!cls || !active) {
        free(cls);
        free(active);
        pixel_table_free(board_out);
        set_err(errbuf, errlen, "px_boundary: oom");
        return -1;
    }

    /* Stage 1 — recognize (integer px). */
    for (size_t i = 0; i < n; i++) {
        if (mask && !mask->mask[i]) {
            continue;
        }
        size_t o = i * 3u;
        cls[i] = class_id(observation->rgb[o], observation->rgb[o + 1u], observation->rgb[o + 2u], quant_bits);
        active[i] = 1;
    }

    /* Stage 2 — fill at fill_step_px (default 0.1). */
    int rc = fill_edges_subpixel(cls,
                                 active,
                                 w,
                                 h,
                                 quant_bits,
                                 edge_min,
                                 params.fill_step_px,
                                 params.stroke_width_px,
                                 board_out,
                                 errbuf,
                                 errlen);

    free(cls);
    free(active);
    return rc;
}
