#define _POSIX_C_SOURCE 200809L
#include "png_loader.h"

#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t *load_one_png(const char *path, int dst_w, int dst_h) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) { fclose(fp); return NULL; }
    png_infop info = png_create_info_struct(png);
    if (!info) { png_destroy_read_struct(&png, NULL, NULL); fclose(fp); return NULL; }

    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return NULL;
    }

    png_init_io(png, fp);
    png_read_info(png, info);

    int src_w = (int)png_get_image_width(png, info);
    int src_h = (int)png_get_image_height(png, info);
    png_byte ct = png_get_color_type(png, info);
    png_byte bd = png_get_bit_depth(png, info);

    if (bd == 16) png_set_strip_16(png);
    if (ct == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (ct == PNG_COLOR_TYPE_GRAY && bd < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (ct == PNG_COLOR_TYPE_RGB || ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
    }
    if (ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    png_read_update_info(png, info);

    png_bytep *rows = malloc((size_t)src_h * sizeof(png_bytep));
    size_t rowbytes = png_get_rowbytes(png, info);
    uint8_t *raw = malloc((size_t)src_h * rowbytes);
    if (!rows || !raw) {
        free(rows); free(raw);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return NULL;
    }
    for (int y = 0; y < src_h; y++) rows[y] = raw + (size_t)y * rowbytes;
    png_read_image(png, rows);

    png_destroy_read_struct(&png, &info, NULL);
    fclose(fp);

    uint32_t *out = calloc((size_t)(dst_w * dst_h), sizeof(uint32_t));
    if (out) {
        for (int dy = 0; dy < dst_h; dy++) {
            int sy = (dy * src_h) / dst_h;
            for (int dx = 0; dx < dst_w; dx++) {
                int sx = (dx * src_w) / dst_w;
                const uint8_t *px = rows[sy] + sx * 4;
                uint32_t r = px[0], g = px[1], b = px[2], a = px[3];
                // Premultiply alpha for WL_SHM_FORMAT_ARGB8888.
                r = (r * a + 127) / 255;
                g = (g * a + 127) / 255;
                b = (b * a + 127) / 255;
                out[dy * dst_w + dx] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
    }

    free(rows);
    free(raw);
    return out;
}

static int load_seq(const char *dir, const char *prefix, int dst_w, int dst_h, uint32_t *frames[MAX_PNG_FRAMES]) {
    int count = 0;
    char path[512];
    for (int i = 0; i < MAX_PNG_FRAMES; i++) {
        snprintf(path, sizeof(path), "%s/%s_%d.png", dir, prefix, i);
        uint32_t *buf = load_one_png(path, dst_w, dst_h);
        if (!buf) break;
        frames[count++] = buf;
    }
    return count;
}

int load_png_pet(const char *pet_name, int dst_w, int dst_h, PngPet *out) {
    memset(out, 0, sizeof(*out));
    const char *home = getenv("HOME");
    if (!home || !pet_name) return 0;

    char dir[512];
    snprintf(dir, sizeof(dir), "%s/.config/pixel-pet/pets/%s", home, pet_name);

    out->walk_n = load_seq(dir, "walk", dst_w, dst_h, out->walk);
    out->sit_n = load_seq(dir, "sit", dst_w, dst_h, out->sit);
    out->sleep_n = load_seq(dir, "sleep", dst_w, dst_h, out->sleep);
    // Opcionales: si faltan, main.c cae a walk/sit.
    out->jump_n = load_seq(dir, "jump", dst_w, dst_h, out->jump);
    out->stretch_n = load_seq(dir, "stretch", dst_w, dst_h, out->stretch);
    out->lick_n = load_seq(dir, "lick", dst_w, dst_h, out->lick);

    if (out->walk_n == 0) {
        free_png_pet(out);
        return 0;
    }
    out->loaded = 1;
    return 1;
}

void free_png_pet(PngPet *p) {
    for (int i = 0; i < MAX_PNG_FRAMES; i++) {
        free(p->walk[i]); p->walk[i] = NULL;
        free(p->sit[i]); p->sit[i] = NULL;
        free(p->sleep[i]); p->sleep[i] = NULL;
        free(p->jump[i]); p->jump[i] = NULL;
        free(p->stretch[i]); p->stretch[i] = NULL;
        free(p->lick[i]); p->lick[i] = NULL;
    }
    p->loaded = 0;
}

void flip_buf_x(const uint32_t *src, uint32_t *dst, int w, int h) {
    for (int y = 0; y < h; y++) {
        const uint32_t *srow = src + y * w;
        uint32_t *drow = dst + y * w;
        for (int x = 0; x < w; x++) {
            drow[x] = srow[w - 1 - x];
        }
    }
}
