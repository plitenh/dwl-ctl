#include <errno.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pixel_table.h"

static void set_err(char *errbuf, size_t errlen, const char *msg) {
    if (errbuf && errlen) {
        snprintf(errbuf, errlen, "%s", msg);
    }
}

int pixel_table_init(PixelTable *t, int width, int height) {
    if (!t || width <= 0 || height <= 0) {
        return -1;
    }
    size_t n = (size_t)width * (size_t)height * 3u;
    unsigned char *rgb = calloc(1, n);
    if (!rgb) {
        return -1;
    }
    t->width = width;
    t->height = height;
    t->rgb = rgb;
    return 0;
}

void pixel_table_free(PixelTable *t) {
    if (!t) {
        return;
    }
    free(t->rgb);
    t->rgb = NULL;
    t->width = 0;
    t->height = 0;
}

void pixel_table_fill(PixelTable *t, unsigned char r, unsigned char g, unsigned char b) {
    if (!t || !t->rgb) {
        return;
    }
    size_t n = (size_t)t->width * (size_t)t->height;
    for (size_t i = 0; i < n; i++) {
        t->rgb[i * 3u] = r;
        t->rgb[i * 3u + 1u] = g;
        t->rgb[i * 3u + 2u] = b;
    }
}

int pixel_table_get(const PixelTable *t, int x, int y, unsigned char *r, unsigned char *g, unsigned char *b) {
    if (!t || !t->rgb || x < 0 || y < 0 || x >= t->width || y >= t->height) {
        return -1;
    }
    size_t i = ((size_t)y * (size_t)t->width + (size_t)x) * 3u;
    if (r) {
        *r = t->rgb[i];
    }
    if (g) {
        *g = t->rgb[i + 1u];
    }
    if (b) {
        *b = t->rgb[i + 2u];
    }
    return 0;
}

int pixel_table_set(PixelTable *t, int x, int y, unsigned char r, unsigned char g, unsigned char b) {
    if (!t || !t->rgb || x < 0 || y < 0 || x >= t->width || y >= t->height) {
        return -1;
    }
    size_t i = ((size_t)y * (size_t)t->width + (size_t)x) * 3u;
    t->rgb[i] = r;
    t->rgb[i + 1u] = g;
    t->rgb[i + 2u] = b;
    return 0;
}

int pixel_table_load_png(PixelTable *t, const char *path, char *errbuf, size_t errlen) {
    if (!t || !path || !path[0]) {
        set_err(errbuf, errlen, "pixel_table: need path");
        return -1;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        set_err(errbuf, errlen, "pixel_table: open failed");
        return -1;
    }

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) {
        fclose(fp);
        set_err(errbuf, errlen, "pixel_table: png_create_read_struct failed");
        return -1;
    }
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_read_struct(&png, NULL, NULL);
        fclose(fp);
        set_err(errbuf, errlen, "pixel_table: png_create_info_struct failed");
        return -1;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        set_err(errbuf, errlen, "pixel_table: png read error");
        return -1;
    }

    png_init_io(png, fp);
    png_read_info(png, info);
    int width = (int)png_get_image_width(png, info);
    int height = (int)png_get_image_height(png, info);
    png_byte color_type = png_get_color_type(png, info);
    png_byte bit_depth = png_get_bit_depth(png, info);

    if (bit_depth == 16) {
        png_set_strip_16(png);
    }
    if (color_type == PNG_COLOR_TYPE_PALETTE) {
        png_set_palette_to_rgb(png);
    }
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) {
        png_set_expand_gray_1_2_4_to_8(png);
    }
    if (png_get_valid(png, info, PNG_INFO_tRNS)) {
        png_set_tRNS_to_alpha(png);
    }
    if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    if (color_type == PNG_COLOR_TYPE_RGB_ALPHA || color_type == PNG_COLOR_TYPE_GRAY_ALPHA ||
        color_type == PNG_COLOR_TYPE_PALETTE) {
        png_set_strip_alpha(png);
    }
    png_read_update_info(png, info);

    if (pixel_table_init(t, width, height) < 0) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        set_err(errbuf, errlen, "pixel_table: oom");
        return -1;
    }

    png_bytep *rows = malloc((size_t)height * sizeof(png_bytep));
    if (!rows) {
        pixel_table_free(t);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        set_err(errbuf, errlen, "pixel_table: oom rows");
        return -1;
    }
    for (int y = 0; y < height; y++) {
        rows[y] = t->rgb + (size_t)y * (size_t)width * 3u;
    }
    png_read_image(png, rows);
    free(rows);
    png_destroy_read_struct(&png, &info, NULL);
    fclose(fp);
    return 0;
}

int pixel_table_save_png(const PixelTable *t, const char *path, char *errbuf, size_t errlen) {
    if (!t || !t->rgb || !path || !path[0]) {
        set_err(errbuf, errlen, "pixel_table: need table and path");
        return -1;
    }

    FILE *fp = fopen(path, "wb");
    if (!fp) {
        set_err(errbuf, errlen, "pixel_table: open for write failed");
        return -1;
    }

    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) {
        fclose(fp);
        set_err(errbuf, errlen, "pixel_table: png_create_write_struct failed");
        return -1;
    }
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_write_struct(&png, NULL);
        fclose(fp);
        set_err(errbuf, errlen, "pixel_table: png_create_info_struct failed");
        return -1;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        set_err(errbuf, errlen, "pixel_table: png write error");
        return -1;
    }

    png_init_io(png, fp);
    png_set_IHDR(png,
                 info,
                 (png_uint_32)t->width,
                 (png_uint_32)t->height,
                 8,
                 PNG_COLOR_TYPE_RGB,
                 PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT,
                 PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);

    png_bytep *rows = malloc((size_t)t->height * sizeof(png_bytep));
    if (!rows) {
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        set_err(errbuf, errlen, "pixel_table: oom rows");
        return -1;
    }
    for (int y = 0; y < t->height; y++) {
        rows[y] = t->rgb + (size_t)y * (size_t)t->width * 3u;
    }
    png_write_image(png, rows);
    png_write_end(png, NULL);
    free(rows);
    png_destroy_write_struct(&png, &info);
    fclose(fp);
    return 0;
}
