#define _GNU_SOURCE
#include "wl_layer_backend.h"
#include "wlr-layer-shell-client-protocol.h"
#include "xdg-output-client-protocol.h"
#include "xdg-shell-client-protocol.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#define MAX_OUTPUTS 4

typedef struct {
    struct wl_output *wl_out;
    struct zxdg_output_v1 *xdg_out;
    struct wl_surface *surface;
    struct zwlr_layer_surface_v1 *layer_surface;
    struct wl_buffer *buffers[2];
    uint32_t *shm_data[2];
    int buf_busy[2];
    int shm_size;
    int prev_x0[2];
    int prev_w[2];

    int log_x;
    int log_w;
    int mode_w;
    int surf_w;
    int surf_h;
    int configured;
    int closed;
} OutputStrip;

static struct wl_display *display = NULL;
static struct wl_registry *registry = NULL;
static struct wl_compositor *compositor = NULL;
static struct wl_shm *shm = NULL;
static struct zwlr_layer_shell_v1 *layer_shell = NULL;
static struct zxdg_output_manager_v1 *xdg_out_mgr = NULL;

static OutputStrip strips[MAX_OUTPUTS];
static int num_strips = 0;
static int spr_w = 64;
static int spr_h = 64;
static int init_done = 0;
static int outputs_changed = 0;

// Click sobre la mascota: la region de entrada solo cubre su hitbox,
// el resto de la franja sigue dejando pasar el mouse.
static struct wl_seat *seat = NULL;
static struct wl_pointer *pointer = NULL;
static int hit_x = 0, hit_y = 0, hit_w = 0, hit_h = 0;
static int clicked = 0;

