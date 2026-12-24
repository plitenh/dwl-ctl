#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "px_change.h"

static void set_err(char *errbuf, size_t errlen, const char *msg) {
    if (errbuf && errlen) {
        snprintf(errbuf, errlen, "%s", msg);
    }
}

void change_mask_free(ChangeMask *m) {
    if (!m) {
        return;
    }
    free(m->mask);
    memset(m, 0, sizeof(*m));
}

int px_change_extract(const PixelTable *current,
                      const PixelTable *baseline,
                      int threshold,
                      ChangeMask *out,
                      char *errbuf,
                      size_t errlen) {
    if (!current || !current->rgb || !out) {
        set_err(errbuf, errlen, "px_change: need current and out");
        return -1;
    }
    if (baseline && (baseline->width != current->width || baseline->height != current->height || !baseline->rgb)) {
        set_err(errbuf, errlen, "px_change: baseline size mismatch");
        return -1;
    }

    int w = current->width;
    int h = current->height;
    unsigned char *mask = calloc((size_t)w * (size_t)h, 1);
    if (!mask) {
        set_err(errbuf, errlen, "px_change: oom");
        return -1;
    }

    int thr = threshold < 0 ? 0 : threshold;
    int count = 0;
    int min_x = w, min_y = h, max_x = -1, max_y = -1;
    const unsigned char *a = current->rgb;
    const unsigned char *b = baseline ? baseline->rgb : NULL;

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            size_t i = (size_t)y * (size_t)w + (size_t)x;
            size_t o = i * 3u;
            int br = b ? b[o] : 0;
            int bg = b ? b[o + 1u] : 0;
            int bb = b ? b[o + 2u] : 0;
            int dist = abs((int)a[o] - br) + abs((int)a[o + 1u] - bg) + abs((int)a[o + 2u] - bb);
            if (dist > thr) {
                mask[i] = 1;
                count++;
                if (x < min_x) {
                    min_x = x;
                }
                if (y < min_y) {
                    min_y = y;
                }
                if (x > max_x) {
                    max_x = x;
                }
                if (y > max_y) {
                    max_y = y;
                }
            }
        }
    }

    out->width = w;
    out->height = h;
    out->mask = mask;
    out->count = count;
    out->threshold = thr;
    if (count == 0) {
        out->bx = out->by = out->bw = out->bh = 0;
    } else {
        out->bx = min_x;
        out->by = min_y;
        out->bw = max_x - min_x + 1;
        out->bh = max_y - min_y + 1;
    }
    return 0;
}

int px_change_to_table(const PixelTable *current, const ChangeMask *mask, PixelTable *out, char *errbuf, size_t errlen) {
    if (!current || !mask || !out || !current->rgb || !mask->mask) {
        set_err(errbuf, errlen, "px_change_to_table: bad args");
        return -1;
    }
    if (mask->width != current->width || mask->height != current->height) {
        set_err(errbuf, errlen, "px_change_to_table: size mismatch");
        return -1;
    }
    if (pixel_table_init(out, current->width, current->height) < 0) {
        set_err(errbuf, errlen, "px_change_to_table: oom");
        return -1;
    }
    size_t n = (size_t)current->width * (size_t)current->height;
    for (size_t i = 0; i < n; i++) {
        if (mask->mask[i]) {
            out->rgb[i * 3u] = current->rgb[i * 3u];
            out->rgb[i * 3u + 1u] = current->rgb[i * 3u + 1u];
            out->rgb[i * 3u + 2u] = current->rgb[i * 3u + 2u];
        }
    }
    return 0;
}

int change_mask_save_png(const ChangeMask *mask, const char *path, char *errbuf, size_t errlen) {
    if (!mask || !mask->mask) {
        set_err(errbuf, errlen, "change_mask_save: bad mask");
        return -1;
    }
    PixelTable t;
    if (pixel_table_init(&t, mask->width, mask->height) < 0) {
        set_err(errbuf, errlen, "change_mask_save: oom");
        return -1;
    }
    size_t n = (size_t)mask->width * (size_t)mask->height;
    for (size_t i = 0; i < n; i++) {
        unsigned char v = mask->mask[i] ? 255 : 0;
        t.rgb[i * 3u] = v;
        t.rgb[i * 3u + 1u] = v;
        t.rgb[i * 3u + 2u] = v;
    }
    int rc = pixel_table_save_png(&t, path, errbuf, errlen);
    pixel_table_free(&t);
    return rc;
}
