#ifndef PX_REGIONS_H
#define PX_REGIONS_H

#include <stddef.h>
#include <stdio.h>

#include "pixel_table.h"
#include "px_boundary.h"

/*
 * Serialize recognized color-class regions:
 * - color semantics from observation mean RGB
 * - center = area centroid (px)
 * - interference filter (heuristic; tunable by task agent)
 */
typedef struct {
    int min_area;           /* drop speckles */
    double max_area_ratio;  /* drop giants (wallpaper / full panels) as interference */
    double min_fill_ratio;  /* area / bbox_area */
    double max_aspect;      /* max(w/h, h/w) */
    int drop_touching_border_giant; /* 1: drop large border-touching blobs */
} PxRegionFilter;

static inline PxRegionFilter px_region_filter_default(void) {
    PxRegionFilter f;
    f.min_area = 64;
    f.max_area_ratio = 0.20;
    f.min_fill_ratio = 0.12;
    f.max_aspect = 15.0;
    f.drop_touching_border_giant = 1;
    return f;
}

typedef struct {
    int id;
    unsigned int class_id;
    int area;
    double center_x; /* px, may be fractional */
    double center_y;
    int cx; /* rounded px */
    int cy;
    int bx, by, bw, bh;
    unsigned char mean_r, mean_g, mean_b;
    int kept; /* 1 kept, 0 rejected as interference */
    const char *reject_reason;
} PxRegion;

typedef struct {
    PxRegion *items;
    int count;
    int kept;
    int rejected;
    int width;
    int height;
} PxRegionList;

void px_region_list_free(PxRegionList *list);

int px_regions_extract(const PixelTable *observation,
                       PxPaintParams paint,
                       PxRegionFilter filter,
                       PxRegionList *out,
                       char *errbuf,
                       size_t errlen);

int px_regions_write_json(const PxRegionList *list,
                          const PxPaintParams *paint,
                          const PxRegionFilter *filter,
                          const char *observation_path,
                          FILE *fp);

/* Convenience: extract + write path. */
int px_serialize(const PixelTable *observation,
                 const char *observation_path,
                 const char *json_path,
                 PxPaintParams paint,
                 PxRegionFilter filter,
                 char *errbuf,
                 size_t errlen);

#endif