static int create_shm_file(size_t size) {
    int fd = memfd_create("pixel-pet-shm", MFD_CLOEXEC);
    if (fd < 0) return -1;
    if (ftruncate(fd, (off_t)size) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

typedef struct {
    int strip_idx;
    int buf_idx;
} BufTag;

static BufTag buf_tags[MAX_OUTPUTS][2];

static void buffer_release(void *data, struct wl_buffer *wl_buf) {
    (void)wl_buf;
    BufTag *tag = (BufTag *)data;
    if (tag) strips[tag->strip_idx].buf_busy[tag->buf_idx] = 0;
}

static const struct wl_buffer_listener buffer_listener = {
    .release = buffer_release,
};

static void output_geometry(void *data, struct wl_output *out, int32_t x, int32_t y,
                            int32_t pw, int32_t ph, int32_t subpixel,
                            const char *make, const char *model, int32_t transform) {
    (void)out; (void)y; (void)pw; (void)ph;
    (void)subpixel; (void)make; (void)model; (void)transform;
    OutputStrip *s = (OutputStrip *)data;
    if (s->log_w == 0) s->log_x = x;
}

static void output_mode(void *data, struct wl_output *out, uint32_t flags,
                        int32_t width, int32_t height, int32_t refresh) {
    (void)out; (void)height; (void)refresh;
    OutputStrip *s = (OutputStrip *)data;
    if ((flags & WL_OUTPUT_MODE_CURRENT) && width > 0) {
        s->mode_w = width;
        if (s->log_w == 0) s->log_w = width;
    }
}

static void output_done(void *data, struct wl_output *out) { (void)data; (void)out; }
static void output_scale(void *data, struct wl_output *out, int32_t factor) {
    (void)data; (void)out; (void)factor;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
};

static void xdg_out_pos(void *data, struct zxdg_output_v1 *xo, int32_t x, int32_t y) {
    (void)xo; (void)y;
    OutputStrip *s = (OutputStrip *)data;
    s->log_x = x;
}

static void xdg_out_size(void *data, struct zxdg_output_v1 *xo, int32_t w, int32_t h) {
    (void)xo; (void)h;
    OutputStrip *s = (OutputStrip *)data;
    if (w > 0) s->log_w = w;
}

static void xdg_out_done(void *data, struct zxdg_output_v1 *xo) { (void)data; (void)xo; }
static void xdg_out_name(void *data, struct zxdg_output_v1 *xo, const char *n) { (void)data; (void)xo; (void)n; }
static void xdg_out_desc(void *data, struct zxdg_output_v1 *xo, const char *d) { (void)data; (void)xo; (void)d; }

static const struct zxdg_output_v1_listener xdg_out_listener = {
    .logical_position = xdg_out_pos,
    .logical_size = xdg_out_size,
    .done = xdg_out_done,
    .name = xdg_out_name,
    .description = xdg_out_desc,
};

static const struct wl_seat_listener seat_listener;
static void registry_global(void *data, struct wl_registry *reg, uint32_t name,
                            const char *iface, uint32_t version) {
    (void)data; (void)version;
    if (strcmp(iface, wl_compositor_interface.name) == 0) {
        compositor = wl_registry_bind(reg, name, &wl_compositor_interface, 4);
    } else if (strcmp(iface, wl_shm_interface.name) == 0) {
        shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
    } else if (strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0) {
        layer_shell = wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, 1);
    } else if (strcmp(iface, zxdg_output_manager_v1_interface.name) == 0) {
        xdg_out_mgr = wl_registry_bind(reg, name, &zxdg_output_manager_v1_interface, 3);
    } else if (strcmp(iface, wl_seat_interface.name) == 0 && !seat) {
        seat = wl_registry_bind(reg, name, &wl_seat_interface, version < 5 ? version : 5);
        wl_seat_add_listener(seat, &seat_listener, NULL);
    } else if (strcmp(iface, wl_output_interface.name) == 0) {
        if (init_done) {
            outputs_changed = 1;
            return;
        }
        if (num_strips < MAX_OUTPUTS) {
            OutputStrip *s = &strips[num_strips++];
            memset(s, 0, sizeof(*s));
            s->wl_out = wl_registry_bind(reg, name, &wl_output_interface, 2);
            wl_output_add_listener(s->wl_out, &output_listener, s);
        }
    }
}

static void registry_global_remove(void *data, struct wl_registry *reg, uint32_t name) {
    (void)data; (void)reg; (void)name;
    if (init_done) outputs_changed = 1;
}

static void ptr_enter(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)s; (void)sf; (void)x; (void)y;
}
static void ptr_leave(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *sf) {
    (void)d; (void)p; (void)s; (void)sf;
}
static void ptr_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)t; (void)x; (void)y;
}
static void ptr_button(void *d, struct wl_pointer *p, uint32_t s, uint32_t t, uint32_t btn, uint32_t st) {
    (void)d; (void)p; (void)s; (void)t; (void)btn;
    if (st == WL_POINTER_BUTTON_STATE_PRESSED) clicked = 1;
}
static void ptr_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) {
    (void)d; (void)p; (void)t; (void)a; (void)v;
}
static void ptr_frame(void *d, struct wl_pointer *p) { (void)d; (void)p; }
static void ptr_axis_source(void *d, struct wl_pointer *p, uint32_t s) { (void)d; (void)p; (void)s; }
static void ptr_axis_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) { (void)d; (void)p; (void)t; (void)a; }
static void ptr_axis_discrete(void *d, struct wl_pointer *p, uint32_t a, int32_t v) { (void)d; (void)p; (void)a; (void)v; }
static const struct wl_pointer_listener pointer_listener = {
    .enter = ptr_enter, .leave = ptr_leave, .motion = ptr_motion, .button = ptr_button,
    .axis = ptr_axis, .frame = ptr_frame, .axis_source = ptr_axis_source,
    .axis_stop = ptr_axis_stop, .axis_discrete = ptr_axis_discrete,
};
static void seat_caps(void *d, struct wl_seat *st, uint32_t caps) {
    (void)d;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !pointer) {
        pointer = wl_seat_get_pointer(st);
        wl_pointer_add_listener(pointer, &pointer_listener, NULL);
    } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && pointer) {
        wl_pointer_destroy(pointer);
        pointer = NULL;
    }
}
static void seat_name(void *d, struct wl_seat *st, const char *n) { (void)d; (void)st; (void)n; }
static const struct wl_seat_listener seat_listener = { .capabilities = seat_caps, .name = seat_name };

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *ls,
                            uint32_t serial, uint32_t width, uint32_t height) {
    OutputStrip *s = (OutputStrip *)data;
    if (width > 0) s->surf_w = (int)width;
    if (height > 0) s->surf_h = (int)height;
    zwlr_layer_surface_v1_ack_configure(ls, serial);
    s->configured = 1;
}

static void layer_closed(void *data, struct zwlr_layer_surface_v1 *ls) {
    (void)ls;
    OutputStrip *s = (OutputStrip *)data;
    s->closed = 1;
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    .configure = layer_configure,
    .closed = layer_closed,
};

