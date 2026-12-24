#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "px_regions.h"

static void set_err(char *errbuf, size_t errlen, const char *msg) {
    if (errbuf && errlen) {
        snprintf(errbuf, errlen, "%s", msg);
    }
}

static unsigned int class_id_at(const PixelTable *obs, int x, int y, int quant_bits) {
    size_t o = ((size_t)y * (size_t)obs->width + (size_t)x) * 3u;
    unsigned char r = obs->rgb[o], g = obs->rgb[o + 1u], b = obs->rgb[o + 2u];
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

static int uf_find(int *parent, int x) {
    while (parent[x] != x) {
        parent[x] = parent[parent[x]];
        x = parent[x];
    }
    return x;
}

static void uf_union(int *parent, int a, int b) {
    a = uf_find(parent, a);
    b = uf_find(parent, b);
    if (a != b) {
        parent[b] = a;
    }
}

void px_region_list_free(PxRegionList *list) {
    if (!list) {
        return;
    }
    free(list->items);
    memset(list, 0, sizeof(*list));
}

static int passes_filter(const PxRegion *r, int w, int h, const PxRegionFilter *f, const char **reason) {
    long screen = (long)w * (long)h;
    if (r->area < f->min_area) {
        *reason = "min_area";
        return 0;
    }
    if (screen > 0 && (double)r->area / (double)screen > f->max_area_ratio) {
        *reason = "max_area_ratio";
        return 0;
    }
    long bbox_a = (long)r->bw * (long)r->bh;
    if (bbox_a <= 0) {
        *reason = "empty_bbox";
        return 0;
    }
    double fill = (double)r->area / (double)bbox_a;
    if (fill < f->min_fill_ratio) {
        *reason = "min_fill_ratio";
        return 0;
    }
    double aspect = r->bw >= r->bh ? (double)r->bw / (double)r->bh : (double)r->bh / (double)r->bw;
    if (aspect > f->max_aspect) {
        *reason = "max_aspect";
        return 0;
    }
    if (f->drop_touching_border_giant) {
        int touch = 0;
        if (r->bx <= 0) {
            touch++;
        }
        if (r->by <= 0) {
            touch++;
        }
        if (r->bx + r->bw >= w) {
            touch++;
        }
        if (r->by + r->bh >= h) {
            touch++;
        }
        if (touch >= 2 && (double)r->area / (double)screen > f->max_area_ratio * 0.5) {
            *reason = "border_giant";
            return 0;
        }
    }
    *reason = NULL;
    return 1;
}

int px_regions_extract(const PixelTable *observation,
                       PxPaintParams paint,
                       PxRegionFilter filter,
                       PxRegionList *out,
                       char *errbuf,
                       size_t errlen) {
    if (!observation || !observation->rgb || !out) {
        set_err(errbuf, errlen, "px_regions: bad args");
        return -1;
    }
    memset(out, 0, sizeof(*out));
    int w = observation->width;
    int h = observation->height;
    int quant_bits = paint.quant_bits;
    if (quant_bits < 1) {
        quant_bits = 1;
    }
    if (quant_bits > 8) {
        quant_bits = 8;
    }

    size_t n = (size_t)w * (size_t)h;
    unsigned int *cls = malloc(n * sizeof(unsigned int));
    int *parent = malloc(n * sizeof(int));
    if (!cls || !parent) {
        free(cls);
        free(parent);
        set_err(errbuf, errlen, "px_regions: oom");
        return -1;
    }

    for (size_t i = 0; i < n; i++) {
        int x = (int)(i % (size_t)w);
        int y = (int)(i / (size_t)w);
        cls[i] = class_id_at(observation, x, y, quant_bits);
        parent[i] = (int)i;
    }

    /* 4-connected same-class union. */
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            size_t i = (size_t)y * (size_t)w + (size_t)x;
            if (x + 1 < w) {
                size_t j = i + 1u;
                if (cls[i] == cls[j]) {
                    uf_union(parent, (int)i, (int)j);
                }
            }
            if (y + 1 < h) {
                size_t j = i + (size_t)w;
                if (cls[i] == cls[j]) {
                    uf_union(parent, (int)i, (int)j);
                }
            }
        }
    }

    int *root_index = malloc(n * sizeof(int));
    if (!root_index) {
        free(cls);
        free(parent);
        set_err(errbuf, errlen, "px_regions: oom index");
        return -1;
    }
    for (size_t i = 0; i < n; i++) {
        root_index[i] = -1;
    }

    int region_count = 0;
    for (size_t i = 0; i < n; i++) {
        int r = uf_find(parent, (int)i);
        if (root_index[r] < 0) {
            root_index[r] = region_count++;
        }
    }

    PxRegion *items = calloc((size_t)region_count, sizeof(PxRegion));
    long long *sum_x = calloc((size_t)region_count, sizeof(long long));
    long long *sum_y = calloc((size_t)region_count, sizeof(long long));
    long long *sum_r = calloc((size_t)region_count, sizeof(long long));
    long long *sum_g = calloc((size_t)region_count, sizeof(long long));
    long long *sum_b = calloc((size_t)region_count, sizeof(long long));
    if (!items || !sum_x || !sum_y || !sum_r || !sum_g || !sum_b) {
        free(items);
        free(sum_x);
        free(sum_y);
        free(sum_r);
        free(sum_g);
        free(sum_b);
        free(root_index);
        free(cls);
        free(parent);
        set_err(errbuf, errlen, "px_regions: oom agg");
        return -1;
    }

    for (int k = 0; k < region_count; k++) {
        items[k].bx = w;
        items[k].by = h;
        items[k].bw = 0;
        items[k].bh = 0;
    }

    for (size_t i = 0; i < n; i++) {
        int root = uf_find(parent, (int)i);
        int k = root_index[root];
        int x = (int)(i % (size_t)w);
        int y = (int)(i / (size_t)w);
        size_t o = i * 3u;
        if (items[k].area == 0) {
            items[k].class_id = cls[i];
        }
        items[k].area++;
        sum_x[k] += x;
        sum_y[k] += y;
        sum_r[k] += observation->rgb[o];
        sum_g[k] += observation->rgb[o + 1u];
        sum_b[k] += observation->rgb[o + 2u];
        if (x < items[k].bx) {
            items[k].bx = x;
        }
        if (y < items[k].by) {
            items[k].by = y;
        }
        if (x > items[k].bw) {
            items[k].bw = x; /* temp max x */
        }
        if (y > items[k].bh) {
            items[k].bh = y; /* temp max y */
        }
    }

    int kept = 0, rejected = 0;
    for (int k = 0; k < region_count; k++) {
        int max_x = items[k].bw;
        int max_y = items[k].bh;
        items[k].id = k;
        items[k].bw = max_x - items[k].bx + 1;
        items[k].bh = max_y - items[k].by + 1;
        items[k].center_x = items[k].area ? (double)sum_x[k] / (double)items[k].area : 0.0;
        items[k].center_y = items[k].area ? (double)sum_y[k] / (double)items[k].area : 0.0;
        items[k].cx = (int)lround(items[k].center_x);
        items[k].cy = (int)lround(items[k].center_y);
        if (items[k].area > 0) {
            items[k].mean_r = (unsigned char)(sum_r[k] / items[k].area);
            items[k].mean_g = (unsigned char)(sum_g[k] / items[k].area);
            items[k].mean_b = (unsigned char)(sum_b[k] / items[k].area);
        }
        const char *reason = NULL;
        if (passes_filter(&items[k], w, h, &filter, &reason)) {
            items[k].kept = 1;
            items[k].reject_reason = NULL;
            kept++;
        } else {
            items[k].kept = 0;
            items[k].reject_reason = reason;
            rejected++;
        }
    }

    free(sum_x);
    free(sum_y);
    free(sum_r);
    free(sum_g);
    free(sum_b);
    free(root_index);
    free(cls);
    free(parent);

    /* Compact to kept-only form (delta vs empty/#000000 board). */
    PxRegion *kept_items = NULL;
    if (kept > 0) {
        kept_items = malloc((size_t)kept * sizeof(PxRegion));
        if (!kept_items) {
            free(items);
            set_err(errbuf, errlen, "px_regions: oom compact");
            return -1;
        }
        int j = 0;
        for (int k = 0; k < region_count; k++) {
            if (items[k].kept) {
                kept_items[j] = items[k];
                kept_items[j].id = j;
                j++;
            }
        }
    }
    free(items);

    out->items = kept_items;
    out->count = kept; /* form length = kept only */
    out->kept = kept;
    out->rejected = rejected;
    out->width = w;
    out->height = h;
    return 0;
}

