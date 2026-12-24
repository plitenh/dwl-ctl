#ifndef PIXEL_TABLE_H
#define PIXEL_TABLE_H

#include <stddef.h>

/*
 * Fixed-size screen pixel table (色板 / 底板).
 * - units: px (integer screen pixels, same as grim / ABS_X|Y)
 * - origin: top-left (0,0)
 * - size: always width * height (volume does not change)
 * - #000000: empty board cell (unpainted). NOT a diff baseline.
 * - Primary fill path: color-class / gamut solid fill + white class borders
 *   (see px_boundary / px_paint). Frame-to-frame RGB diff is optional aux only.
 */
typedef struct {
    int width;
    int height;
    unsigned char *rgb; /* length width*height*3, row-major RGB */
} PixelTable;

int pixel_table_init(PixelTable *t, int width, int height); /* all #000000 */
void pixel_table_free(PixelTable *t);
void pixel_table_fill(PixelTable *t, unsigned char r, unsigned char g, unsigned char b);

int pixel_table_load_png(PixelTable *t, const char *path, char *errbuf, size_t errlen);
int pixel_table_save_png(const PixelTable *t, const char *path, char *errbuf, size_t errlen);

int pixel_table_get(const PixelTable *t, int x, int y, unsigned char *r, unsigned char *g, unsigned char *b);
int pixel_table_set(PixelTable *t, int x, int y, unsigned char r, unsigned char g, unsigned char b);

#endif