static int init_strip_shm(int si) {
    OutputStrip *s = &strips[si];
    if (s->surf_w <= 0) s->surf_w = s->log_w > 0 ? s->log_w : 1920;
    if (s->surf_h <= 0) s->surf_h = spr_h;

    int stride = s->surf_w * 4;
    s->shm_size = stride * s->surf_h;
    int total_size = s->shm_size * 2;
    int fd = create_shm_file((size_t)total_size);
    if (fd < 0) return -1;

    uint8_t *base = mmap(NULL, (size_t)total_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (base == MAP_FAILED) {
        close(fd);
        return -1;
    }

    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, total_size);
    for (int i = 0; i < 2; i++) {
        s->shm_data[i] = (uint32_t *)(base + i * s->shm_size);
        s->buffers[i] = wl_shm_pool_create_buffer(
            pool, i * s->shm_size, s->surf_w, s->surf_h, stride, WL_SHM_FORMAT_ARGB8888);
        buf_tags[si][i].strip_idx = si;
        buf_tags[si][i].buf_idx = i;
        wl_buffer_add_listener(s->buffers[i], &buffer_listener, &buf_tags[si][i]);
        s->buf_busy[i] = 0;
        s->prev_x0[i] = -1;
        s->prev_w[i] = 0;
    }
    wl_shm_pool_destroy(pool);
    close(fd);
    return 0;
}