int px_regions_write_json(const PxRegionList *list,
                          const PxPaintParams *paint,
                          const PxRegionFilter *filter,
                          const char *observation_path,
                          FILE *fp) {
    if (!list || !fp) {
        return -1;
    }
    fprintf(fp, "{\n");
    fprintf(fp, "  \"version\": 1,\n");
    fprintf(fp, "  \"kind\": \"pixel_form\",\n");
    fprintf(fp, "  \"transfer\": \"serialize_form_not_image\",\n");
    fprintf(fp, "  \"baseline\": \"#000000\",\n");
    fprintf(fp, "  \"encoding\": \"delta_vs_empty_board\",\n");
    fprintf(fp, "  \"units\": \"px\",\n");
    fprintf(fp, "  \"origin\": \"top-left\",\n");
    fprintf(fp, "  \"observation\": \"%s\",\n", observation_path ? observation_path : "");
    fprintf(fp, "  \"size\": {\"w\": %d, \"h\": %d},\n", list->width, list->height);
    fprintf(fp,
            "  \"recognize\": {\"quant_bits\": %d, \"edge_min\": %d},\n",
            paint ? paint->quant_bits : 0,
            paint ? paint->edge_min : 0);
    fprintf(fp,
            "  \"fill\": {\"fill_step_px\": %.3f, \"stroke_width_px\": %.3f},\n",
            paint ? paint->fill_step_px : 0.1,
            paint ? paint->stroke_width_px : 0.1);
    fprintf(fp,
            "  \"filter\": {\"min_area\": %d, \"max_area_ratio\": %.3f, \"min_fill_ratio\": %.3f, "
            "\"max_aspect\": %.1f, \"drop_touching_border_giant\": %s},\n",
            filter ? filter->min_area : 0,
            filter ? filter->max_area_ratio : 0.0,
            filter ? filter->min_fill_ratio : 0.0,
            filter ? filter->max_aspect : 0.0,
            filter && filter->drop_touching_border_giant ? "true" : "false");
    fprintf(fp,
            "  \"stats\": {\"form_regions\": %d, \"kept\": %d, \"rejected_interference\": %d, "
            "\"raw_board_bytes_rgb\": %lld, \"note\": \"form is diff vs empty black board\"},\n",
            list->count,
            list->kept,
            list->rejected,
            (long long)list->width * (long long)list->height * 3ll);
    fprintf(fp,
            "  \"note\": \"Downstream should pass this form (not PNG). Empty/#000000 board => "
            "regions:[]. color=obs mean RGB; center=centroid; interference filter heuristic\",\n");
    fprintf(fp, "  \"regions\": [\n");

    int first = 1;
    for (int i = 0; i < list->count; i++) {
        const PxRegion *r = &list->items[i];
        if (!first) {
            fprintf(fp, ",\n");
        }
        first = 0;
        fprintf(fp,
                "    {\"id\": %d, \"class_id\": %u, \"area\": %d, "
                "\"center\": {\"x\": %.3f, \"y\": %.3f, \"cx\": %d, \"cy\": %d}, "
                "\"bbox\": {\"x\": %d, \"y\": %d, \"w\": %d, \"h\": %d}, "
                "\"color\": {\"r\": %u, \"g\": %u, \"b\": %u, \"hex\": \"#%02x%02x%02x\"}}",
                r->id,
                r->class_id,
                r->area,
                r->center_x,
                r->center_y,
                r->cx,
                r->cy,
                r->bx,
                r->by,
                r->bw,
                r->bh,
                r->mean_r,
                r->mean_g,
                r->mean_b,
                r->mean_r,
                r->mean_g,
                r->mean_b);
    }
    fprintf(fp, "\n  ]\n}\n");
    return 0;
}

