#ifndef PX_CHANGE_H
#define PX_CHANGE_H

#include <stddef.h>

#include "pixel_table.h"

/*
 * Optional auxiliary: ROI / frame-to-frame mask helpers.
 * NOT the primary board model. #000000 on the pixel table means "unpainted
 * board cell", not "diff against black". Prefer px_paint / px_boundary.
 */
typedef struct {
    int width;
    int height;
    unsigned char *mask; /* 1 = selected, 0 = leave board black */
    int count;
    int bx;
    int by;
    int bw;
    int bh;
    int threshold;
} ChangeMask;

void change_mask_free(ChangeMask *m);

int px_change_extract(const PixelTable *current,
                      const PixelTable *other,
                      int threshold,
                      ChangeMask *out,
                      char *errbuf,
                      size_t errlen);

int px_change_to_table(const PixelTable *current, const ChangeMask *mask, PixelTable *out, char *errbuf, size_t errlen);

int change_mask_save_png(const ChangeMask *mask, const char *path, char *errbuf, size_t errlen);

#endif
