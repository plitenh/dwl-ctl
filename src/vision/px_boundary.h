#ifndef PX_BOUNDARY_H
#define PX_BOUNDARY_H

#include <stddef.h>

#include "pixel_table.h"
#include "px_change.h"

typedef struct {
    int quant_bits;     /* recognition only */
    int edge_min;       /* recognition: min class L1 */
    double fill_step_px; /* fill grid step after recognition; default 0.1 */
    double stroke_width_px; /* white stroke width in screen px; default 1.0 */
} PxPaintParams;

static inline PxPaintParams px_paint_params_default(void) {
    PxPaintParams p;
    p.quant_bits = 5;
    p.edge_min = 3; /* less sensitive: fewer weak class borders */
    p.fill_step_px = 0.1;    /* recognize then fill on 0.1px grid */
    p.stroke_width_px = 0.1;  /* hairline = one fill step; avoid 1px dual-side bloat */
    return p;
}

/*
 * Stage1 recognize (integer class grid) → Stage2 fill on fill_step_px grid
 * (default 0.1px), white stroke of stroke_width_px on black board.
 */
int px_boundary_model(const PixelTable *observation,
                      const ChangeMask *mask,
                      PxPaintParams params,
                      PixelTable *board_out,
                      char *errbuf,
                      size_t errlen);

int px_paint_board(const PixelTable *observation,
                   PxPaintParams params,
                   PixelTable *board_out,
                   char *errbuf,
                   size_t errlen);

#endif