int px_serialize(const PixelTable *observation,
                 const char *observation_path,
                 const char *json_path,
                 PxPaintParams paint,
                 PxRegionFilter filter,
                 char *errbuf,
                 size_t errlen) {
    PxRegionList list;
    if (px_regions_extract(observation, paint, filter, &list, errbuf, errlen) < 0) {
        return -1;
    }
    FILE *fp = fopen(json_path, "w");
    if (!fp) {
        px_region_list_free(&list);
        set_err(errbuf, errlen, "px_serialize: open json failed");
        return -1;
    }
    int rc = px_regions_write_json(&list, &paint, &filter, observation_path, fp);
    fclose(fp);
    if (rc < 0) {
        px_region_list_free(&list);
        set_err(errbuf, errlen, "px_serialize: write failed");
        return -1;
    }
    long long raw = (long long)list.width * (long long)list.height * 3ll;
    long long form_bytes = 0;
    {
        FILE *sz = fopen(json_path, "rb");
        if (sz) {
            if (fseek(sz, 0, SEEK_END) == 0) {
                form_bytes = (long long)ftell(sz);
            }
            fclose(sz);
        }
    }
    printf("PX_SERIALIZE form_regions=%d rejected=%d out=%s form_bytes=%lld raw_rgb_bytes=%lld ratio=%.4f (delta vs #000000)\n",
           list.kept,
           list.rejected,
           json_path,
           form_bytes,
           raw,
           raw > 0 ? (double)form_bytes / (double)raw : 0.0);
    px_region_list_free(&list);
    return 0;
}