int wl_pet_init(int sprite_w, int sprite_h) {
    spr_w = sprite_w;
    spr_h = sprite_h;
    num_strips = 0;

    display = wl_display_connect(NULL);
    if (!display) return -1;

    registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &registry_listener, NULL);
    wl_display_roundtrip(display);
    wl_display_roundtrip(display);

    if (!compositor || !shm || !layer_shell || num_strips == 0) {
        wl_pet_close();
        return -2;
    }

    if (xdg_out_mgr) {
        for (int i = 0; i < num_strips; i++) {
            strips[i].xdg_out = zxdg_output_manager_v1_get_xdg_output(xdg_out_mgr, strips[i].wl_out);
            zxdg_output_v1_add_listener(strips[i].xdg_out, &xdg_out_listener, &strips[i]);
        }
        wl_display_roundtrip(display);
    }

    for (int i = 0; i < num_strips; i++) {
        OutputStrip *s = &strips[i];
        s->surf_w = s->log_w > 0 ? s->log_w : 1920;
        s->surf_h = spr_h;
        s->surface = wl_compositor_create_surface(compositor);

        struct wl_region *empty_region = wl_compositor_create_region(compositor);
        wl_surface_set_input_region(s->surface, empty_region);
        wl_region_destroy(empty_region);

        s->layer_surface = zwlr_layer_shell_v1_get_layer_surface(
            layer_shell, s->surface, s->wl_out,
            ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "pixel-pet");

        zwlr_layer_surface_v1_set_size(s->layer_surface, 0, (uint32_t)spr_h);
        zwlr_layer_surface_v1_set_anchor(
            s->layer_surface,
            ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_exclusive_zone(s->layer_surface, -1);
        zwlr_layer_surface_v1_set_keyboard_interactivity(
            s->layer_surface, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
        zwlr_layer_surface_v1_add_listener(s->layer_surface, &layer_listener, s);
        wl_surface_commit(s->surface);
    }

    for (;;) {
        int all_cfg = 1;
        for (int i = 0; i < num_strips; i++) {
            if (!strips[i].configured && !strips[i].closed) all_cfg = 0;
        }
        if (all_cfg) break;
        if (wl_display_dispatch(display) < 0) {
            wl_pet_close();
            return -3;
        }
    }

    for (int i = 0; i < num_strips; i++) {
        if (init_strip_shm(i) != 0) {
            wl_pet_close();
            return -4;
        }
    }

    init_done = 1;
    outputs_changed = 0;
    return 0;
}

static void clear_rect(uint32_t *dst, int surf_w, int x0, int w) {
    if (x0 < 0 || w <= 0 || x0 + w > surf_w) return;
    for (int row = 0; row < spr_h; row++) {
        memset(dst + row * surf_w + x0, 0, (size_t)w * 4);
    }
}

int wl_pet_step(const uint32_t *sprite_argb, int global_x, int y) {
    (void)y;
    if (!display) return -1;
    if (wl_display_dispatch_pending(display) < 0) return -1;
    if (outputs_changed) return -2;

    for (int si = 0; si < num_strips; si++) {
        OutputStrip *s = &strips[si];
        if (s->closed) return -2;
        if (!s->buffers[0]) continue;

        int mon_x0 = s->log_x;
        int mon_x1 = s->log_x + s->surf_w;
        int inter_l = global_x > mon_x0 ? global_x : mon_x0;
        int inter_r = (global_x + spr_w) < mon_x1 ? (global_x + spr_w) : mon_x1;
        int vis_w = inter_r - inter_l;

        int local_x = inter_l - mon_x0;
        int src_x = inter_l - global_x;

        // Si ni antes ni ahora está en este monitor, no hacer commit innecesario.
        if (vis_w <= 0 && s->prev_w[0] == 0 && s->prev_w[1] == 0) continue;

        int idx = !s->buf_busy[0] ? 0 : (!s->buf_busy[1] ? 1 : -1);
        if (idx < 0) {
            if (wl_display_roundtrip(display) < 0) return -1;
            idx = !s->buf_busy[0] ? 0 : 1;
        }

        s->buf_busy[idx] = 1;
        uint32_t *dst = s->shm_data[idx];

        int old_x = s->prev_x0[idx];
        int old_w = s->prev_w[idx];
        if (old_w > 0) clear_rect(dst, s->surf_w, old_x, old_w);

        if (vis_w > 0) {
            for (int row = 0; row < spr_h; row++) {
                memcpy(dst + row * s->surf_w + local_x,
                       sprite_argb + row * spr_w + src_x,
                       (size_t)vis_w * 4);
            }
            s->prev_x0[idx] = local_x;
            s->prev_w[idx] = vis_w;
        } else {
            s->prev_x0[idx] = -1;
            s->prev_w[idx] = 0;
        }

        struct wl_region *rg = wl_compositor_create_region(compositor);
        if (hit_w > 0 && hit_h > 0) wl_region_add(rg, global_x + hit_x - mon_x0, hit_y, hit_w, hit_h);
        wl_surface_set_input_region(s->surface, rg);
        wl_region_destroy(rg);

        wl_surface_attach(s->surface, s->buffers[idx], 0, 0);
        if (old_w > 0) wl_surface_damage_buffer(s->surface, old_x, 0, old_w, spr_h);
        if (vis_w > 0) wl_surface_damage_buffer(s->surface, local_x, 0, vis_w, spr_h);
        wl_surface_commit(s->surface);
    }

    wl_display_flush(display);
    return 0;
}

void wl_pet_world_bounds(int *min_x, int *max_x) {
    int lo = 0, hi = 1920;
    if (num_strips > 0) {
        lo = strips[0].log_x;
        hi = strips[0].log_x + strips[0].surf_w;
        for (int i = 1; i < num_strips; i++) {
            if (strips[i].log_x < lo) lo = strips[i].log_x;
            if (strips[i].log_x + strips[i].surf_w > hi) hi = strips[i].log_x + strips[i].surf_w;
        }
    }
    if (min_x) *min_x = lo;
    if (max_x) *max_x = hi;
}

void wl_pet_set_hitbox(int x, int y, int w, int h) {
    hit_x = x; hit_y = y; hit_w = w; hit_h = h;
}

int wl_pet_take_click(void) {
    int c = clicked;
    clicked = 0;
    return c;
}

void wl_pet_close(void) {
    if (pointer) { wl_pointer_destroy(pointer); pointer = NULL; }
    if (seat) { wl_seat_destroy(seat); seat = NULL; }
    for (int si = 0; si < num_strips; si++) {
        OutputStrip *s = &strips[si];
        for (int i = 0; i < 2; i++) {
            if (s->buffers[i]) { wl_buffer_destroy(s->buffers[i]); s->buffers[i] = NULL; }
        }
        if (s->shm_data[0]) { munmap(s->shm_data[0], (size_t)(s->shm_size * 2)); s->shm_data[0] = s->shm_data[1] = NULL; }
        if (s->layer_surface) { zwlr_layer_surface_v1_destroy(s->layer_surface); s->layer_surface = NULL; }
        if (s->surface) { wl_surface_destroy(s->surface); s->surface = NULL; }
        if (s->xdg_out) { zxdg_output_v1_destroy(s->xdg_out); s->xdg_out = NULL; }
        if (s->wl_out) { wl_output_destroy(s->wl_out); s->wl_out = NULL; }
    }
    if (xdg_out_mgr) { zxdg_output_manager_v1_destroy(xdg_out_mgr); xdg_out_mgr = NULL; }
    if (layer_shell) { zwlr_layer_shell_v1_destroy(layer_shell); layer_shell = NULL; }
    if (shm) { wl_shm_destroy(shm); shm = NULL; }
    if (compositor) { wl_compositor_destroy(compositor); compositor = NULL; }
    if (registry) { wl_registry_destroy(registry); registry = NULL; }
    if (display) { wl_display_disconnect(display); display = NULL; }
}
