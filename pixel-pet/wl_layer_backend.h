#ifndef WL_LAYER_BACKEND_H
#define WL_LAYER_BACKEND_H

#include <stdint.h>

int wl_pet_init(int sprite_w, int sprite_h);
int wl_pet_step(const uint32_t *sprite_argb, int global_x, int y);
void wl_pet_world_bounds(int *min_x, int *max_x);
// Rectangulo clicable en coords de la ventana de la mascota.
void wl_pet_set_hitbox(int x, int y, int w, int h);
// 1 si hubo click desde la ultima llamada.
int wl_pet_take_click(void);
void wl_pet_close(void);

#endif
