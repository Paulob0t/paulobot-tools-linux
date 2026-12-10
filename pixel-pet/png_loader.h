#ifndef PNG_LOADER_H
#define PNG_LOADER_H

#include <stdint.h>

#define MAX_PNG_FRAMES 8

typedef struct {
    int loaded;
    int walk_n;
    int sit_n;
    int sleep_n;
    int jump_n;
    int stretch_n;
    int lick_n;
    uint32_t *walk[MAX_PNG_FRAMES];
    uint32_t *sit[MAX_PNG_FRAMES];
    uint32_t *sleep[MAX_PNG_FRAMES];
    uint32_t *jump[MAX_PNG_FRAMES];
    uint32_t *stretch[MAX_PNG_FRAMES];
    uint32_t *lick[MAX_PNG_FRAMES];
} PngPet;

int load_png_pet(const char *pet_name, int dst_w, int dst_h, PngPet *out);
void free_png_pet(PngPet *p);
void flip_buf_x(const uint32_t *src, uint32_t *dst, int w, int h);

#endif
